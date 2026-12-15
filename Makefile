# SPDX-License-Identifier: MIT
# nehost: GNU make with Open Watcom ($WATCOM, default /opt/watcom) and NASM.
#
#   make [O=build] [EXTENDER=causeway]
#     O/nehost.lib
#     O/HELLO.EXE, O/CKSUM.DLL      the example (examples/hello.c, cksum.c)
#     O/NETEST.EXE, O/NETESTD.DLL   the test; run NETEST next to its DLL
#   make check    build, then run HELLO and NETEST in DOSBox-X (check.sh)
#
# A larger build may include this file after setting NE_DIR (this
# directory, with a trailing slash), NE_O, NE_OBJDIR and NE_LIB; it then
# gets the targets $(NE_LIB) and nehost-test, and no "all" or "clean".

NE_DIR    ?=
NE_O      ?= $(or $(O),build)
NE_OBJDIR ?= $(NE_O)/obj
NE_LIB    ?= $(NE_O)/nehost.lib
NE_CFLAGS ?= -5r -fp3 -fpi87 -os -s -w4 -we -zq
NE_DLLCFLAGS := -bt=windows -ms -zu -s -zl -os -w4 -we -zq
NE_LDFLAGS := option quiet option stack=64k option caseexact
EXTENDER  ?= dos32a

NE_SRC := $(wildcard $(NE_DIR)*.c $(NE_DIR)*.asm)
NE_OBJ := $(patsubst $(NE_DIR)%,$(NE_OBJDIR)/%.obj,$(basename $(NE_SRC)))
NE_EX  := $(NE_DIR)examples/

ifeq ($(NE_DIR),)
WATCOM ?= /opt/watcom
export WATCOM
# binw: the DOS/32A and CauseWay stubs wlink binds
export PATH := $(WATCOM)/binl64:$(WATCOM)/binl:$(PATH):$(WATCOM)/binw
export INCLUDE := $(WATCOM)/h

all: $(NE_LIB) nehost-test
check: nehost-test
	./check.sh $(NE_O)
clean:
	rm -rf $(NE_O)
.PHONY: all check clean
endif

$(NE_OBJDIR)/%.obj: $(NE_DIR)%.c $(wildcard $(NE_DIR)*.h)
	@mkdir -p $(dir $@)
	wcc386 $(NE_CFLAGS) -bt=dos -i=$(NE_DIR). -i=$(WATCOM)/h -fo=$@ $<

$(NE_OBJDIR)/%.obj: $(NE_DIR)%.asm
	@mkdir -p $(dir $@)
	nasm -f obj -o $@ $<

$(NE_LIB): $(NE_OBJ)
	@mkdir -p $(dir $@)
	rm -f $@
	cd $(dir $@) && wlib -q -b -n -c $(notdir $@) $(addprefix +,$(abspath $^))

.PHONY: nehost-test
nehost-test: $(NE_O)/HELLO.EXE $(NE_O)/CKSUM.DLL \
             $(NE_O)/NETEST.EXE $(NE_O)/NETESTD.DLL

# 16-bit DLLs: small model, SS != DS, no C run-time.
$(NE_O)/CKSUM.DLL: $(NE_EX)cksum.c
	@mkdir -p $(dir $@)
	wcc $(NE_DLLCFLAGS) -fo=$(NE_O)/cksum.obj $<
	wlink format windows dll name $@ option quiet,nocaseexact \
	  import SHOW HOST.SHOW file $(NE_O)/cksum.obj

$(NE_O)/NETESTD.DLL: $(NE_EX)netestd.c $(NE_EX)netestd.lnk
	@mkdir -p $(dir $@)
	wcc $(NE_DLLCFLAGS) -fo=$(NE_O)/netestd.obj $<
	wlink name $@ @$(NE_EX)netestd.lnk file $(NE_O)/netestd.obj

$(NE_O)/HELLO.EXE: $(NE_EX)hello.c $(NE_DIR)nehost.h $(NE_LIB)
$(NE_O)/NETEST.EXE: $(NE_EX)netest.c $(NE_DIR)nehost.h $(NE_LIB)
$(NE_O)/HELLO.EXE $(NE_O)/NETEST.EXE:
	@mkdir -p $(dir $@)
	wcc386 $(NE_CFLAGS) -bt=dos -i=$(NE_DIR). -i=$(WATCOM)/h \
	  -fo=$(basename $@).obj $<
	wlink name $@ system $(EXTENDER) $(NE_LDFLAGS) \
	  file $(basename $@).obj library $(NE_LIB)
