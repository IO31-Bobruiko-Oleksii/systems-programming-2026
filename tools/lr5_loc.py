#!/usr/bin/env python3
"""LR5: lines of code of one firmware tree, counted as tools/lr4_loc.py counts them.

usage: lr5_loc.py <tree root> <meas regex> <dir> [<dir> ...]

A line is code if it is not blank and not a comment (// and /* */). A line inside an
#if/#ifdef/#ifndef whose condition matches <meas regex> (the macros of the measurement and
failure-scenario variants) is counted as "meas" instead, so the product code and the
experiment code are shown apart. Only .c and .h files are read.
"""
import os
import re
import sys


def count_file(path, meas_re):
    code = meas = 0
    in_block = False
    stack = []
    for raw in open(path, errors="replace"):
        s = raw.strip()
        if in_block:
            if "*/" in s:
                in_block = False
                s = s.split("*/", 1)[1].strip()
            else:
                continue
        if s.startswith("/*"):
            if "*/" not in s:
                in_block = True
                continue
            s = s.split("*/", 1)[1].strip()
        if not s or s.startswith("//"):
            continue
        if re.match(r"^#\s*if", s):
            stack.append(bool(re.match(r"^#\s*(ifdef|ifndef|if)\b.*\b(%s)\b" % meas_re, s)))
        elif re.match(r"^#\s*endif", s):
            if stack:
                stack.pop()
            continue
        elif re.match(r"^#\s*(else|elif)", s):
            continue
        if any(stack):
            meas += 1
        else:
            code += 1
    return code, meas


def main():
    root, meas_re = sys.argv[1], sys.argv[2]
    tot_c = tot_m = 0
    for d in sys.argv[3:]:
        c = m = n = 0
        for dp, _, fn in os.walk(os.path.join(root, d)):
            for f in sorted(fn):
                if f.endswith((".c", ".h")):
                    a, b = count_file(os.path.join(dp, f), meas_re)
                    c += a
                    m += b
                    n += 1
        print("%-22s files %2d  code %5d  meas %4d" % (d, n, c, m))
        tot_c += c
        tot_m += m
    print("%-22s            code %5d  meas %4d" % ("total", tot_c, tot_m))


if __name__ == "__main__":
    main()
