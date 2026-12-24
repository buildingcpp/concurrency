"""Regenerate the scheduling locality figures from the recorded trials."""

import csv
from collections import defaultdict
from pathlib import Path
from statistics import median
from xml.sax.saxutils import escape

root = Path(__file__).resolve().parent
threads = (1, 2, 4, 8)
samples = defaultdict(list)
for filename in ("locality.csv", "scaling.csv"):
    with (root / filename).open() as source:
        for row in csv.DictReader(source):
            # The missing-selector experiment uses seven threads and eight ranges.
            if row["threads"] != row["ranges"]:
                continue
            key = row["backend"], row["layout"], row["policy"], int(row["threads"])
            samples[key].append(float(row["millions_per_second"]))

# Line style and markers also distinguish the series in print.
styles = {
    "follow": ("#b4491c", "", '<circle r="4.7"/>'),
    "prefer": ("#00796e", "", '<path d="M0 -6 L6 0 0 6 -6 0Z"/>'),
    "scan": ("#325fc4", "10 5", '<rect x="-4" y="-4" width="8" height="8"/>'),
    "shard": ("#7b489d", "2 6", '<path d="M0 -6 L5 4 -5 4Z"/>'),
    "local": ("#183d61", "", '<path d="M0 -6 L6 0 0 6 -6 0Z"/>'),
}
ink, muted = "#162e43", "#43596b"


def figure(name, title):
    svg = ['<svg xmlns="http://www.w3.org/2000/svg" width="1000" height="444" viewBox="0 0 1000 444">',
           f'<title>{escape(title)}</title>', '<rect width="1000" height="444" fill="#ffffff"/>',
           '<g font-family="Lato, Arial, sans-serif" font-size="17">']

    def text(x, y, label, color=ink, size=17, anchor="start", weight=400):
        svg.append(f'<text x="{x:g}" y="{y:g}" fill="{color}" text-anchor="{anchor}" '
                   f'font-size="{size}" font-weight="{weight}">{escape(str(label))}</text>')

    def line(points, color, width=1, dash=""):
        coords = " ".join(f"{x:.2f},{y:.2f}" for x, y in points)
        pattern = f' stroke-dasharray="{dash}"' if dash else ""
        svg.append(f'<polyline points="{coords}" fill="none" stroke="{color}" '
                   f'stroke-width="{width}" stroke-linejoin="round" stroke-linecap="round"{pattern}/>')

    def marker(x, y, color, shape):
        svg.append(f'<g transform="translate({x:.2f} {y:.2f})" fill="{color}" '
                   f'stroke="#fff" stroke-width="1.2">{shape}</g>')

    text(28, 36, title, size=25, weight=700)
    def save():
        svg.append("</g></svg>")
        (root / f"{name}.svg").write_text("\n".join(svg) + "\n")

    return svg, text, line, marker, save


def chart(name, title, panels, tick, unit="pairs"):
    svg, text, line, marker, save = figure(name, title)
    overview = name == "overview"
    if overview:
        svg.append('<g transform="translate(27 208) rotate(-90)">')
        text(0, 0, "Million select/set pairs per second", muted, 17, "middle")
        svg.append("</g>")
    else:
        text(972, 35, f"Million {unit} per second", muted, 18, "end")
    single = len(panels) == 1
    top, bottom = (78 if single else 104), 338
    limit = 5 * tick
    for index, (subtitle, series) in enumerate(panels):
        if overview:
            left, right = 86, 538
        else:
            left = 70 + index * 494
            right = left + (640 if single else 390)

        def x(n):
            return left + (n - 1) * (right - left) / 7

        def y(rate):
            return bottom - rate * (bottom - top) / limit

        if subtitle:
            text(left, 75, subtitle, size=19, weight=700)
        for level in range(0, limit + 1, tick):
            line([(left, y(level)), (right, y(level))], "#dce4eb" if level else "#91a5b4")
            text(left - 14, y(level) + 6, level, muted, anchor="end")
        for n in threads:
            text(x(n), bottom + 27, n, muted, anchor="middle")
        text((left + right) / 2, bottom + 50, "Threads", muted, anchor="middle")

        labels = []
        for key, label, style in series:
            color, dash, shape = styles[style]
            points = []
            for n in threads:
                rates = samples[(*key, n)]
                if len(rates) != 5 or not 0 < min(rates) <= max(rates) <= limit:
                    raise ValueError(f"Check data and axis for {key} at {n} threads: {rates}")
                points.append((x(n), y(median(rates))))
                line([(x(n), y(min(rates))), (x(n), y(max(rates)))], color, 1.6)
            line(points, color, 3.2, dash)
            for point in points:
                marker(*point, color, shape)
            labels.append((points[-1][1], label, color, median(rates)))

        if overview:
            # Space the two-line captions downwards from the first endpoint.
            last = top - 60
            for pos, (label, detail), color, value in sorted(labels):
                end = max(pos, last + 64)
                line([(right + 7, pos), (right + 37, end), (right + 47, end)], color, 1.4)
                text(right + 57, end + 5, label, color, 17, weight=700)
                text(right + 57, end + 27, detail, muted, 16)
                text(970, end + 5, f"{value:.1f}", color, 18, "end", 700)
                last = end
        elif single:
            # Spread adjacent endpoint labels out without moving the observations.
            last = bottom + 28
            for pos, label, color, value in sorted(labels, reverse=True):
                end = min(pos, last - 28)
                line([(right + 8, pos), (right + 27, end), (right + 38, end)], color, 1.2)
                text(right + 47, end + 6, label, color, 18, weight=700)
                text(969, end + 6, f"{value:.1f}", color, 18, "end", 700)
                last = end

    if overview:
        text(28, 425, "512 IDs per tree", muted, 16, weight=700)
        text(970, 425, "Median of five runs · Vertical lines show min to max · Values at right use eight threads", muted, 16, "end")
    elif single:
        text(28, 425, "Markers show five-run medians. Vertical lines show the range. Values at right use eight threads.", muted)
    else:
        for i, (_, label, style) in enumerate(series):
            color, dash, shape = styles[style]
            start = 52 + i * 940 / len(series)
            line([(start, 416), (start + 37, 416)], color, 3.2, dash)
            marker(start + 18, 416, color, shape)
            text(start + 49, 422, label, size=18, weight=700)

    save()


def policies(backend, layout):
    options = [("follow", "Follow hint"), ("prefer", "Prefer range"), ("scan", "Periodic scan")]
    if backend != "wc":
        options.append(("shard", "Shard selection"))
    return [((backend, layout, policy), label, policy) for policy, label in options]


def layouts(backend):
    return [((backend, layout, "follow"), label, style) for layout, label, style in (
        ("same-leaf", "Same leaf", "local"), ("cross-tree", "Cross tree", "follow"),
        ("shuffled", "Shuffled", "shard"))]


nearby = "Next ID in the same 64-bit word"
distant = "Next ID in a different tree"
chart("overview", "How a preferred search range affects Signal Tree throughput", [("", [
    (("st1", "same-leaf", "follow"), ("Default search", nearby), "local"),
    (("st1", "cross-tree", "follow"), ("Default search", distant), "follow"),
    (("st1", "cross-tree", "prefer"), ("Prefer one range per thread", distant), "prefer"),
    (("st1", "cross-tree", "scan"), ("Prefer a range on 63 of 64 tries", distant), "scan")])], 70)
chart("layouts", "Where the next signal lands", [
    ("64 IDs per tree", layouts("st0")), ("512 IDs per tree", layouts("st1"))], 70)
chart("selection", "Selection policies with 512 IDs per tree", [
    ("Cross tree", policies("st1", "cross-tree")), ("Shuffled", policies("st1", "shuffled"))], 70)
chart("queues", "Shared containers on cross-tree cycles", [("", [
    ((backend, "cross-tree", "follow"), label, style) for backend, label, style in (
        ("st1", "ST · 512 IDs", "follow"), ("moodycamel", "MoodyCamel", "prefer"),
        ("tbb", "oneTBB", "scan"), ("boost", "Boost.Lockfree", "shard"))])], 12)
chart("contracts", "Work Contract creation order", [
    ("Stage first", policies("wc", "stage-first")), ("Chain first", policies("wc", "chain-first"))], 50, "callbacks")


def progress():
    traces = defaultdict(list)
    with (root / "progress.csv").open() as source:
        for row in csv.DictReader(source):
            pending = [int(row[str(ms)]) for ms in range(121)]
            if pending[0] != 16_384 or pending != sorted(pending, reverse=True) or min(pending) < 0:
                raise ValueError("Invalid initial backlog")
            traces[row["policy"]].append(pending)

    svg, text, line, marker, save = figure("progress", "How long do ready contracts wait when one thread pauses?")
    svg.append('<g transform="translate(25 209) rotate(-90)">')
    text(0, 0, "Initial requests still waiting", muted, 17, "middle")
    svg.append("</g>")
    for left, right, start, stop, limit, ticks, title in [
        (111, 356, 0, 3, 16384, [0, 1, 2, 3], "First 3 ms"),
        (467, 960, 2, 120, 2048, [2, 20, 40, 60, 80, 100, 120], "Remaining requests from 2 ms onward"),
    ]:
        def x(ms):
            return left + (right - left) * (ms - start) / (stop - start)

        def y(count):
            return 333 - 228 * count / limit

        text(left, 76, title, size=18, weight=700)
        for count in range(0, limit + 1, limit // 4):
            line([(left, y(count)), (right, y(count))], "#dce4eb")
            text(left - 12, y(count) + 6, f"{count:,}", muted, anchor="end")
        for ms in ticks:
            text(x(ms), 359, ms, muted, anchor="middle")
        if stop == 120:
            line([(x(100), 101), (x(100), 333)], muted, 1.4, "4 5")
            text(x(100) - 10, 150, "Thread returns", muted, 16, "end")
        for policy in ("follow", "scan", "prefer"):
            color, dash, shape = styles[policy]
            if len(traces[policy]) != 5:
                raise ValueError(f"Expected five runs for {policy}")
            values = [median(sample) for sample in zip(*traces[policy])]
            if max(values[start:stop + 1]) > limit:
                raise ValueError("Adjust vertical scale for remaining requests")
            end = next((ms for ms in range(start, stop + 1) if values[ms] == 0), stop)
            line([(x(ms), y(values[ms])) for ms in range(start, end + 1)], color, 3.2, dash)
            for ms in sorted(set([start, end] + [t for t in ticks if t < end])):
                marker(x(ms), y(values[ms]), color, shape)

    text(525, 385, "Time since the pause began (ms)", muted, anchor="middle")
    for pos, policy, label in [(65, "follow", "Default search"), (315, "prefer", "Prefer one range per thread"),
                               (656, "scan", "Prefer a range on 63 of 64 tries")]:
        color, dash, shape = styles[policy]
        line([(pos, 418), (pos + 35, 418)], color, 3.2, dash)
        marker(pos + 17, 418, color, shape)
        text(pos + 46, 424, label, size=17, weight=700)
    save()


progress()
