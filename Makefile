# CursedC translators (holyc2c, c2holyc). Plain C11 and POSIX make; no Python needed to build, test or run.
# SPDX-License-Identifier: GPL-3.0-or-later
VERSION  = 0.2.0
CC      ?= cc
PREFIX  ?= /usr
BINDIR  ?= $(PREFIX)/bin
MANDIR  ?= $(PREFIX)/share/man
DATADIR ?= $(PREFIX)/share/cursedc
CFLAGS  ?= -O2
WARN     = -std=c11 -Wall -Wextra -Wpedantic -Werror
BUILD   ?= build

COMMON   = src/cc_common.c
HC2C_SRC = src/hc2c.c $(COMMON)
C2HC_SRC = src/c2hc.c src/c2hc_parse.c $(COMMON)
HDRS     = src/cc_common.h src/c2hc_parse.h

all: $(BUILD)/holyc2c $(BUILD)/c2holyc $(BUILD)/cursedc

$(BUILD)/holyc2c: $(HC2C_SRC) $(HDRS)
	@mkdir -p $(BUILD)
	$(CC) $(WARN) $(CFLAGS) $(CPPFLAGS) $(LDFLAGS) -o $@ $(HC2C_SRC)

$(BUILD)/c2holyc: $(C2HC_SRC) $(HDRS)
	@mkdir -p $(BUILD)
	$(CC) $(WARN) $(CFLAGS) $(CPPFLAGS) $(LDFLAGS) -o $@ $(C2HC_SRC)

$(BUILD)/cursedc: src/cursedc.c
	@mkdir -p $(BUILD)
	$(CC) $(WARN) $(CFLAGS) $(CPPFLAGS) $(LDFLAGS) -o $@ src/cursedc.c

# sanitizer build of both tools in build-asan/
SAN = -O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=undefined
asan:
	$(MAKE) BUILD=build-asan CFLAGS="$(SAN)" LDFLAGS="" all

check: all
	sh tests/run.sh $(BUILD)

check-asan: asan
	ASAN_OPTIONS=detect_leaks=1 sh tests/run.sh build-asan

# libFuzzer harnesses (needs clang) and a dependency-free mutation driver; FUZZ_SECONDS per target
FUZZ_SECONDS ?= 60
fuzz-build:
	@mkdir -p build-fuzz
	clang $(WARN) -O1 -g -fsanitize=fuzzer,address,undefined -DCC_NO_MAIN -o build-fuzz/fuzz_hc2c tests/fuzz/fuzz_hc2c.c src/hc2c.c $(COMMON)
	clang $(WARN) -O1 -g -fsanitize=fuzzer,address,undefined -DCC_NO_MAIN -o build-fuzz/fuzz_c2hc tests/fuzz/fuzz_c2hc.c src/c2hc.c src/c2hc_parse.c $(COMMON)
fuzz: fuzz-build
	@mkdir -p build-fuzz/corpus_hc2c build-fuzz/corpus_c2hc
	cp -n tests/cases/*.HC tests/mixed/*.HC tests/temple/*.HC build-fuzz/corpus_hc2c/ 2>/dev/null || true
	cp -n tests/ccases/*.c tests/fuzz/seeds/*.c build-fuzz/corpus_c2hc/ 2>/dev/null || true
	build-fuzz/fuzz_hc2c -dict=tests/fuzz/hc.dict -max_total_time=$(FUZZ_SECONDS) -max_len=4096 -timeout=10 build-fuzz/corpus_hc2c
	build-fuzz/fuzz_c2hc -dict=tests/fuzz/c.dict -max_total_time=$(FUZZ_SECONDS) -max_len=4096 -timeout=10 build-fuzz/corpus_c2hc

install: all
	install -Dm755 $(BUILD)/holyc2c $(DESTDIR)$(BINDIR)/holyc2c
	install -Dm755 $(BUILD)/c2holyc $(DESTDIR)$(BINDIR)/c2holyc
	install -Dm755 $(BUILD)/cursedc $(DESTDIR)$(BINDIR)/cursedc
	install -Dm644 man/holyc2c.1 $(DESTDIR)$(MANDIR)/man1/holyc2c.1
	install -Dm644 man/c2holyc.1 $(DESTDIR)$(MANDIR)/man1/c2holyc.1
	install -Dm644 include/cursed.h $(DESTDIR)$(DATADIR)/include/cursed.h
	install -Dm644 include/temple_api.h $(DESTDIR)$(DATADIR)/include/temple_api.h
	install -Dm644 include/COPYING.LESSER $(DESTDIR)$(DATADIR)/include/COPYING.LESSER
	install -Dm644 runtime/Libc.HC $(DESTDIR)$(DATADIR)/runtime/Libc.HC
	install -Dm644 COPYING $(DESTDIR)$(PREFIX)/share/licenses/cursedc/COPYING

# reproducible source tarball of the committed tree (what the PKGBUILD downloads as the release asset)
dist:
	@mkdir -p $(BUILD)
	git archive --format=tar --mtime=2026-01-01T00:00:00Z --prefix=cursedc-$(VERSION)/ HEAD^{tree} | gzip -n -9 > $(BUILD)/cursedc-$(VERSION).tar.gz
	@sha256sum $(BUILD)/cursedc-$(VERSION).tar.gz

clean:
	rm -rf build build-asan build-fuzz

.PHONY: dist all asan check check-asan fuzz-build fuzz install clean
