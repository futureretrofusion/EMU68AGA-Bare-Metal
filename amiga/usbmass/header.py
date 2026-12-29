b=open('usbmass.device','rb').read()
with open('../../machine/Emu68/src/boards/usbmass.device.h','w') as f:
    f.write('/* amiga/usbmass, build.sh and header.py */\nunsigned char usbmass_device[] __attribute__((aligned(4))) = {\n')
    for i in range(0,len(b),16): f.write('  '+' '.join('0x%02x,'%x for x in b[i:i+16])+'\n')
    f.write('};\n')
