#!/usr/bin/env python3
"""Draws docs/replacement.png from the cycle table in RESULTS.md, investigation 6.
Needs matplotlib:  python3 tools/plot.py"""
import pathlib, re
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

root = pathlib.Path(__file__).resolve().parent.parent
text = (root / "RESULTS.md").read_text()
table = text.split("Change in cycles against LRU, out-of-order core of width 4:")[1].split("\n\n")[1]
rows = [[c.strip(" `*") for c in line.strip("|").split("|")] for line in table.splitlines()[2:]]
rows = [r for r in rows if r[0] != "Worst case"]
names = [r[0] + (" †" if r[0] in ("search", "hash") else "") for r in rows]
number = lambda s: int(re.sub(r"[^0-9+-]", "", s))
series = [("DRRIP (published)", "#257de0", [number(r[1]) for r in rows]),
          ("Three-way duel (this project)", "#f47230", [number(r[2]) for r in rows])]

plt.rcParams.update({"font.family": "DejaVu Sans", "font.size": 10, "text.color": "#0b0b0b",
                     "xtick.color": "#52514e", "ytick.color": "#0b0b0b"})
fig, ax = plt.subplots(figsize=(8, 5), dpi=200)
h = 0.36
for k, (label, colour, values) in enumerate(series):
    y = [i + (k - 0.5) * (h + 0.04) for i in range(len(rows))]
    ax.barh(y, values, height=h, color=colour, label=label)
    for yy, v in zip(y, values):
        ax.annotate(f"{v:+d}%" if v else "0%", (v, yy), xytext=(4 if v >= 0 else -4, 0),
                    textcoords="offset points", va="center", ha="left" if v >= 0 else "right",
                    fontsize=8, color="#52514e")
ax.axvline(0, color="#c2c2c2", linewidth=1)
ax.set_yticks(range(len(rows)), names)
ax.invert_yaxis()
ax.set_xlim(-42, 37)
ax.xaxis.grid(True, color="#e7e7e7", linewidth=0.8)
ax.set_axisbelow(True)
ax.xaxis.set_major_formatter(lambda v, _: f"{v:+.0f}%" if v else "0%")
ax.tick_params(length=0)
for s in ax.spines.values():
    s.set_visible(False)
fig.suptitle("Change in run time against LRU (lower is better)", x=0.02, ha="left", fontsize=13, fontweight="bold")
fig.legend(loc="upper left", bbox_to_anchor=(0.01, 0.93), ncols=2, frameon=False)
fig.text(0.02, 0.015, "Simulated cycles, out-of-order core of width 4, 8 KiB 8-way L2.   † written after both designs were finished.",
         fontsize=8, color="#52514e")
fig.subplots_adjust(left=0.14, right=0.97, top=0.83, bottom=0.11)
fig.savefig(root / "docs" / "replacement.png", facecolor="white")
