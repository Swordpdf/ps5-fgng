/* sys/auxv.h for the WebAssembly build: Mesa's CPU detection asks the kernel for CPU feature bits; there are none */
#pragma once
#define AT_HWCAP 16
#define AT_HWCAP2 26
static inline unsigned long getauxval(unsigned long type) { (void)type; return 0; }
