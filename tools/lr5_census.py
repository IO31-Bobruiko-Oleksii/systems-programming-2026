#!/usr/bin/env python3
"""Census of the QP/C runs that have button presses: the "Controller one event behind" state.

usage: python3 tools/lr5_census.py [en|uk] [repo root]

A run is in the state when the maximum of the T2 body (start of the Sensor sample -> end of the Controller's
handling, `STAT name=track` in stats-<scenario>.txt) is longer than 40 ms (= normal body + one 50 ms period).
Runs without a statistics file (the earlier `sizing` run) use the number of presses over 10 ms (5 or more).
The table is the one in docs/lab5-report.md section 9.3 and docs/comparison.md section 5.
"""
import os
import sys
import re

RUNS = [
    ("qp-23fc", "s2-nominal"), ("qp-23fc", "s3-worst"), ("qp-23fc", "e1-idle"),
    ("qp", "s2-nominal"), ("qp", "s3-worst"), ("qp", "s3-tasks"), ("qp", "e1-idle"),
    ("qp-p2", "e1-idle-p2"),
    ("qp-r2", "s3-tasks"), ("qp-r3", "s3-tasks"),
    ("sizing", "s3-worst"),
]


def presses(root, tag, sc):
    p = os.path.join(root, "docs/captures/lr5/%s/%s.serial.log" % (tag, sc))
    txt = open(p, errors="replace").read() if os.path.exists(p) else ""
    return [(int(a), int(b)) for a, b in re.findall(r"EVT stow t_us=(\d+) lat_us=(\d+)", txt)]


def collect(root, d):
    rows = []
    for tag, sc in RUNS:
        pr = presses(root, tag, sc)
        if not pr:
            continue
        lat = [l for _, l in pr]
        st = d.m.get(tag, {}).get("stats:" + sc)
        body = st["windows"][0].get("t2body_max") if st and st.get("windows") else None
        over = sum(1 for x in lat if x > 10000)
        state = (body > 40000) if body is not None else (over >= 5)
        onset = None
        if state:
            for i in range(len(lat)):
                if all(x > 1000 for x in lat[i:]) and lat[i] > 2000:
                    onset = i + 1
                    break
        slow = [((t + l) % 50000) for t, l in pr if l > 1000]
        rows.append(dict(tag=tag, sc=sc, n=len(lat), over=over, slow=len(slow), mx=max(lat), body=body, state=state,
                         onset=onset, band=sum(1 for ph in slow if 12000 <= ph <= 12600), phases=slow,
                         product=(tag != "sizing")))
    return rows


def summary(rows):
    prod = [r for r in rows if r["product"]]
    st = [r for r in prod if r["state"]]
    cl = [r for r in prod if not r["state"] and r["body"] is not None]
    slowall = [ph for r in rows if r["state"] for ph in r["phases"]]
    inband = [ph for ph in slowall if 12000 <= ph <= 12600]
    return dict(n=len(prod), k=len(st), state=st, clean=cl,
                bmin=min(r["body"] for r in st), bmax=max(r["body"] for r in st),
                cmax=max(r["body"] for r in cl if r["tag"] != "qp-r3"),
                r3=next((r["body"] for r in cl if r["tag"] == "qp-r3"), None),
                slow_n=len(slowall), band_n=len(inband),
                pmin=min(inband) if inband else None, pmax=max(inband) if inband else None,
                sizing=next((r for r in rows if r["tag"] == "sizing" and r["state"]), None))


def per_scenario(rows):
    out = {}
    for r in rows:
        if not r["product"]:
            continue
        k = "e1-idle" if r["sc"].startswith("e1-idle") else r["sc"]
        a = out.setdefault(k, [0, 0])
        a[1] += 1
        a[0] += 1 if r["state"] else 0
    return out


def table(rows, lang):
    names = {"en": {"qp-23fc": "QP/C, first build", "qp": "QP/C, final build", "qp-p2": "QP/C, shifted run", "qp-r2": "QP/C, repeat 2",
                    "qp-r3": "QP/C, repeat 3", "sizing": "QP/C, earlier build (step 4)"},
             "uk": {"qp-23fc": "QP/C, перша збірка", "qp": "QP/C, фінальна збірка", "qp-p2": "QP/C, зсунутий прогін", "qp-r2": "QP/C, повтор 2",
                    "qp-r3": "QP/C, повтор 3", "sizing": "QP/C, ранішої збірки (крок 4)"}}[lang]
    hdr = {"en": ["run", "scenario", "presses", "over 10 ms", "E1 max, us", "`T2 body max`, us", "state"],
           "uk": ["прогін", "сценарій", "натискань", "понад 10 мс", "E1 max, мкс", "`T2 body max`, мкс", "стан"]}[lang]
    out = ["| " + " | ".join(hdr) + " |", "|" + "---|" * len(hdr)]
    for r in rows:
        if r["state"]:
            st = ({"en": "yes, from press %d", "uk": "так, з натискання %d"}[lang] % r["onset"]) if r["onset"] else {"en": "yes", "uk": "так"}[lang]
        else:
            st = {"en": "no", "uk": "ні"}[lang]
        body = "{:,}".format(r["body"]).replace(",", "," if lang == "en" else "\u00a0") if r["body"] is not None else "-"
        mx = "{:,}".format(r["mx"]).replace(",", "," if lang == "en" else "\u00a0")
        out.append("| %s (`%s`) | `%s` | %d | %d | %s | %s | %s |" % (names[r["tag"]], r["tag"], r["sc"], r["n"], r["over"], mx, body, st))
    return "\n".join(out)


if __name__ == "__main__":
    here = os.path.dirname(os.path.abspath(__file__))
    sys.path.insert(0, here)
    import lr5_tab as T
    lang = sys.argv[1] if len(sys.argv) > 1 and sys.argv[1] in ("en", "uk") else "en"
    root = sys.argv[2] if len(sys.argv) > 2 else os.path.join(here, "..")
    d = T.Data(root)
    rows = collect(root, d)
    print(table(rows, lang))
    s = summary(rows)
    print()
    print("state in %d of %d runs of the product builds; slow presses in the 12.0-12.6 ms phase band: %d of %d" % (s["k"], s["n"], s["band_n"], s["slow_n"]))
    print("T2 body max: in state %d..%d us, without state at most %d us (qp-r3: %s us)" % (s["bmin"], s["bmax"], s["cmax"], s["r3"]))
    for k, v in sorted(per_scenario(rows).items()):
        print("  %-12s %d of %d runs in the state" % (k, v[0], v[1]))
