"""Screenshot of the player over USB: python shot.py out.png PORT [keys sent before, '|' = 0.5 s pause]"""
import sys,time,serial
from PIL import Image
import numpy as np
out=sys.argv[1]; port=sys.argv[2]; keys=sys.argv[3] if len(sys.argv)>3 else ''
s=serial.Serial(port=None,baudrate=115200,timeout=.2); s.dtr=False; s.rts=False; s.port=port; s.open()
log=b''
for part in keys.split('|'):
    s.write(part.replace(';','\n').encode()); time.sleep(.5 if '|' in keys else .1); log+=s.read(4000)
s.write(b'$'); m=b''; t=time.time()
while b'SHOT\r\n' not in m and time.time()-t<4: m+=s.read(1)
s.baudrate=460800; s.timeout=.5; d=b''; t=time.time()
while len(d)<153600 and time.time()-t<8: d+=s.read(153600-len(d))
s.baudrate=115200; s.close(); print((log+m).decode(errors='replace').strip()); print('bytes',len(d))
a=np.frombuffer(d.ljust(153600,b'\0'),'<u2').reshape(320,240).astype(np.uint32)
rgb=np.stack([(a>>11)*255//31,((a>>5)&63)*255//63,(a&31)*255//31],-1).astype(np.uint8)
Image.fromarray(rgb).resize((480,640),Image.NEAREST).save(out)
