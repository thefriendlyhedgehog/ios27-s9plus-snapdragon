# A made-up dim room through the rear camera's way at a zoom (s9raw.c as s9cam.m uses it): what each way of smoothing leaves of the noise, against the
# same picture without any. usage: zoomed.py DIR, where DIR has rnew.dylib (see sharp.py) -> numbers, and DIR/zoomed.png: as it was, smoothed, clean
import numpy as np, ctypes as C, sys, math
from PIL import Image, ImageDraw, ImageFilter, ImageFont
S=sys.argv[1]+'/'; RW,RH=2016,1512; line=RW*5//4; W,H=1280,720; F=C.c_float
lib=C.CDLL(S+'rnew.dylib'); lib.s9raw_noise.restype=F; u8=lambda a:a.ctypes.data_as(C.c_void_p)
class Tone(C.Structure): _fields_=[(n,F) for n in('red','blue','digital','colour')]+[('front',C.c_uint32),('shade',F),('zoom',F)]
im=Image.new('RGB',(RW,RH),(120,112,100)); d=ImageDraw.Draw(im); cx,cy=RW//2,RH//2
for i in range(-14,14): d.rectangle((cx+i*46,cy-190,cx+i*46+36,cy-40),fill=[(120,60,50),(60,90,120),(190,170,110),(70,110,70),(210,205,195),(95,70,110),(60,60,65)][i%7])
for i,s in enumerate((60,34,22,14)): d.text((cx-230,cy-20+i*52),'Exit 24B daylight',font=ImageFont.truetype('/System/Library/Fonts/Helvetica.ttc',s),fill=(235,235,230))
cam=(np.asarray(im.filter(ImageFilter.GaussianBlur(.7))).astype(float)/255)**2.2; cam[...,0]/=1.5; cam[...,2]/=1.73; CAM=cam; SHAKE=0
def raw(rng,light,gain,k=None):
  global cam
  at=(0,0) if k is None else (round(SHAKE*math.cos(k*.8)),round(SHAKE*1.3*math.sin(k*1.1))); cam=np.roll(CAM,at,(0,1)); m=np.empty((RH,RW)); m[0::2,0::2]=cam[0::2,0::2,1]; m[0::2,1::2]=cam[0::2,1::2,0]; m[1::2,0::2]=cam[1::2,0::2,2]; m[1::2,1::2]=cam[1::2,1::2,1]
  e=m*light*6000
  if rng is not None: e=rng.poisson(e)+rng.normal(0,1.6,m.shape)
  q=np.clip(np.round(64+e/6000*959*gain),0,1023).astype(np.uint16).reshape(RH,RW//4,4); o=np.empty((RH,RW//4,5),np.uint8); o[...,:4]=q>>2
  o[...,4]=(q[...,0]&3)|(q[...,1]&3)<<2|(q[...,2]&3)<<4|(q[...,3]&3)<<6; return np.ascontiguousarray(o)
def pictures(zoom,light,gain,digital,noisy,cap=1,n=11):
  rng=np.random.default_rng(3); past=[np.zeros(W*H,np.uint16) for _ in(0,1)]; pc=[np.zeros(W*H//2,np.uint16) for _ in(0,1)]; no=[0.,0.]; sums=(C.c_int32*4000)(); more=min(max(math.log2(gain)-2,0),2)
  for k in range(n if noisy else 1):
    r=raw(rng if noisy else None,light,gain,k if noisy else 10); t=Tone(1.5,1.73,digital,1-more/4,0,1-more/4,zoom); l=np.zeros((H,W),np.uint8); c=np.zeros((H//2,W),np.uint8)
    lib.s9raw_convert_rows(u8(r),RW,RH,line,C.byref(t),u8(l),W,u8(c),W,W,H,0,H,0)
    dx,dy=C.c_int(),C.c_int(); lib.s9raw_moved(sums,u8(l),W,W,H,C.byref(dx),C.byref(dy)); on=no[0]>1.5; dx,dy=dx.value*on,dy.value*on
    for pl,pa,h,i,ddx,ddy in((l,past,H,0,dx,dy),(c,pc,H//2,1,int(dx/2)*2,int(dy/2))):
      o=np.zeros(512,np.uint32); lib.s9raw_steady(None if k==0 else u8(pa[k%2]),u8(pa[1-k%2]),ddx,ddy,F(no[i]),u8(o),u8(pl),W,W,h,0,h); no[i]=0 if k==0 else min(lib.s9raw_noise(u8(o)),.75*cap*math.sqrt(digital*gain))
  return l,c,no
def smooth(l,c,no,ls,cs,kl,kc):
  for p,steps,h,pair,thr in((0,ls,H,1,kl*no[0]),(1,cs,H//2,2,kc*no[1])):
    a=(l,c)[p]
    for s in steps:
      o=np.zeros_like(a); lib.s9raw_smooth(u8(a),u8(o),W,W,h,pair,s,F(thr),0,h); a=o
    if p: c=a
    else: l=a
  return l,c
def rgb(l,c):
  y=(l.astype(float)-16)/219; uv=np.repeat(np.repeat(c.reshape(H//2,W//2,2),2,0),2,1).astype(float)-128; b=uv[...,0]/224; r=uv[...,1]/224
  return (np.clip(np.stack([y+1.5748*r,y-.1873*b-.4681*r,y+1.8556*b],-1),0,1)*255).astype(np.uint8)
rms=lambda a,b:float(np.sqrt(((a.astype(float)-b)**2).mean())); mid=(slice(H//4,3*H//4),slice(W//4,3*W//4)); flat=(slice(0,60),slice(200,1000))
lib.s9raw_louder.restype=F; rows=[]; SHAKE=5
for name,light,gain,digital in(('dim',.05,14,1),('dark',.012,16,3)):
  for zoom in(1,1.5,2,3,5):
    n=lib.s9raw_rounds(F(zoom)); steps=[1<<i for i in range(n)]; l0,c0,_=pictures(zoom,light,gain,digital,False); out=[]
    for a,cap in((((),(),1,1),1),((steps,steps,.9,1.1),lib.s9raw_louder(F(zoom)))):   # ZOOM_BRIGHT and ZOOM_COLOUR in s9cam.m
      l,c,no=pictures(zoom,light,gain,digital,True,cap); x,y=smooth(l,c,no,*a); out.append('%.1f/%.1f'%(rms(x,l0),rms(y,c0)))
      if zoom in(3,5): rows.append(rgb(x,y)[150:570,300:980])
    print('%s zoom %.1f: noise left in brightness/colours: before %s, now %s (%d rounds)'%(name,zoom,*out,n))
    if zoom in(3,5): rows.append(rgb(l0,c0)[150:570,300:980])
Image.fromarray(np.concatenate([np.concatenate(rows[i:i+3],1) for i in range(0,len(rows),3)],0)).save(S+'zoomed.png')
