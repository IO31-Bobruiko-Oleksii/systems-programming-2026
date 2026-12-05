#!/usr/bin/env python3
"""Reads docs/metrics/lr5/<tag>/*.txt (reports of tools/lr3_stats.py and lr3_analyze.py) into dicts."""
import os
import re

LABELS = [
    ("window_ms", "window_ms"), ("T2 runs", "runs"), ("T2 skipped (missed)", "missed"),
    ("T2 start late, max us", "late_max"), ("T2 start late, avg us", "late_avg"),
    ("T2 period, avg us", "period_avg"), ("T2 period, max us", "period_max"),
    ("T1 sense, max us", "t1_max"), ("T2 body (track), max us", "t2body_max"),
    ("loop pass, avg us", "pass_avg"), ("loop pass, max us", "pass_max"),
    ("T4 commands, n", "t4_n"), ("T4 command, avg us", "t4_avg"), ("T4 command, max us", "t4_max"),
    ("T5 log block writes, n", "t5_n"), ("T5 log block write, max us", "t5_max"),
    ("E1 stow, n", "e1_n"), ("E1 stow, avg us", "e1_avg"), ("E1 stow, max us", "e1_max"),
    ("CPU load, per mille", "cpu_pm"), ("rx bytes taken", "rx_taken"), ("rx bytes dropped", "rx_dropped"),
    ("rx errors", "rx_errors"), ("rx ring max (of 256)", "ring_max"),
    ("rx interrupt avg, cycles", "isr_avg"), ("stack used, bytes", "stack_used"),
    ("heap used, bytes", "heap_used"),
]


def num(tok):
    if tok in ("-", ""):
        return None
    try:
        return int(tok)
    except ValueError:
        try:
            return float(tok)
        except ValueError:
            return None


def parse_stats(path):
    out = {"path": path, "windows": [], "e1": {}, "e1_kind": {}, "press": {}, "fail_lines": []}
    if not os.path.exists(path):
        return None
    lines = open(path, errors="replace").read().replace("\r", "").split("\n")
    nwin = 0
    for ln in lines:
        m = re.match(r"^metric\s+(W\d+(?:\s+W\d+)*)\s+deadline", ln)
        if m:
            nwin = len(m.group(1).split())
            out["windows"] = [dict() for _ in range(nwin)]
            continue
        m = re.match(r"^serial log .*?(\d+) statistics window\(s\), (\d+) EVT stow line\(s\), (\d+) FAIL line\(s\)", ln)
        if m:
            out["n_windows"], out["n_evt"], out["n_fail"] = map(int, m.groups())
            continue
        if ln.startswith("  FAIL: "):
            out["fail_lines"].append(ln[8:])
        if nwin:
            for lab, key in LABELS:
                if ln.startswith(lab + " "):
                    toks = ln[len(lab):].split()
                    for i in range(nwin):
                        out["windows"][i][key] = num(toks[i]) if i < len(toks) else None
                    break
        m = re.match(r"^\s+(W\d+)\s+n\s+(\d+)\s+min\s+(\d+)\s+avg\s+(\d+)\s+median\s+(\d+)\s+p90\s+(\d+)\s+p99\s+(\d+)\s+max\s+(\d+) us\s+over 10 ms: (\d+)", ln)
        if m:
            k = m.group(1)
            out["e1"][k] = dict(zip(("n", "min", "avg", "median", "p90", "p99", "max", "over"), map(int, m.groups()[1:])))
            continue
        m = re.match(r"^\s+(\w[\w-]*)\s+n\s+(\d+)\s+min\s+(\d+)\s+avg\s+(\d+)\s+median\s+(\d+)\s+p90\s+(\d+)\s+p99\s+(\d+)\s+max\s+(\d+) us\s+over 10 ms: (\d+)", ln)
        if m:
            out["e1_kind"][m.group(1)] = dict(zip(("n", "min", "avg", "median", "p90", "p99", "max", "over"), map(int, m.groups()[1:])))
            continue
        m = re.match(r"^\s+(\d+) ms:\s+(.*)$", ln)
        if m:
            out["press"][int(m.group(1))] = [int(x) for x in m.group(2).split()]
            continue
        m = re.match(r"^button: edges (\d+), accepted (\d+), ignored (\d+) \(presses sent: (\d+)\)", ln)
        if m:
            out["button"] = dict(zip(("edges", "accepted", "ignored", "sent"), map(int, m.groups())))
        m = re.match(r"^log: on (\d+), seq (\d+), stored (\d+), blocks (\d+), dropped (\d+), errors (\d+), flushes (\d+), flush_max_us (\d+)", ln)
        if m:
            out["log"] = dict(zip(("on", "seq", "stored", "blocks", "dropped", "errors", "flushes", "flush_max"), map(int, m.groups())))
    return out


def parse_stow(path):
    """analyzer-stow*.txt: list of presses."""
    if not os.path.exists(path):
        return None
    res = []
    cur = None
    for ln in open(path, errors="replace").read().replace("\r", "").split("\n"):
        m = re.match(r"^press (\d+): first falling edge at ([\d.]+) ms, (\d+) falling edge", ln)
        if m:
            cur = {"n": int(m.group(1)), "edge_ms": float(m.group(2)), "bounce": int(m.group(3))}
            res.append(cur)
            continue
        if cur is None:
            continue
        m = re.match(r"^\s+EVENT pulse: starts ([\d.]+) us after the edge, ends ([\d.]+) us after the edge \(handler ([\d.]+) us\)", ln)
        if m:
            cur["ev_start"], cur["ev_end"], cur["ev_len"] = map(float, m.groups())
        m = re.match(r"^\s+firmware EVT line: lat_us=(\d+)", ln)
        if m:
            cur["lat_us"] = int(m.group(1))
        m = re.match(r"^\s+servo 1 pulse: (\d+) us before, (\d+) us after; the new pulse starts ([\d.]+) us", ln)
        if m:
            cur["servo_start"] = float(m.group(3))
        if "no EVENT pulse" in ln:
            cur["ignored"] = True
    return res


def parse_table(path, header_re):
    """rows of numeric columns after a section header (analyzer flood / sweep reports)."""
    rows = []
    if not os.path.exists(path):
        return rows
    on = False
    for ln in open(path, errors="replace").read().replace("\r", "").split("\n"):
        if re.match(header_re, ln):
            on = True
            continue
        if on:
            if not ln.strip():
                if rows:
                    break
                continue
            if ln.strip().startswith("X us"):
                continue
            rows.append(ln)
    return rows


def parse_flood(path):
    """returns {X: dict(rx, lost, ..)} from the first section and ring/isr from the second."""
    txt = open(path, errors="replace").read().replace("\r", "") if os.path.exists(path) else ""
    out = {}
    sec = None
    for ln in txt.split("\n"):
        if ln.startswith("UART AND LOAD"):
            sec = "load"
            continue
        if ln.startswith("RECEIVE BUFFER"):
            sec = "rx"
            continue
        if ln.startswith("DEADLINES"):
            sec = "dl"
            continue
        if ln.startswith("BREAKING POINTS"):
            sec = "bp"
            continue
        m = re.match(r"^\s+(\d+)\s+(.*)$", ln)
        if not m or sec not in ("load", "rx", "dl"):
            continue
        x = int(m.group(1))
        toks = m.group(2).split()
        # window names (stats-reply / sd-write) are the last token when it is not numeric
        d = out.setdefault((x, toks[-1]) if toks and re.match(r"^[a-z-]+$", toks[-1]) and toks[-1] not in ("ok",) and sec != "dl" else (x, ""), {})
        if sec == "load":
            nm = toks[-1] if re.match(r"^[a-z-]+$", toks[-1]) else ""
            vals = toks[:-1] if nm else toks
            # P avg, P max, margin, fw pm, pin pm, rx, lost, err, ok, bad, T2 in burst..
            d["pavg"], d["pmax"], d["margin"] = (num(v) for v in vals[:3])
            d["fw_pm"], d["pin_pm"] = num(vals[3]), num(vals[4])
            d["rx"], d["lost"], d["err"] = (num(v) for v in vals[5:8])
            d["name"] = nm
        elif sec == "rx":
            nm = toks[-1] if re.match(r"^[a-z-]+$", toks[-1]) else ""
            vals = toks[:-1] if nm else toks
            d["arrived"], d["read"], d["dropped"], d["left"], d["ring_max"], d["errors"], d["isr_avg"], d["isr_max"] = (num(v) for v in vals[:8])
    return out


def parse_deadlines(path):
    """DEADLINES section of flood/sweep: rows keyed by X (in order)."""
    rows = []
    if not os.path.exists(path):
        return rows
    sec = False
    for ln in open(path, errors="replace").read().replace("\r", "").split("\n"):
        if ln.startswith("DEADLINES"):
            sec = True
            continue
        if ln.startswith("BREAKING"):
            break
        if not sec:
            continue
        m = re.match(r"^\s+(\d+)\s+(\d+)\s+(\d+)\s+(\d+)\s+(\d+)\s+(\d+)\s+(\w+)\s+(\d+)\s+(\S+)\s+(\S+)\s+(\w*)\s*(.*)$", ln)
        if m:
            g = m.groups()
            rows.append({"x": int(g[0]), "period_avg": int(g[1]), "period_max": int(g[2]), "runs": int(g[3]),
                         "late_max": int(g[4]), "missed": int(g[5]), "t2": g[6], "presses": int(g[7]),
                         "lat_fw": num(g[8]), "lat_pin": num(g[9]), "e1": g[10]})
    return rows


def parse_burst(path):
    if not os.path.exists(path):
        return None
    t = open(path, errors="replace").read().replace("\r", "")
    out = {}
    m = re.search(r"burst: replies that end later than 100 ms: (\d+) of (\d+)", t)
    if m:
        out["late"], out["n"] = int(m.group(1)), int(m.group(2))
        out["ontime"] = out["n"] - out["late"]
    m = re.search(r"burst: one reply per ([\d.]+) us", t)
    if m:
        out["per_reply"] = float(m.group(1))
    m = re.search(r"a reply of 100 bytes takes ([\d.]+) us: ([\d.]+) us per byte", t)
    if m:
        out["reply_us"], out["per_byte"] = float(m.group(1)), float(m.group(2))
    m = re.search(r"single line: reply starts after ([\d.]+) us and ends after ([\d.]+) us", t)
    if m:
        out["single_start"], out["single_end"] = float(m.group(1)), float(m.group(2))
    m = re.search(r"avg ([\d.]+) us, min ([\d.]+) us", t)
    if m:
        out["gap_avg"], out["gap_min"] = float(m.group(1)), float(m.group(2))
    m = re.search(r"T2 in the burst: (\d+) runs, start to start: (.*)", t)
    if m:
        out["t2"] = m.group(2).strip()
    return out


def load_all(root):
    """root = directory that contains docs/metrics/lr5"""
    base = os.path.join(root, "docs", "metrics", "lr5")
    d = {}
    for tag in sorted(os.listdir(base)):
        p = os.path.join(base, tag)
        if not os.path.isdir(p):
            continue
        t = {}
        for f in sorted(os.listdir(p)):
            full = os.path.join(p, f)
            if f.startswith("stats-"):
                t["stats:" + f[6:-4]] = parse_stats(full)
            elif f in ("analyzer-stow.txt", "analyzer-stow-busy.txt", "analyzer-stow-busy-mid.txt"):
                t["stow:" + f[9:-4]] = parse_stow(full)
            elif f == "analyzer-burst.txt":
                t["burst"] = parse_burst(full)
            elif f in ("analyzer-flood.txt",):
                t["flood"] = parse_flood(full)
                t["flood_dl"] = parse_deadlines(full)
            elif f == "analyzer-flood-p2.txt":
                t["flood_p2"] = parse_flood(full)
                t["flood_p2_dl"] = parse_deadlines(full)
            elif f in ("analyzer-sweep-ms.txt", "analyzer-sweep-uart.txt"):
                t["sweep:" + f[9:-4]] = parse_deadlines(full)
        d[tag] = t
    # the shifted flood rerun of the FreeRTOS build (tag rtos-p2) stands for the first run, which stopped three times
    if "rtos" in d and "flood" not in d["rtos"] and "flood_p2" in d.get("rtos-p2", {}):
        d["rtos"]["flood"] = d["rtos-p2"]["flood_p2"]
        d["rtos"]["flood_dl"] = d["rtos-p2"]["flood_p2_dl"]
        d["rtos"]["flood_src"] = "rtos-p2"
    return d


if __name__ == "__main__":
    import sys, json
    D = load_all(sys.argv[1])
    for tag, t in D.items():
        print("==", tag, sorted(t))
    for tag in ("loop", "rtos", "qp"):
        s = D[tag]["stats:s3-worst"]
        print(tag, s["windows"][0]["e1_max"], s["windows"][0]["late_max"], s["e1"], s.get("button"))
        print(tag, D[tag]["stow:stow-busy"])
        print(tag, D[tag].get("burst"))
        print(tag, D[tag].get("sweep:sweep-ms")[:2])


# ---------------------------------------------------------------- serial logs

def _kv(s):
    d = {}
    for m in re.finditer(r"(\w+)=(-?[\d.]+)", s):
        v = m.group(2)
        d[m.group(1)] = float(v) if "." in v else int(v)
    return d


def parse_serial(path):
    """STAT task / QUEUE / DEFER / POOL / STAT os / STAT name=<x> lines found anywhere in a serial log
    (a reply line can be glued to the end of the previous one without a line break)."""
    if not os.path.exists(path):
        return None
    t = open(path, errors="replace").read().replace("\r", "")
    out = {"tasks": {}, "queue": {}, "defer": {}, "pool": {}, "os": {}, "stat": {}, "evt": []}
    for m in re.finditer(r"STAT task name=(\w+) prio=(\d+) run_us=(\d+) cpu_pm=(\d+) stack=(\d+) peak=(\d+)", t):
        out["tasks"][m.group(1)] = dict(prio=int(m.group(2)), run_us=int(m.group(3)), cpu_pm=int(m.group(4)),
                                        stack=int(m.group(5)), peak=int(m.group(6)))
    for m in re.finditer(r"QUEUE (\w+) max_used=(\d+)/(\d+)", t):
        out["queue"][m.group(1)] = (int(m.group(2)), int(m.group(3)))
    for m in re.finditer(r"DEFER (\w+) min_free=(\d+)/(\d+)", t):
        out["defer"][m.group(1)] = (int(m.group(2)), int(m.group(3)))
    for m in re.finditer(r"POOL (\d+) min_free=(\d+)/(\d+)", t):
        out["pool"][int(m.group(1))] = (int(m.group(2)), int(m.group(3)))
    m = re.search(r"STAT os (.*)", t)
    if m:
        out["os"] = _kv(m.group(1))
    for m in re.finditer(r"STAT name=(\w+) n=(\d+) min_us=(\d+) avg_us=(\d+) max_us=(\d+)", t):
        out["stat"][m.group(1)] = dict(n=int(m.group(2)), min=int(m.group(3)), avg=int(m.group(4)), max=int(m.group(5)))
    for m in re.finditer(r"STAT mem (.*)", t):
        out["mem"] = _kv(m.group(1))
    for m in re.finditer(r"^(?:CMD|EVT|FATAL)[^\n]*", t, re.M):
        out["evt"].append(m.group(0))
    return out


def parse_park(path):
    if not os.path.exists(path):
        return None
    t = open(path, errors="replace").read().replace("\r", "")
    out = {}
    for k in ("before", "after", "cloud"):
        m = re.search(r"^%s\s+(\d+) of (\d+)" % k, t, re.M)
        if m:
            out[k] = (int(m.group(1)), int(m.group(2)))
    m = re.search(r"T2 missed at the end: (\d+)", t)
    if m:
        out["missed"] = int(m.group(1))
    m = re.search(r"margin at least (\d+) ms", t)
    if m:
        out["margin"] = int(m.group(1))
    return out


def parse_startup_text(t):
    out = {}
    m = re.search(r"first byte on the UART.*?([\d.]+) ms", t)
    if m:
        out["byte"] = float(m.group(1))
    m = re.search(r"first T2 run starts\s+([\d.]+) ms", t)
    if m:
        out["t2"] = float(m.group(1))
    m = re.search(r"self-test report finished.*?([\d.]+) ms", t)
    if m:
        out["selftest"] = float(m.group(1))
    return out


def parse_sizes_refs(path):
    """refs/sizes.txt: '## name sha256=..' followed by an arm-none-eabi-size line"""
    out = {}
    if not os.path.exists(path):
        return out
    name = None
    for ln in open(path, errors="replace").read().replace("\r", "").split("\n"):
        m = re.match(r"^## (\S+) sha256=(\w+)", ln)
        if m:
            name = m.group(1)
            out[name] = {"sha": m.group(2)}
            continue
        m = re.match(r"^\s*(\d+)\s+(\d+)\s+(\d+)\s+(\d+)\s+\w+\s+(\S+)", ln)
        if m and name:
            out[name].update(text=int(m.group(1)), data=int(m.group(2)), bss=int(m.group(3)))
    return out


def parse_sizes_variants(path):
    out = {}
    if not os.path.exists(path):
        return out
    for ln in open(path, errors="replace").read().replace("\r", "").split("\n")[1:]:
        p = ln.split()
        if len(p) == 5:
            out[p[0]] = dict(text=int(p[1]), data=int(p[2]), bss=int(p[3]), free=int(p[4]))
    return out


def parse_mid(root, tag, name="stow-busy-mid"):
    """Press in the middle of an SD block write, read from the VCD of tools/lr5_stowmid.sh.

    Times are microseconds relative to the first falling edge of the button (t = 0).
    Needs tools/lr3_analyze.py under <root>/tools. Returns None when the capture is missing.
    """
    import sys
    tdir = os.path.join(root, "tools")
    path = os.path.join(root, "docs/captures/lr5/%s/%s.vcd" % (tag, name))
    if not os.path.exists(path) or not os.path.isdir(tdir):
        return None
    if tdir not in sys.path:
        sys.path.insert(0, tdir)
    import lr3_analyze as A
    cap = A.Capture(path)
    falls = [t for t in cap.edges(A.BUTTON, 0) if t > 1.0e9]
    if not falls:
        return None
    t0 = falls[0]
    ev = [q for q in cap.pulses(A.EVENT) if q[0] >= t0 - 1000]
    cs = [lo for lo in cap.lows(A.CS) if lo[0] < t0 < lo[1]]
    if not ev or not cs:
        return None
    lines = [(t, s) for t, s in A.uart_lines(cap) if t >= t0]
    evt = next(((t, s) for t, s in lines if s.startswith("EVT stow")), None)
    cmd = next(((t, s) for t, s in lines if s.startswith("CMD sd-write")), None)
    return dict(
        edge_ms=t0 / 1e6,
        ev_start=(ev[0][0] - t0) / 1e3, ev_end=(ev[0][1] - t0) / 1e3,
        cs_before=(t0 - cs[0][0]) / 1e3, cs_after=(cs[0][1] - t0) / 1e3, cs_len=(cs[0][1] - cs[0][0]) / 1e3,
        evt_line=(evt[0] - t0) / 1e3 if evt else None, evt_text=evt[1] if evt else "",
        cmd_line=(cmd[0] - t0) / 1e3 if cmd else None, cmd_text=cmd[1] if cmd else "",
    )
