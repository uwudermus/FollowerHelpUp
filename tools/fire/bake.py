"""Hornea las texturas de los aros: python3 bake.py oro.raw rojo.raw carpeta  (numpy, opencv, etcpak)"""
import sys, struct, numpy as np, cv2, etcpak
FW, FH, COLS, ROWS, N = 256, 288, 8, 8, 64
def ramp(t, stops):
    k = np.array([s[0] for s in stops]); c = np.array([s[1] for s in stops], np.float32)
    return np.stack([np.interp(t, k, c[:, i]) for i in range(3)], -1).astype(np.float32)
GOLD = [(0, (0, 0, 0)), (.12, (.10, .022, 0)), (.3, (.62, .17, .012)), (.52, (1.25, .56, .07)), (.76, (1.7, 1.12, .34)), (1, (2.1, 1.8, 1.05))]
RED = [(0, (0, 0, 0)), (.12, (.07, .002, 0)), (.32, (.42, .012, .006)), (.56, (1.05, .06, .02)), (.8, (1.55, .30, .06)), (1, (2.0, .85, .26))]
def tone(c): return 1 - np.exp(-1.25 * c)
def bloom(c, k):
    s = cv2.resize(c, None, fx=.25, fy=.25, interpolation=cv2.INTER_AREA)
    g = sum(w * cv2.GaussianBlur(s, (0, 0), r) for r, w in ((2, .5), (6, .32), (14, .18)))
    return c + k * cv2.resize(g, (c.shape[1], c.shape[0]), interpolation=cv2.INTER_LINEAR)
def edges(h, w):
    y, x = np.mgrid[0:h, 0:w].astype(np.float32); x = (x + .5) / w; y = (y + .5) / h
    s = lambda v: np.clip(v, 0, 1) ** 2 * (3 - 2 * np.clip(v, 0, 1))
    return s(x / .12) * s((1 - x) / .12) * s(y / .16) * s((1 - y) / .06)
def book(raw, stops, dark, glow):
    a = np.fromfile(raw, np.uint8).reshape(-1, 576, 512, 2); extra = len(a) - N; out = np.zeros((FH * ROWS, FW * COLS, 4), np.float32); e = edges(FH, FW)[..., None]
    pre = lambda i: shade(a[i].astype(np.float32) / 255, stops, dark, glow)
    for i in range(N):
        f = pre(i + extra)
        if i >= N - extra: # los últimos se funden con lo que había antes del primero: bucle sin salto
            t = (i - (N - extra) + 1) / (extra + 1); f = f * (1 - t) + pre(i - (N - extra)) * t
        y, x = i // COLS * FH, i % COLS * FW; out[y:y + FH, x:x + FW] = f * e
    return out
def shade(f, stops, dark, glow):
    T = cv2.GaussianBlur(f[..., 0], (0, 0), .7); S = f[..., 1]
    c = ramp(np.clip(T * 1.12, 0, 1) , stops); c = tone(bloom(c, glow)); c = cv2.resize(c, (FW, FH), interpolation=cv2.INTER_AREA)
    smoke = cv2.resize(cv2.GaussianBlur(S, (0, 0), 3), (FW, FH), interpolation=cv2.INTER_AREA) * dark
    al = np.clip(c.max(-1), 0, 1); al = al + (1 - al) * np.clip(smoke, 0, .8)
    return np.dstack([c, al]) # premultiplicado
def straight(p):
    a = np.clip(p[..., 3:], 0, 1); c = np.where(a > 1 / 512, p[..., :3] / np.maximum(a, 1e-4), 0)
    return np.dstack([np.clip(c, 0, 1), a])
def dds(path, pre, mips):
    h, w = pre.shape[:2]; data = []; m = pre
    for _ in range(mips):
        img = (straight(m) * 255 + .5).astype(np.uint8); H, W = img.shape[:2]
        img = cv2.copyMakeBorder(img, 0, -H % 4, 0, -W % 4, cv2.BORDER_REPLICATE)
        data.append(etcpak.compress_bc7(np.ascontiguousarray(img).tobytes(), img.shape[1], img.shape[0], None)); m = cv2.resize(m, (W // 2, H // 2), interpolation=cv2.INTER_AREA)
    head = struct.pack('<7I44x', 124, 0xA1007, h, w, len(data[0]), 0, mips) + struct.pack('<2I4s5I', 32, 4, b'DX10', 0, 0, 0, 0, 0) + struct.pack('<5I', 0x401008, 0, 0, 0, 0)
    open(path, 'wb').write(b'DDS ' + head + struct.pack('<5I', 98, 3, 0, 1, 0) + b''.join(data))
# --- el aro: metal biselado con canal grabado, y la brasa que corre por él ---
C = 512; R = C / 2 / 1.5 # el aro ocupa 1/1.5 de su celda
def grid(ss=2):
    y, x = np.mgrid[0:C * ss, 0:C * ss].astype(np.float32); x = (x + .5) / ss - C / 2; y = (y + .5) / ss - C / 2
    return x, y, np.hypot(x, y), np.arctan2(y, x)
def down(p): return cv2.resize(p, (C, C), interpolation=cv2.INTER_AREA)
def sm(a, b, v): t = np.clip((v - a) / (b - a), 0, 1); return t * t * (3 - 2 * t)
HALF = 21. # medio ancho del metal
def metal(base, spec, rough):
    x, y, r, a = grid(); d = (r - R) / HALF; rng = np.random.default_rng(4)
    h = np.sqrt(np.clip(1 - np.abs(d) ** 2.6, 0, 1)) * 15
    h -= 9 * (1 - sm(.30, .46, np.abs(d)))                                   # canal central
    k = a / (2 * np.pi) * 24; f = np.abs(k - np.round(k))                    # muescas talladas en el borde
    h -= 3.2 * (1 - sm(.05, .13, f)) * sm(.5, .6, np.abs(d)) * (1 - sm(.86, .96, np.abs(d)))
    wear = cv2.GaussianBlur(rng.standard_normal(r.shape).astype(np.float32), (0, 0), 5); wear /= wear.std(); h += wear * .35
    h = cv2.GaussianBlur(h, (0, 0), 1.6); gx = cv2.Sobel(h, cv2.CV_32F, 1, 0) / 8 * 2; gy = cv2.Sobel(h, cv2.CV_32F, 0, 1) / 8 * 2
    n = np.dstack([-gx, -gy, np.ones_like(gx)]); n /= np.linalg.norm(n, axis=-1, keepdims=True)
    rz = 2 * n[..., 2] * n[..., 2] - 1; ry = 2 * n[..., 2] * n[..., 1]; rx = 2 * n[..., 2] * n[..., 0]
    env = .20 + 1.35 * sm(.15, .75, -ry) + .55 * np.exp(-((ry - .25) / .10) ** 2) + .35 * sm(.5, .95, rx) # cielo, horizonte, relleno
    hi = np.clip(n @ (np.array([-.42, -.62, .66]) / 1.0), 0, 1) ** rough
    ao = .42 + .58 * sm(.28, .5, np.abs(d)); c = np.array(base, np.float32) * (env * ao * (1 + .10 * wear))[..., None] + np.array(spec, np.float32) * (hi * ao)[..., None]
    al = 1 - sm(.93, 1.0, np.abs(d)); shadow = np.exp(-np.clip(np.abs(d) - .8, 0, 9) ** 2 / .09) * .72
    p = np.dstack([tone(c * 1.15) * al[..., None], al + (1 - al) * shadow]); return down(p.astype(np.float32))
def molten(core, mid, halo):
    x, y, r, a = grid(); d = np.abs(r - R) / HALF; rng = np.random.default_rng(8)
    s = 0
    for g in (4, 10, 24): t = cv2.GaussianBlur(rng.standard_normal(r.shape).astype(np.float32), (0, 0), g); s = s + t / t.std()
    s = np.clip(.95 + .13 * s, .6, 1.4)
    c = np.array(core, np.float32) * (np.exp(-(d / .20) ** 2) * s)[..., None] + np.array(mid, np.float32) * (np.exp(-(d / .40) ** 2) * s)[..., None] + np.array(halo, np.float32) * (.42 * np.exp(-(d / 1.0) ** 1.3))[..., None]
    c = tone(c * 1.3) * (1 - sm(2.0, 3.0, d))[..., None]; return down(np.dstack([c, c.max(-1)]).astype(np.float32))
def glow():
    x, y, r, _ = grid(1); g = np.exp(-(r / 62) ** 2) * .75 + .5 * np.exp(-r / 42) ; g = np.clip(g, 0, 1) * (1 - sm(150, 250, r)); return np.dstack([g] * 4).astype(np.float32)
def flare():
    x, y, r, _ = grid(1); s = lambda a, b: np.exp(-np.abs(a) / 3.2) * np.exp(-np.abs(b) / 46)
    g = s(x, y) + s(y, x) + .35 * (s((x + y) * .707 * 1.5, (x - y) * .707 * 2) + s((x - y) * .707 * 1.5, (x + y) * .707 * 2)) + np.exp(-(r / 15) ** 2) + .25 * np.exp(-r / 36)
    g = np.clip(g, 0, 1) * (1 - sm(170, 250, r)); return np.dstack([g] * 4).astype(np.float32)
if __name__ == '__main__':
    gold, red, to = sys.argv[1:4]
    dds(f'{to}/FireGold.dds', book(gold, GOLD, .10, .55), 4); dds(f'{to}/FireRed.dds', book(red, RED, .85, .5), 4)
    ring = np.vstack([np.hstack([metal((1.0, .62, .20), (1.5, 1.2, .75), 34), metal((.27, .22, .225), (.75, .55, .5), 26)]),
                      np.hstack([molten((2.6, 2.3, 1.5), (1.5, .85, .2), (.9, .42, .06)), molten((2.4, 1.15, .5), (1.5, .16, .05), (.8, .03, .015))]), np.hstack([glow(), flare()])])
    dds(f'{to}/Ring.dds', ring, 6)
