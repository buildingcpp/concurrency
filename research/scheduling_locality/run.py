"""Run matched trials in a different order each round. CSV goes to stdout."""

import argparse
import csv
import random
import subprocess
import sys


def signal_controls(threads):
    for backend in ("st0", "st1"):
        for layout in ("same-leaf", "cross-tree", "shuffled"):
            yield backend, layout, "follow", len(threads), threads


def cases(cpus, queues, intermediate=False):
    if intermediate:
        size = len(cpus) // 2
    else:
        yield from signal_controls(cpus[:1])
        size = len(cpus)

    while size:
        threads = cpus[:size]
        if size > 1:
            yield from signal_controls(threads)

        for layout in ("cross-tree", "shuffled"):
            for policy in ("prefer", "scan", "shard"):
                yield "st1", layout, policy, size, threads

        for policy in ("follow", "prefer", "scan"):
            for layout in ("chain-first", "stage-first"):
                yield "wc", layout, policy, size, threads
            if size == len(cpus):
                # Leave one preferred range without its usual selector.
                yield "wc", "chain-first", policy, size, threads[:-1]

        if queues:
            for backend in ("moodycamel", "tbb", "boost"):
                yield backend, "cross-tree", "follow", size, threads

        if not intermediate:
            return
        size //= 2


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable")
    parser.add_argument("--cpus", nargs="+", required=True, type=int)
    parser.add_argument("--ms", type=int, default=500)
    parser.add_argument("--trials", type=int, default=5)
    parser.add_argument("--queues", action="store_true")
    parser.add_argument("--intermediate", action="store_true", help="run only the missing points for the scaling graphs")
    args = parser.parse_args()
    if len(args.cpus) not in (2, 4, 8, 16, 32) or len(set(args.cpus)) != len(args.cpus):
        parser.error("Choose 2, 4, 8, 16 or 32 distinct CPUs for the matched ST and WC runs")
    if args.trials < 1 or args.ms < 1:
        parser.error("Duration and trial count must be positive")

    schedule = list(cases(args.cpus, args.queues, args.intermediate))
    rng = random.Random(520)
    output = csv.writer(sys.stdout, lineterminator="\n")
    first = True
    for trial in range(1, args.trials + 1):
        rng.shuffle(schedule)
        for backend, layout, policy, ranges, cpus in schedule:
            command = [args.executable, backend, layout, policy, str(args.ms), str(ranges), *map(str, cpus)]
            result = subprocess.check_output(command, text=True, timeout=args.ms / 1000 + 30)
            header, row = csv.reader(result.splitlines())
            if first:
                output.writerow(["trial", *header])
                first = False
            output.writerow([trial, *row])
            sys.stdout.flush()


if __name__ == "__main__":
    main()
