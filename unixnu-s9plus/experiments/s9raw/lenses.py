# The main lens and the telephoto on the same made-up room at the same zoom, in the dark: which is nearer to the truth, and with how much smoothing?
# usage: lenses.py DIR [LIGHT...], where DIR has rnew.dylib (see sharp.py); LIGHT as s9raw_lens has it for the main lens (32: its most, 1/15 s at full
# gain) -> numbers, and DIR/lenses.png: a row for each zoom, main lens, telephoto, truth. Of the same thing the telephoto's pixels get 1/5.1 the light
# (openings 1.5 and 2.4, pixels of 1.4 and 1.0 um) at 1.97 times the size.
import sys,os
sys.argv[1]=sys.argv[1].rstrip('/'); src=open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'zoomed.py')).read(); exec(src[:src.index("im=Image.new")]); D=sys.argv[1]+'/'
exec(src[src.index("def raw("):src.index("rms=")])
def scene(scale):
  k=4; im=Image.new('RGB',(RW*k//2,RH*k//2),(120,112,100)); d=ImageDraw.Draw(im); cx,cy=im.size[0]//2,im.size[1]//2; q=lambda v:v*k/2/1.97*scale/1   # in the main lens's pixels
  for i in range(-60,60): d.rectangle((cx+q(i*23),cy-q(95),cx+q(i*23+18),cy-q(20)),fill=[(120,60,50),(60,90,120),(190,170,110),(70,110,70),(210,205,195),(95,70,110),(60,60,65)][i%7])
  y=-14
  for s in(30,17,11,7,5):
    d.text((cx-q(115),cy+q(y)),'Exit 24B daylight Exit 24B daylight',font=ImageFont.truetype('/System/Library/Fonts/Helvetica.ttc',max(q(s),1)),fill=(235,235,230)); y+=s*1.25
  a=np.asarray(im.filter(ImageFilter.GaussianBlur(k/2*.7)).resize((RW,RH),Image.BOX)).astype(float)/255; a=a**2.2; a[...,0]/=1.5; a[...,2]/=1.73; return a
MAIN,TELE=scene(1.97),scene(1.97*1.97); SHAKE=3; CAM=MAIN; cam=MAIN
rms=lambda a,b:float(np.sqrt(((a.astype(float)-b)**2).mean())); rows=[]
def one(lens,zoom,light,rounds,lb,lc,noisy=True):
  global CAM; CAM=TELE if lens==2 else MAIN; full=.0078*(32/light)   # at 32 the average is about where s9raw_adjust wants it
  e=full*10/(5.1 if lens==2 else 1); dig=min(max(light/32*(5.1 if lens==2 else 1),1),8); z=zoom/(1.97 if lens==2 else 1); cap=lib.s9raw_louder(F(zoom))
  l,c,no=pictures(z,e,16,dig,noisy,cap); return smooth(l,c,no,[1<<i for i in range(rounds)],[1<<i for i in range(rounds)],lb,lc)+(no,dig)
lib.s9raw_louder.restype=F
for light in [float(x) for x in sys.argv[2:]] or[8,32,48]:
  for zoom in(2,3,5):
    t=one(2,zoom,light,0,1,1,False); a=one(1,zoom,light,lib.s9raw_rounds(F(zoom)),.9,1.1); s='light %g zoom %g: main %.1f/%.1f; tele'%(light,zoom,rms(a[0],t[0]),rms(a[1],t[1])); best=None
    for r,lb in((0,1),(3,.9),(4,.9),(4,1.2)):
      b=one(2,zoom,light,r,lb,lb*1.2); v=rms(b[0],t[0]); s+=' r%d*%g %.1f/%.1f'%(r,lb,v,rms(b[1],t[1])); best=(v,b) if best is None or v<best[0] else best
    print(s+' brightened %.1f level %d/%d'%(b[3],a[0].mean(),t[0].mean())); rows.append(np.concatenate([rgb(x[0],x[1])[130:590,300:980] for x in(a,best[1],t)],1))
Image.fromarray(np.concatenate(rows[-6:-3] if len(rows)>3 else rows,0)).save(D+'lenses.png')
