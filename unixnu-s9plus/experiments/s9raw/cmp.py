exec(open('/private/tmp/claude-501/s/325980028727/scratchpad/sim.py').read())
def truth(t=None):
  st=RW/W; top=(RH-H*st)/2; a=Image.fromarray((srgb(scene(t))*255).astype(np.uint8)).crop((0,int(top),RW,int(top+H*st))).resize((W,H),Image.BOX); return np.asarray(a)/255.
def psnr(a,b): return 10*np.log10(1/np.mean((a-b)**2))
rows=[]
for nm,br,g in(('day',1.0,1),('indoor',.10,10),('dark',.012,16)):
  a=min(1/(br*g),6) ; rs=[raw(scene(None),br,g) for _ in range(14)]
  k0,k1=look(old,rs[0]),look(new,rs[0]); f=lambda k:(max(1,min(3.2,k.g/max(k.r,.1))),max(1,min(3.2,k.g/max(k.b,.1))))
  T=truth(); o=rgb(*conv_old(rs[-1],1.9,1.6))
  t=Tone(1.9,1.6,a,1.0 if g<10 else .8 if g<16 else .5); P=Past()
  for r in rs: n=P.go(*conv_new(r,t))
  one=rgb(*conv_new(rs[-1],t)); n=rgb(*n)
  print(nm,'level old %.1f new %.1f'%(k0.level,k1.level),'wb seen old %.2f/%.2f new %.2f/%.2f (true 1.90/1.60)'%(f(k0)+f(k1)),'digital %.1f'%a,'PSNR old %.1f new one frame %.1f steady %.1f'%(psnr(o,T),psnr(one,T),psnr(n,T)),'noise est %.1f/%.1f'%(P.nl,P.nc))
  q=(slice(150,470),slice(110,750)); rows.append(np.concatenate([o[q],n[q],T[q]],1))
Image.fromarray((np.concatenate(rows,0)*255).astype(np.uint8)).save(S+'cmp.png')
# movement: a block going 30 raw pixels a frame, dark
P=Past(); t=Tone(1.9,1.6,5,.5)
for i in range(12): n=P.go(*conv_new(raw(scene(i),.012,16),t))
Image.fromarray((rgb(*n)[380:620,100:900]*255).astype(np.uint8)).save(S+'mov.png')
