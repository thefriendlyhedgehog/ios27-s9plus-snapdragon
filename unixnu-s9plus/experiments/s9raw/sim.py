import numpy as np, ctypes as C, time
from PIL import Image, ImageDraw, ImageFont
S='/private/tmp/claude-501/s/325980028727/scratchpad/'
W,H,RW,RH=1280,720,2016,1512; line=RW*5//4
im=Image.open(S+'sc.png').convert('RGB'); k=max(RW/im.width,RH/im.height); im=im.resize((int(im.width*k)+1,int(im.height*k)+1)).crop((0,0,RW,RH)); d=ImageDraw.Draw(im)
f=ImageFont.truetype('/System/Library/Fonts/Helvetica.ttc',44); f2=ImageFont.truetype('/System/Library/Fonts/Helvetica.ttc',24)
d.rectangle((200,300,1000,760),fill=(236,234,228)); 
for i,t in enumerate(('The quick brown fox','jumps over the lazy dog')): d.text((230,320+60*i),t,font=f,fill=(20,20,20))
for i in range(4): d.text((230,460+34*i),'Small print, 0123456789 Il1| edges',font=f2,fill=(30,30,30))
for i,c in enumerate([(180,50,50),(50,150,60),(40,70,170),(230,200,40),(200,140,110),(128,128,128),(60,60,60)]): d.rectangle((1100+110*i,300,1200+110*i,440),fill=c)
for i in range(14): d.line((1150+i*50,520,1100+i*50+30,760),fill=(240,240,240) if i%2 else (10,10,10),width=5)
def lin(a): a=a/255.; return np.where(a<=.04045,a/12.92,((a+.055)/1.055)**2.4)
def srgb(a): a=np.clip(a,0,1); return np.where(a<=.0031308,a*12.92,1.055*a**(1/2.4)-.055)
M=np.array([[390,-110,-24],[-46,358,-56],[-10,-118,384]])/256.; MI=np.linalg.inv(M)
base=lin(np.asarray(im).astype(float)); rng=np.random.default_rng(1)
def scene(t):
  if t is None: return base
  a=base.copy(); x=300+int(t*30); a[900:1100,x:x+200]=(.6,.25,.05); return a
def raw(sc,bright,gain):
  c=np.clip(sc@MI.T,0,None)*bright; c[...,0]/=1.9; c[...,2]/=1.6
  m=np.empty((RH,RW)); m[0::2,0::2]=c[0::2,0::2,1]; m[0::2,1::2]=c[0::2,1::2,0]; m[1::2,0::2]=c[1::2,0::2,2]; m[1::2,1::2]=c[1::2,1::2,1]
  e=rng.poisson(np.clip(m,0,None)*6000)+rng.normal(0,1.6,m.shape); dn=np.clip(np.round(64+e/6000*959*gain),0,1023).astype(np.uint16)
  q=dn.reshape(RH,RW//4,4); o=np.empty((RH,RW//4,5),np.uint8); o[...,:4]=q>>2; o[...,4]=(q[...,0]&3)|(q[...,1]&3)<<2|(q[...,2]&3)<<4|(q[...,3]&3)<<6
  return np.ascontiguousarray(o)
u8=C.POINTER(C.c_uint8); p=lambda a:a.ctypes.data_as(u8)
class Tone(C.Structure): _fields_=[(n,C.c_float) for n in('red','blue','digital','colour')]
class Look(C.Structure): _fields_=[(n,C.c_float) for n in('r','g','b','level','blown')]
old=C.CDLL(S+'rold.dylib'); new=C.CDLL(S+'rnew.dylib'); new.s9raw_noise.restype=C.c_float
def rgb(l,c):
  y=(l.astype(float)-16)/219; uv=np.repeat(np.repeat(c.reshape(H//2,W//2,2),2,0),2,1).astype(float)-128; b=uv[...,0]/224; r=uv[...,1]/224
  return np.clip(np.stack([y+1.5748*r,y-.1873*b-.4681*r,y+1.8556*b],-1),0,1)
def conv_old(r,red,blue):
  l=np.zeros((H,W),np.uint8); c=np.zeros((H//2,W),np.uint8)
  old.s9raw_convert_rows(p(r),RW,RH,line,C.c_float(red),C.c_float(blue),p(l),W,p(c),W,W,H,0,H,0); return l,c
def conv_new(r,t):
  l=np.zeros((H,W),np.uint8); c=np.zeros((H//2,W),np.uint8)
  new.s9raw_convert_rows(p(r),RW,RH,line,C.byref(t),p(l),W,p(c),W,W,H,0,H,0); return l,c
class Past:
  def __init__(s): s.l=np.zeros((H,W),np.uint16); s.c=np.zeros((H//2,W),np.uint16); s.first=True; s.nl=s.nc=0.
  def go(s,l,c):
    if s.first: s.l[:]=l.astype(np.uint16)*16; s.c[:]=c.astype(np.uint16)*16; s.first=False; return l,c
    for pl,pa,h,k in((l,s.l,H,'nl'),(c,s.c,H//2,'nc')):
      o=np.zeros(512,np.uint32); new.s9raw_steady(pa.ctypes.data_as(C.POINTER(C.c_uint16)),C.c_float(getattr(s,k)),o.ctypes.data_as(C.POINTER(C.c_uint32)),p(pl),W,W,0,h); setattr(s,k,new.s9raw_noise(o.ctypes.data_as(C.POINTER(C.c_uint32))))
    return l,c
def look(lib,r):
  k=Look(); lib.s9raw_measure(p(r),RW,RH,line,C.byref(k)); return k
