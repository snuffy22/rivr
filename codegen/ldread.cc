// rivr - x86-64 COFF objects and regular archives (Microsoft PE/COFF specification)
// Copyright (C) 2026 René Rebe <rene@exactco.de>
// SPDX-License-Identifier: GPL-2.0-only
#include "codegen/ld.h"
#include "codegen/peformat.h"

namespace ld {
namespace {
using namespace pe;
enum : u32 {
  HEADER = 20,
  SYMBOL = 18,
  MEMBER = 60,
  STATIC = 3,
  WEAK = 105,
  ASSOCIATIVE = 5
};

u32 word(const u8* p) { return (u32)getN(p, 4, false); }
u16 half(const u8* p) { return (u16)getN(p, 2, false); }
Name shortName(const u8* p) {
  Name s((const char*)p, NAME_BYTES);
  return svSub(s, 0, s.find('\0'));
}

struct Reader {
  Name path, bytes;

  [[noreturn]] void error(const char* what) const {
    fatal("%.*s: %s", (int)path.size(), path.data(), what);
  }
  const u8* at(u64 off, u64 len) const {
    if (off > bytes.size() || len > bytes.size() - off)
      error("truncated linker input");
    return (const u8*)bytes.data() + off;
  }
  u32 decimal(Name field) const {
    if (field.empty())
      error("missing decimal field");
    u64 n = 0;
    for (char c : field)
      if (c < '0' || c > '9' || (n = n * 10 + c - '0') > UINT32_MAX)
        error("invalid decimal field");
    return (u32)n;
  }
  void object(Object& o, bool archive) const;
  void archive(Vec<Object>& objects) const;
};

void Reader::object(Object& o, bool archive) const {
  o.name = path;
  o.archive = archive;
  const u8* h = at(0, HEADER);
  if (half(h) != 0x8664 || half(h + 16))
    error("expected an x86-64 COFF object");
  u32 ns = half(h + 2), off = word(h + 8), n = word(h + 12);
  const u8* sections = at(HEADER, ns * SECT_HEADER);
  u64 symBytes = (u64)n * SYMBOL;
  const u8* syms = at(off, symBytes);
  Name strings;
  if (off) {
    u64 pos = off + symBytes;
    u32 size = word(at(pos, 4));
    if (size < 4)
      error("invalid COFF string table");
    strings = Name((const char*)at(pos, size), size);
  } else if (n)
    error("missing COFF symbols");
  auto longName = [&](u32 pos) {
    if (pos < 4 || pos >= strings.size())
      error("invalid COFF name offset");
    Name s = svSub(strings, pos);
    size_t end = s.find('\0');
    if (end == Name::npos)
      error("unterminated COFF name");
    return svSub(s, 0, end);
  };

  o.sections.resize(ns);
  o.symbols.resize(n);
  for (u32 i = 0; i < n;) {
    const u8* p = syms + (u64)i * SYMBOL;
    Symbol& s = o.symbols[i++];
    s.name = word(p) ? shortName(p) : longName(word(p + 4));
    s.value = word(p + 8);
    u32 sec = half(p + 12);
    s.sec = sec >= 0xfffe ? (i32)sec - 65536 : (i32)sec;
    s.storage = p[16];
    u32 aux = p[17];
    if (aux > n - i || s.sec > (i32)ns)
      error("invalid COFF symbol");
    const u8* a = p + SYMBOL;
    if (s.storage == WEAK) {
      if (aux != 1 || word(a) >= n)
        error("invalid weak external");
      s.fallback = word(a);
    } else if (s.storage == STATIC && s.sec > 0 && aux && !s.value && !half(p + 14)) {
      Section& t = o.sections[sec - 1];
      if (t.selection)
        error("duplicate COMDAT section definition");
      t.selection = a[14];
      if (t.selection == ASSOCIATIVE) {
        t.parent = half(a + 12);
        if (!t.parent || t.parent > ns || t.parent == sec)
          error("invalid associative COMDAT parent");
      }
    }
    i += aux;
  }
  for (const Symbol& s : o.symbols)
    if (s.fallback != ~0u && !o.symbols[s.fallback].storage)
      error("invalid weak external fallback");

  // Mark each chain by its first traversal to reject cycles in linear time.
  Vec<u32> seen;
  seen.resize(ns + 1);
  for (u32 i = 1; i <= ns; i++) {
    u32 j = i;
    while (j && !seen[j]) {
      seen[j] = i;
      j = o.sections[j - 1].parent;
    }
    if (seen[j] == i)
      error("cyclic associative COMDAT");
  }

  for (u32 i = 0; i < ns; i++) {
    const u8* p = sections + i * SECT_HEADER;
    Section& s = o.sections[i];
    s.name = shortName(p);
    if (*p == '/')
      s.name = longName(decimal(svSub(s.name, 1)));
    s.size = word(p + 16);
    s.flags = word(p + 36);
    s.discarded = (s.flags & (SCN_INFO | SCN_REMOVE)) || svSub(s.name, 0, 6) == ".debug";
    u32 a = (s.flags >> 20) & 15;
    if (a == 15)
      error("invalid COFF section alignment");
    s.align = a ? 1u << (a - 1) : 16;
    if (bool(s.flags & SCN_COMDAT) != bool(s.selection) || s.selection > 7 || (s.parent && !o.sections[s.parent - 1].selection))
      error("invalid COFF COMDAT selection");
    if (s.size && !(s.flags & SCN_BSS)) {
      if (!word(p + 20))
        error("missing COFF section data");
      s.data = at(word(p + 20), s.size);
    }

    u32 count = half(p + 32), pos = word(p + 24);
    bool overflow = s.flags & SCN_MANY_RELOCS;
    if (count && (!pos || !s.data))
      error("missing COFF relocation data");
    if (overflow && (count != RELOCS_MAX || (count = word(at(pos, RELOC_BYTES))) <= RELOCS_MAX))
      error("invalid extended COFF relocation count");
    const u8* r = at(pos, (u64)count * RELOC_BYTES);
    s.rels.reserve(count - overflow);
    for (u32 j = overflow; j < count; j++) {
      const u8* q = r + (u64)j * RELOC_BYTES;
      Rel rel{word(q), word(q + 4), half(q + 8)};
      if (!rel.type)
        continue;
      if (rel.sym >= n || !o.symbols[rel.sym].storage || rel.off >= s.size)
        error("invalid COFF relocation");
      s.rels.push(rel);
    }
  }
}

void Reader::archive(Vec<Object>& objects) const {
  Name names;
  for (u64 off = 8; off < bytes.size();) {
    const char* p = (const char*)at(off, MEMBER);
    if (Name(p + 58, 2) != "`\n")
      error("invalid archive header");
    Name name(p, 16), length(p + 48, 10);
    while (!name.empty() && name.back() == ' ')
      name.remove_suffix(1);
    while (!length.empty() && length.back() == ' ')
      length.remove_suffix(1);
    u32 size = decimal(length);
    off += MEMBER;
    Name member((const char*)at(off, size), size);
    off += (u64)size + (size & 1);
    if (name == "/" || name == "/SYM64/")
      continue;
    if (name == "//") {
      names = member;
      continue;
    }
    if (svSub(name, 0, 3) == "#1/") {
      u32 len = decimal(svSub(name, 3));
      if (len > size)
        error("invalid archive name length");
      name = svSub(member, 0, len);
      name = svSub(name, 0, name.find('\0'));
      member.remove_prefix(len);
    } else if (!name.empty() && name.front() == '/') {
      u32 pos = decimal(svSub(name, 1));
      if (pos >= names.size())
        error("invalid archive name offset");
      name = svSub(names, pos);
      size_t end = name.find_first_of(Name("\n\0", 2));
      if (end == Name::npos)
        error("unterminated archive name");
      name = svSub(name, 0, end);
    }
    if (!name.empty() && name.back() == '/')
      name.remove_suffix(1);
    if (name.empty())
      error("empty archive name");
    if (name != "__.SYMDEF" && name != "__.SYMDEF SORTED")
      Reader{name, member}.object(objects.add(), true);
  }
}
}  // namespace

void readInput(Name path, Name bytes, Vec<Object>& objects) {
  Reader r{path, bytes};
  if (svSub(bytes, 0, 8) == "!<arch>\n")
    r.archive(objects);
  else
    r.object(objects.add(), false);
}
}  // namespace ld
