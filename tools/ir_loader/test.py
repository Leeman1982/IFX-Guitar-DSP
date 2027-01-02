#!/usr/bin/env python3
"""Runs ir-loader.html in Chromium and checks the UF2 it makes against numpy.   python3 test.py [screenshot.png]"""
import os, struct, subprocess, sys, tempfile, wave
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); fails = 0
def check(ok, what, info=""):
    global fails; fails += not ok; print(f"{'PASS' if ok else 'FAIL'}  {what:52} {info}")
t = tempfile.mkdtemp(); rng = np.random.default_rng(1)
def ir(fs, n):                            # starts smoothly and peaks below 1, so every sample rate and format can hold it
    k = np.arange(n) / fs; return 0.25 * (1 - np.exp(-k * 9000)) ** 4 * sum(a * np.exp(-k * d) * np.sin(2 * np.pi * f * k + p) for f, a, d, p in ((110, .5, 90, .3), (450, .6, 300, 1), (2300, .8, 900, .2), (4100, .3, 1500, 2)))
def wav(name, fs, bits, x, ch=1, tag=1):
    x = np.repeat(x[:, None], ch, 1); x[:, 1:] = 0; x = x.ravel()
    d = x.astype("<f4").tobytes() if tag == 3 else (x * 32767).astype("<i2").tobytes() if bits == 16 else b"".join(struct.pack("<i", int(v * 8388607))[:3] for v in x)
    open(f"{t}/{name}", "wb").write(b"RIFF" + struct.pack("<I", 44 + len(d)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, tag, ch, fs, fs * ch * bits // 8, ch * bits // 8, bits) + b"LIST" + struct.pack("<I", 4) + b"abcd" + b"data" + struct.pack("<I", len(d)) + d)
wav("Brit 4x12 (sm57).wav", 48000, 24, np.r_[np.zeros(300), ir(48000, 9000)]); wav("b.wav", 44100, 16, ir(44100, 1200), 2); wav("c.wav", 96000, 32, ir(96000, 4000), 1, 3)
open(t + "/bad.wav", "wb").write(b"nope" * 30); wav("silent.wav", 48000, 16, np.zeros(500))
js = f"""const {{chromium}}=require('playwright');(async()=>{{const b=await chromium.launch(),p=await b.newPage({{viewport:{{width:420,height:900}},deviceScaleFactor:2}});const err=[];p.on('pageerror',e=>err.push(''+e));
await p.goto('file://{HERE}/ir-loader.html');await p.setInputFiles('#file',['Brit 4x12 (sm57).wav','b.wav','c.wav','bad.wav','silent.wav'].map(f=>'{t}/'+f));await p.waitForFunction(()=>document.querySelectorAll('li').length==3&&document.getElementById('msg').textContent);
console.log(await p.textContent('#msg'));{f"await p.screenshot({{path:'{os.path.abspath(sys.argv[1])}',fullPage:true}});" if len(sys.argv) > 1 else ""}
const d=p.waitForEvent('download');await p.click('#save');await (await d).saveAs('{t}/o.uf2');console.log('errors',err.length);await b.close();}})()"""
out = subprocess.run(["node", "-e", js], capture_output=True, text=True); print(out.stderr[-500:], end="")
check("bad.wav: not a WAV" in out.stdout and "silent.wav: the file is silent" in out.stdout and "errors 0" in out.stdout, "bad files are refused with a reason")
u = open(t + "/o.uf2", "rb").read(); B = [u[i:i + 512] for i in range(0, len(u), 512)]; img = b""
for i, b in enumerate(B):
    h = struct.unpack("<8I", b[:32]); assert h == (0x0A324655, 0x9E5D5157, 0x2000, 0x080C0000 + 256 * i, 256, i, len(B), 0x57755A57) and b[508:] == struct.pack("<I", 0x0AB16F30), h; img += b[32:288]
magic, count = struct.unpack("<II", img[:8]); names = [img[8 + 16 * i:20 + 16 * i].split(b"\0")[0].decode() for i in range(4)]
check(magic == 0x31424143 and count == 3 and names == ["BRIT 4X12 S", "B", "C", ""], "header", str(names))
S = np.frombuffer(img, "<f4", 3 * 2080, 96).reshape(3, 16, 65, 2); ok = True
for i in range(3):
    h = 2166136261
    for w in np.frombuffer(img, "<u4", 2080, 96 + 8320 * i): h = (h ^ int(w)) * 16777619 & 0xFFFFFFFF
    ok &= h == struct.unpack("<I", img[20 + 16 * i:24 + 16 * i])[0]
check(ok, "checksums")
y = [np.fft.irfft(s[..., 0] + 1j * s[..., 1], 128)[:, :64].ravel() for s in S]; tail = max(np.abs(np.fft.irfft(s[..., 0] + 1j * s[..., 1], 128)[:, 64:]).max() for s in S); check(tail < 1e-6, "partitions are 64 samples plus 64 zeros", f"{tail:.1e}")
f = np.geomspace(100, 5000, 200); H = lambda x, fs: 20 * np.log10(np.abs(np.exp(-2j * np.pi * np.outer(f, np.arange(len(x))) / fs) @ x))
fade = np.ones(1024); fade[:-129:-1] = 0.5 - 0.5 * np.cos(np.pi * np.arange(128) / 128)     # as the page ends a long response
want = H(ir(48000, 1024) * fade, 48000)
for n, x in zip("48k 44.1k 96k".split(), y): d = H(x, 48000) - want; d -= d.mean(); check(np.abs(d).max() < 0.7, f"response kept, {n} file", f"{np.abs(d).max():.2f} dB, 100 Hz - 5 kHz")
g = [10 * np.log10(np.mean(10 ** (H(x, 48000) / 10))) for x in y]; check(max(abs(v - 0.7) for v in g) < 0.3, "level matches the built-in cabinets", " ".join(f"{v:+.2f}" for v in g) + " dB")
print(fails, "failure(s)"); sys.exit(fails > 0)
