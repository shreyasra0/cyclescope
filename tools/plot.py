#!/usr/bin/env python3
"""Draws docs/replacement.png from the tables in RESULTS.md (investigation 9) and results/spec.csv.
Needs matplotlib:  python3 tools/plot.py"""
import collections
import csv
import math
import pathlib
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

root = pathlib.Path(__file__).resolve().parent.parent
text = (root / "RESULTS.md").read_text()

def table(after):
    """The first table after the given words: {row name: {column: number}}."""
    lines = text.split(after)[1].split("\n|", 1)[1]
    lines = ("|" + lines).split("\n\n")[0].splitlines()
    cells = [[c.replace(" (new)", "").strip(" `*%") for c in line.strip("|").split("|")] for line in lines]
    return {r[0]: dict(zip(cells[0][1:], map(float, r[1:]))) for r in cells[2:]}

small = table("Change against LRU with 64-byte lines:")
# SPEC: 2 MiB rows of the sweep, for traces with at least 1 miss per thousand instructions
rows = collections.defaultdict(dict)
for r in csv.DictReader(open(root / "results" / "spec.csv")):
    if r["llc_kib"] == "2048":
        rows[r["name"]][r["policy"]] = int(r["misses"]) / int(r["instructions"])
used = {n.split(".")[1].split("_")[0]: m for n, m in sorted(rows.items()) if 1000 * m["lru"] >= 1}
keys = {"DRRIP": "drrip", "shadow3": "shadow3", "SHiP": "ship"}
traces = {n: {k: 100 * (m[v] / m["lru"] - 1) for k, v in keys.items()} for n, m in used.items()}
traces["geometric mean"] = {k: 100 * (math.prod(m[v] / m["lru"] for m in used.values()) ** (1 / len(used)) - 1)
                            for k, v in keys.items()}

series = [("DRRIP (published)", "DRRIP", "#257de0"), ("shadow3 (this project)", "shadow3", "#f47230"),
          ("SHiP (published)", "SHiP", "#00b894")]
plt.rcParams.update({"font.family": "DejaVu Sans", "font.size": 10, "text.color": "#0b0b0b",
                     "xtick.color": "#52514e", "ytick.color": "#0b0b0b"})
fig, axes = plt.subplots(2, 1, figsize=(8, 10.5), dpi=200, sharex=True,
                         gridspec_kw={"height_ratios": [len(small), len(traces)]})
h = 0.26
for ax, data, title in [(axes[0], small, "Small C programs, 8 KiB cache, 64-byte lines"),
                        (axes[1], traces, "SPEC CPU 2017 traces, 2 MiB cache, 64-byte lines")]:
    for k, (label, key, colour) in enumerate(series):
        y = [i + (k - 1) * (h + 0.02) for i in range(len(data))]
        values = [row[key] for row in data.values()]
        ax.barh(y, values, height=h, color=colour, label=label)
        for yy, v in zip(y, values):
            ax.annotate(f"{v:+.0f}%" if round(v) else "0%", (v, yy), xytext=(3 if v >= 0 else -3, 0),
                        textcoords="offset points", va="center", ha="left" if v >= 0 else "right",
                        fontsize=7, color="#52514e")
    ax.set_title(title, loc="left", fontsize=11)
    ax.set_yticks(range(len(data)), list(data))
    ax.invert_yaxis()
    ax.axvline(0, color="#c2c2c2", linewidth=1)
    ax.xaxis.grid(True, color="#e7e7e7", linewidth=0.8)
    ax.set_axisbelow(True)
    ax.tick_params(length=0)
    for s in ax.spines.values():
        s.set_visible(False)
axes[1].set_xlim(-68, 68)
axes[1].xaxis.set_major_formatter(lambda v, _: f"{v:+.0f}%" if v else "0%")
fig.suptitle("Change in cache misses against LRU (lower is better)", x=0.02, ha="left", fontsize=13, fontweight="bold")
fig.legend(*axes[0].get_legend_handles_labels(), loc="upper left", bbox_to_anchor=(0.01, 0.97), ncols=3, frameon=False)
fig.subplots_adjust(left=0.165, right=0.97, top=0.91, bottom=0.04, hspace=0.11)
fig.savefig(root / "docs" / "replacement.png", facecolor="white")
