#!/usr/bin/env python3
"""Exercise the disconnected worker with retained scanner descriptions only."""
import argparse
import hashlib
import pathlib
import subprocess
import sys
import xml.etree.ElementTree as ET


parser = argparse.ArgumentParser()
parser.add_argument("--build", type=pathlib.Path, required=True)
parser.add_argument("--diagnostics", type=pathlib.Path, required=True)
parser.add_argument("--output", type=pathlib.Path, required=True)
parser.add_argument("--matrix", action="store_true")
parser.add_argument("--seconds", type=int, default=2)
args = parser.parse_args()
args.output.mkdir(parents=True, exist_ok=True)
plugins = {
    name: args.diagnostics / f"verified-{name}-normal" / "description.xml"
    for name in ("fixture", "au", "vinyl", "micro")
}
# The original fixture descriptor pointed at a build directory. Resolve to its
# retained bundle without changing the original scan evidence.
fixture = ET.parse(plugins["fixture"])
fixture.getroot().set("file", str((args.diagnostics / "Keys Effect Probe Fixture.vst3").resolve()))
plugins["fixture"] = args.output / "fixture-description.xml"
fixture.write(plugins["fixture"], encoding="utf-8", xml_declaration=True)

command = [str((args.build / name).resolve()) for name in ("KeysInsertSupervisor", "KeysInsertWorker")]
with (args.output / "SHA256SUMS.txt").open("w") as hashes:
    for name in [*command, *plugins.values()]:
        path = pathlib.Path(name)
        print(f"{hashlib.sha256(path.read_bytes()).hexdigest()}  {path}", file=hashes)


def run(label, *arguments, timeout=75):
    line = [*command, *(str(argument) for argument in arguments)]
    with (args.output / f"{label}.log").open("w") as output:
        try:
            result = subprocess.run(line, stdout=output, stderr=subprocess.STDOUT, timeout=timeout, check=False)
            status = result.returncode
        except subprocess.TimeoutExpired:
            status = 124
    if status == 0 and label in {"fixture", "fixture-chain", "au", "vinyl", "micro-reject"}:
        log = (args.output / f"{label}.log").read_text(errors="replace")
        expectations = {"fixture": "energy_ratio=0.062500000",
                        "fixture-chain": "energy_ratio=0.003906250",
                        "au": "editor=opened_closed", "vinyl": "latency_samples=336",
                        "micro-reject": "effect_io midi_in=1 midi_out=0"}
        if expectations[label] not in log:
            status = 1
    print(f"{label} exit={status}", flush=True)
    return status


failures = [
    run("fixture", "probe", plugins["fixture"]),
    run("fixture-chain", "probe", plugins["fixture"], plugins["fixture"]),
    run("au", "probe", plugins["au"]),
    run("vinyl", "probe", plugins["vinyl"]),
    run("au-vst3-chain", "probe", plugins["au"], plugins["vinyl"]),
    run("vst3-au-chain", "probe", plugins["vinyl"], plugins["au"]),
    run("micro-reject", "reject", plugins["micro"]),
    run("faults", "faults", plugins["fixture"]),
]

if args.matrix:
    for product in ("fixture", "au", "vinyl"):
        for rate, buffers, tracks in ((48000, (64, 128, 256, 512), (1, 4, 8, 16)),
                                      (44100, (64, 512), (1, 16))):
            for frames in buffers:
                for count in tracks:
                    failures.append(run(f"matrix-{product}-{rate}-{frames}-{count}", "matrix",
                                        rate, frames, count, args.seconds, plugins[product],
                                        timeout=70 + args.seconds))
sys.exit(bool(any(failures)))
