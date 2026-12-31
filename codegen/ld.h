// rivr - static x86-64 COFF linker
// Copyright (C) 2026 René Rebe <rene@exactco.de>
// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "comp/util.h"
namespace ld {
using Name = std::string_view;
struct Rel {
  u32 off, sym;
  u16 type;
};
struct Section {
  static constexpr bool relocatable = true;
  Name name;
  const u8* data = nullptr;  // null for BSS
  u32 size = 0, align = 1, flags = 0;
  u32 parent = 0;  // one-based associative COMDAT parent
  u32 child = 0, sibling = 0;
  u8 selection = 0;
  Vec<Rel> rels;
  bool live = false, discarded = false;
  u32 rva = 0, out = 0, offset = 0;
};
struct Object;
struct Ref {
  Object* obj = nullptr;
  u32 index = 0;
};
struct Symbol {
  Name name;
  i32 sec = 0;  // COFF section number (one-based), -1 absolute, 0 undefined
  u32 value = 0;
  u8 storage = 0;  // 0 for skipped aux rows
  u32 fallback = ~0u;
  Ref def;
};
struct Object {
  static constexpr bool relocatable = true;
  Name name;
  Vec<Section> sections;
  Vec<Symbol> symbols;
  bool archive = false, active = false;
  u64 imageBase = 0;
};
struct Options {
  Name entry;
  const char* output = nullptr;
  u64 base = 0x140000000ull;
  u16 subsystem = 10;
  bool gc = false;
};
struct Target {
  u64 va;
  u32 out, offset;  // one-based output section, offset within it
};
struct Reader {
  Name path, bytes;
  bool archive = false;

  [[noreturn]] void error(const char* what) const {
    fatal("%.*s: %s", (int)path.size(), path.data(), what);
  }
  const u8* at(u64 off, u64 len) const {
    if (off > bytes.size() || len > bytes.size() - off)
      error("truncated linker input");
    return (const u8*)bytes.data() + off;
  }
  u32 decimal(Name field) const;
  void each(void* ctx, void (*visit)(const Reader&, void*)) const;
  void object(Object& o) const;
};
void readInput(Name path, Name bytes, Vec<Object>& objects);
Target resolve(Object& obj, u32 sym);
void writeImage(const Options& opts, Vec<Object>& objects, Object& entryObj, u32 entrySym);
int run(int argc, char** argv);
}  // namespace ld
