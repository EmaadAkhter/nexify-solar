import json, numpy as np, potrace
from PIL import Image
from collections import Counter
MAT = {1:'#f0e9da',2:'#8a8379',3:'#5d574e',4:'#2a4a9c',5:'#3a62c4',7:'#3a3631',8:'#1e1c1a',9:'#b5b0a6',10:'#e2a33a'}
TONE = [0.52, 0.68, 0.84, 1.0]
def shade(hexc, f):
    c = [int(hexc[i:i+2],16) for i in (1,3,5)]
    return '#%02x%02x%02x' % tuple(min(255,int(v*f)) for v in c)
S = 0.5
def load(f):
    im = np.array(Image.open(f).convert('RGBA'))
    return (np.round(im[...,0]/20).astype(int), np.round(im[...,2]/20).astype(int), np.clip(np.round(im[...,1]/60).astype(int),0,3), im[...,3] > 0)
def path_of(mask, ox, oy, turd=8):
    bm = potrace.Bitmap(~mask)
    pl = bm.trace(turdsize=turd, alphamax=0.6, opticurve=True, opttolerance=0.3)
    f = lambda p: f"{(p.x+ox)*S:.1f} {(p.y+oy)*S:.1f}"
    d = []
    for curve in pl:
        d.append('M' + f(curve.start_point))
        for seg in curve.segments:
            if seg.is_corner: d.append('L' + f(seg.c) + 'L' + f(seg.end_point))
            else: d.append('C' + f(seg.c1) + ' ' + f(seg.c2) + ' ' + f(seg.end_point))
        d.append('Z')
    return ''.join(d)
def layer(f, keep=None, extra_mask=None, groups=None):
    pi, mi, t, a = load(f)
    if extra_mask is not None: a = a & extra_mask
    if keep: a = a & np.isin(pi, keep)
    ys, xs = np.nonzero(a)
    out = []
    # underlay: whole silhouette in a dark tone, hides seams
    out.append(f'<path fill="#2a2723" fill-rule="evenodd" d="{path_of(a, 0, 0)}"/>')
    cnt = Counter(zip(pi[a].tolist(), mi[a].tolist(), t[a].tolist()))
    named = {}
    for (p, m, tt), n in sorted(cnt.items(), key=lambda kv: -kv[1]):
        if n < 60: continue
        mask = a & (pi == p) & (mi == m) & (t == tt)
        col = shade(MAT.get(m, '#777777'), TONE[tt])
        d = path_of(mask, 0, 0, 4)
        if not d: continue
        el = f'<path fill="{col}" stroke="{col}" stroke-width="0.6" stroke-linejoin="round" fill-rule="evenodd" d="{d}"/>'
        if groups and (p, m) in groups: named.setdefault(groups[(p, m)], []).append(el)
        else: out.append(el)
    return out, named, a
base, nb, _ = layer('/tmp/rig/base0.png', groups={(1,4): 'glass', (4,5): 'twin'})
pf, mf, tf, af = load('/tmp/rig/basefull.png')
cover, _, _ = layer('/tmp/rig/basefull.png', extra_mask=(pf == 7))
carr, _, _ = layer('/tmp/rig/carriage.png')
glass_mask = load('/tmp/rig/base0.png'); gm = glass_mask[3] & (glass_mask[0] == 1) & (glass_mask[1] == 4)
glass_outline = path_of(gm, 0, 0, 40)
tm = glass_mask[3] & (glass_mask[0] == 4)
res = {'base': base, 'glass': nb.get('glass', []), 'twin': nb.get('twin', []), 'cover': cover, 'carriage': carr, 'glassClip': glass_outline,
       'twinClip': path_of(tm, 0, 0, 20), 'info': json.load(open('/tmp/rig/info.json'))}
json.dump(res, open('/tmp/rig/out/layers.json', 'w'))
for k, v in res.items():
    if isinstance(v, list): print(k, len(v), sum(len(x) for x in v))
