/** @file
  The watchdog stops when SetVirtualAddressMap returns. build.sh writes
  this file for a build with WATCHDOG=<seconds>, which keeps it running
  into the OS for that long (see RtLogDxe.c).
**/

#define S9_WATCHDOG_KEEP  0
