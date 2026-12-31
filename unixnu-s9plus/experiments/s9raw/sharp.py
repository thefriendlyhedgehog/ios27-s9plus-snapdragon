# How much fine detail s9raw.c keeps, old against new, on a made-up scene (print, texture, a zone plate) in three lights. usage: sharp.py DIR [front],
# where DIR has rold.dylib and rnew.dylib: cc -O3 -shared -I UniXNU-star2qlte/package/s9tools .../s9raw.c -o DIR/rnew.dylib
import numpy as np, ctypes as C, sys, time
from PIL import Image, ImageDraw, ImageFont, ImageFilter
S=sys.argv[1]+'/'; RW,RH=(2640,1980) if sys.argv[2:]==['front'] else (2016,1512); line=RW*5//4
K=2
im=Image.new('RGB',(RW*K,RH*K),(150,140,125)); d=ImageDraw.Draw(im); F=lambda n:ImageFont.truetype('/System/Library/Fonts/Helvetica.ttc',n*K)
R=lambda x0,y0,x1,y1,c:d.rectangle((x0*K,y0*K,x1*K,y1*K),fill=c)
R(120,240,1000,800,(236,234,228))
for i,n in enumerate((44,32,24,18,14,11)): d.text((150*K,(260+i*62)*K),'Sharp small print 0123456789 Il1| edges',font=F(n),fill=(20,20,20))
for i,c in enumerate([(180,50,50),(50,150,60),(40,70,170),(230,200,40),(200,140,110),(128,128,128),(60,60,60)]): R(1100+110*i,260,1200+110*i,400,c)
for i in range(16): d.line(((1100+i*45)*K,430*K,(1060+i*45+30)*K,640*K),fill=(240,240,240) if i%2 else (10,10,10),width=4*K)
yy,xx=np.mgrid[0:RH*K,0:RW*K]; a=np.asarray(im).astype(float)
# zone plate: up to one line pair in 2 raw pixels at its edge
cx,cy,rad=1450*K,960*K,280*K; r2=((xx-cx)**2+(yy-cy)**2); z=127+110*np.cos(np.pi*r2/(2*rad*K)*1.0); m=r2<rad*rad; a[m]=z[m][:,None]
rng=np.random.default_rng(1); tex=rng.normal(0,1,(RH*K,RW*K)); tex=np.asarray(Image.fromarray(((tex-tex.min())/(np.ptp(tex))*255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(1.6*K/2))).astype(float); tex=(tex-tex.mean())/tex.std()
q=(slice(850*K,1300*K),slice(120*K,1000*K)); a[q]=np.array((90,120,60))+tex[q][:,:,None]*22
lin=lambda a:np.where(a<=.04045,a/12.92,((np.clip(a,0,1)+.055)/1.055)**2.4); srgb=lambda a:np.where(a<=.0031308,a*12.92,1.055*np.clip(a,1e-9,1)**(1/2.4)-.055)
hi=lin(np.clip(a,0,255)/255)
M=np.array([[390,-110,-24],[-46,358,-56],[-10,-118,384]])/256.; MI=np.linalg.inv(M)
def blur(x,s):
  n=int(3*s+1); k=np.exp(-np.arange(-n,n+1)**2/(2*s*s)); k/=k.sum()
  for ax in(0,1): x=np.apply_along_axis(lambda v:np.convolve(v,k,'same'),ax,x)
  return x
hb=np.stack([blur(hi[...,i],.45*K) for i in range(3)],-1)      # the lens
base=hb.reshape(RH,K,RW,K,3).mean((1,3))
def raw(bright,gain,seed):
  r=np.random.default_rng(seed); c=np.clip(base@MI.T,0,None)*bright; c[...,0]/=1.9; c[...,2]/=1.6
  m=np.empty((RH,RW)); m[0::2,0::2]=c[0::2,0::2,1]; m[0::2,1::2]=c[0::2,1::2,0]; m[1::2,0::2]=c[1::2,0::2,2]; m[1::2,1::2]=c[1::2,1::2,1]
  e=r.poisson(m*6000)+r.normal(0,1.6,m.shape); dn=np.clip(np.round(64+e/6000*959*gain),0,1023).astype(np.uint16)
  q=dn.reshape(RH,RW//4,4); o=np.empty((RH,RW//4,5),np.uint8); o[...,:4]=q>>2; o[...,4]=(q[...,0]&3)|(q[...,1]&3)<<2|(q[...,2]&3)<<4|(q[...,3]&3)<<6
  return np.ascontiguousarray(o)
p=lambda a:a.ctypes.data_as(C.POINTER(C.c_uint8))
class Tone(C.Structure): _fields_=[(n,C.c_float) for n in('red','blue','digital','colour')]+[('front',C.c_uint32),('shade',C.c_float),('zoom',C.c_float)]   # an older library reads only the first four
libs={n:C.CDLL(S+f) for n,f in(('old','rold.dylib'),('new','rnew.dylib'))}
def conv(n,r,t,W,H):
  l=np.zeros((H,W),np.uint8); c=np.zeros((H//2,W),np.uint8); libs[n].s9raw_convert_rows(p(r),RW,RH,line,C.byref(t),p(l),W,p(c),W,W,H,0,H,0); return l,c
def sharpen(n,l,W,H,noise):
  o=np.zeros_like(l); libs[n].s9raw_sharpen(p(l),W,p(o),W,W,H,C.c_float(noise),0,H); return o
def rgb(l,c,W,H):
  y=(l.astype(float)-16)/219; uv=np.repeat(np.repeat(c.reshape(H//2,W//2,2),2,0),2,1).astype(float)-128; b=uv[...,0]/224; r=uv[...,1]/224
  return np.clip(np.stack([y+1.5748*r,y-.1873*b-.4681*r,y+1.8556*b],-1),0,1)
def truth(W,H):
  st=RW/W; top=(RH-H*st)/2; out=[]
  im=Image.fromarray((srgb(base)*255).astype(np.uint8)); return np.asarray(im.resize((W,H),Image.LANCZOS,box=(0,top,RW,top+H*st)))/255.
def psnr(a,b): return 10*np.log10(1/np.mean((a-b)**2))
def detail(o,T,box):   # how much of the true fine detail is there: slope of high-pass(out) on high-pass(true)
  def f(a):
    y=a.mean(-1); k=np.ones(5)/5; b=y
    for ax in(0,1): b=np.apply_along_axis(lambda v:np.convolve(v,k,'same'),ax,b)
    return (y-b)[box]
  x,y=f(T).ravel(),f(o).ravel(); return (x*y).sum()/(x*x).sum(), np.corrcoef(x,y)[0,1]
if __name__=='__main__':
  rows=[]
  for W,H in((1920,1080),(1280,720)):
    T=truth(W,H); s=W/RW; top=(RH-H/s)/2; B=lambda x0,y0,x1,y1:(slice(int((y0-top)*s),int((y1-top)*s)),slice(int(x0*s),int(x1*s)))
    for nm,br,g,dg,col in(('day',1,1,1,1),('indoor',.12,8,1,.75),('dark',.02,16,3,.5)):
      r=raw(br,g,3); t=Tone(1.9,1.6,dg,col)
      for n in libs:
        l,c=conv(n,r,t,W,H); o=rgb(l,c,W,H); o2=rgb(sharpen(n,l,W,H,0 if nm=='day' else 3 if nm=='indoor' else 8),c,W,H)
        print(W,nm,n,'PSNR %.1f'%psnr(o,T),'texture %.2f (r %.2f)'%detail(o,T,B(130,860,990,1290)),'print %.2f (r %.2f)'%detail(o,T,B(130,380,990,640)),'colour error in zone plate %.4f'%np.abs(o[B(1180,700,1720,1230)]-o[B(1180,700,1720,1230)].mean(-1,keepdims=True)).mean())
        if W==1920 and nm!='dark': rows.append((nm,n,o2))
      if W==1920 and nm!='dark': rows.append((nm,'true',T))
  s=1920/2016; q=(slice(170,420),slice(110,700)); z=(slice(560,960),slice(1120,1640))
  Image.fromarray((np.concatenate([np.concatenate([o[q] for m,n,o in rows if m==k],0) for k in('day','indoor')],1)*255).astype(np.uint8)).save(S+'text.png')
  Image.fromarray((np.concatenate([o[z] for m,n,o in rows if m=='day'],1)*255).astype(np.uint8)).save(S+'zone.png')
