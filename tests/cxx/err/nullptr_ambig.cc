// error: is ambiguous
// Copyright (C) 2026 René Rebe <rene@exactco.de>
// SPDX-License-Identifier: GPL-2.0-only
int pick(void*) { return 1; }
int pick(int*) { return 2; }

int main() {
  return pick(nullptr);
}
