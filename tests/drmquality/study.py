#!/usr/bin/env python3
"""Score the decoded pictures of study.cpp with ssimulacra2 and summarize per codec/parameter (#219).
   study.py <outdir>      writes <outdir>/scores.tsv and prints, per codec, the median score and bytes-per-pixel per parameter."""
import csv, statistics, subprocess, sys, os
from concurrent.futures import ThreadPoolExecutor

out = sys.argv[1]
rows = list(csv.DictReader(open(os.path.join(out, "manifest.tsv")), delimiter="\t"))

def score(r):
    try:
        p = subprocess.run(["ssimulacra2", r["ref"], r["dec"]], capture_output=True, text=True, timeout=120)
        return float(p.stdout.strip().split()[-1])
    except Exception:
        return float("nan")

with ThreadPoolExecutor(4) as ex:
    scores = list(ex.map(score, rows))
with open(os.path.join(out, "scores.tsv"), "w") as f:
    f.write("case\tsource\tcodec\tparam\tbytes\tw\th\tms\tscore\n")
    for r, s in zip(rows, scores):
        f.write("\t".join([r["case"], r["source"], r["codec"], r["param"], r["bytes"], r["w"], r["h"], r["ms"], "%.2f" % s]) + "\n")

for codec in ("avif", "jp2ratio"):
    print("==", codec)
    params = sorted({float(r["param"]) for r in rows if r["codec"] == codec})
    print("%8s %8s %8s %8s %8s %7s" % ("param", "med", "min", "max", "bpp", "ratio"))
    for p in params:
        sel = [(r, s) for r, s in zip(rows, scores) if r["codec"] == codec and float(r["param"]) == p and s == s]
        if not sel: continue
        ss = [s for _, s in sel]
        bpp = [int(r["bytes"]) * 8 / (int(r["w"]) * int(r["h"])) for r, _ in sel]
        mb = statistics.median(bpp)
        print("%8g %8.1f %8.1f %8.1f %8.2f %7.1f" % (p, statistics.median(ss), min(ss), max(ss), mb, 24 / mb))
