#!/usr/bin/env python3
"""The FRF logo for the settings menu: assets/FRF_logo.png -> machine/arm/frf_logo.h
A menu pixel is twice as high as wide, so a picture is made at half its height. SPDX-License-Identifier: GPL-2.0-only"""
import sys, numpy as np
from PIL import Image
src, out = sys.argv[1], sys.argv[2]
full = Image.open(src).convert('RGB')          # the round logo of the GitHub profile
a = np.asarray(full).astype(float); n = a.shape[0]
FIRST = 16; N = 96; BIG = 58
big = np.asarray(full.resize((2 * BIG, BIG), Image.LANCZOS)).astype(float)
allp = big.reshape(-1, 3).round().astype('uint8')
n = len(allp); q = Image.fromarray(allp.reshape(1, n, 3)).quantize(N, method=Image.MEDIANCUT, kmeans=4)
pal = np.array(q.getpalette()[:3 * N]).reshape(-1, 3)
def pens(p): d = ((p[:, :, None, :] - pal[None, None]) ** 2).sum(-1); return d.argmin(-1) + FIRST
B = pens(big); B[big.max(2) < 10] = 1                                      # plain black
def arr(name, m): return 'static const uint8_t %s[%d * %d] = {\n%s};\n' % (name, m.shape[1], m.shape[0], ''.join('    ' + ','.join(map(str, r)) + ',\n' for r in m))
s = '/* Made by tools/make_frf_logo.py from assets/FRF_logo.png: the Future Retro Fusion logo. (C) 2026 Future Retro Fusion.\n   Pens: 1 black, from PEN_LOGO on frf_logo_rgb. */\n'
s += '#define PEN_LOGO %d\n#define FRF_LOGO_COLOURS %d\n#define FRF_LOGO_W %d\n#define FRF_LOGO_H %d\n' % (FIRST, N, B.shape[1], B.shape[0])
s += 'static const uint32_t frf_logo_rgb[FRF_LOGO_COLOURS] = { ' + ', '.join('0xFF%02X%02X%02Xu' % tuple(c) for c in pal) + ' };\n' + arr('frf_logo_big', B)
open(out, 'w').write(s); print(B.shape[::-1])
