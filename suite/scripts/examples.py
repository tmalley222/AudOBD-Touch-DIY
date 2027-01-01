"""Reproducible synthetic examples. No personal journals or GPS fixes."""
import math, pathlib, struct, zlib
root=pathlib.Path(__file__).resolve().parents[1]/"examples"
root.mkdir(exist_ok=True)
def make(k):
    h=struct.pack("<4sI16sI24s8x", b"AOD1",3192949914,bytes([k])*16,k,b"example")
    data=h+struct.pack("<I",zlib.crc32(h))
    block=b""
    seq=0
    def add(body,tag=b"BLK1"):
        nonlocal data,seq
        data+=struct.pack("<4sIII",tag,seq,len(body),zlib.crc32(body))+body
        seq+=1
    for n in range(1801):
        if k==1 and 870<=n<920:continue
        t=n*.1
        load=max(0,math.sin(t*.17-1))**2
        pedal=(19+load*65+9*math.sin(t*.65))*(1 if k==1 else .86)
        rpm=800+pedal*17+load*(3700-250*k)+330*math.sin(t*.9)
        pressure=30+pedal*1.25+load*60
        samples=[(0,rpm),(6,pedal),(17,pressure)]
        if n%10==0:samples.extend([(31,99.0),(66,68+25*(1-math.exp(-t/90))+k)])
        frame=struct.pack("<4B5I",165,2,len(samples),0,3192949914,k,n,n*100,n*100+30)
        frame+=b"".join(struct.pack("<BBf",i,0,v) for i,v in samples)
        if len(block)+len(frame)>2048:add(block);block=b""
        block+=frame
    add(block)
    add(struct.pack("<I",0),b"END1")
    (root/f"Example-{k}.aod").write_bytes(data)
for k in [1,2]:make(k)
