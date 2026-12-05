#!/usr/bin/env python3
"""Prints the main tables of LR5 from docs/metrics/lr5 and docs/captures/lr5.

usage: python3 tools/lr5_table.py [en|uk] [repo root]

The tables are the ones in docs/comparison.md section 5 and docs/lab5-report.md section 9: S1-S3,
E1 reaction, flood, sweep-ms, bus access (mutex against owner) and the AO table of a `tasks` run.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import lr5_blocks as B
import lr5_tab as T

lang = sys.argv[1] if len(sys.argv) > 1 and sys.argv[1] in ("en", "uk") else "en"
root = sys.argv[2] if len(sys.argv) > 2 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
d = T.Data(root)

print(B.block_s123(d, lang))
print()
print(B.block_e1(d, lang))
print()
print(B.block_flood(d, lang))
print()
print(B.block_sweep(d, lang))
print()
print(T.table_bus(d, lang))
for rel in ("s3-tasks/qp.serial.log", "sizing/s3-worst.serial.log"):
    r = T.table_ao(d, rel, lang)
    if r:
        print()
        print("AO table from docs/captures/lr5/" + rel)
        print(r[0])
        print("pools:", r[1])
        break
