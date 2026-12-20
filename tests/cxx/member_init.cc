// Copyright (C) 2026 René Rebe <rene@exactco.de>
// SPDX-License-Identifier: GPL-2.0-only
#include "tests/c/rt.h"

struct Base {
  int* p;
  Base(int* value) : p(value) {}
  Base(int value) : p(nullptr) { I(value); }
};

int choose(int*) { return 1; }
int choose(bool) { return 2; }
int typed(void*) { return 3; }
int typed(int*) { return 4; }

template <class A, class B>
int bytes() { return sizeof(A) + sizeof(B); }

struct Defaults {
  int value = 5, next = value + 1;
  int small = (value < 6), large = (value > 4);
  int width = bytes<char, short>();
  int values[2]{next, next + 1};
  Base nested{nullptr};
  int* ptr = nullptr;
  int& ref = value;
};

int calls;
int init() { return ++calls; }

struct Explicit : Base {
  int first = init(), second = first + 10;
  int later = getSecond();
  int pair[2] = {first, second};

  Explicit(int first);
  Explicit() : Base{nullptr}, first{8}, pair{3, 4} {}
  int getSecond() { return second; }
};

Explicit::Explicit(int first) : Base(nullptr) { I(first); }

struct Item {
  int count = 42;
  int* ptr{};
};

struct Group {
  Item first;
  Item others[2]{};
};

Item global;

int order;
struct Tracked {
  int id = init();
  ~Tracked() { order = order * 10 + id; }
};

int main() {
  Defaults a, b{};
  Defaults c = {};
  a.ref = 9;
  I(a.value);
  I(a.next);
  I(a.small && a.large);
  I(a.width);
  I(b.values[0]);
  I(c.values[1]);
  I(!a.ptr && !b.nested.p);

  Explicit d(30), e;
  I(!d.p && !e.p);
  I(d.first);
  I(d.later);
  I(e.first);
  I(e.later);
  I(calls);
  I(d.pair[1]);
  I(e.pair[1]);
  Group group = {};
  static Item local;
  I(global.count + local.count);
  I(group.first.count + group.others[1].count);
  I(!group.others[0].ptr);
  {
    Tracked items[3];
    I(items[2].id);
  }
  I(order);
  if (choose(nullptr) != 1 || typed(static_cast<void*>(nullptr)) != 3)
    return 1;
  putstr("overloads OK\n");
  return 0;
}
