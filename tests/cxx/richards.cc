// only: x86-64 ppc
// modes: obj jit
// flags: -std=c++11 -DPFX=cxx_
// with: tests/bench/richardsk.cpp
// Copyright (C) 2026 René Rebe <rene@exactco.de>
// SPDX-License-Identifier: GPL-2.0-only
#include <stdint.h>

#include "tests/c/rt.h"

extern "C" void cxx_richards(int64_t n, int64_t* out);

int main() {
  const int64_t runs[] = {10000, 1000000};
  int64_t out[2];
  for (unsigned i = 0; i < sizeof(runs) / sizeof(runs[0]); i++) {
    cxx_richards(runs[i], out);
    I(out[0]);
    putstr("packets, ");
    I(out[1]);
    putstr("holds\n");
  }
  return 0;
}
