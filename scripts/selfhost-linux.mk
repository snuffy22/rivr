# rivr - rebuild the x86-64 Linux compiler with a previous rivr and glibc
# Copyright (C) 2026 René Rebe <rene@exactco.de>
# SPDX-License-Identifier: GPL-2.0-only
RIVR ?= build/rivr
OUT ?= build/rivr-selfhost
LIBDIR ?= /usr/lib/x86_64-linux-gnu
INCDIR ?= /usr/include/x86_64-linux-gnu
MULTIARCH ?= x86_64-linux-gnu
LOADER ?= /lib64/ld-linux-x86-64.so.2

BACKENDS := $(sort $(dir $(wildcard codegen/*/*.cc)))
DEFS := $(addprefix -DRIVR_BACKEND_,$(shell echo $(BACKENDS:codegen/%/=%) | tr a-z A-Z))
SRC := $(sort $(wildcard comp/*.cc front/*.cc front/c/*.cc codegen/*.cc codegen/*/*.cc)) lib/selfhost/linux.cc
OBJ := $(addprefix $(OUT).objs/,$(SRC:.cc=.o))
INC := $(OUT).objs/include
# Use the host C headers, not the freestanding libc declarations in lib/selfhost.
HEADERS := $(INC)/atomic $(INC)/csetjmp

.PHONY: all
all: $(OUT)

$(OUT): $(OBJ) $(LIBDIR)/Scrt1.o $(LIBDIR)/libm.so.6 $(LIBDIR)/libc.so.6
	$(RIVR) ld -pie --dynamic-linker=$(LOADER) -o $@.new $(LIBDIR)/Scrt1.o $(OBJ) $(LIBDIR)/libm.so.6 $(LIBDIR)/libc.so.6
	$@.new --host-target
	mv $@.new $@

$(INC)/%: lib/selfhost/%
	@mkdir -p $(@D)
	cp $< $@

$(OUT).objs/%.o: %.cc $(HEADERS) $(RIVR) scripts/selfhost-linux.mk $(wildcard comp/*.h front/*.h front/c/*.h codegen/*.h codegen/*/*.h lib/c/*)
	@mkdir -p $(@D)
	$(RIVR) -c -fPIC -O2 -w -std=c++17 -fno-exceptions -fno-rtti -fno-threadsafe-statics \
		-I. -Icomp -I$(INC) -Ilib/c -isystem $(INCDIR) -isystem /usr/include \
		$(DEFS) '-DRIVR_MULTIARCH="$(MULTIARCH)"' '-DRIVR_HOST_TARGET="x86-64"' $< -o $@

.PHONY: check
check: $(OUT)
	$(MAKE) -f scripts/selfhost-linux.mk RIVR=$(OUT) OUT=$(OUT).next all
	cmp $(OUT) $(OUT).next
	$(OUT).next --target x86-64 -c lib/std.rv -o $(OUT).objs/std.o
