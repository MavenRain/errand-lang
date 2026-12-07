# Builds the errand-lang kernel on the tcc-wasm host with TinyCC. S2 ports
# the kernel of notary-lang 1bcab14 (rampart-lang b935f1a, pontoon-lang a82331d).
# See README.md.
TCC ?= tcc
CC ?= cc
CFLAGS = -std=c99 -Wall -Werror -Isrc
CLANG_FLAGS = -std=c99 -Wall -Wextra -Wswitch-enum -Werror -fsyntax-only -Isrc
FRONT = src/front/base.c src/front/lexer.c src/front/parser.c src/front/front.c src/front/eval.c src/front/check.c src/front/lower.c
TARGET = src/wasm.c
SRC = src/main.c $(FRONT) $(TARGET)
FRONT_TOOL = test/fronttool.c $(filter-out src/front/front.c src/front/lower.c,$(FRONT))
PATH_TOOL = test/pathtool.c $(filter-out src/front/front.c src/front/lower.c,$(FRONT))
NOTRAP_TOOL = test/notraptool.c
HEADERS = $(wildcard src/*.h src/front/*.h)
# The S1 probes. PIN gives the SQLite version and libtcc path.
SQLITE_FLAGS = -DSQLITE_THREADSAFE=0 -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_DQS=0 -DSQLITE_DEFAULT_MEMSTATUS=0 -DSQLITE_DISABLE_INTRINSIC
# libtcc.a holds Mach-O objects on AArch64 Darwin, so $(CC) links libtcc-probe
# (probe/CAPABILITY.md section 11). TCC_LIB_DIR holds libtcc1.a and include/.
TCC_HOME ?= $(HOME)/.local
TCC_FLAGS = -I"$(TCC_HOME)/include" -DTCC_LIB_DIR='"$(TCC_HOME)/lib/tcc"'

.PHONY: build check check-clang clean probe-sqlite probe-libtcc probe-hash probes

build: build/langc build/fronttool build/pathtool build/notraptool

build/domain.c: domain/domain.lang gen/embed.c
	mkdir -p build
	$(TCC) -run gen/embed.c domain/domain.lang build/domain.c

build/langc: $(SRC) $(HEADERS) build/domain.c
	$(TCC) $(CFLAGS) -o build/langc $(SRC) build/domain.c

build/fronttool: $(FRONT_TOOL) $(HEADERS)
	mkdir -p build
	$(TCC) $(CFLAGS) -o build/fronttool $(FRONT_TOOL)

build/pathtool: $(PATH_TOOL) $(HEADERS)
	mkdir -p build
	$(TCC) $(CFLAGS) -o build/pathtool $(PATH_TOOL)

build/notraptool: $(NOTRAP_TOOL) $(HEADERS)
	mkdir -p build
	$(TCC) $(CFLAGS) -o build/notraptool $(NOTRAP_TOOL)

build/probe/sqlite3.o: vendor/sqlite/sqlite3.c vendor/sqlite/sqlite3.h
	mkdir -p build/probe
	$(TCC) $(SQLITE_FLAGS) -c -o build/probe/sqlite3.o vendor/sqlite/sqlite3.c

build/probe/sqlite-probe: probe/sqlite-probe.c build/probe/sqlite3.o
	$(TCC) $(CFLAGS) -Ivendor/sqlite -o build/probe/sqlite-probe probe/sqlite-probe.c build/probe/sqlite3.o

# Relink against the requested TinyCC installation on every probe build.
.PHONY: build/probe/libtcc-probe
build/probe/libtcc-probe: probe/libtcc-probe.c
	mkdir -p build/probe
	$(CC) -std=c99 -Wall -Wextra -Werror $(TCC_FLAGS) -o build/probe/libtcc-probe probe/libtcc-probe.c "$(TCC_HOME)/lib/libtcc.a"

build/probe/hash-probe: probe/hash-probe.c
	mkdir -p build/probe
	$(TCC) $(CFLAGS) -o build/probe/hash-probe probe/hash-probe.c

probe-sqlite: build/probe/sqlite-probe
	@tmp=$$(mktemp -d "$${TMPDIR:-/tmp}/errand-sqlite.XXXXXXXX") || exit; \
	trap 'rm -rf "$$tmp"' EXIT; \
	build/probe/sqlite-probe "$$tmp/errand.db"

probe-libtcc: build/probe/libtcc-probe
	build/probe/libtcc-probe

probe-hash: build/probe/hash-probe
	build/probe/hash-probe

probes: probe-sqlite probe-libtcc probe-hash

check-clang: build/domain.c
	$(CC) $(CLANG_FLAGS) $(SRC) build/domain.c
	$(CC) $(CLANG_FLAGS) $(FRONT_TOOL)
	$(CC) $(CLANG_FLAGS) $(PATH_TOOL)
	$(CC) $(CLANG_FLAGS) $(NOTRAP_TOOL)
	$(CC) $(CLANG_FLAGS) -Ivendor/sqlite probe/sqlite-probe.c
	$(CC) $(CLANG_FLAGS) $(TCC_FLAGS) probe/libtcc-probe.c
	$(CC) $(CLANG_FLAGS) probe/hash-probe.c

check: build/langc build/fronttool build/pathtool build/notraptool build/probe/sqlite-probe build/probe/libtcc-probe build/probe/hash-probe check-clang
	sh test/gate.sh
	sh test/review.sh
	build/fronttool
	build/pathtool

clean:
	rm -rf build
