// Disassembles a shader saved by xnu-ios27-shaderdump (turnip-shader-dump.patch): ir3dis FILE.ir3. Everything up to `shpe` is the
// preamble (once per draw); the rest runs per pixel. Build from UniXNU/, after build-turnip-darwin.py --target host:
//   M=.cache/mesa-work B=build/mesa-tu; cc -w -I$M/src -I$M/include -I$B/src -I$B/src/freedreno/isa -I$M/src/freedreno/isa \
//     -I$M/src/compiler/isaspec ../unixnu-s9plus/experiments/scroll/ir3dis.c $M/src/compiler/isaspec/isaspec.c \
//     $(find $B/src -name '*.a' | grep -E 'ir3decode|libmesa_util|isaspec|c11') -lz -lc++ -o ir3dis
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include "ir3-isa.h"
int main(int c,char**v){FILE*f=fopen(v[1],"rb");fseek(f,0,2);long n=ftell(f);rewind(f);void*b=malloc(n);fread(b,1,n,f);
struct isa_decode_options o={.gpu_id=630,.show_errors=true,.branch_labels=true};ir3_isa_disasm(b,(int)n,stdout,&o);return 0;}
