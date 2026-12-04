"""Markdown blocks for docs/comparison.md and docs/lab5-report.md (language en / uk)."""
import os
import re
import lr5_data as D
import lr5_tab as T
from lr5_tab import grp, ms

TAGS = T.TAGS
HEAD3 = {
    "en": ("Loop (LR3)", "FreeRTOS (LR4)", "QP/C (LR5)"),
    "uk": ("Super loop (ЛР3)", "FreeRTOS (ЛР4)", "QP/C (ЛР5)"),
}
U = {"en": "us", "uk": "мкс"}


def g(v, lang, dec=0):
    return grp(v, lang, dec)


def triple(vals, lang, dec=0):
    return [g(v, lang, dec) for v in vals]


def qp_e1_idle_tag(d):
    """tag that holds the usable qp e1-idle run (the shifted rerun if it exists)"""
    return "qp-p2" if d.stx("qp-p2", "e1-idle") else "qp"


def block_s123(d, lang):
    cols = []
    hdr = ["Metric" if lang == "en" else "Метрика"]
    for sc, nm in (("s1-idle", "S1"), ("s2-nominal", "S2"), ("s3-worst", "S3")):
        for i, t in enumerate(("loop", "rtos", "QP") if lang == "en" else ("цикл", "RTOS", "QP")):
            hdr.append("%s %s" % (nm, t))
    rows = [
        ("T2 runs / missed", "Запусків T2 / пропущено", lambda t, sc: "%s / %s" % (g(d.v(t, sc, "runs"), lang), g(d.v(t, sc, "missed"), lang))),
        ("T2 start late, avg, us", "T2, запізнення початку, середнє, мкс", lambda t, sc: g(d.v(t, sc, "late_avg"), lang)),
        ("T2 start late, max, us (limit 25,000)", "T2, запізнення початку, max, мкс (вимога 25 000)", lambda t, sc: g(d.v(t, sc, "late_max"), lang)),
        ("T2 period, max, us", "T2, період, max, мкс", lambda t, sc: g(d.v(t, sc, "period_max"), lang)),
        ("T1 sense, max, us (limit 5,000)", "T1, опитування, max, мкс (вимога 5 000)", lambda t, sc: g(d.v(t, sc, "t1_max"), lang)),
        ("T2 body, max, us (with preemption)", "T2, тіло, max, мкс (з витісненням)", lambda t, sc: g(d.v(t, sc, "t2body_max"), lang)),
        ("T4 command, max, us (limit 100,000)", "T4, команда, max, мкс (вимога 100 000)", lambda t, sc: g(d.v(t, sc, "t4_max"), lang)),
        ("T5 block write, max, us", "T5, запис блоку, max, мкс", lambda t, sc: g(d.v(t, sc, "t5_max"), lang)),
        ("E1 presses / accepted", "E1, натискань / прийнято", lambda t, sc: ("%s / %s" % (g((d.stx(t, sc) or {}).get("button", {}).get("sent"), lang), g((d.stx(t, sc) or {}).get("button", {}).get("accepted"), lang))) if (d.stx(t, sc) or {}).get("button") else "-"),
        ("E1 stow, avg / max, us (limit 10,000)", "E1 stow, avg / max, мкс (вимога 10 000)", lambda t, sc: ("%s / %s" % (g(d.v(t, sc, "e1_avg"), lang), g(d.v(t, sc, "e1_max"), lang))) if d.v(t, sc, "e1_max") is not None else "-"),
        ("CPU load, %", "Завантаження CPU, %", lambda t, sc: g((d.v(t, sc, "cpu_pm") or 0) / 10.0, lang, 1)),
        ("bytes lost", "Байтів втрачено", lambda t, sc: g(d.v(t, sc, "rx_dropped"), lang)),
        ("rx ring, max (of 256)", "Кільце прийому, max (з 256)", lambda t, sc: g(d.v(t, sc, "ring_max"), lang)),
        ("rx interrupt, avg, cycles", "Обробник прийому, середнє, такти", lambda t, sc: g(d.v(t, sc, "isr_avg"), lang)),
    ]
    out = ["| " + " | ".join(hdr) + " |", "|" + "---|" * len(hdr)]
    for en, uk, f in rows:
        cells = [en if lang == "en" else uk]
        for sc in ("s1-idle", "s2-nominal", "s3-worst"):
            for t in TAGS:
                cells.append(f(t, sc))
        out.append("| " + " | ".join(cells) + " |")
    return "\n".join(out)


def block_e1(d, lang):
    hdr = {"en": "| Run | n | min | avg | median | p90 | max | over 10 ms |",
           "uk": "| Прогін | n | min | середнє | медіана | p90 | max | понад 10 мс |"}[lang]
    out = [hdr, "|---|---|---|---|---|---|---|---|"]
    names = {"loop": {"en": "loop", "uk": "цикл"}, "rtos": {"en": "FreeRTOS", "uk": "FreeRTOS"}, "qp": {"en": "QP/C (final build)", "uk": "QP/C (фінальна збірка)"}, "qp-23fc": {"en": "QP/C (first build)", "uk": "QP/C (перша збірка)"}}
    for sc, label in (("s3-worst", "S3"), ("s2-nominal", "S2"), ("e1-idle", "e1-idle")):
        for t in ("loop", "rtos", "qp", "qp-23fc") + (("qp-p2",) if sc == "e1-idle" and d.stx("qp-p2", sc) else ()):
            s = d.stx(t, sc)
            if not s or "W1" not in s["e1"]:
                continue
            e = s["e1"]["W1"]
            nm = names.get(t, {"en": "QP/C, shifted rerun", "uk": "QP/C, повторний прогін зі зсувом"})[lang]
            out.append("| %s, %s | %s | %s | %s | %s | %s | %s | %s |" % (
                label, nm, e["n"], g(e["min"], lang), g(e["avg"], lang), g(e["median"], lang), g(e["p90"], lang), g(e["max"], lang), e["over"]))
    return "\n".join(out)


def block_flood(d, lang):
    """lost bytes per window of the flood capture"""
    hdr = {"en": "| Window | loop | FreeRTOS | QP/C |", "uk": "| Вікно | цикл | FreeRTOS | QP/C |"}[lang]
    out = [hdr, "|---|---|---|---|"]
    fl = {t: d.m.get(t, {}).get("flood") for t in TAGS}
    keys = [(0, ""), (8, ""), (17, ""), (34, ""), (68, ""), (100, ""), (1, "stats-reply"), (2, "sd-write")]
    tot = {t: 0 for t in TAGS}
    for x, nm in keys:
        cells = []
        for t in TAGS:
            f = fl.get(t) or {}
            r = f.get((x, nm))
            if r is None:
                cells.append("-")
                continue
            lost = r.get("lost")
            cells.append("%s %s %s" % (g(lost, lang), {"en": "of", "uk": "з"}[lang], g(r.get("rx"), lang)) if lost is not None else "-")
            if nm == "" and lost is not None:
                tot[t] += lost
        label = ("X = %d us" % x) if nm == "" else {"stats-reply": {"en": "reply of `stats` (486 bytes)", "uk": "відповідь `stats` (486 байтів)"}, "sd-write": {"en": "`sd write` (255 bytes)", "uk": "`sd write` (255 байтів)"}}[nm][lang]
        out.append("| %s | %s |" % (label, " | ".join(cells)))
    out.append("| %s | %s |" % ({"en": "**sum of the six flood windows**", "uk": "**разом за шість вікон потоку**"}[lang], " | ".join("**%s**" % g(tot[t], lang) if (fl.get(t)) else "-" for t in TAGS)))
    return "\n".join(out)


def block_sweep(d, lang, kind="sweep-ms"):
    hdr = {"en": "| X | loop: T2 late max / E1 max | FreeRTOS: T2 late max / E1 max | QP/C: T2 late max / E1 max |",
           "uk": "| X | цикл: T2 запізнення max / E1 max | FreeRTOS: T2 запізнення max / E1 max | QP/C: T2 запізнення max / E1 max |"}[lang]
    sw = {t: d.m.get(t, {}).get("sweep:" + kind) or [] for t in TAGS}
    xs = sorted({r["x"] for t in TAGS for r in sw[t]})
    out = [hdr, "|---|---|---|---|"]
    for x in xs:
        cells = []
        for t in TAGS:
            r = next((r for r in sw[t] if r["x"] == x), None)
            if not r:
                cells.append("-")
            else:
                cells.append("%s / %s%s" % (g(r["late_max"], lang), g(r["lat_fw"], lang) if r["lat_fw"] is not None else "-",
                                           " (T2 **%s**)" % ("MISSED" if lang == "en" else "порушено") if r["t2"] != "ok" else "") + (" (E1 **%s**)" % ("MISSED" if lang == "en" else "порушено") if r["e1"] not in ("ok", "") else ""))
        unit = "ms" if lang == "en" else "мс"
        out.append("| %s %s | %s |" % (g(x / 1000.0, lang), unit, " | ".join(cells)))
    return "\n".join(out)


def block_size(d, lang):
    refs = D.parse_sizes_refs(os.path.join(d.root, "docs", "metrics", "lr5", "refs", "sizes.txt")) if hasattr(D, "parse_sizes_refs") else {}
    return ""
