#!/usr/bin/env python3
"""Signed-distance outlines of both hands, traced from the rectified photo: hands.py OUTDIR
1024px covering +-1.6 dial units, XII up. Grey value = .5 + distance/.16 (inside < .5).
The solid parts (sun ball, crescent, spindle) are modelled in src/scene.frag."""
import sys
import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage as nd
Z, out = 4096, sys.argv[1]
P = lambda x, y: (Z/2 + x/3.2*Z, Z/2 - y/3.2*Z)
def disc(d, x, y, r, f=255): d.ellipse([P(x-r, y+r), P(x+r, y-r)], fill=f)
def poly(d, pts, f=255, sym=True):
    if sym: pts = pts + [(-x, y) for x, y in reversed(pts)]
    d.polygon([P(*p) for p in pts], fill=f)
def spline(pts, n=160):                                   # Catmull-Rom through the traced points
    p = np.array([pts[0]] + pts + [pts[-1]], float); o = []
    for i in range(1, len(p)-2):
        for t in np.linspace(0, 1, n, endpoint=False):
            a, b, c, e = p[i-1:i+3]; o.append(.5*(2*b + (c-a)*t + (2*a-5*b+4*c-e)*t*t + (3*b-a-3*c+e)*t**3))
    return o + [p[-2]]
def stroke(d, pts, mirror=True):                         # pts: (x, y, half width)
    for x, y, r in spline(pts):
        disc(d, x, y, r)
        if mirror: disc(d, -x, y, r)
def save(draw, name):
    im = Image.new('L', (Z, Z)); draw(ImageDraw.Draw(im)); m = np.asarray(im) > 0
    m = m[::2, ::2]; u = 3.2 / 2048
    sd = (nd.distance_transform_edt(~m) - nd.distance_transform_edt(m)) * u
    sd = nd.gaussian_filter(sd, 1.6)
    sd = sd.reshape(1024, 2, 1024, 2).mean((1, 3))
    Image.fromarray(((.5 + sd/.16)*255 + .5).clip(0, 255).astype(np.uint8)).save(f'{out}/{name}.png')

def minute(d):
    stroke(d, [(0, 0, .020), (0, .42, .017), (0, .47, .025), (0, .53, .023), (0, .58, .015), (0, .72, .015)], False)
    stroke(d, [(0, .725, .012), (.026, .728, .011)])                                  # collar
    stroke(d, [(.004, .74, .017), (.022, .80, .019), (.062, .845, .019), (.098, .855, .017), (.108, .838, .012)])   # lower scrolls
    stroke(d, [(.098, .855, .015), (.085, .895, .014), (.058, .925, .014), (.024, .865, .012), (.004, .845, .014)])
    stroke(d, [(.058, .925, .013), (.040, .985, .014), (.022, 1.04, .015), (.014, 1.085, .017)])
    stroke(d, [(.056, .925, .011), (.066, .955, .012), (.079, .972, .020), (.078, .988, .014)])      # upper buds
    stroke(d, [(0, .89, .007), (0, .95, .013), (0, 1.02, .010), (0, 1.10, .016)], False)             # inner tongue
    stroke(d, [(0, 1.10, .020), (.022, 1.112, .011)])
    stroke(d, [(0, 1.145, .017), (.026, 1.165, .013), (.050, 1.200, .013), (.064, 1.222, .008)])     # crown
    poly(d, [(.010, 1.10), (.014, 1.18), (.012, 1.46), (.004, 1.535)])                              # blade
    stroke(d, [(.018, -.03, .012), (.017, -.15, .012), (.024, -.215, .015), (.052, -.268, .016), (.090, -.298, .014), (.128, -.302, .027)])
    stroke(d, [(.052, -.275, .016), (.046, -.320, .013), (.022, -.352, .015), (.008, -.385, .014), (0, -.41, .015)])
    stroke(d, [(.022, -.225, .012), (.004, -.245, .010)]); disc(d, 0, -.452, .040)
    disc(d, 0, 0, .046)

def hour(d):
    stroke(d, [(0, -.27, .022), (0, 0, .022), (0, .30, .018), (0, .56, .015)], False)
    stroke(d, [(0, .555, .014), (.024, .548, .010)])
    n, c = 14, .67
    for i in range(n):                                   # alternating straight and flaming rays
        a = 2*np.pi*(i+.5)/n; L = .205 if i % 2 else .180; s = np.linspace(0, 1, 160)
        for t in s:
            r = .10 + (L-.10)*t; w = .021*(1-t)**.85 + .0015; b = a + (0 if i % 2 else .16*np.sin(t*5.2)*t**.6)
            disc(d, r*np.sin(b), c + r*np.cos(b), w)
    disc(d, 0, c, .112)
    stroke(d, [(0, .80, .014), (0, .86, .020), (0, .90, .014)], False)                               # finial: palmette
    stroke(d, [(.004, .855, .012), (.034, .868, .015), (.058, .900, .015), (.050, .930, .008)])
    stroke(d, [(.004, .880, .010), (.022, .925, .013), (.034, .965, .008)])
    stroke(d, [(0, .90, .014), (0, .95, .018), (0, 1.00, .010), (0, 1.06, .003)], False)
save(minute, 'minute'); save(hour, 'hour')
