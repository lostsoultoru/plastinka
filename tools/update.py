"""Update the player over USB, no BOOT button: python update.py PORT [firmware.bin]"""
import sys,time,zlib,struct,pathlib,serial
if len(sys.argv)<2: sys.exit(__doc__)
port=sys.argv[1]
fw=pathlib.Path(sys.argv[2]) if len(sys.argv)>2 else pathlib.Path(__file__).resolve().parent.parent/'build/Plastinka.ino.bin'
d=fw.read_bytes(); assert d[0]==0xE9 and len(d)<=0x1E0000,'not an ESP32 application image'
s=serial.Serial(port=None,baudrate=115200,timeout=.1); s.dtr=False; s.rts=False; s.port=port; s.open()
s.rts=True; time.sleep(.2); s.reset_input_buffer(); s.rts=False
msg=b''; t=time.time(); sent=False
while time.time()-t<12 and b'UPD READY' not in msg and b'UPD ERR' not in msg:
    msg+=s.read(1)
    if b'RESCUE' in msg and msg.endswith(b'\n') and not sent:
        s.write(b'CYDUPD'+struct.pack('<II',len(d),zlib.crc32(d))); sent=True
if b'UPD READY' not in msg: sys.exit('no answer: '+msg.decode(errors='replace')[-600:])
s.baudrate=460800; time.sleep(.05); s.timeout=1.5; s.reset_input_buffer(); t=time.time()
for p in range(0,len(d),1024):
    s.write(d[p:p+1024])
    if s.read(1)!=b'K': s.baudrate=115200; sys.exit(f'failed at {p}: '+s.read(200).decode(errors='replace'))
s.baudrate=115200; s.timeout=.2; msg=b''; e=time.time()+float(sys.argv[3] if len(sys.argv)>3 else 6)
while time.time()<e: msg+=s.read(500)
print(f'{len(d)} bytes in {time.time()-t:.0f}s'); print(msg.decode('ascii',errors='replace').replace('\ufffd','?')); s.close()
