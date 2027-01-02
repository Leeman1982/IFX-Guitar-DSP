#!/usr/bin/env python3
"""Draws the wiring diagram and checklist (SVG, PNG, PDF) of the two pedals with this wiring.
  python3 wiring.py out_dir [clean_factory | ninja_warrior]      needs: node + playwright with Chromium, Inter font
Every wire to the F405 board is checked against the firmware's pin definitions before drawing."""
import html, os, re, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__)); FW = HERE + "/../../firmware/STM32F405_WeAct"
OUT = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else "."); os.makedirs(OUT, exist_ok=True)
PEDAL = sys.argv[2] if len(sys.argv) > 2 else "clean_factory"
NAME, FIRST, TAPS, EXTRA = dict(clean_factory=("80s CLEAN FACTORY v1.4", "GLASS", "", "  Joining left and right yourself can cancel the chorus."),
    ninja_warrior=("NINJA WARRIOR v1.0", "shown on the OLED", ", hold = tuner or freeze", "  Into a real amp: Output L CAB R AMP, right side (no speaker sound)."))[PEDAL]
W, H = 2280, 1560
COL = dict(BCK="#1f5fd0", WS="#1a9e3f", AOUT="#12a5b5", DIN="#7a3fc4", MCK="#d6336c", SDA="#b8860b", SCL="#6b8e23", MUTE="#e07b00", ENCA="#46606e",
           ENCB="#8b4a1f", ENCSW="#a3277c", FOOT="#0b7285", TAP="#5c940d", LED="#c2255c", CON="#20c997", BAK="#e64980", AUD="#4a4a4a", GND="#111111", V9="#9b1c1c", V5="#e0452c", V3="#f08c00")
MONO = "'Liberation Mono','DejaVu Sans Mono',monospace"
svg, wires, late = [], [], []
def T(x, y, s, size=13, fill="#222", w=500, a="start", mono=False, it=False, out=None, sp=None):
    (svg if out is None else out).append(f'<text x="{x}" y="{y}" font-size="{size}" fill="{fill}" font-weight="{w}" text-anchor="{a}"' + (f' font-family="{MONO}"' if mono else "") + (' font-style="italic"' if it else "") + f'>{re.sub("^ +", lambda m: chr(160) * 2 * len(m[0]), html.escape(s))}</text>')
def R(x, y, w, h, fill, stroke="none", sw=1.5, rx=8, out=None): (svg if out is None else out).append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{rx}" fill="{fill}" stroke="{stroke}" stroke-width="{sw}"/>')
def raw(s, out=None): (svg if out is None else out).append(s)
def num(x, y, n): late.append(f'<circle cx="{x}" cy="{y}" r="11" fill="#fff" stroke="#111" stroke-width="1.6"/><text x="{x}" y="{y+4}" font-size="11.5" font-weight="700" text-anchor="middle" fill="#111">{n}</text>')
def dot(x, y, c): late.append(f'<circle cx="{x}" cy="{y}" r="6.5" fill="{c}" stroke="#fff" stroke-width="2"/>')
BUS = {"9V BUS": (COL["V9"], "#fff"), "5V BUS": (COL["V5"], "#fff"), "3V3 BUS": (COL["V3"], "#111"), "GND BUS": ("#111", "#fff")}
def pill(x, y, n): c, f = BUS[n]; late.append(f'<rect x="{x-34}" y="{y-9.5}" width="68" height="19" rx="9.5" fill="{c}"/><text x="{x}" y="{y+4}" font-size="11.5" font-weight="700" text-anchor="middle" fill="{f}">{n}</text>')
def wire(net, pts, c=None, w=4.2): wires.append((net, pts, c or COL[net], w))
def power(pts, bus): wire(bus, pts, {"9V BUS": COL["V9"], "5V BUS": COL["V5"], "3V3 BUS": COL["V3"], "GND BUS": "#111"}[bus], 3)
def draw_wires():
    """horizontal wires hop over the vertical wires of other nets"""
    V = [(n, a[0], min(a[1], b[1]), max(a[1], b[1])) for n, p, _, _ in wires for a, b in zip(p, p[1:]) if a[0] == b[0]]; o = []
    for n, p, c, w in wires:
        d = f"M{p[0][0]} {p[0][1]}"
        for (x0, y0), (x1, y1) in zip(p, p[1:]):
            assert x0 == x1 or y0 == y1, (n, p)
            if y0 == y1:
                s = 1 if x1 > x0 else -1
                for x in sorted({v[1] for v in V if v[0] != n and min(x0, x1) + 9 < v[1] < max(x0, x1) - 9 and v[2] < y0 - 3 and v[3] > y0 + 3}, reverse=s < 0): d += f" L{x-8*s} {y0} A8 8 0 0 {1 if s > 0 else 0} {x+8*s} {y0}"
            d += f" L{x1} {y1}"
        o.append(f'<path d="{d}" fill="none" stroke="#fff" stroke-width="{w+4}" stroke-linejoin="round"/>'); o.append(f'<path d="{d}" fill="none" stroke="{c}" stroke-width="{w}" stroke-linejoin="round" stroke-linecap="round"/>')
    return o
# overlapping parallel wires of different nets would be unreadable (or look like a short)
def check_overlap():
    seg = [(n, a, b) for n, p, _, _ in wires for a, b in zip(p, p[1:])]
    for i, (n, a, b) in enumerate(seg):
        for m, c, d in seg[i + 1:]:
            if n == m: continue
            for k in (0, 1):
                if a[k] == b[k] and c[k] == d[k] and abs(a[k] - c[k]) < 7:
                    lo, hi = max(min(a[1-k], b[1-k]), min(c[1-k], d[1-k])), min(max(a[1-k], b[1-k]), max(c[1-k], d[1-k])); assert hi - lo < 1, ("overlap", n, a, b, m, c, d)
def pad(x, y, c="#c9c9c9"): late.append(f'<circle cx="{x}" cy="{y}" r="8" fill="#dcdcdc" stroke="#8a8a8a" stroke-width="1.5"/>')
def resistor(x, y, vert=True, c="#111"): late.append(f'<rect x="{x-7}" y="{y-20}" width="14" height="40" fill="#fff" stroke="#111" stroke-width="2"/>' if vert else f'<rect x="{x-20}" y="{y-7}" width="40" height="14" fill="#fff" stroke="#111" stroke-width="2"/>')
def gnd(x, y, out=None): (late if out is None else out).append(f'<path d="M{x-10} {y} H{x+10} M{x-6.5} {y+5} H{x+6.5} M{x-3} {y+10} H{x+3}" stroke="#111" stroke-width="2.2"/>')
def new(x, y): late.append(f'<rect x="{x}" y="{y}" width="32" height="14" rx="3" fill="#fff4e6" stroke="#e8590c" stroke-width="1.3"/><text x="{x+16}" y="{y+11}" font-size="10" font-weight="700" text-anchor="middle" fill="#e8590c">NEW</text>')
def diode(x, y, left): late.append(f'<rect x="{x-19}" y="{y-8}" width="38" height="16" rx="2" fill="#2b2b2b"/><rect x="{x-15 if left else x+9}" y="{y-8}" width="6" height="16" fill="#e8e8e8"/>')

# ---- the F405 board: real header order, USB at the top (WeAct schematic V1.0 and V1.1: P1-P4)
LO = "GND 5V B13 B15 C7 C9 A9 A11 A15 C11 D2 B4 B6 B8 GND".split(); LI = "GND 5V B12 B14 C6 C8 A8 A10 A12 C10 C12 B3 B5 B7 B9".split()
RI = "GND GND GND B10 B1 C5 A7 A5 A3 A1 C3 C1 C15 C13 GND".split(); RO = "3V3 3V3 3V3 B11 B2 B0 C4 A6 A4 A2 A0 C2 C0 C14 VB".split()
X = dict(LO=1124, LI=1180, RI=1380, RO=1436); ROW = lambda i: 450 + 44 * i
USE = dict(WS="B12", BCK="B13", AOUT="B14", DIN="B15", MCK="C6", MUTE="C7", LED="A8", SCL="B6", SDA="B7", ENCA="C0", ENCB="C1", ENCSW="C2", FOOT="C3", TAP="C4", CON="C5", BAK="B1")
cfg = open(FW + f"/{PEDAL}/ifx_board_config.h").read(); aud = open(FW + "/bsp/audio/audio_i2s.c").read()
fw = {k: m[0][1] + m[1] for k, d in dict(MUTE="PIN_DAC_UNMUTE", LED="PIN_STATUS_LED", SCL="OLED_SCL_PIN", SDA="OLED_SDA_PIN", ENCA="PIN_ENC_A", ENCB="PIN_ENC_B", ENCSW="PIN_ENC_PUSH", FOOT="PIN_FOOT", TAP="PIN_TAP", CON="PIN_CONFIRM", BAK="PIN_BACK").items() for m in [re.search(rf"#define {d}\s+(P[A-D])\((\d+)\)", cfg).groups()]}
fw |= {k: m[1] + m[2] for k, m in zip(("WS", "BCK", "DIN", "AOUT", "MCK"), re.findall(r"gpio_config\((P)([A-D])\((\d+)\), +GPIO_AF", aud))}
assert fw == USE, (fw, USE); print("all", len(USE), "signal pins match the firmware")
def pin(name, col=None):
    for c, L in (("LO", LO), ("LI", LI), ("RI", RI), ("RO", RO)):
        if name in L and col in (None, c): return X[c], ROW(L.index(name)), c
def board():
    R(1092, 388, 376, 724, "#14171f", "#3b4252", 2, 14); R(1140, 366, 92, 62, "#c8ccd2", "#7d8590", 1.5, 6); T(1186, 394, "USB-C", 12, "#333", 700, "middle", out=svg)
    T(1280, 340, "WEACT STM32F405RGT6 (top view, USB at top)", 15, "#111", 700, "middle"); T(1280, 360, "Pin names as printed: B13 = PB13, C7 = PC7", 12, "#555", 500, "middle")
    raw('<g transform="translate(1280,742) rotate(45)"><rect x="-46" y="-46" width="92" height="92" rx="4" fill="#2b2f38" stroke="#555" stroke-width="2"/></g>'); T(1280, 738, "STM32", 14, "#cfd3da", 700, "middle", True); T(1280, 755, "F405RGT6", 11, "#8d949e", 500, "middle", True)
    for x, t in ((1236, "C13"), (1280, "B0"), (1324, "NR")): R(x - 15, 1040, 30, 30, "#d9d4c6", "#777", 1, 4); raw(f'<circle cx="{x}" cy="1055" r="9" fill="#222"/>'); T(x, 1032, t, 11, "#e6e6e6", 700, "middle", True)
    T(1236, 1087, "KEY", 10, "#9aa", 600, "middle"); T(1280, 1087, "BOOT", 10, "#9aa", 600, "middle"); T(1324, 1087, "RESET", 10, "#9aa", 600, "middle")
    inv = {v: k for k, v in USE.items()}
    for c, L in (("LO", LO), ("LI", LI), ("RI", RI), ("RO", RO)):
        for i, n in enumerate(L):
            k = COL.get(inv.get(n, "")); k = {("LO", 0): "#777", ("LO", 14): "#777", ("LO", 1): COL["V5"], ("RO", 0): COL["V3"]}.get((c, i), k); x, y = X[c], ROW(i)
            late.append(f'<rect x="{x-21}" y="{y-11}" width="42" height="22" rx="11" fill="{"#fff" if k else "#2a2f3a"}" stroke="{k or "#4a5160"}" stroke-width="{3 if k else 1}"/><text x="{x}" y="{y+4.5}" font-size="12.5" font-family="{MONO}" font-weight="700" text-anchor="middle" fill="{"#111" if k else "#737b89"}">{n}</text>')

# ---- header
T(32, 48, NAME + " — COMPLETE WIRING", 30, "#111", 800); T(32, 74, "WeAct STM32F405RGT6 · PCM1808 ADC · PCM5100A DAC · TL071 input buffer · 9V → 3.3/5/12V module", 15, "#444")
T(W - 32, 48, "Wire by the NAME printed next to each pin.", 15, "#111", 700, "end"); T(W - 32, 72, "Circled numbers = steps on the checklist sheet. Pills (9V BUS, GND BUS…) = solder to that bus.", 13, "#444", 500, "end")
x = 32
for k, t in (("BCK", "BCK"), ("WS", "LRC / WS"), ("AOUT", "ADC data OUT"), ("DIN", "DAC data DIN"), ("MCK", "SCK (MCLK)"), ("MUTE", "DAC un-mute"), ("SDA", "OLED SDA"), ("SCL", "OLED SCL"), ("ENCA", "Enc A"), ("ENCB", "Enc B"), ("ENCSW", "Enc push"), ("CON", "Confirm"), ("BAK", "Back"), ("FOOT", "Footswitch"), ("TAP", "Tap"), ("LED", "LED"), ("AUD", "Audio")):
    raw(f'<path d="M{x} 109 h28" stroke="{COL[k]}" stroke-width="5" stroke-linecap="round"/>'); T(x + 36, 114, t, 12.5, "#222", 600); x += 62 + 7.3 * len(t)
T(W - 32, 114, "Hop = NOT connected. Dot ● = connected.", 12.5, "#444", 500, "end")

# ---- DAC
T(97, 188, "PCM5100A DAC", 15, "#111", 700); R(243, 168, 81, 40, "#222", "#555", 1.5, 5); raw('<circle cx="284" cy="184" r="8" fill="#000" stroke="#666"/>'); T(332, 180, "3.5 mm STEREO LINE OUT → amps", 12, "#222", 600); T(332, 196, "(stereo plug, see notes)", 11, "#666")
R(97, 203, 405, 242, "#1b1b1d", "#000", 1.5, 6); R(146, 244, 73, 72, "#2c2c2f", "#555", 1, 2); R(308, 260, 138, 88, "#2c2c2f", "#555", 1, 2); T(377, 301, "PCM5100A", 13, "#ddd", 700, "middle", True); T(377, 318, "(PCM5102A family)", 11, "#999", 500, "middle")
T(113, 372, "SD → board C7: the firmware un-mutes the DAC.", 11.5, "#ffd166", 600); T(113, 388, "MC → GND: the DAC makes its own clock.", 11.5, "#ffd166", 600)
DP = dict(zip("VCC GND SD MC BCK DIN WS".split(), (130, 186, 243, 300, 356, 413, 470)))
for n, x in DP.items(): T(x, 413, n, 12, "#eee", 700, "middle", True); pad(x, 429)
power([(130, 429), (130, 478)], "5V BUS"); pill(130, 478, "5V BUS"); num(130, 502, 35)
power([(186, 429), (186, 518)], "GND BUS"); pill(186, 518, "GND BUS"); num(186, 542, 36)
power([(300, 429), (300, 478)], "GND BUS"); pill(300, 478, "GND BUS"); num(300, 502, 38)
# ---- ADC
def up(net, name, x0, n=None): px, py, c = pin(name); return px, py, c
AX = dict(BCK=623, OUT=680, LRC=737, SCK=793, GND=850)
R(583, 1092, 372, 258, "#5b2a86", "#3d1a5e", 1.5, 6); T(769, 1175, "PCM1808 ADC (purple board)", 13.5, "#fff", 700, "middle"); R(721, 1188, 105, 66, "#2a2a2c", "#111", 1, 3); T(773, 1217, "PCM1808", 13, "#ddd", 700, "middle", True); T(773, 1234, "ADC", 11, "#999", 500, "middle", True)
for cx, cy in ((899, 1201), (899, 1262), (692, 1276), (818, 1285)): raw(f'<circle cx="{cx}" cy="{cy}" r="16" fill="#d8d8d8" stroke="#a9a9a9" stroke-width="3"/><circle cx="{cx}" cy="{cy}" r="10" fill="#f4f4f4"/>')
for n, x in list(AX.items()) + [("3.3V", 907)]: pad(x, 1108); T(x, 1131, n, 12, "#fff", 700, "middle", True)
T(907, 1084, "empty", 10.5, "#7a3fc4", 500, "middle", it=True)
for y, n, e in ((1173, "LIN", ""), (1221, "", "(empty)"), (1270, "RIN", "(empty)")):
    pad(599, y); T(613, y + 4, n, 12, "#fff", 700, mono=True); e and T(613, y + 17, e, 10, "#d9c9ea")
for n, x in zip(("FMY", "MD1", "MD0", "GND", "3.3", "+5V"), (623, 680, 737, 793, 850, 907)): T(x, 1319, n, 12, "#fff", 700, "middle", True); pad(x, 1335)
power([(623, 1335), (623, 1369), (793, 1369), (793, 1335)], "GND BUS"); power([(680, 1335), (680, 1369)], "GND BUS"); power([(737, 1335), (737, 1369)], "GND BUS"); power([(708, 1369), (708, 1396)], "GND BUS")
dot(708, 1369, "#111"); dot(680, 1369, "#111"); dot(737, 1369, "#111"); pill(708, 1396, "GND BUS"); num(603, 1392, 32); T(708, 1424, "link FMY + MD1 + MD0 + GND together", 11.5, "#333", 600, "middle")
power([(850, 1335), (850, 1396)], "3V3 BUS"); pill(850, 1396, "3V3 BUS"); num(850, 1424, 33); power([(907, 1335), (907, 1446)], "5V BUS"); pill(907, 1446, "5V BUS"); num(955, 1446, 34)
power([(850, 1108), (850, 1056)], "GND BUS"); pill(850, 1056, "GND BUS"); num(899, 1056, 31)
# ---- wires, left side.  Inner pins are reached between the outer ones.
def inner(net, x0, off=-22): x, y, c = pin(USE[net]); return [(x0, y + off), (x, y + off), (x, y)]
def outer(x0, net): x, y, c = pin(USE[net]); return [(x0, y), (x, y)]
wire("WS", [(470, 429)] + inner("WS", 470)); wire("BCK", [(356, 429)] + outer(356, "BCK")); wire("DIN", [(413, 429)] + outer(413, "DIN")); wire("MUTE", [(243, 429)] + outer(243, "MUTE"))
wire("AOUT", [(680, 1108)] + inner("AOUT", 680)); wire("MCK", [(793, 1108)] + inner("MCK", 793)); wire("BCK", [(623, 538), (623, 1108)]); wire("WS", [(737, 516), (737, 1108)]); dot(623, 538, COL["BCK"]); dot(737, 516, COL["WS"])
for x, n in ((598, 27), (655, 28), (712, 29), (818, 30)): num(x, 1060 if n != 30 else 1030, n)
num(385, 470, 39); num(442, 470, 40); num(497, 470, 41); num(268, 560, 37)
# board power
power([(1034, 450), (1124, 450)], "GND BUS"); pill(996, 450, "GND BUS"); num(946, 450, 10)
power([(880, 494), (1124, 494)], "5V BUS"); pill(880, 494, "5V BUS"); diode(990, 494, False); T(972, 478, "D2 1N5817 (stripe → board)", 11, "#222", 600, "middle"); num(828, 494, 9)
power([(1034, 1066), (1124, 1066)], "GND BUS"); pill(1030, 1066, "GND BUS"); num(980, 1066, 11)
# LED
wire("LED", [(960, 692), (1180, 692), (1180, 714)]); power([(850, 692), (940, 692)], "GND BUS"); pill(860, 692, "GND BUS"); resistor(1022, 692, False); late.append(f'<path d="M963 680 V704 L939 692 Z" fill="{COL["LED"]}"/><path d="M937 680 V704" stroke="#111" stroke-width="3"/><path d="M948 676 l-6 -9 M957 675 l-6 -9" stroke="{COL["LED"]}" stroke-width="2"/>')
T(950, 722, "LED1", 11.5, "#222", 700, "middle"); T(950, 736, "flat side → GND", 10.5, "#666", 500, "middle"); T(1022, 720, "R5 1k", 11.5, "#222", 700, "middle"); num(990, 714, 55); num(906, 714, 56); T(848, 664, "STATUS LED (on = effect on)", 12, "#111", 700)
# OLED + encoder module, seen with the picture upright
MP = {n: 1594 + 31 * i for i, n in enumerate("CON SDA SCL PSH TRA TRB BAK GND VCC".split())}; MN = dict(VCC=42, GND=43, SCL=44, SDA=45, TRA=46, TRB=47, PSH=48, CON=49, BAK=50)
R(1574, 214, 294, 190, "#1450a0", "#0b2f66", 1.5, 8); R(1590, 288, 172, 102, "#05080d", "#000", 1, 2); T(1676, 334, "OLED", 14, "#58d0ff", 700, "middle", True); T(1676, 352, "128×64 I2C 0x3C", 11.5, "#58d0ff", 500, "middle", True)
raw('<circle cx="1818" cy="340" r="22" fill="#7d8188" stroke="#333" stroke-width="2"/><circle cx="1818" cy="340" r="12" fill="#c9ccd1" stroke="#666"/>')
for y, t, ty in ((301, "BACK", 305), (379, "CONFIRM", 398)): R(1806 if t == "CONFIRM" else 1826, y - 7, 24, 14, "#d9d4c6", "#555", 1, 2)
T(1820, 305, "BACK", 10, "#fff", 700, "end"); T(1818, 399, "CONFIRM", 10, "#fff", 700, "middle")
for n, x in MP.items(): pad(x, 228); T(x, 252, n, 11, "#fff", 700, "middle", True); num(x, 269, MN[n])
T(1574, 424, "OLED + ENCODER MODULE (your 9-pin board)", 12.5, "#111", 700)
power([(MP["GND"], 228), (MP["GND"], 160)], "GND BUS"); pill(1822, 160, "GND BUS"); power([(MP["VCC"], 228), (MP["VCC"], 190)], "3V3 BUS"); pill(1848, 190, "3V3 BUS")
wire("BAK", [(MP["BAK"], 228), (MP["BAK"], 130), (1484, 130), (1484, 604), (1380, 604), (1380, 626)]); wire("ENCB", [(MP["TRB"], 228), (MP["TRB"], 142), (1502, 142), (1502, 956), (1380, 956), (1380, 934)])
wire("ENCA", [(MP["TRA"], 228), (MP["TRA"], 154), (1520, 154), (1520, 978), (1436, 978)]); wire("ENCSW", [(MP["PSH"], 228), (MP["PSH"], 164), (1538, 164), (1538, 934), (1436, 934)])
wire("CON", [(MP["CON"], 228), (MP["CON"], 206), (1556, 206), (1556, 648), (1380, 648), (1380, 670)])
wire("SCL", [(MP["SCL"], 228), (MP["SCL"], 182), (1054, 182), (1054, 978), (1124, 978)]); wire("SDA", [(MP["SDA"], 228), (MP["SDA"], 194), (1076, 194), (1076, 1000), (1180, 1000), (1180, 1022)])
# ---- right side
power([(1436, 450), (1620, 450)], "3V3 BUS"); pill(1620, 450, "3V3 BUS"); num(1672, 450, 12); T(1690, 454, "← the ONLY source of 3V3", 11.5, "#c26a00", 700)
def switch(y, title, sub, net, n1, n2, lane):
    R(1660, y - 30, 100, 60, "#b9bcc2", "#70757d", 1.5, 8); raw(f'<circle cx="1710" cy="{y}" r="20" fill="#8a8f98" stroke="#555" stroke-width="2"/><circle cx="1710" cy="{y}" r="11" fill="#d5d8dd"/>'); pad(1660, y); pad(1760, y)
    T(1660, y - 52, title, 13.5, "#111", 700); T(1660, y - 37, sub, 11, "#666"); power([(1760, y), (1812, y)], "GND BUS"); pill(1812, y, "GND BUS"); num(1620, y - 20, n1); num(1860, y, n2)
switch(714, "TAP TEMPO (optional)", "momentary, push-to-make", "TAP", 53, 54, 0); wire("TAP", [(1436, 714), (1660, 714)])
switch(846, "FOOTSWITCH", "MOMENTARY, not a latching 3PDT", "FOOT", 51, 52, 0); wire("FOOT", [(1380, 890), (1380, 868), (1560, 868), (1560, 846), (1660, 846)])
R(1576, 916, 294, 232, "#fff", "#bbb", 1.5, 7); T(1586, 940, "MODULE PINS → F405 BOARD", 14, "#111", 700)
for i, (a, c, d) in enumerate((("VCC", "3V3 BUS", "not 5V"), ("GND", "GND BUS", ""), ("SCL", "B6", "display clock"), ("SDA", "B7", "display data"), ("TRA", "C0", "encoder A"), ("TRB", "C1", "encoder B"), ("PSH", "C2", "encoder push"), ("CON", "C5", "CONFIRM button"), ("BAK", "B1", "BACK button"))): T(1586, 963 + 18 * i, a, 12, "#1450a0", 700, mono=True); T(1628, 963 + 18 * i, "→ " + c, 12, "#111", 700); T(1724, 963 + 18 * i, d, 11.5, "#555")
T(1586, 1130, "Turns the wrong way? Swap TRA and TRB.", 11.5, "#c2183c", 600)
# ---- power
D = 268; T(1620 + D, 180, "POWER (9V pedal adapter → your 3.3/5/12V module)", 14, "#111", 700)
R(1628 + D, 241, 65, 76, "#3a3a3c", "#111", 1.5, 5); T(1660 + D, 272, "J1", 13, "#fff", 700, "middle", True); T(1660 + D, 288, "9V DC", 11, "#ddd", 500, "middle"); T(1660 + D, 303, "jack", 11, "#ddd", 500, "middle"); T(1684 + D, 262, "+", 13, "#ff9a9a", 700, "middle"); T(1684 + D, 313, "−", 13, "#fff", 700, "middle")
for i, t in enumerate(("on the", "enclosure,", "centre = −")): T(1628 + D, 332 + 13.5 * i, t, 11, "#333", 600)
R(1838 + D, 241, 109, 277, "#17181b", "#000", 1.5, 6); R(1891 + D, 212, 45, 42, "#2a2a2c", "#555", 1.5, 4); raw(f'<path d="M{1897+D} 218 l33 30 M{1930+D} 218 l-33 30" stroke="#d11" stroke-width="4"/>')
for y, c, t in ((283, "#d7263d", "+12V"), (348, "#2f9e44", "+5V"), (413, "#f2c500", "+3.3V"), (478, "#333", "GND")):
    R(1846 + D, y - 24, 24, 48, c, "#000", 1, 2); raw("".join(f'<circle cx="{1853+D+10*a}" cy="{y-17+11*b}" r="2.4" fill="#f5e9c8"/>' for a in (0, 1) for b in range(4))); T(1876 + D, y + 4, t, 11, "#fff", 700)
for y, t in ((345, "U1"), (409, "U2")): R(1912 + D, y - 12, 30, 24, "#333", "#555", 1, 2); T(1927 + D, y + 4, t, 10, "#aaa", 500, "middle", True)
power([(1693 + D, 259), (1765 + D, 259), (1765 + D, 283), (1846 + D, 283)], "9V BUS"); power([(1765 + D, 259), (1765 + D, 224)], "9V BUS"); diode(1726 + D, 259, False); T(1726 + D, 244, "D1", 11, "#222", 700, "middle"); pill(1765 + D, 222, "9V BUS"); dot(1765 + D, 259, COL["V9"])
power([(1693 + D, 307), (1701 + D, 307), (1701 + D, 478), (1846 + D, 478)], "GND BUS"); power([(1773 + D, 478), (1773 + D, 504)], "GND BUS"); dot(1773 + D, 478, "#111"); pill(1773 + D, 504, "GND BUS"); power([(1768 + D, 348), (1846 + D, 348)], "5V BUS"); pill(1766 + D, 348, "5V BUS"); T(1834 + D, 417, "× leave empty", 11.5, "#c2183c", 600, "end", it=True)
for x, y, n in ((1707, 282, 1), (1745, 282, 2), (1684, 388, 3), (1807, 270, 4), (1818, 462, 5), (1822, 333, 6), (1740, 413, 7), (1876, 215, 8)): num(x + D, y, n)
T(1979 + D, 535, "Module's own DC jack: leave EMPTY", 11.5, "#c2183c", 700, "end")
def box(x, y, w, h, title, lines, fill="#fff", stroke="#bbb", tc="#111", fs=11.8, lh=16, c="#222"):
    R(x, y, w, h, fill, stroke, 1.5, 7); T(x + 10, y + 24, title, 14.5, tc, 700)
    for i, l in enumerate(lines): T(x + 10, y + 45 + lh * i, l, fs, c, 500)
for i, l in enumerate(("• Feed the module through a +12V HEADER PIN, not its own jack.", "  Its jack is almost always centre-POSITIVE, pedal adapters are", "  centre-NEGATIVE. Wrong way round can kill it.", "• Its +12V pins just carry the input: about 8.6 V here, not 12 V.", "• Leave its +3.3V pins empty. The F405 board's 3V3 pin is the only", "  3.3 V source; two regulators on one rail fight each other.", "• D1 (1N5817 or 1N4001): stripe toward 9V BUS.", "• D2 (1N5817): stripe toward the board's 5V pin, so USB and 9V", "  can be plugged in together.", "• Adapter: regulated 9 V DC, 300 mA or more.")): T(1620 + D, 562 + 15.5 * i, l, 11.3, "#222")
bx = 1620 + D; R(bx, 728, 360, 330, "#fff", "#bbb", 1.5, 7); T(bx + 10, 752, 'WHAT A "BUS" IS', 14.5, "#111", 700); T(bx + 10, 772, "One strip of stripboard (or one bare wire).", 11.8); T(bx + 10, 788, "Everything with that pill solders to it.", 11.8)
for y, n, ls in ((818, "9V BUS", ("D1 stripe end · module +12V pin", "TL071 pin 7 · R3 · C4")), (866, "5V BUS", ("module +5V pin · PCM1808 +5V", "DAC VCC · D2 (→ board 5V)")), (914, "3V3 BUS", ("board 3V3 (only source!)", "PCM1808 3.3 · module VCC")), (962, "GND BUS", ("J1 centre · module GND · board GND × 2", "every GND pill · the buffer ground", "DAC MC · OLED/encoder module GND", "one side of each switch · LED flat side"))):
    pill(bx + 46, y, n); [T(bx + 90, y + 4 + 15 * i, l, 11.3) for i, l in enumerate(ls)]
T(bx + 10, 1034, "Check with a meter BEFORE power: no bus may", 11.8, "#c2183c", 700); T(bx + 10, 1049, "beep to any other bus.", 11.8, "#c2183c", 700)
box(bx, 1078, 360, 192, "DON'T", ("× No 5V into the OLED module, DAC SD or board signal pins.", "× Don't leave FMY / MD0 / MD1 / MC floating.", "× No mono 3.5 mm plug in the DAC jack: it shorts", "   the right channel. Use a stereo plug.", "× No latching footswitch: the pedal needs a momentary one.", "× Don't bridge SB3 on the F405 board: 9V power would then", "   feed 5V back into your computer's USB.", "× Don't plug in 9V until the checklist meter tests pass."), "#fff3f3", "#f0a0a0", "#c2183c")
# ---- notes
box(987, 1190, 440, 306, "AUDIO NOTES", ("• Board B13 gets TWO wires (ADC BCK + DAC BCK), and B12 gets", "  TWO (ADC LRC + DAC WS). A dot ● means same wire.", "• Keep BCK, LRC/WS, OUT, DIN, SCK short: under ~10 cm each.", "• LIN wire (buffer → PCM1808): short, or shielded with the", "  shield to GND.", "• Output is STEREO: tip = left, ring = right.", "• One amp? Set Output to MONO in the menu and use either side.", EXTRA, "• DAC output is LINE level (up to 2.1 V rms), far hotter than a", "  guitar. Start with Level turned down into a guitar amp.", "• NEW parts are the buffer's hum filter (R3 + C3), decoupling (C4)", "  and C2's pull-down (R4). It works without them, just noisier.", "• Signal 0 V? First suspects: FMY/MD0/MD1 not grounded, SCK missing."), "#eef5fc", "#9dbfe0", "#1a4f8a", 11.3, 17, "#123")
box(1443, 1190, 428, 306, "CONTROLS AND FLASHING", ("• Footswitch: tap = bypass, hold = next preset.", "• Tap switch: tap the beat to set the delay time" + TAPS + ".", "• Encoder push or CONFIRM: open / edit / done. Hold: section on/off.", "• BACK: undo the edit, or go back a page.", "• KEY on the board: tap = next preset, hold = bypass, 3 s = input test.", "• Required: the two audio modules and the buffer. The rest is optional.", "", "To flash in a closed box: hold the FOOTSWITCH while powering on,", "with USB connected. A drive called PEDAL appears; drop the .uf2 on it.", "Open box: double-tap NR.", "", "USB alone runs the board and OLED, but not the audio.", "Use USB alone for flashing only; plug in the 9V to play."), "#f4f9ee", "#a9cf86", "#3d6b12", 11.3, 17, "#1c2a10")
# ---- parts
R(23, 660, 530, 250, "#fffdf2", "#e2d48a", 1.5, 7); T(36, 683, "PARTS YOU NEED (besides F405 board, PCM1808, PCM5100A, OLED module)", 12.5, "#111", 700)
for i, (a, b) in enumerate((("Buffer", "TL071 (DIP-8) · R1, R2 1MΩ · R3 10kΩ · R4 100kΩ"), ("", "C1 100nF film · C2 10µF elec · C3 47µF elec · C4 100nF ceramic"), ("Power", "your 3.3/5/12V module · D1, D2 1N5817 (1N4001 OK for D1)"), ("", "Electrolytics 16V or more"), ("Jacks", "J1 2.1mm pedal DC jack (centre −) · J2 ¼\" mono jack"), ("", "Output: the DAC's own 3.5mm jack (stereo plug)"), ("Switches", "1 momentary footswitch · 1 momentary tap switch (optional)"), ("LED", "any 3 or 5 mm LED · R5 1kΩ"), ("Other", "Stripboard strips for the 4 buses · multimeter with beeper"))): T(36, 708 + 21.5 * i, a, 12, "#8a6d00", 700); T(102, 708 + 21.5 * i, b, 12)
# ---- input buffer
Y = 80; R(23, 963 + Y, 542, 453, "#fafafa", "#bbb", 1.5, 7); T(36, 986 + Y, "INPUT BUFFER — TL071", 14.5, "#111", 700); T(212, 986 + Y, "(your schematic + 4 parts marked NEW)", 12, "#e8590c", 600)
G = lambda p: [(a, b + Y) for a, b in p]
power(G([(88, 1014), (421, 1014), (421, 1174), (365, 1174)]), "9V BUS"); power(G([(194, 1014), (194, 1080), (138, 1080), (138, 1112)]), "9V BUS"); power(G([(421, 1086), (478, 1086), (478, 1112)]), "9V BUS")
pill(89, 1014 + Y, "9V BUS"); dot(194, 1014 + Y, COL["V9"]); dot(194, 1080 + Y, COL["V9"]); dot(421, 1086 + Y, COL["V9"])
AU = lambda p, c="#4a4a4a": wire("AUDIN" if p[0][0] in (155, 194) else "AUD" + str(p[0]), G(p), c, 3)
AU([(194, 1080), (194, 1315)]); AU([(97, 1206), (144, 1206)]); AU([(155, 1206), (267, 1206)]); AU([(365, 1206), (392, 1206)]); AU([(405, 1206), (566, 1206), (566, 1093), (599, 1093)]); AU([(486, 1206), (486, 1315)])
for p in ([(138, 1130), (138, 1160)], [(478, 1124), (478, 1152)], [(97, 1238), (97, 1278)], [(267, 1238), (243, 1238), (243, 1298)]): wire("g", G(p), "#111", 3)
for x, y in ((138, 1160), (478, 1152), (97, 1278), (243, 1298), (194, 1315), (486, 1315)): gnd(x, y + Y)
resistor(194, 1047 + Y); resistor(194, 1143 + Y); resistor(194, 1260 + Y); resistor(486, 1260 + Y); dot(194, 1206 + Y, "#4a4a4a"); dot(486, 1206 + Y, "#4a4a4a")
late.append(f'<path d="M126 {1114+Y} H151 M126 {1132+Y} Q138 {1124+Y} 151 {1132+Y}" stroke="#222" stroke-width="2.6" fill="none"/><path d="M466 {1113+Y} H491 M466 {1122+Y} H491 M145 {1193+Y} V{1219+Y} M154 {1193+Y} V{1219+Y} M394 {1193+Y} V{1219+Y} M405 {1193+Y} Q397 {1206+Y} 405 {1219+Y}" stroke="#222" stroke-width="2.6" fill="none"/>')
for x, y, t, w, a in ((207, 1045, "R3 10k", 700, "start"), (112, 1117, "C3", 700, "end"), (112, 1131, "47µF", 500, "end"), (121, 1111, "+", 700, "middle"), (207, 1142, "R1 1M", 700, "start"), (181, 1258, "R2 1M", 700, "end"), (150, 1237, "C1 100nF", 700, "middle"), (398, 1237, "C2 10µF", 700, "middle"), (387, 1191, "+", 700, "middle"), (495, 1117, "C4", 700, "start"), (495, 1131, "100nF", 500, "start"), (499, 1258, "R4", 700, "start"), (499, 1272, "100k", 500, "start")): T(x, y + Y, t, 12, "#222", w, a, out=late)
new(207, 1050 + Y); new(79, 1136 + Y); new(495, 1136 + Y); new(499, 1276 + Y)
R(267, 1125 + Y, 98, 138, "#1c1c1e", "#000", 1.5, 4, late); late.append(f'<path d="M306 {1125+Y} a10 10 0 0 0 20 0 Z" fill="#fafafa"/><circle cx="293" cy="{1135+Y}" r="3" fill="#888"/>'); T(316, 1118 + Y, "TL071 top view, notch up", 10.5, "#333", 600, "middle", out=late); T(316, 1254 + Y, "TL071", 12, "#eee", 700, "middle", True, out=late)
for i, y in enumerate((1141, 1174, 1206, 1238)):
    for x, n, tx in ((267, i + 1, 282), (365, 8 - i, 350)): R(x - 6, y - 6 + Y, 12, 12, "#c8c8c8", "#777", 1, 1, late); T(tx, y + 4 + Y, str(n), 11, "#fff", 700, "middle", True, out=late)
late.append(f'<path d="M267 {1174+Y} Q320 {1130+Y} 365 {1206+Y}" fill="none" stroke="#fff" stroke-width="6"/><path d="M267 {1174+Y} Q320 {1130+Y} 365 {1206+Y}" fill="none" stroke="#4a4a4a" stroke-width="3"/>'); T(317, 1190 + Y, "2→6", 10.5, "#ffd166", 700, "middle", out=late)
R(32, 1184 + Y, 65, 61, "#4a4a4c", "#222", 1.5, 5); T(64, 1206 + Y, "GUITAR", 11, "#fff", 700, "middle"); T(64, 1219 + Y, "IN", 11, "#fff", 700, "middle"); T(64, 1234 + Y, '¼" mono', 10, "#ccc", 500, "middle"); T(104, 1201 + Y, "T", 10.5, "#333", 600); T(102, 1242 + Y, "S", 10.5, "#333", 600)
for x, y, n in ((125, 1186, 13), (57, 1295, 14), (171, 1143, 15), (153, 1292, 16), (263, 1052, 17), (47, 1122, 18), (434, 1044, 19), (450, 1068, 20), (267, 1295, 21), (241, 1170, 22), (380, 1260, 23), (453, 1295, 24), (547, 1150, 25), (372, 1387, 26)): num(x, y + Y, n)
gnd(48, 1374 + Y); T(73, 1378 + Y, "= buffer ground. Join every ⏚ in this box together,", 11.5, "#222", 600); T(73, 1394 + Y, "then ONE wire from there to the", 11.5, "#222", 600); pill(291, 1390 + Y, "GND BUS"); T(36, 1410 + Y, "TL071: 2 = −in, 3 = +in, 4 = V− (GND), 6 = out, 7 = V+ (9V). Pins 1, 5, 8: nothing.", 10.5, "#444")
board(); check_overlap()
T(1280, 1136, "Seen from above with the USB socket at the top, as in your photo.", 12, "#222", 600, "middle"); T(1280, 1154, "Two rows per side. If your board differs, go by the printed names.", 12, "#555", 500, "middle")
T(32, H - 24, "Pin order from WeAct's schematic (V1.0 / V1.1). Signal pins checked against the firmware source. Not yet built on hardware: do the meter tests.", 11.5, "#666")
page1 = f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}" width="{W}" height="{H}" font-family="Inter,Arial,sans-serif"><rect width="{W}" height="{H}" fill="#fff"/>' + "".join(svg + draw_wires() + late) + "</svg>"

# ---- checklist
STEPS = [("Power module (nothing plugged in)", [(1, "J1 plus (outer sleeve of the plug) → D1, end without the stripe"), (2, "D1 stripe end → 9V BUS"), (3, "J1 minus (centre pin) → GND BUS"), (4, "9V BUS → module +12V header pin"), (5, "GND BUS → module GND pin"), (6, "Module +5V pin → 5V BUS"), (7, "Module +3.3V pins: leave empty"), (8, "Module's own DC jack: leave empty, tape over it")]),
 ("F405 board power", [(9, "5V BUS → D2 → board 5V (stripe toward the board)"), (10, "Board GND (top left) → GND BUS"), (11, "Board GND (bottom left corner) → GND BUS"), (12, "Board 3V3 (top right corner) → 3V3 BUS")]),
 ("Input buffer", [(13, "Guitar jack tip → C1 → TL071 pin 3"), (14, "Guitar jack sleeve → buffer ground"), (15, "R1 1M: R3/C3 joint → pin 3"), (16, "R2 1M: pin 3 → buffer ground"), (17, "R3 10k: 9V BUS → R1"), (18, "C3 47µF: + to the R3/R1 joint, − to buffer ground"), (19, "9V BUS → pin 7"), (20, "C4 100nF: pin 7 → buffer ground, close to the chip"), (21, "Pin 4 → buffer ground"), (22, "Link pin 2 to pin 6"), (23, "C2 10µF: + to pin 6"), (24, "R4 100k: C2 − side → buffer ground"), (25, "C2 − side → PCM1808 LIN"), (26, "Buffer ground → GND BUS, one wire")]),
 ("PCM1808 ADC", [(27, "BCK → board B13"), (28, "OUT → board B14"), (29, "LRC → board B12"), (30, "SCK → board C6"), (31, "GND (top) → GND BUS"), (32, "FMY + MD1 + MD0 + GND linked → GND BUS"), (33, "3.3 → 3V3 BUS"), (34, "+5V → 5V BUS")]),
 ("PCM5100A DAC", [(35, "VCC → 5V BUS"), (36, "GND → GND BUS"), (37, "SD → board C7"), (38, "MC → GND BUS"), (39, "BCK → board B13"), (40, "DIN → board B15"), (41, "WS → board B12")]),
 ("OLED + encoder module", [(42, "VCC → 3V3 BUS (not 5V)"), (43, "GND → GND BUS"), (44, "SCL → board B6"), (45, "SDA → board B7"), (46, "TRA → board C0"), (47, "TRB → board C1"), (48, "PSH → board C2"), (49, "CON → board C5"), (50, "BAK → board B1")]),
 ("Switches and LED (optional)", [(51, "Footswitch → board C3"), (52, "Footswitch other side → GND BUS"), (53, "Tap switch → board C4"), (54, "Tap switch other side → GND BUS"), (55, "Board A8 → R5 1k → LED long leg"), (56, "LED short leg (flat side) → GND BUS")])]
used = sorted(int(v) for v in re.findall(r'font-size="11.5" font-weight="700" text-anchor="middle" fill="#111">(\d+)</text>', page1)); assert used == list(range(1, 57)) == [n for _, L in STEPS for n, _ in L], used
svg, c2 = [], []; T(32, 48, NAME + " — CHECKLIST", 30, "#111", 800); T(32, 74, "Tick each step as you solder it. Numbers match the circles on the wiring sheet.", 15, "#444")
cols = [(32, STEPS[:2] + STEPS[6:]), (580, STEPS[2:3] + STEPS[5:6]), (1128, STEPS[3:5])]
for cx, secs in cols:
    y = 130
    for t, L in secs:
        R(cx, y, 520, 46 + 31 * len(L), "#fff", "#bbb", 1.5, 7); T(cx + 14, y + 26, t, 15.5, "#111", 700); y += 50
        for n, s in L: raw(f'<rect x="{cx+14}" y="{y-3}" width="16" height="16" rx="3" fill="#fff" stroke="#444" stroke-width="1.6"/><circle cx="{cx+52}" cy="{y+5}" r="11.5" fill="#fff" stroke="#111" stroke-width="1.5"/>'); T(cx + 52, y + 9, str(n), 11.5, "#111", 700, "middle"); T(cx + 74, y + 10, s, 13.2); y += 31
        y += 18
def tests(x, y, t, L, fill, st, tc):
    R(x, y, 572, 48 + 31 * sum(1 + (isinstance(l, tuple)) * .6 for l in L), fill, st, 1.5, 7); T(x + 14, y + 27, t, 15.5, tc, 700); y += 54
    for l in L:
        a, b = l if isinstance(l, tuple) else (l, None); raw(f'<rect x="{x+14}" y="{y-8}" width="16" height="16" rx="3" fill="#fff" stroke="#444" stroke-width="1.6"/>'); T(x + 42, y + 5, a, 13.2, "#111", 600)
        if b: T(x + 42, y + 23, b, 12, "#555"); y += 18.6
        y += 31
    return y + 10
y = tests(1676, 130, "1. METER TESTS — nothing plugged in", ["GND BUS to 9V BUS: no steady beep", "GND BUS to 5V BUS: no steady beep", "GND BUS to 3V3 BUS: no steady beep", "9V to 5V, 9V to 3V3, 5V to 3V3: no beep", "J1 centre pin to GND BUS: beep", ("Each signal wire, pin to pin: beep", "and no beep to the pin beside it")], "#fff3f3", "#f0a0a0", "#c2183c")
y = tests(1676, y + 8, "2. POWER TEST — modules out of their sockets", [("9V in, board and modules not fitted", "or D2 and both +5V wires not connected yet"), "9V BUS: 8 to 9.5 V", "5V BUS: 4.8 to 5.2 V", ("Unplug, fit everything, plug in again", "Anything hot within 10 s: unplug at once"), "3V3 BUS: 3.2 to 3.4 V", ("TL071 pin 6: about half of pin 7", "A meter on pin 3 reads low; that is normal")], "#eef5fc", "#9dbfe0", "#1a4f8a")
y = tests(1676, y + 8, "3. SOUND TEST — amp volume low", [("Do steps 27–41 first, then try without OLED etc.", "The pedal starts with preset 1, " + FIRST), "Boot picture on the OLED for 2.5 s", "Guitar comes out of BOTH sides of the jack", "KEY on the board: next preset", ("Board LED flickering fast: CPU overload", "Note the % shown on the OLED")], "#f4f9ee", "#a9cf86", "#3d6b12")
H2 = 1010
page2 = f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H2}" width="{W}" height="{H2}" font-family="Inter,Arial,sans-serif"><rect width="{W}" height="{H}" fill="#fff"/>' + "".join(svg) + "</svg>"
for n, p in (("wiring", page1), ("checklist", page2)): open(f"{OUT}/{n}.svg", "w").write(p)
js = f"""const {{chromium}}=require('playwright');const fs=require('fs');(async()=>{{const b=await chromium.launch();const p=await b.newPage({{viewport:{{width:{W},height:{H}}},deviceScaleFactor:2}});const S=['wiring','checklist'].map(n=>fs.readFileSync('{OUT}/'+n+'.svg','utf8'));
for(const [i,n] of ['wiring','checklist'].entries()){{await p.setContent('<style>*{{margin:0}}svg{{display:block}}</style>'+S[i]);await p.locator('svg').screenshot({{path:'{OUT}/'+n+'.png'}});}}
await p.setContent('<style>@page{{size:{W}px {H}px;margin:0}}*{{margin:0}}svg{{display:block;page-break-after:always}}svg:last-child{{page-break-after:auto}}</style>'+S.join(''));await p.pdf({{path:'{OUT}/wiring-and-checklist.pdf',width:'{W}px',height:'{H}px',printBackground:true}});await b.close();}})()"""
subprocess.run(["node", "-e", js], check=True); print("wrote wiring.svg/png, checklist.svg/png, wiring-and-checklist.pdf")
