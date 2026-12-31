// rivr - archive creation, ELF symbol listing and stripping for freestanding builds
// Copyright (C) 2026 René Rebe <rene@exactco.de>
// SPDX-License-Identifier: GPL-2.0-only
#include "codegen/ldelf.h"
#include "codegen/link.h"
#include "comp/compile.h"

namespace {
using ld::Name;
void header(Vec<u8>& out, Name name, u32 size) {
  char h[64];
  int n = snprintf(h, sizeof h, "%-16.*s%-12u%-6u%-6u%-8o%-10u`\n", (int)name.size(), name.data(), 0u, 0u, 0u, 0644u, size);
  if (n != 60)
    fatal("ar: invalid member header");
  appendBytes(out, h, 60);
}
void even(Vec<u8>& b) {
  if (b.n & 1)
    b.push((u8)'\n');
}

// A System V archive index stores big-endian offsets to member headers.
void archive(int argc, char** argv) {
  if (argc < 3 || Name(argv[0]) != "rcs")
    fatal("usage: rivr ar rcs NEW-ARCHIVE OBJECT...");
  if (FILE* f = fopen(argv[1], "rb")) {
    fclose(f);
    fatal("ar: create a fresh archive (remove the old file first)");
  }
  Vec<u8> members, names, strings, out;
  Vec<u32> offsets;
  for (int i = 2; i < argc; i++) {
    Name path = argv[i], base = svSub(path, path.rfind('/') + 1);
    u32 size;
    char* data = readFile(argv[i], size);
    Name bytes(data, size);
    auto record = [&](Name name) {
      offsets.push(members.n);
      putZStr(strings, name);
    };
    if (bytes.size() >= 4 && svSub(bytes, 0, 4) == "\177ELF") {
      Vec<ldelf::Object> objects;
      ldelf::readInput(path, bytes, objects);
      for (auto& s : objects[0].symbols)
        if (s.bind && (s.sec || s.absolute || s.common))
          record(s.name);
    } else {
      ld::Object obj;
      ld::Reader{path, bytes}.object(obj);
      for (auto& s : obj.symbols)
        if (s.storage == 2 && (s.sec != 0 || s.value))
          record(s.name);
    }
    StrBuf field;
    if (base.size() > 15 || base.find(' ') != Name::npos) {
      field.put('/').putU64(names.n);
      putStr(names, base);
      putStr(names, "/\n");
    } else
      field.put(base).put('/');
    header(members, field.sv(), size);
    appendBytes(members, data, size);
    even(members);
    free(data);
  }
  putStr(out, "!<arch>\n");
  even(names);
  u64 len = 4ull * (1 + offsets.n) + strings.n;
  u64 first = 8 + 60 + alignUp(len, 2) + (names.n ? 60 + names.n : 0);
  if (first + members.n > UINT32_MAX)
    fatal("ar: archive too large");
  header(out, "/", len);
  putN(out, offsets.n, 4, true);
  for (u32 off : offsets)
    putN(out, first + off, 4, true);
  appendBytes(out, strings);
  even(out);
  if (names.n) {
    header(out, "//", names.n);
    appendBytes(out, names);
  }
  appendBytes(out, members);
  if (!writeFile(argv[1], out, false))
    fatal("ar: cannot write %s", argv[1]);
}

struct Elf : ld::Reader {
  u64 table;
  u32 count;
  Elf(Name path, Name bytes) : Reader{path, bytes} {
    auto h = at(0, 64);
    if (svSub(bytes, 0, 6) != "\177ELF\2\1" || getN(h + 18, 2, false) != EM_X86_64 || getN(h + 58, 2, false) != 64)
      error("expected x86-64 ELF");
    table = getN(h + 40, 8, false);
    count = getN(h + 60, 2, false);
    at(table, 64ull * count);
  }
  const u8* section(u32 i) const {
    if (i >= count)
      error("invalid section index");
    return at(table + 64ull * i, 64);
  }
  Name contents(const u8* s) const {
    u64 len = getN(s + 32, 8, false);
    return Name((const char*)at(getN(s + 24, 8, false), len), len);
  }
  void list(bool prefix) const {
    for (u32 i = 1; i < count; i++) {
      auto s = section(i);
      if (getN(s + 4, 4, false) != 2)
        continue;
      Name syms = contents(s), names = contents(section(getN(s + 40, 4, false)));
      if (syms.size() % 24)
        error("invalid symbol table");
      for (size_t j = 24; j < syms.size(); j += 24) {
        auto p = (const u8*)syms.data() + j;
        u32 idx = getN(p + 6, 2, false), bind = p[4] >> 4;
        if ((p[4] & 15) < 3 || (p[4] & 15) == 6) {
          Name name = svSub(names, getN(p, 4, false));
          if (name.empty() || !name.front())
            continue;
          if (name.find('\0') == Name::npos)
            error("invalid symbol name");
          char c = 'U';
          if (idx == 0xfff1)
            c = 'A';
          else if (idx == 0xfff2)
            c = 'C';
          else if (idx) {
            auto sec = section(idx);
            c = sec[8] & 4 ? 'T' : getN(sec + 4, 4, false) == 8 ? 'B'
                               : sec[8] & 1                     ? 'D'
                                                                : 'R';
          }
          if (bind == 2)
            c = idx ? 'W' : 'w';
          else if (!bind)
            c += 'a' - 'A';
          if (prefix)
            printf("%.*s:", (int)path.size(), path.data());
          if (idx)
            printf("%016llx", (unsigned long long)getN(p + 8, 8, false));
          else
            printf("                ");
          printf(" %c %s\n", c, name.data());
        }
      }
    }
  }
  // Keep section numbers stable for dynamic tables and .krnl.modinfo.
  void strip(const char* dest) const {
    auto h = at(0, 64);
    u32 type = getN(h + 16, 2, false), names = getN(h + 62, 2, false);
    if ((type != 2 && type != 3) || !names || getN(h + 54, 2, false) != 56)
      error("expected executable or shared object");
    u64 end = 64;
    for (u32 i = 0; i < getN(h + 56, 2, false); i++) {
      auto p = at(getN(h + 32, 8, false) + 56ull * i, 56);
      u64 off = getN(p + 8, 8, false), len = getN(p + 32, 8, false);
      at(off, len);
      if (off + len > end)
        end = off + len;
    }
    Name strings = contents(section(names));
    Vec<u8> out;
    appendBytes(out, h, end);
    appendBytes(out, strings.data(), strings.size());
    padTo(out, alignUp(out.n, 8));
    u32 sh = out.n;
    appendBytes(out, section(0), count * 64);
    setN(out.p + 40, sh, 8, false);
    for (u32 i = 1; i < count; i++) {
      u8* s = out.p + sh + 64 * i;
      if (i == names)
        setN(s + 24, end, 8, false);
      else if (!(s[8] & 2))
        memset(s, 0, 64);
      else if (getN(s + 4, 4, false) != 8 && getN(s + 32, 8, false)) {
        u64 off = getN(s + 24, 8, false);
        if (off > end || getN(s + 32, 8, false) > end - off)
          error("section outside load image");
      }
    }
    if (!writeFile(dest, out, true))
      fatal("strip: cannot write %s", dest);
  }
};
}  // namespace
int binaryTool(Name tool, int argc, char** argv) {
  if (tool == "ar") {
    archive(argc, argv);
    return 0;
  }
  bool prefix = argc && Name(argv[0]) == "-A";
  if (tool == "strip" && (argc != 3 || Name(argv[0]) != "-o"))
    fatal("usage: rivr strip -o OUTPUT INPUT");
  if (argc <= prefix)
    fatal("usage: rivr nm [-A] FILE...");
  for (int i = tool == "strip" ? 2 : prefix; i < argc; i++) {
    u32 len;
    char* data = readFile(argv[i], len);
    Elf elf(argv[i], Name(data, len));
    if (tool == "strip")
      elf.strip(argv[1]);
    else
      elf.list(prefix);
    free(data);
  }
  return 0;
}
