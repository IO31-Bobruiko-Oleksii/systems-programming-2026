"""Table builders shared by the comparison and the report (en / uk)."""
import os
import lr5_data as D


def grp(v, lang="en", dec=0):
    """thousands separator and decimal mark for the language"""
    if v is None:
        return "-"
    if isinstance(v, str):
        return v
    s = f"{v:,.{dec}f}"
    if lang == "uk":
        s = s.replace(",", " ").replace(".", ",")
    return s


def ms(v_us, lang="en", dec=3):
    return None if v_us is None else grp(v_us / 1000.0, lang, dec)


class Data:
    def __init__(self, root):
        self.root = root
        self.m = D.load_all(root)
        self.cap = os.path.join(root, "docs", "captures", "lr5")

    def st(self, tag, sc, w=0):
        s = self.m.get(tag, {}).get("stats:" + sc)
        if not s or w >= len(s["windows"]):
            return None
        return s["windows"][w]

    def stx(self, tag, sc):
        return self.m.get(tag, {}).get("stats:" + sc)

    def has(self, tag):
        return tag in self.m

    def serial(self, rel):
        return D.parse_serial(os.path.join(self.cap, rel))

    def exists(self, rel):
        return os.path.exists(os.path.join(self.root, rel))

    def v(self, tag, sc, key, w=0):
        s = self.st(tag, sc, w)
        return None if s is None else s.get(key)


TAGS = ("loop", "rtos", "qp")


def row3(d, sc, key, w=0):
    return [d.v(t, sc, key, w) for t in TAGS]


def pm_to_pct(v, lang):
    return None if v is None else grp(v / 10.0, lang, 1) + " %"


def faults_bus(d):
    """buswait / late / period per variant of fault-bus"""
    out = {}
    for var in ("owner", "owner-hog", "mutex", "mutex-hog", "bsem", "bsem-hog", "bus-poll", "bus-5ms"):
        s = d.serial("faults/fault-bus.%s.serial.log" % var)
        if s:
            out[var] = s
    return out


def table_bus(d, lang="en"):
    fb = faults_bus(d)
    names = {
        "owner": ("Bus AO owner (request / reply)", "AO-власник Bus (запит / відповідь)"),
        "owner-hog": ("owner + hog task (100 ms)", "власник + задача-hog (100 мс)"),
        "mutex": ("mutex with priority inheritance", "м'ютекс з успадкуванням пріоритету"),
        "mutex-hog": ("mutex + hog task", "м'ютекс + hog"),
        "bsem": ("binary semaphore", "двійковий семафор"),
        "bsem-hog": ("binary semaphore + hog task", "двійковий семафор + hog"),
        "bus-poll": ("owner, blocking poll loop in the handler", "власник, блокувальний цикл опитування в обробнику"),
        "bus-5ms": ("owner, 5 ms blocking call in the handler", "власник, блокувальний виклик 5 мс в обробнику"),
    }
    hdr = {"en": "| Variant | wait min / avg / max, us | Sensor late max, us | Sensor period min .. max, us |",
           "uk": "| Варіант | очікування min / avg / max, мкс | запізнення Sensor max, мкс | період Sensor min .. max, мкс |"}[lang]
    lines = [hdr, "|---|---|---|---|"]
    for k, (en, uk) in names.items():
        s = fb.get(k)
        if not s:
            continue
        bw, late, per = s["stat"]["buswait"], s["stat"]["late"], s["stat"]["period"]
        lines.append("| %s | %s / %s / %s | %s | %s .. %s |" % (
            en if lang == "en" else uk, grp(bw["min"], lang), grp(bw["avg"], lang), grp(bw["max"], lang),
            grp(late["max"], lang), grp(per["min"], lang), grp(per["max"], lang)))
    return "\n".join(lines)


AO_ORDER = ("Sensor", "Control", "Bus", "Uart", "Console", "Logger", "Capture", "IDLE")


def table_ao(d, rel, lang="en"):
    s = d.serial(rel)
    if not s or not s["tasks"]:
        return None
    hdr = {"en": "| AO | Prio | CPU, pm | run time, ms | stack, B | peak, B | queue max / size | defer min free |",
           "uk": "| AO | Пр. | CPU, ‰ | час виконання, мс | стек, Б | пік, Б | черга max / розмір | відкладені, мін. вільно |"}[lang]
    lines = [hdr, "|---|---|---|---|---|---|---|---|"]
    tot_stack = tot_peak = 0
    for n in AO_ORDER:
        t = s["tasks"].get(n)
        if not t:
            continue
        q = s["queue"].get(n)
        df = s["defer"].get(n if n != "Control" else "Controller") or s["defer"].get(n)
        lines.append("| %s | %d | %d | %s | %s | %s | %s | %s |" % (
            "Controller" if n == "Control" else n, t["prio"], t["cpu_pm"], grp(t["run_us"] / 1000.0, lang, 1),
            grp(t["stack"], lang), grp(t["peak"], lang),
            "%d / %d" % q if q else "-", "%d / %d" % df if df else "-"))
        if n != "IDLE":
            tot_stack += t["stack"]
            tot_peak += t["peak"]
    lines.append("| %s | | | | %s | %s | | |" % ({"en": "**sum**", "uk": "**сума**"}[lang], grp(tot_stack, lang), grp(tot_peak, lang)))
    pools = ", ".join("P%d %d/%d" % (k - 1, v[0], v[1]) for k, v in sorted(s["pool"].items()))
    return "\n".join(lines), pools, s
