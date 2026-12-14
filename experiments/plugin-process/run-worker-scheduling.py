#!/usr/bin/env python3
"""Run serialized ADR 0006 scheduling comparisons and preserve every outcome."""
import argparse
import os
from pathlib import Path
import subprocess
import sys

parser = argparse.ArgumentParser()
parser.add_argument("--build", type=Path, required=True)
parser.add_argument("--fixture", type=Path, required=True)
parser.add_argument("--diagnostics", type=Path, required=True)
parser.add_argument("--output", type=Path, required=True)
parser.add_argument("--full", action="store_true", help="60-second sample-rate/buffer/track matrix")
args = parser.parse_args()
args.output.mkdir(parents=True, exist_ok=True)

host = args.build.resolve() / "KeysInsertSupervisor"
worker = args.build.resolve() / "KeysInsertWorker"
policies = {
    "fixed": None, "cadence": "KEYS_INSERT_CADENCE_POLL",
    "adaptive": "KEYS_INSERT_ADAPTIVE", "mach": "KEYS_INSERT_MACH",
    "event": "KEYS_INSERT_EXPERIMENT_WAKE",
}
outcomes = []
fixture = args.fixture.resolve()
au = args.diagnostics / "verified-au-normal/description.xml"
vinyl = args.diagnostics / "verified-vinyl-normal/description.xml"


def run(policy, label, rate, frames, count, seconds, effects, editor=False, load=False, idle=False):
    environment = os.environ.copy()
    for flag in (*policies.values(), "KEYS_INSERT_ACTIVE_EDITOR", "KEYS_INSERT_MEASURE_IDLE"):
        if flag:
            environment.pop(flag, None)
    if policies[policy]:
        environment[policies[policy]] = "1"
    if editor:
        environment["KEYS_INSERT_ACTIVE_EDITOR"] = "1"
    if idle:
        environment["KEYS_INSERT_MEASURE_IDLE"] = "1"
    competitors = []
    try:
        if load:
            for _ in range(2):
                competitors.append(subprocess.Popen([sys.executable, "-c", "while True: pass"]))
        destination = args.output / f"{policy}-{label}-{rate}-{frames}-{count}-{seconds}s.log"
        with destination.open("x") as log:
            try:
                result = subprocess.run([host, worker, "matrix", str(rate), str(frames), str(count),
                                        str(seconds), *effects], stdout=log, stderr=subprocess.STDOUT,
                                        env=environment, check=False, timeout=seconds + 45)
                status = result.returncode
            except subprocess.TimeoutExpired:
                status = 124
        row = next((line for line in destination.read_text(errors="replace").splitlines()
                    if line.startswith("rate=")), "")
        fields = dict(item.split("=", 1) for item in row.split())
        gate = bool(fields) and status == 0 and not any(int(fields[key]) for key in
                                                        ("late", "dropped", "overrun", "late_wakes", "worker_failures"))
        print(destination.name, f"exit={status}", "delivery=clean" if gate else "delivery=failed",
              *(f"{key}={fields[key]}" for key in ("late", "dropped", "recovery_max_blocks") if key in fields),
              flush=True)
        outcomes.append(gate)
    finally:
        for child in competitors:
            child.terminate()
            try:
                child.wait(timeout=5)
            except subprocess.TimeoutExpired:
                child.kill()
                child.wait()


if args.full:
    # The explicit full suite preserves gate failures and continues collecting
    # independent rows. Use the targeted default before committing to this run.
    for rate in (44100, 48000):
        for frames in (64, 128, 256, 512):
            for count in (1, 4, 8, 16):
                for name, effect in (("fixture", fixture), ("au", au), ("vinyl", vinyl)):
                    run("fixed", name, rate, frames, count, 60, [effect])
else:
    for policy in policies:
        run(policy, "fixture", 48000, 64, 16, 5, [fixture], idle=True)
        run(policy, "vinyl", 48000, 128, 16, 5, [vinyl])
    for policy in ("fixed", "mach", "event"):
        run(policy, "fixture", 48000, 64, 16, 60, [fixture])
    run("fixed", "editor-mixed", 48000, 512, 4, 60, [au, vinyl], editor=True)
    run("fixed", "competing-fixture", 48000, 64, 16, 60, [fixture], load=True)


# A completed process only certifies telemetry capture. Any missed deadline
# still fails the nominal delivery gate and is visible in the exit status.
sys.exit(0 if outcomes and all(outcomes) else 1)
