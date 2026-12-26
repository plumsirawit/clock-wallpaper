#!/usr/bin/env python3
"""Clock face, from the rectified hand-free photo: dial.py DIAL_CLEAN.png OUTDIR
dial.png: paint/stone colour without gilding, spokes or shadows. numerals.png: signed distance of the gilt numerals.
Both span +-1.65 dial units, XII up. Rings, spokes, star and depth are modelled in src/scene.frag."""
import sys
import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage as nd
im = np.asarray(Image.open(sys.argv[1]).convert('RGB'), np.float32); out = sys.argv[2]; n = im.shape[0]
g = (np.arange(n)+.5)/n*3.3-1.65; X, Y = np.meshgrid(g, g); r = np.hypot(X, Y); th = np.arctan2(X, -Y)
G = lambda a, s: nd.gaussian_filter(a, s)
lum = im.mean(-1); gold = np.clip((im[..., 0]-im[..., 2]+2)/30, 0, 1)*np.clip((lum-78)/40, 0, 1)

# rings: brightest circle near each radius, with a small centre offset
T = np.linspace(0, 2*np.pi, 720, endpoint=False)
for name, lo, hi in (('inner', .96, 1.12), ('outer', 1.44, 1.62)):
    R = np.linspace(lo, hi, 160); s = np.array([nd.map_coordinates(gold, [(-np.cos(T)*a+1.65)/3.3*n, (np.sin(T)*a+1.65)/3.3*n], order=1) for a in R])
    c = (s*R[:, None]).sum(0)/(s.sum(0)+1e-6); ok = s.sum(0) > 8
    A = np.c_[np.ones(720), np.sin(T), np.cos(T)][ok]; k = np.linalg.lstsq(A, c[ok], rcond=None)[0]
    w = np.median((s > .5).sum(0)[ok])*(hi-lo)/160
    print(f'{name}: r={k[0]:.4f} centre=({k[1]:.4f},{k[2]:.4f}) half width={w/2:.4f} spread={np.std(c[ok]-A@k):.4f}')

m = G(gold, 1.6)*((r > 1.105) & (r < 1.475)); m = nd.zoom(m, 2048/n, order=3) > .40
m = nd.binary_closing(m, iterations=9)
lab, k = nd.label(m); size = nd.sum(m, lab, range(1, k+1)); m = np.isin(lab, 1+np.flatnonzero(size > 500))
u = 3.3/2048; sd = G((nd.distance_transform_edt(~m)-nd.distance_transform_edt(m)).astype(np.float32), 2.6)*u + .0035
Image.fromarray(((.5+sd/.16)*255+.5).clip(0, 255).astype(np.uint8)).save(f'{out}/numerals.png')

rng = np.random.default_rng(1732); nz = lambda s: (lambda a: a/a.std())(G(rng.standard_normal((n, n)), s))
def base(ok, sig):                                                     # smooth colour from trustworthy pixels only
    w = G(ok.astype(np.float32), sig)+1e-4; return np.stack([G(im[..., c]*ok, sig)/w for c in range(3)], -1)
a30 = np.abs((np.degrees(th)+15) % 30-15); spoke = np.radians(a30)*r < .055
hands = nd.binary_dilation(np.abs(X) < .22, iterations=1)                # patched areas of the photo
stone = base((r > .26) & (r < .93) & ~spoke & ~hands & (lum > 45), 60)
# ashlar courses, as on the wall below the dial
row = np.floor((Y+.13)/.37); fy = (Y+.13)/.37-row; x = X/.66+row*.47+.12*np.sin(row*9.1); col = np.floor(x); fx = x-col
wob = nz(14)*.006; jy = np.minimum(fy, 1-fy)*.37+wob; jx = np.minimum(fx, 1-fx)*.66+wob
tone = np.random.default_rng(5).normal(0, .045, (40, 40))[(row.astype(int)+20) % 40, (col.astype(int)+20) % 40]
j = np.exp(-(np.minimum(jx, jy)/.0065)**2)*np.clip(.55+.3*nz(18), 0, 1)
stone *= (1+tone+.022*nz(.8)+.028*nz(3)+.030*nz(22)+.17*j)[..., None]
dark = (r < .203+.002*nz(5)); stone[G(dark.astype(np.float32), 1) > .5] = (17, 17, 19)
ok = (r > 1.13) & (r < 1.45) & (im[..., 2] > im[..., 0]+9) & (nd.maximum_filter(gold, 9) < .1) & (lum < 75) & (lum > 32)
enamel = np.median(im[ok], 0)*np.array([.74, .80, .92])*np.ones_like(im)      # undo the photo's warm glare
enamel *= (1+.030*nz(1)+.05*nz(9)+.05*nz(40))[..., None]
mk = Image.new('L', (n*2, n*2)); d = ImageDraw.Draw(mk); px = lambda a, q, o: ((np.sin(a)*q+np.cos(a)*o+1.65)/3.3*n*2, (-np.cos(a)*q+np.sin(a)*o+1.65)/3.3*n*2)
for i in range(12):                                                    # black half-hour marks
    a = np.radians(15+30*i); d.polygon([px(a, 1.17, 0), px(a, 1.29, .020), px(a, 1.385, .004), px(a, 1.385, -.004), px(a, 1.29, -.020)], fill=255)
    c = px(a, 1.392, 0); q = .017/3.3*n*2; d.ellipse([c[0]-q, c[1]-q, c[0]+q, c[1]+q], fill=255)
mk = np.asarray(mk.resize((n, n), Image.BOX), np.float32)[..., None]/255; enamel = enamel*(1-.8*mk)
stone *= np.array([1.01, .985, 1.0]); enamel[r > 1.549] = (24, 24, 25)      # plate edge outside the ring
o = np.where((r < 1.0)[..., None], stone, enamel)
Image.fromarray(np.dstack([o, np.full((n, n), 255.)]).clip(0, 255).astype(np.uint8)).save(f'{out}/dial.png')
print('stone', stone[(r > .3) & (r < .9)].mean(0).round(), 'enamel', enamel[(r > 1.1) & (r < 1.4)].mean(0).round())
