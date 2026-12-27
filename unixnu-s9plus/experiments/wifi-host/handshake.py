#!/usr/bin/env python3
"""Runs Sdm845Wifi.cpp's own WPA2 handshake code on the Mac against a small made-up access point, with a made-up network and key.
   python3 -I experiments/wifi-host/handshake.py       (from unixnu-s9plus; needs clang++)
Checks the published vectors, then message 1-4, a repeated message 3, a replay, a wrong key and a group rekey."""
import pathlib, subprocess, sys, tempfile
src = pathlib.Path(__file__).resolve().parents[2] / 'UniXNU-star2qlte/package/Sdm845Wifi.cpp'
t = src.read_text()
def cut(a, b):
    i = t.index(a); return t[i:t.index(b, i)]
crypto = cut('// HMAC-SHA1, the 802.11i PRF', '// The data path. RX: 256 buffers').replace('\n}\n\n}\n', '\n}\n')
wpa = cut('// WPA2: the 4-way handshake and group rekeys', 'void onJoinEvent(uint32_t type, uint32_t status, uint32_t reason, uint16_t flags)\n{')
# the chip's side: the key install and the frame's way out are recorded instead
i = wpa.index('int setKey('); j = wpa.index('// Sends an EAPOL-Key frame', i)
wpa = wpa[:i] + 'int setKey(unsigned index,const uint8_t*key,const uint8_t*ea,uint32_t flags,const uint8_t*rsc);\n' + wpa[j:]
pmk = cut('extern "C" void s9wl_derive_pmk', 'extern "C" int s9wl_connect')
code = r'''
#include <CommonCrypto/CommonCrypto.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>
#include <stdio.h>
#include <stdlib.h>
#define SHA1_CTX CC_SHA1_CTX
#define SHA1Init CC_SHA1_Init
#define SHA1Update(c,d,n) CC_SHA1_Update(c,d,(CC_LONG)(n))
#define SHA1Final(o,c) CC_SHA1_Final(o,c)
#define IOLog(...) ((void)0)
struct aes_decrypt_ctx{uint8_t k[16];};
static void aes_decrypt_key128(const uint8_t*k,aes_decrypt_ctx*c){memcpy(c->k,k,16);}
static void aes_decrypt_cbc(const uint8_t*in,const uint8_t*,unsigned n,uint8_t*out,aes_decrypt_ctx*c){size_t m;uint8_t o[16];CCCrypt(kCCDecrypt,kCCAlgorithmAES,0,c->k,16,0,in,16*n,o,16,&m);memcpy(out,o,16);}
static void read_random(void*p,unsigned n){arc4random_buf(p,n);}
static uint64_t nowUs(){return 0;} static void pollTx(){} static void IOSleep(int){}
uint8_t gPmk[32],gMac[6]={2,1,2,3,4,5},gAp[6]; volatile uint32_t gTxDonePkt; bool gStation=true;
uint8_t out[512]; size_t outLen; unsigned sent;
bool txFrame(const uint8_t*f,size_t n,uint32_t*pkt=nullptr){memcpy(out,f,n);outLen=n;sent++;if(pkt){*pkt=7;gTxDonePkt=7;}return true;}
''' + crypto + wpa + pmk + r'''
struct {unsigned n,index[8];uint8_t key[8][16];} keys;
int setKey(unsigned index,const uint8_t*key,const uint8_t*,uint32_t,const uint8_t*){keys.index[keys.n]=index;memcpy(keys.key[keys.n++],key,16);return 0;}
static int bad; static void check(const char*n,bool ok){printf("%-58s %s\n",n,ok?"ok":"FAILED");bad+=!ok;}
static const uint8_t ap[6]={2,0xaa,0xbb,0xcc,0xdd,0xee}; static uint8_t apPmk[32],an[32],ptk[48],gtk[16]; static uint64_t counter=1;
static void wrap(const uint8_t kek[16],const uint8_t*in,size_t n,uint8_t*o){size_t got=n+8;CCSymmetricKeyWrap(kCCWRAPAES,CCrfc3394_iv,CCrfc3394_ivLen,kek,16,in,n,o,&got);}
static void send(uint16_t info,const uint8_t*nonce,const uint8_t*d,uint16_t dn,uint64_t c){
  uint8_t e[400]={};unsigned b=95+dn;e[0]=2;e[1]=3;e[2]=b>>8;e[3]=b;e[4]=2;e[5]=info>>8;e[6]=info;e[8]=16;
  for(int i=0;i<8;i++)e[9+i]=c>>(56-8*i); if(nonce)memcpy(e+17,nonce,32); e[97]=dn>>8;e[98]=dn;if(dn)memcpy(e+99,d,dn);
  if(info&0x100){const uint8_t*p[1]={e};size_t l[1]={(size_t)4+b};uint8_t m[20];hmacSha1(ptk,16,p,l,1,m);memcpy(e+81,m,16);}
  onEapol(e,4+b,ap);}
static void message1(){arc4random_buf(an,32);send(0x008a,an,0,0,counter++);}
static bool message2(const uint8_t*rsn,unsigned rn){   // what an access point does with it
  const uint8_t*e=out+14,*sn=e+17;uint8_t d[76];bool af=memcmp(ap,gMac,6)<0,nf=memcmp(an,sn,32)<0;
  memcpy(d,af?ap:gMac,6);memcpy(d+6,af?gMac:ap,6);memcpy(d+12,nf?an:sn,32);memcpy(d+44,nf?sn:an,32);
  prf(apPmk,32,"Pairwise key expansion",d,76,ptk,48);
  uint8_t c[400];size_t n=outLen-14;memcpy(c,e,n);bzero(c+81,16);const uint8_t*p[1]={c};size_t l[1]={n};uint8_t m[20];hmacSha1(ptk,16,p,l,1,m);
  return !memcmp(m,e+81,16)&&e[97]==0&&e[98]==rn&&!memcmp(e+99,rsn,rn);}
static void message3(uint64_t c,unsigned id,uint16_t info=0x13ca){uint8_t d[48]={0x30,0x14,1,0,0,0x0f,0xac,4,1,0,0,0x0f,0xac,4,1,0,0,0x0f,0xac,2,0,0,0xdd,0x16,0,0x0f,0xac,1,(uint8_t)id,0},w[56];
  memcpy(d+30,gtk,16);d[46]=0xdd;wrap(ptk+16,d,48,w);send(info,an,w,56,c);}
static void reset(){bzero(&gWpa,sizeof gWpa);bzero(&keys,sizeof keys);gJoin=kJoinLink;sent=0;}
int main(){
  uint8_t k[32];static const uint8_t want[32]={0xf4,0x2c,0x6f,0xc5,0x2d,0xf0,0xeb,0xef,0x9e,0xbb,0x4b,0x90,0xb3,0x8a,0x5f,0x90,0x2e,0x83,0xfe,0x1b,0x13,0x5a,0x70,0xe2,0x3a,0xed,0x76,0x2e,0x97,0x10,0xa1,0x2e};
  s9wl_derive_pmk((const uint8_t*)"password",8,(const uint8_t*)"IEEE",4,k);check("802.11i's passphrase vector",!memcmp(k,want,32));
  s9wl_derive_pmk((const uint8_t*)"made-up key",11,(const uint8_t*)"made-up net",11,apPmk);memcpy(gPmk,apPmk,32);arc4random_buf(gtk,16);
  reset();message1();check("message 2: MIC and our RSN element",sent==1&&message2(kRsnIe,sizeof kRsnIe));
  const uint64_t c3=counter++;message3(c3,1);
  check("message 4 sent, joined",sent==2&&gJoin==kJoinKeys&&gWpa.keysIn);
  check("the pairwise and group keys are the access point's",keys.n==2&&!memcmp(keys.key[0],ptk+32,16)&&!memcmp(keys.key[1],gtk,16)&&keys.index[1]==1);
  message3(counter++,1);check("a repeated message 3 is answered, no key goes in again",sent==3&&keys.n==2);
  message3(c3,1);check("an older frame is dropped",sent==3&&keys.n==2);
  gJoin=kJoinUp;arc4random_buf(gtk,16);{uint8_t d[24]={0xdd,0x16,0,0x0f,0xac,1,2,0},w[32];memcpy(d+8,gtk,16);wrap(ptk+16,d,24,w);send(0x1382,0,w,32,counter++);}
  check("a group rekey is answered and installed",sent==4&&keys.n==3&&keys.index[2]==2&&!memcmp(keys.key[2],gtk,16)&&gJoin==kJoinUp);
  message1();check("a pairwise rekey starts while joined",sent==5&&message2(kRsnIe,sizeof kRsnIe));message3(counter++,1);
  check("and puts new keys in, still joined",keys.n==5&&!memcmp(keys.key[3],ptk+32,16)&&gJoin==kJoinUp);
  reset();memcpy(gSentRsn,kRsnIe,sizeof kRsnIe);gSentRsn[20]=0x0c;gSentRsnLen=sizeof kRsnIe;message1();
  check("message 2 repeats the element the firmware sent",message2(gSentRsn,gSentRsnLen));gSentRsnLen=0;
  reset();gPmk[0]^=1;message1();check("a wrong key fails at the access point",!message2(kRsnIe,sizeof kRsnIe));message3(counter++,1);
  check("and nothing is installed",keys.n==0&&gWpa.micBad==1&&gJoin==kJoinLink);
  return bad!=0;}
'''
with tempfile.TemporaryDirectory() as d:
    p = pathlib.Path(d); (p / 't.cpp').write_text(code)
    subprocess.run(['clang++', '-std=c++17', '-w', '-g', '-fsanitize=address,undefined', '-fno-sanitize=alignment', '-o', p / 't', p / 't.cpp'], check=True)
    sys.exit(subprocess.run([p / 't']).returncode)
