#!/bin/sh
# Host tests of UniXNU drivers/Adreno740 (no build script exists upstream). Usage: ./run.sh gpuctx|submit
set -e
H=$(cd "$(dirname "$0")" && pwd); W=${TMPDIR:-/tmp}/adreno-hosttest; R=$H/../../../UniXNU; D=$R/drivers/Adreno740
mkdir -p $W/stubs/IOKit $W/stubs/kern $W/stubs/pexpert $W/stubs/mach $W/stubs/vm $W/obj
for h in IOKit/IOLib.h IOKit/IOTypes.h IOKit/IOMemoryDescriptor.h IOKit/IOBufferMemoryDescriptor.h IOKit/IOReturn.h IOKit/IOService.h \
  kern/clock.h kern/task.h kern/thread.h pexpert/pexpert.h mach/vm_param.h vm/vm_map.h; do echo '#include "XnuMemoryFixture.h"' > $W/stubs/$h; done
for f in $R/kits/AdrenoPM4/AdrenoPM4.c $R/kits/ArmSmmu4K/ArmSmmu4K*.c; do
  xcrun clang -std=c11 -w -c -I$R/kits/ArmSmmu4K -I$R/kits/AdrenoPM4 $f -o $W/obj/$(basename $f .c).o; done
cd $D
CXX="xcrun clang++ -std=c++20 -w -I$W/stubs -Itests -I. -I../../kits/ArmSmmu4K -I../../kits/AdrenoPM4"
case "$1" in
gpuctx) SRC="tests/test_gpuctx.cpp NativeAdrenoGpuContext.cpp NativeAdrenoSmmuContext.cpp NativeAdrenoSmmuMemory.cpp NativeAdrenoVm.cpp NativeAdrenoMemory.cpp";;
submit) SRC="tests/test_submit.cpp NativeAdrenoSubmit.cpp NativeAdrenoRing.cpp NativeAdrenoVm.cpp NativeAdrenoSmmuMemory.cpp NativeAdrenoPreempt.cpp NativeAdrenoMemory.cpp";;
*) echo "usage: $0 gpuctx|submit"; exit 2;;
esac
$CXX $SRC $W/obj/*.o $H/stubs.cpp -o $W/test_$1
$W/test_$1
