# A made-up selfie in a dim, warm room through the front camera's whole way (s9raw.c as s9cam.m uses it), old against new, over a few pictures with a
# shaking hand. usage: selfie.py DIR [light, default 1] [short: half the pixels with 161 lines, as until cam51], where DIR has rold.dylib and rnew.dylib (see sharp.py) -> DIR/selfie.png: old, new, the scene
import numpy as np, ctypes as C, sys, math
from PIL import Image, ImageDraw, ImageFilter, ImageFont
S=sys.argv[1]+'/'; LIGHT=float(sys.argv[2]) if len(sys.argv)>2 else 1
SHORT=sys.argv[3:]==['short']; RW,RH=2640,1980; line=RW*5//4; W,H=1280,720; rng=np.random.default_rng(2)
im=Image.new('RGB',(RW,RH),(150,140,128)); d=ImageDraw.Draw(im)
for i in range(9): d.rectangle((90+290*i,120,90+290*i+200,760),fill=[(120,60,50),(60,90,120),(190,170,110),(70,110,70),(210,205,195),(95,70,110),(180,90,50),(60,60,65),(130,150,160)][i])
d.rectangle((0,800,RW,830),fill=(80,60,45))
d.ellipse((860,300,1780,1700),fill=(62,44,36)); d.rectangle((1120,1500,1520,1980),fill=(196,142,118)); d.ellipse((700,1780,1940,2600),fill=(70,85,120))
d.ellipse((960,440,1680,1600),fill=(214,160,134))
f=np.asarray(im).astype(float); yy,xx=np.mgrid[0:RH,0:RW]; face=((xx-1320)/360)**2+((yy-1020)/580)**2<1
t=np.asarray(Image.fromarray((rng.random((RH,RW))*255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(2))).astype(float); t=(t-t.mean())/t.std()
f=f.copy(); f[face]*=(1.06-.22*((xx-1200)/420)**2-.08*((yy-900)/600)**2)[face][:,None].clip(.5,1.1); f+=t[...,None]*4
im=Image.fromarray(f.clip(0,255).astype(np.uint8)); d=ImageDraw.Draw(im)
for x in(1170,1470):
  d.ellipse((x-75,880,x+75,955),fill=(238,234,230)); d.ellipse((x-35,880,x+35,955),fill=(70,95,85)); d.ellipse((x-15,902,x+15,932),fill=(8,8,8))
  for k in range(14): d.line((x-85+12*k,868-12*math.sin(k/13*math.pi),x-95+14*k,838-14*math.sin(k/13*math.pi)),fill=(30,22,18),width=3)
  for k in range(20): d.line((x-95+10*k,800-10*math.sin(k/19*math.pi),x-85+10*k,778-12*math.sin(k/19*math.pi)),fill=(50,34,26),width=4)
d.line((1320,960,1290,1150,1350,1165),fill=(170,112,92),width=8); d.ellipse((1190,1290,1450,1380),fill=(176,84,80)); d.line((1195,1335,1445,1335),fill=(110,45,45),width=6)
for k in range(90): d.arc((870+k*4,300+k*5,1770-k*4,1500),180,360,fill=(62+k%3*16,44+k%3*12,36+k%3*9),width=2)
d.text((200,900),'Exit 24B',font=ImageFont.truetype('/System/Library/Fonts/Helvetica.ttc',90),fill=(240,240,235))
lin=lambda a:np.where(a<=.04045,a/12.92,((np.clip(a,0,1)+.055)/1.055)**2.4); srgb=lambda a:np.where(a<=.0031308,a*12.92,1.055*np.clip(a,1e-9,1)**(1/2.4)-.055)
base=lin(np.asarray(im.filter(ImageFilter.GaussianBlur(.8))).astype(float)/255)
M=np.array([[2.2,-.75,-.45],[-.12,1.36,-.24],[.02,-.95,1.93]]); MI=np.linalg.inv(M); cam=np.clip(base@MI.T,0,None); cam[...,0]/=1.5; cam[...,2]/=2.28   # a lamp
r2=((xx-RW/2)**2+(yy-RH/2)**2)/(1640**2+1232**2); cam/=(1+1.45*r2+3.33*r2**2-3.54*r2**3)[...,None]
def smear(a,px):
  n=max(1,int(round(px))); return sum(np.roll(a,(i//2,i),(0,1)) for i in range(n))/n
def raw(k,frames,gain):   # frames: exposure in thirtieths of a second
  dx,dy=int(9*math.sin(k*1.1)),int(7*math.cos(k*.8)); c=np.roll(smear(cam,4*frames),(dy,dx),(0,1))*frames*LIGHT*.012
  m=np.empty((RH,RW)); m[0::2,0::2]=c[0::2,0::2,1]; m[0::2,1::2]=c[0::2,1::2,0]; m[1::2,0::2]=c[1::2,0::2,2]; m[1::2,1::2]=c[1::2,1::2,1]
  e=rng.poisson(m*6000)+rng.normal(0,1.6,m.shape) if not SHORT else rng.poisson(m*6000*np.where((xx+yy)//2%2,1,161/2574/frames))+rng.normal(0,1.6,m.shape); dn=np.clip(np.round(64+e/6000*959*gain),0,1023).astype(np.uint16)
  q=dn.reshape(RH,RW//4,4); o=np.empty((RH,RW//4,5),np.uint8); o[...,:4]=q>>2; o[...,4]=(q[...,0]&3)|(q[...,1]&3)<<2|(q[...,2]&3)<<4|(q[...,3]&3)<<6
  return np.ascontiguousarray(o)
u8=lambda a:a.ctypes.data_as(C.c_void_p); F=C.c_float
class ToneO(C.Structure): _fields_=[(n,F) for n in('red','blue','digital','colour')]
class ToneN(C.Structure): _fields_=[(n,F) for n in('red','blue','digital','colour')]+[('front',C.c_uint32),('shade',F),('zoom',F)]
class AutoO(C.Structure): _fields_=[('exposure',C.c_uint32),('gain',C.c_uint32),('red',F),('blue',F),('digital',F),('frames',C.c_uint32),('fixed',C.c_uint32)]
class AutoN(C.Structure): _fields_=AutoO._fields_+[('front',C.c_uint32)]
class Look(C.Structure): _fields_=[(n,F) for n in('r','g','b','level','middle','blown')]
def rgb(l,c):
  h,w=l.shape; y=(l.astype(float)-16)/219; uv=np.repeat(np.repeat(c.reshape(h//2,w//2,2),2,0),2,1).astype(float)-128; b=uv[...,0]/224; r=uv[...,1]/224
  return np.clip(np.stack([y+1.5748*r,y-.1873*b-.4681*r,y+1.8556*b],-1),0,1)
def run(new,frames,n=22,W=W,H=H):
  lib=C.CDLL(S+('rnew' if new else 'rold')+'.dylib'); lib.s9raw_noise.restype=F
  a=(AutoN if new else AutoO)(); 
  if new: a.front=1
  P=C.c_void_p; past=[np.zeros(W*H,np.uint16),np.zeros(W*H,np.uint16)]; pc=[np.zeros(W*H//2,np.uint16),np.zeros(W*H//2,np.uint16)]; sums=(C.c_int32*4000)(); no=[0.,0.]
  slow=int(2574*frames); ex,ga=1500,0
  for k in range(n):
    r=raw(k,ex/2574,1024/(1024-ga)); lk=Look(); lib.s9raw_measure(u8(r),RW,RH,line,C.byref(lk)); lib.s9raw_adjust(C.byref(a),C.byref(lk),ex,ga,2574,slow)
    more=min(max(math.log2(1024/(1024-ga))-2,0),2); t=(ToneN(a.red,a.blue,a.digital,1-more*.175,1,1-more/4) if new else ToneO(a.red,a.blue,a.digital,1-more/4))
    l=np.zeros((H,W),np.uint8); c=np.zeros((H//2,W),np.uint8); lib.s9raw_convert_rows(u8(r),RW,RH,line,C.byref(t),u8(l),W,u8(c),W,W,H,0,H,1)
    dx,dy=C.c_int(),C.c_int(); lib.s9raw_moved(sums,u8(l),W,W,H,C.byref(dx),C.byref(dy)); dx,dy=dx.value,dy.value; most=.75*math.sqrt(a.digital*1024/(1024-ga))
    for pl,pa,h,i,ddx,ddy in((l,past,H,0,dx,dy),(c,pc,H//2,1,int(dx/2)*2,int(dy/2))):
      o=np.zeros(512,np.uint32); lib.s9raw_steady(None if k==0 else u8(pa[k%2]),u8(pa[1-k%2]),ddx,ddy,F(no[i]),u8(o),u8(pl),W,W,h,0,h); no[i]=0 if k==0 else min(lib.s9raw_noise(u8(o)),most)
    if a.exposure: ex,ga=a.exposure,a.gain
  if new and no[0]>1.2:
    for ap in((1,2) if no[0]>TWICE else (1,)):
      o=np.zeros_like(l); lib.s9raw_smooth(u8(l),u8(o),W,W,H,1,ap,F(K_L*no[0]),0,H); l=o
    for ap in(1,2,4):
      o=np.zeros_like(c); lib.s9raw_smooth(u8(c),u8(o),W,W,H//2,2,ap,F(K_C*no[1]),0,H//2); c=o
  o=np.zeros_like(l); lib.s9raw_sharpen(u8(l),W,u8(o),W,W,H,F(no[0]*(.4 if new and no[0]>1.2 else 1)),0,H)
  print('new' if new else 'old','digital %.2f white %.2f %.2f level %.0f exposure %d gain %d noise %.1f %.1f'%(a.digital,a.red,a.blue,lk.level,ex,ga,no[0],no[1])); return rgb(o,c)[::-1,::-1]
K_L,K_C,TWICE=.7,.9,4   # LEFT_BRIGHT and LEFT_COLOUR in s9cam.m
if __name__=='__main__':
  T=np.asarray(im.crop((0,(RH-RW*9//16)//2,RW,(RH+RW*9//16)//2)).resize((W,H),Image.LANCZOS))/255.
  old,new=run(0,2),run(1,1.25)
  Image.fromarray((np.concatenate([old,new,T],0)*255).astype(np.uint8)).save(S+'selfie.png')
  q=(slice(150,470),slice(440,840)); Image.fromarray((np.concatenate([o[q] for o in(old,new,T)],1)*255).astype(np.uint8)).save(S+'face.png')
