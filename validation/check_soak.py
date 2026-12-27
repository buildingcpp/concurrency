"""Check a Linux concurrency_soak_test log and summarize its cumulative samples."""

import argparse
from pathlib import Path
import re


parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("log", type=Path)
lines = parser.parse_args().log.read_text().splitlines()
start = re.fullmatch(r"START requested_seconds=(\d+)", lines[0]) if lines else None
if not start or len(lines) < 2:
    raise SystemExit("Missing START or result")
requested = int(start[1])
sample = re.compile(
    r"(PROGRESS|PASS) seconds=(\d+) rounds=(\d+) selected=(\d+) delivered=(\d+) "
    r"slots_reused=(\d+) VmHWM:\s+(\d+) kB VmRSS:\s+(\d+) kB"
)

previous_time = -1
previous_rounds = previous_selected = 0
memory = []
for line_number, line in enumerate(lines[1:], 2):
    match = sample.fullmatch(line)
    if not match:
        raise SystemExit(f"Unexpected output at line {line_number}: {line}")
    seconds, rounds, selected, delivered, slots, peak, rss = map(int, match.groups()[1:])
    final = line_number == len(lines)
    if (match[1] == "PASS") != final or (seconds >= requested) != final:
        raise SystemExit(f"Missing, early or misplaced PASS at line {line_number}")
    if seconds <= previous_time or rounds <= previous_rounds:
        raise SystemExit(f"Time or round count did not advance at line {line_number}")

    # Four depths, each with 100,000 attempts and at least one successful set.
    delta = rounds - previous_rounds
    if not 4 * delta <= selected - previous_selected <= 400_000 * delta:
        raise SystemExit(f"Impossible selection count at line {line_number}")
    if delivered != rounds * 200_000 or slots != rounds * 2_048:
        raise SystemExit(f"Inconsistent inbox or reuse totals at line {line_number}")
    memory.append((seconds, rss))
    previous_time, previous_rounds, previous_selected = seconds, rounds, selected

print(f"PASS {len(memory)} samples, {seconds:,} seconds, {rounds:,} rounds")
print(f"{selected:,} selections, {delivered:,} messages, {slots:,} slots reused")
print(f"RSS (KiB) first={memory[0][1]} final={rss} high_water={peak}")
if seconds >= 10_800:
    tail = [value for time, value in memory if time >= seconds - 10_800]
    print(f"Last three hours ({len(tail)} samples) RSS (KiB) min={min(tail)} max={max(tail)}")
