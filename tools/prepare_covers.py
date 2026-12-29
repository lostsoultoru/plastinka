"""Optional: makes covers the player cannot decode itself (progressive JPEG, interlaced PNG, WebP).
Usage: python prepare_covers.py E:    (card in a reader, after the player has indexed it once)"""
import sys,io,struct,pathlib,colorsys
from PIL import Image
import numpy as np
root=pathlib.Path(sys.argv[1]+('\\' if sys.argv[1].endswith(':') else '')); lib=root/'.cyd/library.bin'
if not lib.exists(): sys.exit('No index on the card yet: insert it into the player once first')
b=bytearray(lib.read_bytes()); n=struct.unpack_from('<I',b,4)[0]; made=0
def accent(a):
    p=a.reshape(-1,3).astype(float); hi=p.max(1); d=hi-p.min(1); k=(hi>=50)&(d>=30)
    if (d[k]**2/hi[k]).sum()<a.shape[0]*a.shape[1]*3: return 214,220,232
    h=np.array([colorsys.rgb_to_hsv(*c)[0] for c in p[k]/255]); w=d[k]**2/hi[k]; bins=(h*24).astype(int)%24
    q=np.bincount(bins,w,24).argmax(); c=(p[k][bins==q]*w[bins==q,None]).sum(0)/w[bins==q].sum(); c*=235/c.max(); y=c@[.3,.59,.11]
    if y<130: c+=(255-c)*(130-y)/(255-y)
    return tuple(int(v) for v in c)
for i in range(n):
    o=512*(i+1); path=b[o:o+256].split(b'\0')[0].decode(); f=476
    size,start,dur,cpos,clen,h=struct.unpack_from('<6I',b,o+f); ctype,ok=b[o+f+24],b[o+f+25]
    if ok or not clen: continue
    d=(root/path.lstrip('/')).read_bytes()[cpos:cpos+clen]
    if ctype&0x80: d=d.replace(b'\xff\0',b'\xff')
    try: im=Image.open(io.BytesIO(d)).convert('RGB')
    except Exception as e: print('skip',path,e); continue
    s=min(im.size); x,y=(im.width-s)//2,(im.height-s)//2
    im=im.crop((x,y,x+s,y+s)).resize((120,120),Image.LANCZOS); p=im.quantize(256,Image.MEDIANCUT,dither=Image.NONE)
    pal=bytes(p.getpalette()[:768]).ljust(768,b'\0')
    (root/'.cyd'/f'{h:08x}.cov').write_bytes(struct.pack('<I',0x31565943)+bytes(accent(np.array(im)))+b'\0'+pal+p.tobytes())
    b[o+f+25]=1; b[o+f+26:o+f+29]=bytes(accent(np.array(im))); made+=1; print('cover:',path)
if made: lib.write_bytes(b)
print(made,'covers added')
