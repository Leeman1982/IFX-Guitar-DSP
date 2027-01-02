"""The twelve amplifiers: component values from schematics.
[SCH] read from the schematic, [PUB] published analysis, [EST] estimate or from memory.  Where a whole amp
carries one tag it stands in its header; single values that differ are marked."""
import numpy as np
M, k, u, n, p = 1e6, 1e3, 1e-6, 1e-9, 1e-12
aud = lambda g: (30.0 ** g - 1) / 29.0                         # logarithmic pot [EST]
def pot(a, w, b, R, g): return [("R", a, w, (1 - g) * R + 1), ("R", w, b, g * R + 1)]
def tmb(ct, rs, cb, cm, T, B, Md, load, mid_rheo=True):
    """Fender/Marshall stack between node s and 0.  Pots t, b, m are electrical positions"""
    return lambda t, b, m: [("C", "s", "a", ct), ("R", "s", "j", rs), ("C", "j", "l", cb), ("C", "j", "q", cm)] + pot("a", "out", "l", T, t) + \
        [("R", "l", "q", b * B + 1), ("R", "q", "0", m * Md + 1), ("R", "out", "0", load)]
def twin(t, b, m):                                             # .047 to the middle pot, used as a rheostat
    return [("C", "s", "a", 250*p), ("R", "s", "j", 100*k), ("C", "j", "l", .1*u), ("C", "j", "q", .047*u)] + pot("a", "out", "l", 250*k, t) + \
        [("R", "l", "q", b * 250*k + 1), ("R", "q", "0", m * 10*k + 1), ("R", "out", "0", 1*M)]
def topboost(t, b, m):                                         # bass: wiper to the second .022 and 10k, bottom grounded; no middle
    return [("C", "s", "a", 50*p), ("R", "s", "j", 100*k), ("C", "j", "l", .022*u), ("C", "j", "w", .022*u)] + pot("a", "out", "l", 1*M, t) + \
        [("R", "l", "w", (1 - b) * 1*M + 1), ("R", "w", "0", b * 1*M + 1), ("R", "w", "0", 10*k), ("R", "out", "0", 1*M)]
def deluxe(t, b, m):
    """5E3 tone control (500 p and .005 on a 1 M pot) [PUB]; the bass control is an addition [EST]; no middle"""
    return [("C", "s", "x", 1*n), ("R", "s", "x", 30*k + (1 - b) ** 2 * 1.5*M), ("C", "s", "a", 500*p), ("R", "x", "out", 100*k)] + pot("a", "out", "q", 1*M, t) + \
        [("C", "q", "0", 5*n), ("R", "out", "0", 1*M)]
def coupling(C, mid, leak=None):
    """plate (in, behind Zout) > C > `mid` network > g"""
    return lambda g, z: [("R", "in", "P", z), ("C", "P", "1", C)] + mid(g)
def volume(R, Cb=None, stop=68*k, pre=None, load=None):
    """pre (series R, C across it) > pot with bright capacitor > grid stopper"""
    def f(g):
        g = aud(g); top = "t" if pre else "1"; e = [] if not pre else [("R", "1", "t", pre[0]), ("C", "1", "t", pre[1])]
        e += pot(top, "w", "0", R, g) + ([("C", top, "w", Cb)] if Cb else []) + [("R", "w", "g", stop)]; return e + ([("R", "w", "0", load)] if load else [])
    return f
def divider(Rs, Rg, Cs=None, stop=10*k, Cg=None):
    return lambda g: [("R", "1", "w", Rs), ("R", "w", "0", Rg), ("R", "w", "g", stop)] + ([("C", "1", "w", Cs)] if Cs else []) + ([("C", "w", "0", Cg)] if Cg else [])
# ck: cathode capacitor (None: none), bias shift from C, Rs, leak; cv: cathode follower resistor; cp: plate to cathode capacitor
def S(B, Ra, Rk, ck, net=None, t="12AX7", Rs=68*k, cf=None, C=None, leak=1*M, cp=0, gain=False, extra=None):
    return dict(B=B, Ra=Ra, Rk=Rk, ck=ck, net=net, t=t, Rs=Rs, cf=cf, C=C, leak=leak, cp=cp, gain=gain, extra=extra)
def ltp(t="12AX7", B=330, r1=82*k, r2=100*k, rk=470, tail=10*k): return ("ltp", t, B, r1, r2, rk, tail)
# ts: (network, place: stage index whose input it feeds, or "pa"), tapers a = log, l = linear for treble, bass, middle
# pa: tube, count, B+, Raa, mA, inverter, loop gain; pres: (kind, tau or data); reso: speaker; sag; master: whether the amp has one
AMPS = [
 dict(name="TWEED BASS", tag="5F6-A [SCH]; OT 2k [EST]",
   st=[S(325, 100*k, 820, 250*u, t="12AY7"),
       S(325, 100*k, 820, None, coupling(.02*u, volume(1*M, 100*p, stop=270*k, load=540*k)), cf=100*k, C=.02*u, Rs=220*k, gain=True)],
   ts=(tmb(250*p, 56*k, .02*u, .02*u, 250*k, 1*M, 25*k, 1*M), "pa"), tap="lal", pa=("6L6", 4, 430, 2000, 35, ltp(), 2.0), pres=("nfb", .1*u * 4.2*k), sag=.13),
 dict(name="BLACK TWIN", tag="AB763 [SCH], bright switch on; presence added, centre = stock [EST]",
   st=[S(410, 100*k, 1.5*k, 25*u),
       S(410, 100*k, 820, 25*u, coupling(1.0, volume(1*M, 120*p, stop=1*k)), C=None, Rs=250*k, gain=True),
       S(410, 100*k, 820, 25*u, coupling(.02*u, divider(3.3*M, 220*k, 10*p)), C=.02*u, Rs=200*k)],
   ts=(twin, 1), tap="aal", pa=("6L6", 4, 460, 2000, 40, ltp("12AT7", 420, tail=22*k), 2.2), pres=("tilt", (.1*u * 1*k, .8)), sag=.05),
 dict(name="AC30 TB", tag="Top Boost [SCH]; cut pot 250k/4.7n [EST]",
   st=[S(290, 220*k, 1.5*k, 25*u),
       S(290, 100*k, 1.5*k, 25*u, coupling(500*p, volume(500*k, 100*p)), cf=56*k, C=500*p, Rs=150*k, leak=500*k, gain=True)],
   ts=(topboost, "pa"), tap="lll", pa=("EL84", 4, 310, 4000, 42, ltp(B=300, r1=100*k, r2=100*k, rk=1200, tail=47*k), 0.0), pres=("cut", (4.7*n, 130*k, 250*k)), sag=.12),
 dict(name="PLEXI 1959", tag="JMP 1959 [SCH]; loop gain [EST]",
   st=[S(330, 100*k, 2.7*k, .68*u, cp=100*p),
       S(330, 100*k, 820, None, coupling(.022*u, lambda g: volume(1*M, 220*p, stop=1*k)(g)[:3] + [("R", "w", "g", 470*k), ("C", "w", "g", 470*p), ("R", "g", "0", 470*k)]), cf=100*k, C=.022*u, Rs=230*k, gain=True)],
   ts=(tmb(470*p, 33*k, .022*u, .022*u, 220*k, 1*M, 22*k, 1*M), "pa"), tap="lal", pa=("EL34", 4, 470, 1700, 38, ltp(), 1.3), pres=("nfb", .1*u * 4.5*k), sag=.07),
 dict(name="JCM800", tag="2203 [SCH]; loop gain [EST]",
   st=[S(335, 100*k, 2.7*k, .68*u),
       S(335, 100*k, 10*k, None, coupling(.022*u, volume(1*M, 1*n, pre=(470*k, 470*p), stop=1*k)), C=.022*u, Rs=250*k, gain=True),
       S(350, 100*k, 820, None, coupling(.022*u, divider(470*k, 470*k, 470*p)), cf=100*k, C=.022*u, Rs=250*k)],
   ts=(tmb(470*p, 33*k, .022*u, .022*u, 250*k, 1*M, 25*k, 1*M), "pa"), tap="lal", pa=("EL34", 4, 460, 1700, 38, ltp(), 1.3), pres=("nfb", .1*u * 4.5*k), sag=.07),
 dict(name="SLO-100", tag="overdrive channel [SCH]",
   st=[S(363, 220*k, 1.8*k, 1*u),
       S(350, 100*k, 1.8*k, 1*u, coupling(.02*u, volume(500*k, 1*n, pre=(470*k, 2*n), stop=470*k)), C=.02*u, Rs=600*k, gain=True),
       S(378, 100*k, 39*k, None, coupling(.02*u, divider(470*k, 1*M)), C=.02*u, Rs=330*k, cp=1*n),
       S(378, 220*k, 1.8*k, 1*u, coupling(.02*u, divider(1*k, 330*k, stop=220*k)), cf=104*k, C=.02*u, Rs=250*k, leak=330*k)],
   ts=(tmb(470*p, 47*k, .02*u, .02*u, 250*k, 1*M, 25*k, 1*M), "pa"), tap="lal", pa=("6L6", 4, 495, 1900, 40, ltp(), 1.5), pres=("nfb", .1*u * 4.7*k), sag=.05),
 dict(name="RECTIFIER", tag="topology [PUB], values from memory [EST]",
   st=[S(360, 220*k, 1.8*k, 1*u),
       S(360, 100*k, 1.8*k, 1*u, coupling(.02*u, volume(250*k, 1*n, pre=(680*k, 1*n), stop=470*k)), C=.02*u, Rs=600*k, gain=True),
       S(380, 100*k, 39*k, None, coupling(.02*u, divider(470*k, 1*M)), C=.02*u, Rs=330*k, cp=1*n),
       S(380, 220*k, 1.8*k, 1*u, coupling(.02*u, divider(1*k, 330*k, stop=220*k, Cg=120*p)), cf=100*k, C=.02*u, Rs=250*k, leak=330*k)],
   ts=(tmb(500*p, 47*k, .02*u, .02*u, 250*k, 250*k, 25*k, 1*M), "pa"), tap="lal", pa=("6L6", 4, 440, 1900, 35, ltp(), 0.0), pres=("cut", (4.7*n, 60*k, 100*k)), sag=.16),
 dict(name="5150", tag="lead channel [SCH]; V2B, V5B, V5A as one curve",
   st=[S(350, 220*k, 1.82*k, 1*u),
       S(350, 100*k, 1.82*k, 1*u, coupling(.022*u, volume(500*k, 1*n, pre=(470*k, 2.2*n), stop=470*k)), C=.022*u, Rs=600*k, gain=True),
       S(360, 100*k, 39*k, None, coupling(.022*u, divider(470*k, 1*M)), C=.022*u, Rs=330*k),
       S(360, 220*k, 1.82*k, 1*u, coupling(.022*u, divider(1*k, 330*k, stop=220*k, Cg=1*n * .15)), C=.022*u, Rs=250*k, leak=330*k, extra="5150")],
   ts=(tmb(570*p, 47*k, .022*u, .022*u, 250*k, 1*M, 50*k, 1*M), "pa"), tap="lal", pa=("6L6", 4, 480, 1900, 25, ltp(), 1.2), pres=("nfb", .13*u * 3*k), sag=.05),
 dict(name="MARK IIC+", tag="lead channel, values from memory [EST]",
   st=[S(400, 150*k, 1.5*k, 22*u),
       S(400, 100*k, 1.5*k, 22*u, coupling(1.0, volume(1*M, 180*p, stop=1*k)), C=None, Rs=250*k, gain=True),
       S(390, 82*k, 1.5*k, 22*u, coupling(.022*u, divider(680*k, 330*k, 20*p, stop=68*k)), C=.022*u, Rs=300*k),
       S(390, 270*k, 3.3*k, .22*u, coupling(.022*u, divider(270*k, 68*k, 250*p, stop=47*k)), C=.022*u, Rs=100*k, leak=330*k)],
   ts=(tmb(250*p, 100*k, .1*u, .047*u, 250*k, 250*k, 10*k, 1*M), 1), tap="aal", pa=("6L6", 4, 450, 2100, 35, ltp("12AT7", 400), 1.8), pres=("nfb", .1*u * 2.2*k), sag=.05),
 dict(name="TWEED DLX", tag="5E3 [PUB], bass control added [EST]",
   st=[S(250, 100*k, 820, 25*u, t="12AY7"),
       S(250, 100*k, 1.5*k, 25*u, coupling(1.0, volume(1*M, None)), C=None, Rs=250*k, gain=True)],
   ts=(deluxe, 1), tap="lll", pa=("6V6", 2, 340, 8000, 38, ("cath", 75.0), 0.0), pres=("cut", (1*n, 60*k, 300*k)), sag=.2, pacouple=.1*u),
 dict(name="JTM45", tag="from memory, close to 5F6-A [EST]",
   st=[S(320, 100*k, 820, 250*u),
       S(320, 100*k, 820, None, coupling(.022*u, volume(1*M, 100*p, stop=270*k, load=540*k)), cf=100*k, C=.022*u, Rs=220*k, gain=True)],
   ts=(tmb(270*p, 56*k, .022*u, .022*u, 250*k, 1*M, 25*k, 1*M), "pa"), tap="lal", pa=("6L6", 2, 430, 6600, 40, ltp(B=320), 2.5), pres=("nfb", .1*u * 4.2*k), sag=.15),
 dict(name="HIWATT", tag="DR103: tone stack [PUB], stages [EST]",
   st=[S(330, 220*k, 2.2*k, 22*u),
       S(330, 220*k, 2.2*k, .47*u, coupling(.022*u, volume(500*k, 220*p, stop=150*k, load=330*k)), C=.022*u, Rs=200*k, gain=True)],
   ts=(tmb(220*p, 100*k, .047*u, .047*u, 250*k, 1*M, 100*k, 250*k), "pa"), tap="lal", pa=("EL34", 4, 480, 1900, 45, ltp(B=490, r1=82*k, r2=91*k, rk=470, tail=22*k), 2.5), pres=("nfb", .1*u * 2.2*k), sag=.03)]
