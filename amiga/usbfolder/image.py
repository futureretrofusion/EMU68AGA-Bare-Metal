#!/usr/bin/env python3
"""The boot volume for a folder on a USB drive: FRFFolder and two small files on 64 KB of FFS, as a C array.
The kernel writes the folder's name over the mark. Needs xdftool (amitools). SPDX-License-Identifier: GPL-2.0-or-later"""
import os, subprocess, sys, tempfile
here = os.path.dirname(os.path.abspath(__file__)); out = sys.argv[1]; t = tempfile.mkdtemp(); p = lambda n: os.path.join(t, n)
MARK = b'@@FRF-FOLDER-PATH@@'
open(p('Folder'), 'wb').write(MARK.ljust(79, b'@') + b'\n')
open(p('ss'), 'w').write('C:FRFFolder\n')
img = p('b.hdf')
subprocess.check_call(['xdftool', img, 'create', 'chs=8,1,16', '+', 'format', 'USB folder', 'ffs', '+', 'makedir', 'C', '+', 'makedir', 'S', '+', 'write', os.path.join(here, 'FRFFolder'), 'C/FRFFolder',
                       '+', 'write', p('ss'), 'S/Startup-Sequence', '+', 'write', p('Folder'), 'Folder'])
b = open(img, 'rb').read(); assert len(b) == 65536 and b.count(MARK) == 1, (len(b), b.count(MARK))
with open(out, 'w') as f:
    f.write('/* Made by amiga/usbfolder/image.py. SPDX-License-Identifier: GPL-2.0-or-later */\n#define FOLDER_MARK_AT %du\nstatic const uint8_t folder_image[65536] = {\n' % b.index(MARK))
    end = len(b.rstrip(b'\0'))
    for i in range(0, end, 32): f.write(','.join(map(str, b[i:i + 32])) + ',\n')
    f.write('};\n')
