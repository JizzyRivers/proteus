"""pattern.py OUT: makes test/pattern.xmv (a moving pattern n a tone, nothing of anybody) n says what ffmpeg makes of it. needs av n numpy"""
import av,numpy as np,struct,zlib,sys
from fractions import Fraction
W,H,N=96,64,24
c=av.CodecContext.create('wmv2','w');c.width,c.height=W,H;c.pix_fmt='yuv420p';c.time_base=Fraction(1,25);c.framerate=25;c.bit_rate=150000;c.gop_size=12;c.options={'flags':'+bitexact'}
pk=[]
for i in range(N):
    y,x=np.mgrid[0:H,0:W];a=np.zeros((H*3//2,W),np.uint8);a[:H]=(120+60*np.sin((x+i*3)/9)+50*np.cos((y-i)/7)).clip(16,235)
    a[20+i//2:36+i//2,10+i*2:30+i*2]=235;u=(128+40*np.sin((x[::2,::2]+i)/11)).astype(np.uint8);v=(128+40*np.cos((y[::2,::2]+i)/8)).astype(np.uint8);a[H:H+H//4]=u.reshape(H//4,W);a[H+H//4:]=v.reshape(H//4,W)
    f=av.VideoFrame.from_ndarray(a,'yuv420p');f.pts=i;pk+=c.encode(f)
pk+=c.encode(None);e=int.from_bytes(c.extradata[:4],'big');print(hex(e),[p.size for p in pk])
s=(e>>15&1)|(e>>14&1)<<1|(e>>13&1)<<2|(e>>12&1)<<3|(e>>11&1)<<4|(e>>10&1)<<5|(e>>7&7)<<6;print(hex(s))
def frame(b,ms):
    b=bytes(b);b+=b'\0'*(-len(b)%4);b=b''.join(b[i:i+4][::-1] for i in range(0,len(b),4));return struct.pack('<I',(len(b)//4-1)|ms<<17)+b
# sound: 1 channel plain
packs=[];snd=(8000*np.sin(np.arange(N*40*22050//1000)*2*np.pi*440/22050)).astype('<i2').tobytes()
for g in range(2):
    fr=pk[g*12:g*12+12];v=(struct.pack('<I',s) if g==0 else b'')+b''.join(frame(p,40) for p in fr);a=snd[g*len(snd)//2//2*2:(g+1)*len(snd)//2//2*2]
    packs.append((len(v)+4|len(fr)<<23|(g==0)<<31,a,v))
body=b'';sizes=[16+len(v)+len(a) for _,a,v in packs]
for i,(w,a,v) in enumerate(packs):body+=struct.pack('<IIII',sizes[i+1] if i+1<len(packs) else 0,w,0,len(a))+v+a
head=struct.pack('<III4sIIIIHH',sizes[1],48+sizes[0],max(sizes),b'xobX',4,W,H,N*40,1,0)+struct.pack('<HHIHH',1,1,22050,16,0)
assert len(head)==48;open(sys.argv[1],'wb').write(head+body);print(len(head+body))
d=av.CodecContext.create('wmv2','r');d.width,d.height=W,H;d.extradata=c.extradata;cr=0
for p in pk:
    for f in d.decode(av.Packet(bytes(p))):
        for q in f.planes:cr=zlib.crc32(np.frombuffer(q,np.uint8).reshape(q.height,q.line_size)[:,:q.width].tobytes(),cr)
print('ffmpeg pictures crc',hex(cr),'sound',hex(zlib.crc32(np.repeat(np.frombuffer(snd,'<i2'),2).tobytes())))
