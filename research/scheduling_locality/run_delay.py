"""Measure service delay independently from the throughput trials."""

import argparse
import csv
import random
import subprocess
import sys


def cases():
    for scenario in ("active", "pause", "exit"):
        for backend in ("st0", "st1"):
            for layout in ("same-leaf", "cross-tree", "shuffled"):
                for policy in ("follow", "prefer", "scan", "shard"):
                    yield backend, layout, policy, scenario
        for policy in ("follow", "prefer", "scan"):
            for layout in ("chain-first", "stage-first"):
                yield "wc", layout, policy, scenario
            yield "release", "chain-first", policy, scenario


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable")
    parser.add_argument("--cpus", nargs="+", required=True, type=int)
    parser.add_argument("--trials", type=int, default=5)
    parser.add_argument("--progress", action="store_true", help="trace initial WC requests during a pause")
    args = parser.parse_args()
    if len(args.cpus) not in (2, 4, 8, 16, 32) or len(set(args.cpus)) != len(args.cpus):
        parser.error("Choose 2, 4, 8, 16 or 32 distinct CPUs")
    if args.trials < 1:
        parser.error("Trial count must be positive")

    schedule = list(cases())
    if args.progress:
        schedule = [("wc", "chain-first", policy, "pause") for policy in ("follow", "prefer", "scan")]
    rng = random.Random(520)
    output = csv.writer(sys.stdout, lineterminator="\n")
    for trial in range(1, args.trials + 1):
        rng.shuffle(schedule)
        for index, case in enumerate(schedule):
            command = [args.executable, *case, *map(str, args.cpus)]
            if args.progress:
                command.append("--progress")
            result = subprocess.check_output(command, text=True, timeout=30)
            header, row = csv.reader(result.splitlines())
            if trial == 1 and index == 0:
                output.writerow(["trial", *header])
            output.writerow([trial, *row])
            sys.stdout.flush()


if __name__ == "__main__":
    main()
