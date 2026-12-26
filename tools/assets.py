#!/usr/bin/env python3
"""Build wallpaper textures (the hands come from hands.py): assets.py PHOTO.png TOWER4X.png ROOF4X.png OUTDIR
All output maps share the photo's framing at 2x (4096x2304)."""
import os, sys
import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage as nd

photo_p, tower_p, roof_p, out = sys.argv[1:5]; os.makedirs(out, exist_ok=True)
rgb = lambda p: np.asarray(Image.open(p).convert('RGB'), np.float32)
photo, tower, roof = rgb(photo_p), rgb(tower_p), rgb(roof_p)
TX, TY, RX, RY = 790, 20, 50, 920                 # crop origins in photo px
H = np.load(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'dial_h.npy'))
H = np.array([[1, 0, (857-TX)*4], [0, 1, (610-TY)*4], [0, 0, 1.]]) @ H   # dial plane -> tower4 px
ap = lambda M, x, y: [(M[i, 0]*x + M[i, 1]*y + M[i, 2]) / (M[2, 0]*x + M[2, 1]*y + M[2, 2]) for i in (0, 1)]
samp = lambda im, x, y: np.stack([nd.map_coordinates(im[..., c], [y, x], order=1, mode='nearest') for c in range(3)], -1)

# ---------- 1. erase the hands, using the dial's own 12-fold symmetry ----------
N = 1650; R = 1.65; k = N / 1000                   # rectified canvas; coordinates below are on a 1000px one
g = (np.arange(N) + .5) / N * 2*R - R
X, Y = np.meshgrid(g, g); rect = samp(tower, *ap(H, X, Y))
def mask(draw):
    m = Image.new('L', (N, N)); draw(ImageDraw.Draw(m)); return np.asarray(m) > 0
line = lambda d, pts, w: ([d.line([(x*k, y*k) for x, y in pts], fill=255, width=int(w*k))],
                          [d.ellipse([(x-w/2)*k, (y-w/2)*k, (x+w/2)*k, (y+w/2)*k], fill=255) for x, y in pts])
def m_top(d):
    line(d, [(500, 480), (485, 310)], 50); line(d, [(450, 372), (535, 368)], 40)
    line(d, [(512, 470), (552, 283)], 44); line(d, [(552, 278)], 140); line(d, [(560, 235), (580, 185), (606, 105)], 58)
    line(d, [(474, 208), (486, 310)], 30); line(d, [(596, 312)], 84); line(d, [(556, 345), (535, 420)], 64)
def m_bot(d):
    line(d, [(500, 455), (503, 560), (516, 690), (526, 820)], 48); line(d, [(516, 725)], 92)
    line(d, [(455, 610)], 125); line(d, [(478, 560), (425, 742)], 36); line(d, [(527, 822)], 66)
def m_six(d): d.polygon([(x*k, y*k) for x, y in [(478, 800), (572, 800), (572, 958), (478, 958)]], fill=255)
rr, clean = np.hypot(X, Y), rect.copy()
masks = [mask(m_top), mask(m_bot), mask(m_six) & (rr > 1.075) & (rr < 1.515)]
allm = nd.binary_dilation(np.any(masks, 0), iterations=3)
def fill(m, deg):
    a = np.radians(-deg); x, y = X*np.cos(a) - Y*np.sin(a), X*np.sin(a) + Y*np.cos(a)
    src = samp(rect, (x+R)/(2*R)*N-.5, (y+R)/(2*R)*N-.5)
    d = np.where(allm[..., None], 0, clean - src); w = (~allm).astype(np.float32)
    # smooth offset so tone matches the surroundings
    corr = np.stack([nd.gaussian_filter(d[..., c], 30) for c in range(3)], -1) / (nd.gaussian_filter(w, 30)[..., None] + 1e-3)
    s = nd.gaussian_filter(m.astype(np.float32), 1.5)[..., None]
    clean[:] = clean*(1-s) + (src + np.clip(corr, -14, 14))*s
fill(masks[0], 90); fill(masks[1], 90); fill(masks[2], 28)
hub = (rr < .17)[..., None] * np.clip((clean[..., :1]/(clean[..., 2:]+4) - 1.04)/.12, 0, 1) * np.clip((clean.mean(-1, keepdims=True)-60)/30, 0, 1)
hub = nd.gaussian_filter(nd.grey_dilation(hub[..., 0], 13), 2.5)[..., None]                        # old gilt on the hub star -> steel
clean[:] = clean*(1-hub) + np.array([118, 122, 131.])*hub
Image.fromarray(clean.clip(0, 255).astype(np.uint8)).save(os.path.join(out, '_dial_clean.png'))
yy, xx = np.mgrid[2300:3300, 200:1400].astype(np.float32)
u, v = ap(np.linalg.inv(H), xx, yy)
m = nd.map_coordinates(nd.gaussian_filter(allm.astype(np.float32), 2), [(v+R)/(2*R)*N-.5, (u+R)/(2*R)*N-.5], order=1)[..., None]
m = np.clip(m*1.6, 0, 1); patch = samp(clean, (u+R)/(2*R)*N-.5, (v+R)/(2*R)*N-.5)
tower[2300:3300, 200:1400] = tower[2300:3300, 200:1400]*(1-m) + patch*m

# ---------- 2. matte against the sky ----------
half = lambda im: im[:im.shape[0]//2*2, :im.shape[1]//2*2].reshape(im.shape[0]//2, 2, im.shape[1]//2, 2, -1).mean((1, 3))
def matte(im, seed):
    r, gr, b = im[..., 0], im[..., 1], im[..., 2]
    sky = (b - gr > 38) & (b - r > 55) & (b > 125)
    sky = nd.binary_erosion(sky, iterations=5).astype(np.float32); w = nd.gaussian_filter(sky, 22) + 1e-5
    bg = np.stack([nd.gaussian_filter(im[..., c]*sky, 22) for c in range(3)], -1) / w[..., None]
    dist = np.sqrt(((im - bg)**2).sum(-1)); a = np.clip((dist - 16) / 45, 0, 1)
    a[w < 2e-3] = 1
    lab, _ = nd.label(a > .25); keep = np.unique(lab[seed]); keep = keep[keep > 0]
    near = nd.binary_dilation(np.isin(lab, keep), iterations=3)
    a *= near; core = nd.binary_fill_holes(a > .9); a[nd.binary_erosion(core, iterations=2)] = 1
    # defringe: bleed solid interior colour outward
    solid = nd.binary_erosion(a > .97, iterations=2)
    thin = (a > .5) & ~nd.binary_dilation(solid, iterations=6); solid |= thin
    idx = nd.distance_transform_edt(~solid, return_distances=False, return_indices=True)
    return np.where((a > .97)[..., None], im, im[idx[0], idx[1]]), a
F = np.zeros((2304, 4096, 3), np.float32); A = np.zeros((2304, 4096), np.float32)
def put(im, x0, y0, seed):
    f, a = matte(im, seed); f, a = half(f), half(a[..., None])[..., 0]
    h, w = a.shape; s = np.s_[y0*2:y0*2+h, x0*2:x0*2+w]; F[s], A[s] = f, a
s = np.zeros(tower.shape[:2], bool); s[300:, 720:760] = True; s[90:300, 600:860] = True   # tower axis + weathervane
put(tower, TX, TY, s)
s = np.zeros(roof.shape[:2], bool); s[400:, 1500:1800] = True; s[80:300, 1750:1850] = True
put(roof, RX, RY, s)

fy, fx = np.mgrid[0:2304, 0:4096]/2.                      # remove sky spill (the dial really is navy)
spill = ~((abs(fx-987) < 122) & (abs(fy-714) < 92))
F[..., 2] = np.where(spill, np.minimum(F[..., 2], np.maximum(F[..., 0], F[..., 1])*1.0), F[..., 2])
cable = spill & (F[..., 1] > F[..., 0]*1.25) & ((fx > 1132) & (fy > 735) & (fy < 862) | (fx < 760))
F[cable] = F[cable].min(-1, keepdims=True)

# ---------- 3. material/normal map ----------
yy, xx = np.mgrid[0:2304, 0:4096].astype(np.float32); px, py = xx/2, yy/2
n = np.zeros((2304, 4096, 3), np.float32); n[...] = (0, 0, 1)
lum = F @ np.array([.3, .59, .11], np.float32); teal = (F[..., 1] - F[..., 0] > 12) & (py < 735)
ridge = 972 + (py - 95) * 13/435
s = np.clip((px - ridge) / 5, -1, 1); w = nd.gaussian_filter(teal.astype(np.float32), 2)[..., None]
spire = np.stack([.62*s, np.full_like(s, .22), np.full_like(s, .75)], -1); n = n*(1-w) + spire*w
n[(px > 1141 + (py-740)*.035) & (py > 735) & (px < 1200)] = (.95, 0, .3)          # right-hand return of the tower
rf = (px < 760) & (py > 900); n[rf] = (-.05, .6, .78)
hp = lum - nd.gaussian_filter(lum, 6); hp = nd.gaussian_filter(hp, .7)
n[..., 0] += np.clip(-nd.sobel(hp, 1) * .0035, -.45, .45); n[..., 1] += np.clip(nd.sobel(hp, 0) * .0035, -.45, .45)
n /= np.linalg.norm(n, axis=-1, keepdims=True)
gold = np.clip((F[..., 0] / (F[..., 2] + 8) - 1.22) / .25, 0, 1) * np.clip((lum - 95) / 50, 0, 1) * ((px > 800) & (px < 1200) & (py < 830))
# stone grain: the network leaves flat faces slightly too smooth
rng = np.random.default_rng(1732); gr = nd.gaussian_filter(rng.standard_normal(lum.shape), .8)*1.7 + nd.gaussian_filter(rng.standard_normal(lum.shape), 2.5)*2.5
F *= (1 + .035*gr*(1-gold)*(lum > 25))[..., None]
# premultiplied alpha keeps mip-mapped edges clean
lin = np.clip(F/255, 0, 1)**2.2 * A[..., None]
Image.fromarray((np.dstack([lin**(1/2.2), A])*255+.5).clip(0, 255).astype(np.uint8)).save(f'{out}/tower.png')
Image.fromarray((np.dstack([n[..., :2]*.5+.5, gold])*255+.5).clip(0, 255).astype(np.uint8)).save(f'{out}/material.png')

# ---------- 4. cloud opacity from the real sky ----------
ratio = photo[..., 0] / (photo[..., 2] + 1)
hole = nd.binary_dilation(A[::2, ::2] > .01, iterations=7)
base = np.nanpercentile(np.where(hole, np.nan, ratio), 6, axis=1)
base = nd.gaussian_filter1d(np.minimum(base, .52), 60)[:, None]
c = np.clip((ratio - base - .015) / (.95 - base), 0, 1)
w = (~hole).astype(np.float32); acc, tot = np.zeros_like(c), np.zeros_like(c) + 1e-9
for sg, wt in ((6, 1), (25, 1e-2), (90, 1e-4)):
    acc += wt*nd.gaussian_filter(c*w, sg); tot += wt*nd.gaussian_filter(w, sg)
c = np.where(hole, acc/tot, c); soft = nd.gaussian_filter(hole.astype(np.float32), 3); c = c*(1-soft) + (acc/tot)*soft
Image.fromarray((nd.gaussian_filter(c, .6)*255).clip(0, 255).astype(np.uint8)).save(f'{out}/clouds.png')

# dial plane -> photo px for the renderer
M = np.array([[.25, 0, TX], [0, .25, TY], [0, 0, 1]]) @ H; M /= M[2, 2]
print('dial->photo', M.round(6).tolist())
