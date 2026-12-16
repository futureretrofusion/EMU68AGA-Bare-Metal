#!/usr/bin/env python3
"""Rebuild native 1280x720 RGB565/RLE boot splash for Pi3 HDMI.
Usage: python3 tools/build_bare_metal_logo.py
Requires Pillow and numpy.
"""
from pathlib import Path
from PIL import Image
import numpy as np

ROOT=Path(__file__).resolve().parents[1]
SRC=ROOT/'assets/EMU68AGA_Bare_Metal_Splash.png'
DST=ROOT/'machine/Emu68/include/logo/logo_aga_rgb.h'
im=Image.open(SRC).convert('RGB')
small=im.resize((1280,720),Image.Resampling.LANCZOS)
p=small.quantize(colors=256,method=Image.Quantize.MEDIANCUT,dither=Image.Dither.NONE)
idx=np.asarray(p,dtype=np.uint8).ravel()
pal=p.getpalette()[:256*3]
rgb565=[]
for i in range(256):
    rv,gv,bv=pal[3*i:3*i+3]
    rgb565.append(((rv>>3)<<11)|((gv>>2)<<5)|(bv>>3))
out=bytearray()
i=0
while i<len(idx):
    v=int(idx[i]);j=i+1
    while j<len(idx) and idx[j]==v and j-i<255:j+=1
    out.extend([j-i,v]);i=j
lines=['/* EMU68AGA BARE METAL: 1280x720, 256 colours, 565 palette, RLE; generated from assets/EMU68AGA_Bare_Metal_Splash.png. */',
'#define LOGO_AGA_RGB_WIDTH 1280','#define LOGO_AGA_RGB_HEIGHT 720','#define LOGO_AGA_RGB_COLORS 256',
'static const unsigned short logo_aga_rgb_pal[256]={']
for i in range(0,256,12):lines.append(' '+','.join('0x%x'%n for n in rgb565[i:i+12])+',')
lines.extend(['};','static const unsigned char logo_aga_rgb[]={'])
for i in range(0,len(out),28):lines.append(' '+','.join(str(n) for n in out[i:i+28])+',')
lines.extend(['};',f'#define LOGO_AGA_RGB_LEN {len(out)}'])
assert sum(out[::2])==1280*720
DST.write_text('\n'.join(lines)+'\n')
print(f'Wrote {DST} (1280x720, 256-colour RGB565, {len(out)} RLE bytes)')
assert len(out)<4*1024*1024, 'Unreasonable firmware boot splash size'
