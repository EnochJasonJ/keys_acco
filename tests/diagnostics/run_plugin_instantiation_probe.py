#!/usr/bin/env python3
"""Diagnose one scanned effect in a bounded, write-protected child on macOS."""

import argparse
import json
import os
from pathlib import Path
import subprocess
import time


# Inherited log descriptors remain writable. The child itself cannot modify
# files, persisted preferences or use the network, including in normal-home mode.
PROFILE = "(version 1)(allow default)(deny file-write*)(deny user-preference-write)(deny network*)"


def run_child(command, env, directory, stage, timeout):
    stdout = directory / f"{stage}.stdout"
    stderr = directory / f"{stage}.stderr"
    started = time.monotonic()
    sample_status = None
    with stdout.open("wb") as out, stderr.open("wb") as err:
        child = subprocess.Popen(
            ["/usr/bin/sandbox-exec", "-p", PROFILE, *command],
            stdin=subprocess.DEVNULL, stdout=out, stderr=err, env=env,
        )
        timed_out = False
        try:
            child.wait(timeout=min(4, timeout / 2))
        except subprocess.TimeoutExpired:
            try:
                sample = subprocess.run(
                    ["/usr/bin/sample", str(child.pid), "1", "-file", str(directory / f"{stage}.sample.txt")],
                    capture_output=True, timeout=min(2.5, timeout / 3), check=False,
                )
                sample_status = sample.returncode
                (directory / f"{stage}.sample.stderr").write_bytes(sample.stderr)
            except subprocess.TimeoutExpired:
                sample_status = "timed out"
            try:
                child.wait(timeout=max(0, timeout - (time.monotonic() - started)))
            except subprocess.TimeoutExpired:
                timed_out = True
                child.kill()
                try:
                    child.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    pass  # The OS may defer reaping an uninterruptible syscall.
        status = child.poll()
        return {
            "exit_status": status if status is not None and status >= 0 else None,
            "signal": -status if status is not None and status < 0 else None,
            "timed_out": timed_out,
            "reap_pending": status is None,
            "wall_seconds": round(time.monotonic() - started, 3),
            "sample_status": sample_status,
        }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--scanner", required=True, type=Path)
    parser.add_argument("--probe", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--format", choices=("AU", "VST3"), required=True)
    parser.add_argument("--candidate", required=True)
    parser.add_argument("--id", help="Choose a specific class if discovery yields multiple effects.")
    parser.add_argument("--isolated-home", type=Path, help="Override the effective Cocoa home for the child.")
    parser.add_argument("--override-home", action="store_true", help="Also set the child's HOME to --isolated-home.")
    parser.add_argument("--rate", type=int, default=44100)
    parser.add_argument("--frames", type=int, default=512)
    parser.add_argument("--timeout", type=int, choices=range(5, 61), default=15, metavar="5..60")
    args = parser.parse_args()

    directory = args.output.resolve()
    directory.mkdir(parents=True, exist_ok=False)
    env = dict(os.environ)
    env.pop("CFFIXED_USER_HOME", None)
    if args.isolated_home:
        env["CFFIXED_USER_HOME"] = str(args.isolated_home.resolve())
        if args.override_home:
            env["HOME"] = env["CFFIXED_USER_HOME"]
    elif args.override_home:
        parser.error("--override-home requires --isolated-home")

    report = {
        "mode": "isolated-home" if args.isolated_home else "normal-home",
        "shell_home_overridden": args.override_home,
        "write_protected": True, "network_denied": True,
        "format": args.format, "candidate": args.candidate, "rate": args.rate, "frames": args.frames,
        "timeout_seconds": args.timeout,
    }
    report["discovery"] = run_child(
        [str(args.scanner.resolve()), "1", "inspect", args.format, args.candidate],
        env, directory, "discovery", args.timeout,
    )
    if report["discovery"]["exit_status"] == 0:
        payload = json.loads((directory / "discovery.stdout").read_text())
        matches = [
            item for item in payload["items"]
            if not item["instrument"] and (args.id is None or item["id"] == args.id)
        ]
        report["discovery"].update(ok=payload["ok"], matched_effects=len(matches), error=payload["error"])
        if payload["ok"] and len(matches) == 1:
            item = matches[0]
            description = directory / "description.xml"
            description.write_text(item["description"])
            report["name"] = item["name"]
            report["instantiation"] = run_child(
                [str(args.probe.resolve()), item["format"], item["id"], str(description),
                 str(args.rate), str(args.frames)],
                env, directory, "instantiation", args.timeout,
            )
    (directory / "report.json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report))


if __name__ == "__main__":
    main()
