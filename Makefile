# Builds the errand-lang kernel on the tcc-wasm host with TinyCC. S2 ports
# the kernel of notary-lang 1bcab14 (rampart-lang b935f1a, pontoon-lang a82331d).
# See README.md.
TCC ?= tcc
CC ?= cc
CFLAGS = -std=c99 -Wall -Werror -Isrc
CLANG_FLAGS = -std=c99 -Wall -Wextra -Wswitch-enum -Werror -fsyntax-only -Isrc
FRONT = src/front/base.c src/front/bigint.c src/front/crypto.c src/front/json.c src/front/script.c src/front/lexer.c src/front/parser.c src/front/front.c src/front/pattern.c src/front/eval.c src/front/check.c src/front/lower.c
RUN = src/run/run.c src/run/world.c src/run/shim.c src/run/cmd_env.c src/run/cmd_fs.c src/run/cmd_proc.c src/run/cmd_http.c
TARGET = src/wasm.c
SRC = src/main.c $(FRONT) $(RUN) $(TARGET)
FRONT_TOOL = test/fronttool.c $(filter-out src/front/front.c src/front/lower.c,$(FRONT))
PATH_TOOL = test/pathtool.c $(filter-out src/front/front.c src/front/lower.c,$(FRONT))
NOTRAP_TOOL = test/notraptool.c
# The codebase database of slice S3.
DB = src/db/fr.c src/db/poseidon2.c src/db/tree.c src/db/db.c src/db/store.c src/db/export.c src/db/query.c
DB_TOOL = test/dbtool.c $(DB) $(filter-out src/front/lower.c,$(FRONT))
HEADERS = $(wildcard src/*.h src/front/*.h src/db/*.h src/run/*.h)
# The S1 probes. PIN gives the SQLite version and libtcc path.
SQLITE_FLAGS = -DSQLITE_THREADSAFE=0 -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_DQS=0 -DSQLITE_DEFAULT_MEMSTATUS=0 -DSQLITE_DISABLE_INTRINSIC
# The S5 U2 TLS probe. PIN gives the BearSSL 0.6 archive hash and portable C flags.
BEARSSL_FLAGS = -DBR_INT128=0 -DBR_UMUL128=0 -DBR_AES_X86NI=0 -DBR_SSE2=0 -DBR_RDRAND=0 -DBR_POWER8=0 -DBR_ARMEL_CORTEXM_GCC=0 -DBR_LE_UNALIGNED=0 -DBR_BE_UNALIGNED=0 -DBR_USE_URANDOM=1 -DBR_USE_UNIX_TIME=1
BEARSSL_SRC = $(sort $(wildcard vendor/bearssl/src/*.c vendor/bearssl/src/*/*.c))
BEARSSL_HDR = $(wildcard vendor/bearssl/inc/*.h vendor/bearssl/src/*.h)
BEARSSL_OBJ = $(patsubst vendor/bearssl/src/%.c,build/probe/bearssl/%.o,$(BEARSSL_SRC))
# The S5 U8 runtime object set of langc (design section 2.6). The library makes
# no OS call of its own: the runner gives the entropy and the time.
BEARSSL_RUN_FLAGS = $(filter-out -DBR_USE_URANDOM=1 -DBR_USE_UNIX_TIME=1,$(BEARSSL_FLAGS)) -DBR_USE_URANDOM=0 -DBR_USE_UNIX_TIME=0
BEARSSL_RUN_OBJ = $(patsubst vendor/bearssl/src/%.c,build/bearssl-run/%.o,$(BEARSSL_SRC))
BEARSSL_RUN_LIB = build/bearssl-run/libbearssl.a
# libtcc.a holds Mach-O objects on AArch64 Darwin, so $(CC) links libtcc-probe
# (probe/CAPABILITY.md section 11). TCC_LIB_DIR holds libtcc1.a and include/.
TCC_HOME ?= $(HOME)/.local
TCC_FLAGS = -I"$(TCC_HOME)/include" -DTCC_LIB_DIR='"$(TCC_HOME)/lib/tcc"'

.PHONY: build check check-clang clean probe-sqlite probe-libtcc probe-hash probe-tls probes

build: build/langc build/langc-fault build/fronttool build/pathtool build/notraptool build/dbtool

build/domain.c: domain/domain.lang gen/embed.c
	mkdir -p build
	$(TCC) -run gen/embed.c domain/domain.lang build/domain.c

build/langc: $(SRC) $(DB) $(HEADERS) build/domain.c build/probe/sqlite3.o $(BEARSSL_RUN_LIB)
	$(TCC) $(CFLAGS) -Ivendor/sqlite -Ivendor/bearssl/inc -o build/langc $(SRC) $(DB) build/domain.c build/probe/sqlite3.o $(BEARSSL_RUN_LIB)

# The same source list with the fault shim (design section 6.1). Only this
# binary reads ERRAND_FAULT.
build/langc-fault: $(SRC) $(DB) $(HEADERS) build/domain.c build/probe/sqlite3.o $(BEARSSL_RUN_LIB)
	$(TCC) $(CFLAGS) -DERRAND_FAULT_SHIM=1 -Ivendor/sqlite -Ivendor/bearssl/inc -o build/langc-fault $(SRC) $(DB) build/domain.c build/probe/sqlite3.o $(BEARSSL_RUN_LIB)

build/fronttool: $(FRONT_TOOL) $(HEADERS) $(BEARSSL_RUN_LIB)
	mkdir -p build
	$(TCC) $(CFLAGS) -Ivendor/bearssl/inc -o build/fronttool $(FRONT_TOOL) $(BEARSSL_RUN_LIB)

build/pathtool: $(PATH_TOOL) $(HEADERS) $(BEARSSL_RUN_LIB)
	mkdir -p build
	$(TCC) $(CFLAGS) -Ivendor/bearssl/inc -o build/pathtool $(PATH_TOOL) $(BEARSSL_RUN_LIB)

build/notraptool: $(NOTRAP_TOOL) $(HEADERS)
	mkdir -p build
	$(TCC) $(CFLAGS) -o build/notraptool $(NOTRAP_TOOL)

build/dbtool: $(DB_TOOL) $(HEADERS) build/domain.c build/probe/sqlite3.o $(BEARSSL_RUN_LIB)
	mkdir -p build
	$(TCC) $(CFLAGS) -Ivendor/sqlite -Ivendor/bearssl/inc -o build/dbtool $(DB_TOOL) build/domain.c build/probe/sqlite3.o $(BEARSSL_RUN_LIB)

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

build/probe/hash-probe: probe/hash-probe.c src/db/fr.c src/db/poseidon2.c src/db/fr.h src/db/poseidon2.h
	mkdir -p build/probe
	$(TCC) $(CFLAGS) -o build/probe/hash-probe probe/hash-probe.c src/db/fr.c src/db/poseidon2.c

build/probe/bearssl/%.o: vendor/bearssl/src/%.c $(BEARSSL_HDR)
	@mkdir -p $(dir $@)
	@$(TCC) -std=c99 -Wall -Werror $(BEARSSL_FLAGS) -Ivendor/bearssl/inc -Ivendor/bearssl/src -c -o $@ $<

build/probe/libbearssl.a: $(BEARSSL_OBJ)
	mkdir -p build/probe
	rm -f build/probe/libbearssl.a
	$(TCC) -ar rcs build/probe/libbearssl.a $(BEARSSL_OBJ)

build/bearssl-run/%.o: vendor/bearssl/src/%.c $(BEARSSL_HDR)
	@mkdir -p $(dir $@)
	@$(TCC) -std=c99 -Wall -Werror $(BEARSSL_RUN_FLAGS) -Ivendor/bearssl/inc -Ivendor/bearssl/src -c -o $@ $<

$(BEARSSL_RUN_LIB): $(BEARSSL_RUN_OBJ)
	mkdir -p build/bearssl-run
	rm -f $(BEARSSL_RUN_LIB)
	$(TCC) -ar rcs $(BEARSSL_RUN_LIB) $(BEARSSL_RUN_OBJ)

build/probe/tls-probe: probe/tls-probe.c build/probe/libbearssl.a
	mkdir -p build/probe
	$(TCC) $(CFLAGS) -Ivendor/bearssl/inc -o build/probe/tls-probe probe/tls-probe.c build/probe/libbearssl.a

# The loopback HTTP and TLS server of the S5 `net` run vectors. It uses the
# probe object set of BearSSL, which takes its entropy from the OS.
build/test/http-fixture: test/http-fixture.c build/probe/libbearssl.a
	mkdir -p build/test
	$(TCC) $(CFLAGS) -Ivendor/bearssl/inc -o build/test/http-fixture test/http-fixture.c build/probe/libbearssl.a

probe-sqlite: build/probe/sqlite-probe
	@tmp=$$(mktemp -d "$${TMPDIR:-/tmp}/errand-sqlite.XXXXXXXX") || exit; \
	trap 'rm -rf "$$tmp"' EXIT; \
	build/probe/sqlite-probe "$$tmp/errand.db"

probe-libtcc: build/probe/libtcc-probe
	build/probe/libtcc-probe

probe-hash: build/probe/hash-probe
	build/probe/hash-probe

probe-tls: build/probe/tls-probe probe/tls-ca.crt.txt
	build/probe/tls-probe probe/tls-ca.crt.txt

probes: probe-sqlite probe-libtcc probe-hash probe-tls

check-clang: build/domain.c
	$(CC) $(CLANG_FLAGS) -Ivendor/sqlite -Ivendor/bearssl/inc $(SRC) $(DB) build/domain.c
	$(CC) $(CLANG_FLAGS) -DERRAND_FAULT_SHIM=1 -Ivendor/sqlite -Ivendor/bearssl/inc $(SRC) $(DB) build/domain.c
	$(CC) $(CLANG_FLAGS) -Ivendor/bearssl/inc $(FRONT_TOOL)
	$(CC) $(CLANG_FLAGS) -Ivendor/bearssl/inc $(PATH_TOOL)
	$(CC) $(CLANG_FLAGS) $(NOTRAP_TOOL)
	$(CC) $(CLANG_FLAGS) -Ivendor/sqlite -Ivendor/bearssl/inc $(DB_TOOL) build/domain.c
	$(CC) $(CLANG_FLAGS) -Ivendor/sqlite probe/sqlite-probe.c
	$(CC) $(CLANG_FLAGS) $(TCC_FLAGS) probe/libtcc-probe.c
	$(CC) $(CLANG_FLAGS) probe/hash-probe.c src/db/fr.c src/db/poseidon2.c
	$(CC) $(CLANG_FLAGS) -Ivendor/bearssl/inc probe/tls-probe.c
	$(CC) $(CLANG_FLAGS) -Ivendor/bearssl/inc test/http-fixture.c

check: build/langc build/langc-fault build/fronttool build/pathtool build/notraptool build/dbtool build/probe/sqlite-probe build/probe/libtcc-probe build/probe/hash-probe build/probe/tls-probe build/test/http-fixture check-clang
	sh test/gate.sh
	sh test/review.sh
	build/fronttool
	build/pathtool

clean:
	rm -rf build
