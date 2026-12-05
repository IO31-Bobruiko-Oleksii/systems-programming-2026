#!/usr/bin/env python3
"""LR5: cut a window out of a long Wokwi VCD so that PulseView can open it directly.

Why: the VCD importer of libsigrok keeps `skip` in a 32-bit integer (at most about 2.1 s of
a 1 ns timescale), and stow-busy-mid.vcd has the button edge at 6.1 s. The importer also turns
the whole file into one sample per downsampled tick, so a 6 s file at 1 GHz is far too big.
This script keeps only [edge - PRE, edge + POST] and shifts it to start at 0, so the button
edge sits at exactly PRE on the PulseView ruler.

usage: lr5_vcd_window.py <in.vcd> <out.vcd> --from -3 --to 40 [--edge N]

  --from / --to   window in ms relative to the zero (default -3 .. 40, as in Fig. 11)
  --edge N        the N-th falling edge of D3 (button PB5) is the zero, as in lr5_timeline.py
"""
import argparse
import re
import sys


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("src")
    ap.add_argument("dst")
    ap.add_argument("--from", dest="lo", type=float, default=-3.0)
    ap.add_argument("--to", dest="hi", type=float, default=40.0)
    ap.add_argument("--edge", type=int, default=0)
    a = ap.parse_args()

    ids, names, ev, t = {}, [], [], 0
    with open(a.src) as f:
        for ln in f:
            ln = ln.strip()
            m = re.match(r"\$var\s+\w+\s+\d+\s+(\S+)\s+(\S+)\s+\$end", ln)
            if m:
                ids[m.group(1)] = m.group(2)
                names.append((m.group(1), m.group(2)))
            elif ln.startswith("#"):
                t = int(ln[1:])
            elif ln and ln[0] in "01" and ln[1:] in ids:
                ev.append((t, ln[1:], int(ln[0])))
    if "D3" not in ids.values():
        sys.exit("channel D3 (button) is missing in %s" % a.src)
    d3 = [e for e in ev if ids[e[1]] == "D3"]
    edges, prev = [], None
    for tt, _, v in d3:
        if prev == 1 and v == 0:
            edges.append(tt)
        prev = v
    if len(edges) <= a.edge:
        sys.exit("no falling edge number %d on D3" % a.edge)
    t0 = edges[a.edge]
    lo, hi = t0 + int(round(a.lo * 1e6)), t0 + int(round(a.hi * 1e6))
    if lo < 0:
        sys.exit("the window starts before the capture (%.3f ms)" % (lo / 1e6))

    state = {i: 0 for i in ids}
    body = []
    for tt, i, v in ev:
        if tt <= lo:
            state[i] = v
        elif tt <= hi:
            body.append((tt - lo, i, v))

    out = ["$version window of %s $end" % a.src.replace("\\", "/").split("/")[-1],
           "$timescale 1ns $end", "$scope module logic $end"]
    out += ["$var wire 1 %s %s $end" % (i, n) for i, n in names]
    out += ["$upscope $end", "$enddefinitions $end", "#0"]
    out += ["%d%s" % (state[i], i) for i, _ in names]
    last = 0
    for tt, i, v in body:
        if tt != last:
            out.append("#%d" % tt)
            last = tt
        out.append("%d%s" % (v, i))
    out.append("#%d" % (hi - lo))
    with open(a.dst, "w", newline="\n") as f:
        f.write("\n".join(out) + "\n")
    print("%s: window %g .. %g ms around falling edge %d of D3 (at %.3f ms of the capture)"
          % (a.src, a.lo, a.hi, a.edge, t0 / 1e6))
    print("%s: %d changes, length %.3f ms, the button edge is at %.3f ms on the PulseView ruler"
          % (a.dst, len(body), (hi - lo) / 1e6, -a.lo))


if __name__ == "__main__":
    main()
