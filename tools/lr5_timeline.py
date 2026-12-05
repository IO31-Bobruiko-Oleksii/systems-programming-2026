#!/usr/bin/env python3
"""LR5: timeline of the active objects from a capture of the QPF_TRACEPINS build.

The trace variant (`make build-qp QP_BUILD=build/qp-trace QP_DEFS=-DQPF_TRACEPINS`) puts the
FreeRTOS priority of the task that is switched in on three probe pins: D0 = bit 0, D1 = bit 1,
D7 = bit 2 (code 0 is the idle task). This script decodes the three channels, shows which AO
ran when, and draws it together with the button (D3), the stow handler (D2 EVENT), the SD chip
select (D6), the UART TX line (D4) and the servo 1 PWM (D5).

usage: lr5_timeline.py <capture.vcd> [--out fig.png] [--from -3] [--to 40] [--lang uk|en]
                       [--edge N]        N-th falling edge of the button is the zero of the time axis
                       [--at-ao NAME]    or: the first time the AO NAME (Sensor, Control, Bus, Uart,
                                         Console, Logger, Capture) is switched in, after --skip ms
"""
import argparse
import bisect
import re
import sys

AO = {7: "Sensor", 6: "Control", 5: "Bus", 4: "Uart", 3: "Console", 2: "Logger", 1: "Capture", 0: "Idle"}
COLOR = {7: "#c0504d", 6: "#1f4e79", 5: "#2e7d32", 4: "#e69f00", 3: "#7e57c2", 2: "#00838f", 1: "#8d6e63", 0: "#bbbbbb"}

LANES_UK = {"D3": "кнопка PB5", "D2": "EVENT: обробник stow", "D6": "вибір SD-картки (CS)",
            "D4": "UART TX", "D5": "ШІМ сервопривода 1"}
LANES_EN = {"D3": "button PB5", "D2": "EVENT: stow handler", "D6": "SD chip select",
            "D4": "UART TX", "D5": "servo 1 PWM"}


def read_vcd(path):
    ids, tr, t = {}, {}, 0
    with open(path) as f:
        for ln in f:
            ln = ln.strip()
            m = re.match(r"\$var\s+\w+\s+\d+\s+(\S+)\s+(\S+)\s+\$end", ln)
            if m:
                ids[m.group(1)] = m.group(2)
                tr[m.group(2)] = []
                continue
            if ln.startswith("#"):
                t = int(ln[1:])
            elif ln and ln[0] in "01" and ln[1:] in ids:
                tr[ids[ln[1:]]].append((t / 1000.0, int(ln[0])))
    return tr


def level_at(seq, t):
    """Level of a channel at time t (microseconds); seq is sorted by time."""
    i = bisect.bisect_right(seq, (t, 2)) - 1
    return seq[i][1] if i >= 0 else 0


def code_segments(tr):
    """[(t_us, code)] at every instant where the 3-bit code changes."""
    bit = {"D0": 1, "D1": 2, "D7": 4}
    ev = sorted((t, bit[ch], v) for ch in bit for t, v in tr[ch])
    out, code, i = [], 0, 0
    while i < len(ev):
        t = ev[i][0]
        while i < len(ev) and ev[i][0] == t:
            code = (code | ev[i][1]) if ev[i][2] else (code & ~ev[i][1])
            i += 1
        if not out or out[-1][1] != code:
            out.append((t, code))
    return out


def falling_edges(seq):
    prev, out = None, []
    for t, v in seq:
        if prev == 1 and v == 0:
            out.append(t)
        prev = v
    return out


def pulses(seq, level):
    out, start, cur = [], None, None
    for t, v in seq:
        if v == level and cur != level:
            start = t
        if v != level and cur == level and start is not None:
            out.append((start, t))
            start = None
        cur = v
    return out


def window_segments(segs, lo, hi, t_end):
    """Clip the code segments to [lo, hi] (microseconds) and return [(start, end, code)]."""
    out = []
    for i, (t, c) in enumerate(segs):
        e = segs[i + 1][0] if i + 1 < len(segs) else t_end
        if e <= lo or t >= hi:
            continue
        out.append((max(t, lo), min(e, hi), c))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("vcd")
    ap.add_argument("--out")
    ap.add_argument("--from", dest="lo", type=float, default=-3.0)
    ap.add_argument("--to", dest="hi", type=float, default=40.0)
    ap.add_argument("--lang", default="uk")
    ap.add_argument("--edge", type=int, default=0)
    ap.add_argument("--at-ao")
    ap.add_argument("--skip", type=float, default=0.0)
    a = ap.parse_args()

    tr = read_vcd(a.vcd)
    need = [c for c in ("D0", "D1", "D2", "D3", "D4", "D5", "D6", "D7") if c not in tr]
    if need:
        sys.exit("channels %s are missing in %s" % (need, a.vcd))
    segs = code_segments(tr)
    if a.at_ao:
        want = [c for c, n in AO.items() if n.lower() == a.at_ao.lower()]
        if not want:
            sys.exit("unknown AO %s" % a.at_ao)
        starts = [t for t, c in segs if c == want[0] and t >= a.skip * 1000.0]
        if not starts:
            sys.exit("%s never runs after %g ms" % (a.at_ao, a.skip))
        t0 = starts[0]
        what = "first switch-in of %s" % AO[want[0]]
    else:
        edges = falling_edges(tr["D3"])
        if len(edges) <= a.edge:
            sys.exit("no falling edge number %d on D3" % a.edge)
        t0 = edges[a.edge]
        what = "button falling edge number %d" % a.edge
    t_end = max(t for ch in tr.values() for t, _ in ch) if tr else 0
    lo, hi = t0 + a.lo * 1000.0, t0 + a.hi * 1000.0
    win = window_segments(segs, lo, hi, t_end)

    print("%s: %s at %.3f ms of the capture" % (a.vcd, what, t0 / 1000.0))
    print("code changes in the capture: %d" % len(segs))
    print("\nAO timeline, ms after the edge (%g .. %g ms):" % (a.lo, a.hi))
    share = {}
    for s, e, c in win:
        print("  %8.3f .. %8.3f  %7.3f ms  %s (prio %d)" % ((s - t0) / 1000.0, (e - t0) / 1000.0, (e - s) / 1000.0, AO[c], c))
        share[c] = share.get(c, 0.0) + (e - s)
    tot = sum(share.values()) or 1.0
    print("\nshare of the window:")
    for c in sorted(share, reverse=True):
        print("  %-8s %7.3f ms  %5.1f %%" % (AO[c], share[c] / 1000.0, 100.0 * share[c] / tot))
    ev = [((s - t0) / 1000.0, (e - t0) / 1000.0) for s, e in pulses(tr["D2"], 1)]
    cs = [((s - t0) / 1000.0, (e - t0) / 1000.0) for s, e in pulses(tr["D6"], 0)]
    ev = [p for p in ev if a.lo <= p[0] <= a.hi]
    cs = [p for p in cs if a.lo - 20 <= p[0] <= a.hi]
    for s, e in ev:
        print("EVENT pulse %.3f .. %.3f ms (%.1f us); running at its start: %s" % (
            s, e, (e - s) * 1000.0, AO[level_code(segs, t0 + s * 1000.0)]))
    for s, e in cs:
        print("SD chip select low %.3f .. %.3f ms (%.2f ms)" % (s, e, e - s))

    if a.out:
        draw(a, tr, segs, t0, t_end)
        print("figure: %s" % a.out)


def level_code(segs, t):
    i = bisect.bisect_right(segs, (t, 99)) - 1
    return segs[i][1] if i >= 0 else 0


def draw(a, tr, segs, t0, t_end):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt

    lanes = LANES_UK if a.lang == "uk" else LANES_EN
    idle = "простій" if a.lang == "uk" else "idle"
    order = [3, 2, 1, 0]
    rows = ["D3", "D2"] + ["ao%d" % p for p in (7, 6, 5, 4, 3, 2, 1, 0)] + ["D6", "D4", "D5"]
    n = len(rows)
    fig, ax = plt.subplots(figsize=(10, 6.2))
    lo, hi = a.lo, a.hi
    lo_us, hi_us = t0 + lo * 1000.0, t0 + hi * 1000.0
    for i, r in enumerate(rows):
        y0 = n - 1 - i
        if r.startswith("ao"):
            p = int(r[2:])
            bars = [((s - t0) / 1000.0, (e - s) / 1000.0) for s, e, c in window_segments(segs, lo_us, hi_us, t_end) if c == p]
            ax.broken_barh(bars, (y0 + 0.1, 0.7), facecolors=COLOR[p])
            label = idle if p == 0 else "%s (%d)" % (AO[p], p)
        else:
            seq = tr[r]
            xs, ys = [lo], [level_at(seq, lo_us)]
            for t, v in seq:
                x = (t - t0) / 1000.0
                if lo <= x <= hi:
                    xs += [x, x]
                    ys += [ys[-1], v]
            xs.append(hi)
            ys.append(ys[-1])
            ax.step(xs, [y0 + 0.1 + 0.7 * v for v in ys], where="post", color="#1f4e79", lw=0.9)
            label = lanes[r]
        ax.text(lo - 0.3, y0 + 0.45, label, ha="right", va="center", fontsize=8)
    ax.axvline(0, color="#c00000", lw=0.8, ls="--")
    ax.set_xlim(lo, hi)
    ax.set_ylim(-0.2, n)
    ax.set_yticks([])
    ax.grid(axis="x", color="#dddddd", lw=0.5)
    ax.set_xlabel(("мс після першого спадного фронту кнопки (штрихова лінія)" if not a.at_ao else "мс після початку Capture (штрихова лінія)") if a.lang == "uk"
                  else ("ms after the first falling edge of the button (dashed line)" if not a.at_ao else "ms after Capture starts (dashed line)"), fontsize=8)
    ax.tick_params(labelsize=8)
    plt.subplots_adjust(left=0.22, right=0.98, top=0.97, bottom=0.08)
    fig.savefig(a.out, dpi=150)


if __name__ == "__main__":
    main()
