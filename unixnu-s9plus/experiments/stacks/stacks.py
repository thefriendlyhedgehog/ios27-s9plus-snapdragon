import socket,json,sys,struct,re
s=socket.create_connection(('127.0.0.1',12345),20); s.settimeout(40); buf=b''
def rd():
    global buf
    while True:
        i=buf.find(b'$'); j=buf.find(b'#',i+1) if i>=0 else -1
        if i>=0 and j>=0 and len(buf)>=j+3:
            p=buf[i+1:j]; buf=buf[j+3:]; 
            if ack: s.send(b'+')
            return p
        x=s.recv(1<<20)
        if not x: raise EOFError
        buf+=x
ack=True
def cmd(c):
    if isinstance(c,str): c=c.encode()
    s.send(b'$'+c+b'#%02x'%(sum(c)&255)); return rd()
def unesc(p):
    o=bytearray(); i=0
    while i<len(p):
        if p[i]==0x7d: o.append(p[i+1]^0x20); i+=2
        elif p[i]==0x2a and o: o+=bytes([o[-1]])*(p[i+1]-29); i+=2
        else: o.append(p[i]); i+=1
    return bytes(o)
s.send(b'+'); r=cmd('QStartNoAckMode'); ack=False; cmd('QThreadSuffixSupported')
sc=unesc(cmd('jGetSharedCacheInfo:{}')); 
ti=json.loads(unesc(cmd('jThreadsInfo')))
def mem(a,n):
    r=cmd('m%x,%x'%(a,n)); 
    return b'' if r[:1]==b'E' or not r else bytes.fromhex(unesc(r).decode())
M=0x7fffffffff
le=lambda h:struct.unpack('<Q',bytes.fromhex(h))[0]
out={'sc':json.loads(sc) if sc[:1]==b'{' else sc.decode(errors='replace'),'threads':[]}
regs=None
for t in ti:
    def reg(n):
        r=unesc(cmd('p%x;thread:%x;'%(n,t['tid']))).decode(errors='replace')
        return le(r[:16]) if re.fullmatch('[0-9a-f]{16,}',r) else 0
    if t is ti[0]: print(t.keys(), unesc(cmd('qRegisterInfo1d')), unesc(cmd('qRegisterInfo20')), unesc(cmd('p1d;thread:%x;'%t['tid'])))
    fp=reg(29)&M; lr=reg(30); pc=reg(32)
    fr=[pc,lr&M]; n=0
    while fp and n<40:
        b=mem(fp&M,16)
        if len(b)<16: break
        fp,ra=struct.unpack('<QQ',b); fr.append(ra&M); n+=1
    out['threads'].append({'tid':t['tid'],'name':t.get('name'),'qname':t.get('qname'),'frames':fr})
li=unesc(cmd('jGetLoadedDynamicLibrariesInfos:{"fetch_all_solibs":true,"report_load_commands":false}'))
try: out['images']=[(i['load_address'],i['pathname']) for i in json.loads(li)['images']]
except Exception as e: out['images']=[]; out['err']=str(e)+li[:200].decode(errors='replace')
json.dump(out,open(sys.argv[1],'w')); print(len(out['threads']),'threads',len(out['images']),'images',str(out['sc'])[:200],out.get('err'))
s.send(b'$D#44'); 
