#!/usr/bin/env python3
"""lr5_fault_times.py <capture.vcd> [--grep REGEX] [--anchor REGEX] [--offset MS]

Prints the lines the firmware sent on the UART with the time at which each one started
(decoded from the logic-analyzer capture, the same way tools/lr3_analyze.py does).
With --anchor the first line that matches the anchor is time zero (plus --offset ms,
for a command whose reply is the anchor: the command was sent that much earlier).
The first column is the time from the start of the capture, the second from the anchor.
"""
import argparse
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import lr3_analyze as an  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("vcd")
    ap.add_argument("--grep", default=r"^(CMD|EVT|FATAL|STAT name=(late|period|buswait))")
    ap.add_argument("--anchor", default=None)
    ap.add_argument("--offset", type=float, default=0.0)
    a = ap.parse_args()

    cap = an.Capture(a.vcd)
    lines = an.uart_lines(cap)
    t_anchor = None
    if a.anchor:
        for t, s in lines:
            if re.search(a.anchor, s):
                t_anchor = t
                break
        if t_anchor is None:
            print(f"anchor '{a.anchor}' not found among {len(lines)} lines")
    print(f"{a.vcd}: {len(lines)} UART lines, capture {cap.last / 1e6:.1f} ms")
    prev = None
    for t, s in lines:
        if not re.search(a.grep, s):
            continue
        abs_ms = t / 1e6
        if t_anchor is None:
            rel = ""
        else:
            rel = f"{(t - t_anchor) / 1e6 + a.offset:+10.1f}"
        gap = "" if prev is None else f"{abs_ms - prev:+9.1f}"
        print(f"{abs_ms:10.1f} ms  {rel:>10}  {gap:>9}  {s[:110]}")
        prev = abs_ms


if __name__ == "__main__":
    main()
