"""Run matched native viewport measurements on one unlocked macOS desktop."""

import argparse
import csv
import json
import math
from pathlib import Path
import re
import statistics
import subprocess
import time

FIXTURES = ("4096", "65536", "262144", "dense")
PHASES = ("scroll", "zoom", "select", "marquee", "playhead")
SAMPLE_FIELDS = (
    "projection_ms", "cpu_paint_ms", "event_to_cpu_paint_ms",
    "dispatch_to_invalidation_ms", "invalidation_to_render_ms",
    "swapchain_acquire_ms", "command_encode_ms", "submit_ms",
    "submit_to_fence_ms", "prepare_ms", "event_to_submit_ms",
    "visible_notes", "clip_logical_pixels", "uploaded_bytes", "drawn_quads",
    "queued_to_receipt_ms", "gpu_execution_ms", "receipt_to_gpu_end_ms",
    "receipt_to_present_ms", "present_interval_ms",
)


def distribution(values):
    ordered = sorted(values)
    return {
        f"p{p}": ordered[math.ceil(p * len(ordered) / 100) - 1]
        for p in (50, 95, 99, 100)
    }


def execute(executable, arguments, log, timeout):
    with log.open("w") as output:
        subprocess.run([executable, *arguments], stdout=output, stderr=subprocess.STDOUT,
                       check=True, timeout=timeout)
    return log.read_text().splitlines()


def replay(executable, fixture, frames, log, fence=False):
    arguments = [f"--notes={fixture}", "--replay", f"--frames={frames}"]
    if fence:
        arguments.append("--fence")
    lines = execute(executable, arguments, log, frames / 6 + 20)
    dimensions = re.search(r"logical_grid=\S+ scale=\S+", "\n".join(lines))
    header = next(i for i, line in enumerate(lines) if line.startswith("phase,frame,"))
    rows = list(csv.DictReader(lines[header:]))
    if not dimensions or len(rows) != frames * len(PHASES):
        raise ValueError(f"Incomplete replay: {log}")
    for index, row in enumerate(rows):
        phase, frame = divmod(index, frames)
        expected_rebuilds = 1 if PHASES[phase] in ("scroll", "zoom") else 0
        if (row["phase"], int(row["frame"]), int(row["projection_rebuilds"])) != (
            PHASES[phase], frame, expected_rebuilds
        ):
            raise ValueError(f"Unexpected replay step: {log}, row {index}")
    return dimensions.group(), rows


def cpu_sample(pid):
    wall = time.monotonic()
    cpu, rss = subprocess.check_output(
        ["/bin/ps", "-o", "time=,rss=", "-p", str(pid)], text=True
    ).split()
    seconds = 0.0
    for part in cpu.split(":"):
        seconds = seconds * 60 + float(part)
    return wall, seconds, int(rss) / 1024


def idle(executable, log):
    with log.open("w") as output, subprocess.Popen(
        [executable, "--idle-seconds=12"], stdout=output, stderr=subprocess.STDOUT
    ) as process:
        try:
            time.sleep(4)
            start, cpu_start, rss_start = cpu_sample(process.pid)
            time.sleep(6)
            end, cpu_end, rss_end = cpu_sample(process.pid)
            if process.wait(timeout=10):
                raise RuntimeError(f"Idle harness exited unsuccessfully: {log}")
        finally:
            if process.poll() is None:
                process.terminate()
    content = log.read_text()
    return {
        "window_seconds": end - start,
        "one_core_percent": 100 * (cpu_end - cpu_start) / (end - start),
        "rss_start_mib": rss_start,
        "rss_end_mib": rss_end,
        "total_grid_paints": int(content.split("idle_grid_paints=")[1].strip()),
    }


def presentation_counts(rows):
    counts = {"presented": 0, "reported_dropped": 0, "unavailable": 0}
    names = {-1: "unavailable", 0: "reported_dropped", 1: "presented"}
    for row in rows:
        counts[names[int(row["presentation_status"])]] += 1
    return counts


def phase_summary(rows):
    report = {}
    for phase in PHASES:
        group = [row for row in rows if row["phase"] == phase]
        metrics = {}
        for field in SAMPLE_FIELDS:
            values = [float(row[field]) for row in group if field in row and float(row[field]) >= 0]
            if values:
                metrics[field] = distribution(values)
        if "cpu_paint_ms" in metrics:
            metrics["projection_plus_cpu_paint_ms"] = distribution([
                float(row["projection_ms"]) + float(row["cpu_paint_ms"]) for row in group
            ])
        elif "submit_to_fence_ms" in metrics:
            metrics["input_to_fence_ms"] = distribution([
                float(row["event_to_submit_ms"]) + float(row["submit_to_fence_ms"]) for row in group
            ])
        if group and "presentation_status" in group[0]:
            metrics["presentation_counts"] = presentation_counts(group)
        report[phase] = metrics
    return report


def startup_fields(lines):
    return {
        match[0]: float(match[1])
        for line in lines
        for match in re.findall(r"((?:startup|first)_[a-z_]+_ms)=([0-9.]+)", line)
    }


def signature(rows):
    fields = ("phase", "frame", "input_x", "input_y", "visible_notes", "projection_rebuilds")
    return [tuple(row[field] for field in fields) for row in rows]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--juce", type=Path, required=True)
    parser.add_argument("--sdl", type=Path, required=True)
    parser.add_argument("--metal", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--startup-trials", type=int, default=10)
    parser.add_argument("--idle-trials", type=int, default=3)
    parser.add_argument("--frames", type=int, default=120)
    parser.add_argument("--trials", type=int, default=3)
    args = parser.parse_args()
    if not 1 <= args.frames <= 3600 or min(args.trials, args.startup_trials, args.idle_trials) < 1:
        parser.error("Frames must be 1–3600 and trials must be positive")
    args.out.mkdir(parents=True, exist_ok=False)
    backends = {"juce": args.juce.resolve(), "sdl": args.sdl.resolve()}
    if args.metal:
        backends["metal"] = args.metal.resolve()
    samples = {name: {size: [] for size in FIXTURES} for name in backends}
    report = {
        "frames_per_phase": args.frames, "trials": args.trials,
        "startup_trials": args.startup_trials, "idle_trials": args.idle_trials,
    }

    for fixture in FIXTURES:
        for name, executable in backends.items():
            replay(executable, fixture, 24, args.out / f"{name}-{fixture}-warmup.csv")
    for trial in range(args.trials):
        names = tuple(backends)
        shift = trial % len(names)
        order = names[shift:] + names[:shift]
        for fixture in FIXTURES:
            runs = {}
            for name in order:
                print(f"Replay {trial + 1}/{args.trials}, {fixture}, {name}", flush=True)
                runs[name] = replay(backends[name], fixture, args.frames,
                                    args.out / f"{name}-{fixture}-{trial + 1}.csv")
                samples[name][fixture].extend(runs[name][1])
            reference = runs["juce"][0], signature(runs["juce"][1])
            for name, (dimensions, rows) in runs.items():
                if (dimensions, signature(rows)) != reference:
                    raise ValueError(f"{name} used a different viewport or trace: {fixture}, trial {trial + 1}")
            report["viewport"] = reference[0]

    for name, executable in backends.items():
        startup = {}
        for trial in range(args.startup_trials):
            lines = execute(executable, ["--idle-seconds=1"], args.out / f"{name}-startup-{trial + 1}.log", 8)
            for field, value in startup_fields(lines).items():
                startup.setdefault(field, []).append(value)
        idle_runs = [idle(executable, args.out / f"{name}-idle-{trial + 1}.log") for trial in range(args.idle_trials)]
        report[name] = {
            "binary_bytes": executable.stat().st_size,
            "startup_ms": {key: distribution(values) for key, values in startup.items()},
            "idle_runs": idle_runs,
            "idle_cpu_median_one_core_percent": statistics.median(run["one_core_percent"] for run in idle_runs),
            "idle_end_rss_mib": distribution([run["rss_end_mib"] for run in idle_runs]),
            "fixtures": {fixture: phase_summary(samples[name][fixture]) for fixture in FIXTURES},
        }

    _, fenced = replay(backends["sdl"], "dense", args.frames, args.out / "sdl-dense-fence.csv", fence=True)
    report["sdl_dense_synchronous_fence_probe"] = phase_summary(fenced)
    (args.out / "summary.json").write_text(json.dumps(report, indent=2) + "\n")
    print(args.out / "summary.json")


if __name__ == "__main__":
    main()
