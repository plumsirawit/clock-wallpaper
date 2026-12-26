#!/usr/bin/env python3
"""4x ESRGAN (RRDBNet) upscale of a crop: upscale.py MODEL IN OUT x y w h"""
import json, struct, sys, time, re
import numpy as np, torch, torch.nn as nn, torch.nn.functional as F
from PIL import Image

class RDB(nn.Module):
    def __init__(s, n=64, g=32):
        super().__init__()
        for i in range(5):
            setattr(s, f'conv{i+1}', nn.Conv2d(n + i*g, g if i < 4 else n, 3, 1, 1))
    def forward(s, x):
        f = [x]
        for i in range(4):
            f.append(F.leaky_relu(getattr(s, f'conv{i+1}')(torch.cat(f, 1)), .2))
        return x + .2 * s.conv5(torch.cat(f, 1))

class RRDB(nn.Module):
    def __init__(s):
        super().__init__(); s.rdb1, s.rdb2, s.rdb3 = RDB(), RDB(), RDB()
    def forward(s, x): return x + .2 * s.rdb3(s.rdb2(s.rdb1(x)))

class Net(nn.Module):
    def __init__(s):
        super().__init__()
        c = lambda a, b: nn.Conv2d(a, b, 3, 1, 1)
        s.conv_first = c(3, 64); s.body = nn.Sequential(*[RRDB() for _ in range(23)])
        s.conv_body = c(64, 64); s.conv_up1 = c(64, 64); s.conv_up2 = c(64, 64)
        s.conv_hr = c(64, 64); s.conv_last = c(64, 3)
    def forward(s, x):
        a = lambda t: F.leaky_relu(t, .2)
        up = lambda t: F.interpolate(t, scale_factor=2, mode='nearest')
        x = s.conv_first(x); x = x + s.conv_body(s.body(x))
        x = a(s.conv_up1(up(x))); x = a(s.conv_up2(up(x)))
        return s.conv_last(a(s.conv_hr(x)))

def load(p):
    if p.endswith('.pth'):
        return torch.load(p, map_location='cpu', weights_only=True)['params_ema']
    b = open(p, 'rb').read(); n = struct.unpack('<Q', b[:8])[0]; h = json.loads(b[8:8+n])
    dt = {'F32': np.float32, 'F16': np.float16}; out = {}
    top = {'0': 'conv_first', '3': 'conv_up1', '6': 'conv_up2', '8': 'conv_hr', '10': 'conv_last'}
    for k, v in h.items():
        if k == '__metadata__': continue
        o0, o1 = v['data_offsets']
        t = torch.from_numpy(np.frombuffer(b[8+n+o0:8+n+o1], dt[v['dtype']]).astype(np.float32).reshape(v['shape']))
        k = re.sub(r'^model\.1\.sub\.23\.', 'conv_body.', k)
        k = re.sub(r'^model\.1\.sub\.(\d+)\.RDB(\d)\.conv(\d)\.0\.', r'body.\1.rdb\2.conv\3.', k)
        k = re.sub(r'^model\.(\d+)\.', lambda m: top[m[1]] + '.', k)
        out[k] = t
    return out

model, src, dst = sys.argv[1:4]; x, y, w, h = map(int, sys.argv[4:8])
dev = 'xpu' if torch.xpu.is_available() else 'cpu'
net = Net(); net.load_state_dict(load(model)); net = net.eval().to(dev).half()
img = np.asarray(Image.open(src).convert('RGB').crop((x, y, x+w, y+h)), np.float32) / 255
t = torch.from_numpy(img).permute(2, 0, 1)[None]
T, P = 192, 16; out = torch.zeros(3, h*4, w*4); t0 = time.time()
pad = F.pad(t, (P, P+T, P, P+T), mode='replicate')
with torch.inference_mode():
    for j in range(0, h, T):
        for i in range(0, w, T):
            r = net(pad[:, :, j:j+T+2*P, i:i+T+2*P].to(dev).half())[0].float().cpu()[:, 4*P:-4*P, 4*P:-4*P]
            hh, ww = min(T, h-j)*4, min(T, w-i)*4
            out[:, j*4:j*4+hh, i*4:i*4+ww] = r[:, :hh, :ww]
Image.fromarray((out.clamp(0, 1).permute(1, 2, 0).numpy()*255+.5).astype(np.uint8)).save(dst)
print(dst, f'{time.time()-t0:.1f}s on {dev}')
