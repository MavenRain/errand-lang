# Builds the errand-lang kernel with TinyCC and libtcc. S2 ports
# the kernel of notary-lang 1bcab14 (rampart-lang b935f1a, pontoon-lang a82331d).
# See README.md.
TCC ?= tcc
# Only the independent syntax, sanitizer and symbol checks use CC.
CC ?= cc
CFLAGS = -std=c99 -Wall -Werror -Isrc
CC_FLAGS = -std=c99 -Wall -Wextra -Wswitch-enum -Werror -fno-common -Isrc
CLANG_FLAGS = $(CC_FLAGS) -fsyntax-only
FRONT = src/front/base.c src/front/bigint.c src/front/crypto.c src/front/json.c src/front/script.c src/front/lexer.c src/front/parser.c src/front/front.c src/front/imports.c src/front/pattern_core.c src/front/pattern.c src/front/eval.c src/front/ops.c src/front/check.c src/front/lower.c src/front/gen_lower.c
RUN = src/run/run.c src/run/world.c src/run/state_copy.c src/run/shim.c src/run/cmd_env.c src/run/cmd_fs.c src/run/cmd_proc.c src/run/cmd_http.c
TARGET = src/c99.c src/native.c
SRC = src/main.c src/fmt.c src/check_json.c $(FRONT) $(RUN) src/run/run_host.c $(TARGET) src/mcp_proto.c src/mcp.c src/serve.c src/serve_tools.c
FRONT_TOOL = test/fronttool.c $(filter-out src/front/front.c src/front/lower.c,$(FRONT))
PATH_TOOL = test/pathtool.c $(filter-out src/front/front.c src/front/lower.c src/front/gen_lower.c,$(FRONT))
UB_TOOL = test/ubtool.c
MCP_TOOL = test/mcptool.c src/mcp_proto.c src/front/json.c
SERVICE_TOOL = test/servicetool.c test/discovery.c test/service_json.c src/serve.c src/front/json.c src/front/crypto.c
FMT_TOOL = test/fmttool.c src/fmt.c src/front/base.c src/front/lexer.c src/front/parser.c
CHECK_JSON_TOOL = test/checkjsontool.c src/check_json.c $(filter-out src/front/lower.c src/front/gen_lower.c,$(FRONT))
TOK_TOOL = test/toktool.c src/front/base.c
# The codebase database of slice S3.
DB = src/db/fr.c src/db/poseidon2.c src/db/tree.c src/db/db.c src/db/store.c src/db/export.c src/db/query.c
SERVICE_SAN = $(SERVICE_TOOL) src/serve_tools.c src/check_json.c src/fmt.c $(DB) \
  $(filter-out src/front/lower.c src/front/gen_lower.c src/front/crypto.c src/front/json.c,$(FRONT))
SERVICE_SAN_FLAGS = -fsanitize=address,undefined,integer -fno-omit-frame-pointer \
  -fno-sanitize=unsigned-integer-overflow,unsigned-shift-base -fno-sanitize-recover=all
DB_TOOL = test/dbtool.c $(DB) $(filter-out src/front/lower.c src/front/gen_lower.c,$(FRONT))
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
# Keep the host object set of BearSSL for Clang validation and UBSan.
# Same no-OS-call flags as build/bearssl-run/libbearssl.a.
BEARSSL_CC_OBJ = $(patsubst vendor/bearssl/src/%.c,build/bearssl-cc/%.o,$(BEARSSL_SRC))
BEARSSL_CC_LIB = build/bearssl-cc/libbearssl.a
# The S6 ELF runtime archives for langc build executables (Q-S6-3 (a), Q-S6-14 (a)).
# Built by $(TCC) from runtime front, run, driver, and bearssl-run objects.
RT_FRONT = src/front/base.c src/front/bigint.c src/front/crypto.c src/front/json.c src/front/script.c src/front/pattern_core.c src/front/pattern.c src/front/ops.c src/front/eval.c
RT_FRONT_OBJ = $(patsubst src/front/%.c,build/rt/front/%.o,$(RT_FRONT))
RT_RUN_OBJ = $(patsubst src/run/%.c,build/rt/run/%.o,$(RUN))
RT_RUN_FAULT_OBJ = $(patsubst src/run/%.c,build/rt/run-fault/%.o,$(RUN))
RT_MAIN_OBJ = build/rt/rt_main.o
RT_LIB = build/rt/librt.a
RT_FAULT_LIB = build/rt/librt-fault.a
# TinyCC links ELF objects into a native executable on Darwin (O17).
# TCC_LIB_DIR holds libtcc1.a and include/.
TCC_HOME ?= $(HOME)/.local
TCC_LIB ?= $(TCC_HOME)/lib/libtcc-tiny.a
TCC_INPUTS = $(TCC_LIB) $(TCC_HOME)/include/libtcc.h Makefile
TCC_FLAGS = -I"$(TCC_HOME)/include" -DTCC_LIB_DIR='"$(TCC_HOME)/lib/tcc"'

.PHONY: build check check-required check-clang check-bearssl-nm check-rt-nm clean probe-sqlite probe-libtcc probe-hash probe-tls probes tokens-twins ports-diff

build: build/langc build/langc-fault build/fronttool build/pathtool build/ubtool build/dbtool build/mcptool build/servicetool build/mcp.tcc.o build/fmttool build/fmt.tcc.o build/checkjsontool build/check_json.tcc.o build/toktool $(RT_LIB) $(RT_FAULT_LIB)

build/domain.c: domain/domain.lang gen/embed.c Makefile
	mkdir -p build
	$(TCC) -run gen/embed.c domain/domain.lang build/domain.c

ifeq ($(wildcard $(TCC_LIB)),)
$(TCC_LIB):
	$(error Missing $@. See README.md for the TinyCC archive build or set TCC_LIB)
endif

# A wildcard drops removed headers. Keep its expansion from the last
# successful link so make -q also notices additions with old timestamps.
LANGC_HEADERS := headers $(sort $(HEADERS))
ifneq ($(LANGC_HEADERS),$(shell cat build/langc.headers 2>/dev/null))
.PHONY: build/langc
endif

build/langc: $(SRC) $(DB) $(HEADERS) build/domain.c build/probe/sqlite3.o $(BEARSSL_RUN_LIB) $(TCC_INPUTS)
	mkdir -p build
	$(TCC) $(CFLAGS) $(TCC_FLAGS) -DERRAND_RT_LIB='"$(CURDIR)/$(RT_LIB)"' -Ivendor/sqlite -Ivendor/bearssl/inc -o build/langc $(SRC) $(DB) build/domain.c build/probe/sqlite3.o $(BEARSSL_RUN_LIB) "$(TCC_LIB)"
	@printf '%s\n' '$(subst ','"'"',$(LANGC_HEADERS))' > $@.headers

# The same source list with the fault shim (design section 6.1). Only this
# binary reads ERRAND_FAULT.
build/langc-fault: $(SRC) $(DB) $(HEADERS) build/domain.c build/probe/sqlite3.o $(BEARSSL_RUN_LIB) $(TCC_INPUTS)
	mkdir -p build
	$(TCC) $(CFLAGS) $(TCC_FLAGS) -DERRAND_FAULT_SHIM=1 -DERRAND_RT_LIB='"$(CURDIR)/$(RT_FAULT_LIB)"' -Ivendor/sqlite -Ivendor/bearssl/inc -o build/langc-fault $(SRC) $(DB) build/domain.c build/probe/sqlite3.o $(BEARSSL_RUN_LIB) "$(TCC_LIB)"

build/fronttool: $(FRONT_TOOL) $(HEADERS) $(BEARSSL_RUN_LIB)
	mkdir -p build
	$(TCC) $(CFLAGS) -Ivendor/bearssl/inc -o build/fronttool $(FRONT_TOOL) $(BEARSSL_RUN_LIB)

build/pathtool: $(PATH_TOOL) $(HEADERS) $(BEARSSL_RUN_LIB)
	mkdir -p build
	$(TCC) $(CFLAGS) -Ivendor/bearssl/inc -o build/pathtool $(PATH_TOOL) $(BEARSSL_RUN_LIB)

build/ubtool: $(UB_TOOL)
	mkdir -p build
	$(TCC) $(CFLAGS) -o build/ubtool $(UB_TOOL)

build/mcptool: $(MCP_TOOL) $(HEADERS)
	mkdir -p build
	$(TCC) $(CFLAGS) -o build/mcptool $(MCP_TOOL)

build/servicetool: $(SERVICE_TOOL) test/service_test.h $(HEADERS)
	mkdir -p build
	$(TCC) $(CFLAGS) -o $@ $(SERVICE_TOOL)

build/probe/sqlite3-cc.o: vendor/sqlite/sqlite3.c vendor/sqlite/sqlite3.h
	mkdir -p build/probe
	$(CC) $(SQLITE_FLAGS) -c -o $@ vendor/sqlite/sqlite3.c

build/servicetool.san: $(SERVICE_SAN) test/service_test.h $(HEADERS) build/domain.c build/probe/sqlite3-cc.o $(BEARSSL_CC_LIB)
	$(CC) $(CC_FLAGS) $(SERVICE_SAN_FLAGS) -DSERVICE_INLINE -Ivendor/sqlite -Ivendor/bearssl/inc \
	  -o $@ $(SERVICE_SAN) build/domain.c build/probe/sqlite3-cc.o $(BEARSSL_CC_LIB)

.PHONY: check-service
check-service: build/langc $(RT_LIB) build/servicetool build/servicetool.san
	build/langc fmt --check service/policy.lang
	build/langc fmt --check service/port.lang
	build/langc fmt --check service/payment.lang
	build/langc check --json service/policy.lang
	build/langc check --json service/port.lang
	build/langc check --json service/payment.lang
	build/langc run service/policy.lang main > build/service.catalog
	build/langc run service/policy.lang verify
	build/servicetool
	build/servicetool.san

# S7 U7: compile the MCP tool glue separately with $(TCC).
build/mcp.tcc.o: src/mcp.c $(HEADERS)
	mkdir -p build
	$(TCC) $(CFLAGS) -Ivendor/sqlite -Ivendor/bearssl/inc -c -o build/mcp.tcc.o src/mcp.c

build/fmttool: $(FMT_TOOL) $(HEADERS)
	mkdir -p build
	$(TCC) $(CFLAGS) -o build/fmttool $(FMT_TOOL)

build/importtool: test/importtool.c
	mkdir -p build
	$(TCC) $(CFLAGS) -o $@ $<

.PHONY: check-imports
check-imports: build/langc build/importtool $(RT_LIB)
	build/importtool

# Refuse the names of the Rust build tools in the files of this repo.
.PHONY: check-no-rust
check-no-rust: build/langc $(RT_LIB)
	build/langc fmt --check scripts/no-rust.lang
	build/langc fmt --check scripts/no-rust-tests.lang
	build/langc check --json scripts/no-rust.lang
	build/langc check --json scripts/no-rust-tests.lang
	build/langc run scripts/no-rust-tests.lang main "$(CURDIR)"
	build/langc run scripts/no-rust.lang self .

# S8 U3: compile src/fmt.c separately with $(TCC).
build/fmt.tcc.o: src/fmt.c $(HEADERS)
	mkdir -p build
	$(TCC) $(CFLAGS) -c -o build/fmt.tcc.o src/fmt.c

build/checkjsontool: $(CHECK_JSON_TOOL) $(HEADERS) build/domain.c $(BEARSSL_RUN_LIB)
	mkdir -p build
	$(TCC) $(CFLAGS) -Ivendor/bearssl/inc -o build/checkjsontool $(CHECK_JSON_TOOL) build/domain.c $(BEARSSL_RUN_LIB)

# S8 U5: compile src/check_json.c separately with $(TCC).
build/check_json.tcc.o: src/check_json.c $(HEADERS)
	mkdir -p build
	$(TCC) $(CFLAGS) -Ivendor/bearssl/inc -c -o build/check_json.tcc.o src/check_json.c

build/toktool: $(TOK_TOOL) src/front/base.h
	mkdir -p build
	$(TCC) $(CFLAGS) -o build/toktool $(TOK_TOOL)

build/dbtool: $(DB_TOOL) $(HEADERS) build/domain.c build/probe/sqlite3.o $(BEARSSL_RUN_LIB)
	mkdir -p build
	$(TCC) $(CFLAGS) -Ivendor/sqlite -Ivendor/bearssl/inc -o build/dbtool $(DB_TOOL) build/domain.c build/probe/sqlite3.o $(BEARSSL_RUN_LIB)

build/probe/sqlite3.o: vendor/sqlite/sqlite3.c vendor/sqlite/sqlite3.h Makefile
	mkdir -p build/probe
	$(TCC) $(SQLITE_FLAGS) -c -o build/probe/sqlite3.o vendor/sqlite/sqlite3.c

build/probe/sqlite-probe: probe/sqlite-probe.c build/probe/sqlite3.o
	$(TCC) $(CFLAGS) -Ivendor/sqlite -o build/probe/sqlite-probe probe/sqlite-probe.c build/probe/sqlite3.o

# Relink against the requested TinyCC installation on every probe build.
.PHONY: build/probe/libtcc-probe
build/probe/libtcc-probe: probe/libtcc-probe.c $(TCC_INPUTS)
	mkdir -p build/probe
	$(TCC) $(CFLAGS) $(TCC_FLAGS) -o build/probe/libtcc-probe probe/libtcc-probe.c "$(TCC_LIB)"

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

# A different source set must recreate the archive. A different header
# set must recompile its members as well, even after a header disappears.
BEARSSL_INPUTS := bearssl $(sort $(BEARSSL_SRC) $(BEARSSL_HDR))
ifneq ($(BEARSSL_INPUTS),$(shell cat $(BEARSSL_RUN_LIB).inputs 2>/dev/null))
.PHONY: bearssl-inputs-changed
# A partial rebuild can change objects without reaching the archive recipe.
bearssl-inputs-changed:
	@rm -f $(BEARSSL_RUN_LIB).inputs
$(BEARSSL_RUN_OBJ) $(BEARSSL_RUN_LIB): bearssl-inputs-changed
endif

build/bearssl-run/%.o: vendor/bearssl/src/%.c $(BEARSSL_HDR) Makefile
	@mkdir -p $(dir $@)
	@$(TCC) -std=c99 -Wall -Werror $(BEARSSL_RUN_FLAGS) -Ivendor/bearssl/inc -Ivendor/bearssl/src -c -o $@ $<

$(BEARSSL_RUN_LIB): $(BEARSSL_RUN_OBJ) Makefile
	mkdir -p build/bearssl-run
	rm -f $(BEARSSL_RUN_LIB)
	$(TCC) -ar rcs $(BEARSSL_RUN_LIB) $(BEARSSL_RUN_OBJ)
	@printf '%s\n' '$(subst ','"'"',$(BEARSSL_INPUTS))' > $@.inputs

build/bearssl-cc/%.o: vendor/bearssl/src/%.c $(BEARSSL_HDR)
	@mkdir -p $(dir $@)
	@$(CC) -std=c99 -Wall -Werror $(BEARSSL_RUN_FLAGS) -Ivendor/bearssl/inc -Ivendor/bearssl/src -c -o $@ $<

$(BEARSSL_CC_LIB): $(BEARSSL_CC_OBJ)
	mkdir -p build/bearssl-cc
	rm -f $(BEARSSL_CC_LIB)
	ar rcS $(BEARSSL_CC_LIB) $(BEARSSL_CC_OBJ)
	ranlib -no_warning_for_no_symbols $(BEARSSL_CC_LIB)

build/rt/front/%.o: src/front/%.c $(HEADERS) $(BEARSSL_HDR)
	@mkdir -p $(dir $@)
	$(TCC) $(CFLAGS) -Ivendor/bearssl/inc -c -o $@ $<

build/rt/run/%.o: src/run/%.c $(HEADERS) $(BEARSSL_HDR)
	@mkdir -p $(dir $@)
	$(TCC) $(CFLAGS) -Ivendor/bearssl/inc -c -o $@ $<

build/rt/run-fault/%.o: src/run/%.c $(HEADERS) $(BEARSSL_HDR)
	@mkdir -p $(dir $@)
	$(TCC) $(CFLAGS) -DERRAND_FAULT_SHIM=1 -Ivendor/bearssl/inc -c -o $@ $<

$(RT_MAIN_OBJ): src/run/rt_main.c $(HEADERS) $(BEARSSL_HDR)
	@mkdir -p $(dir $@)
	$(TCC) $(CFLAGS) -Ivendor/bearssl/inc -c -o $@ $<

$(RT_LIB): $(RT_MAIN_OBJ) $(RT_RUN_OBJ) $(RT_FRONT_OBJ) $(BEARSSL_RUN_OBJ)
	mkdir -p build/rt
	rm -f $(RT_LIB)
	$(TCC) -ar rcs $(RT_LIB) $(RT_MAIN_OBJ) $(RT_RUN_OBJ) $(RT_FRONT_OBJ) $(BEARSSL_RUN_OBJ)

$(RT_FAULT_LIB): $(RT_MAIN_OBJ) $(RT_RUN_FAULT_OBJ) $(RT_FRONT_OBJ) $(BEARSSL_RUN_OBJ)
	mkdir -p build/rt
	rm -f $(RT_FAULT_LIB)
	$(TCC) -ar rcs $(RT_FAULT_LIB) $(RT_MAIN_OBJ) $(RT_RUN_FAULT_OBJ) $(RT_FRONT_OBJ) $(BEARSSL_RUN_OBJ)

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

# Expand every build recipe, including up-to-date targets, with CC forbidden.
.PHONY: check-tcc
check-tcc:
	@$(MAKE) -nB 'CC=$$(error CC is reserved for validation)' build build/probe/sqlite-probe build/probe/libtcc-probe build/probe/hash-probe build/probe/tls-probe >/dev/null

check: check-tcc check-service check-imports check-no-rust

check-clang: build/domain.c
	$(CC) $(CLANG_FLAGS) $(TCC_FLAGS) -DERRAND_RT_LIB='"$(CURDIR)/$(RT_LIB)"' -Ivendor/sqlite -Ivendor/bearssl/inc $(SRC) $(DB) build/domain.c
	$(CC) $(CLANG_FLAGS) $(TCC_FLAGS) -DERRAND_FAULT_SHIM=1 -DERRAND_RT_LIB='"$(CURDIR)/$(RT_FAULT_LIB)"' -Ivendor/sqlite -Ivendor/bearssl/inc $(SRC) $(DB) build/domain.c
	$(CC) $(CLANG_FLAGS) -Ivendor/bearssl/inc src/run/rt_main.c
	$(CC) $(CLANG_FLAGS) -Ivendor/bearssl/inc $(FRONT_TOOL)
	$(CC) $(CLANG_FLAGS) -Ivendor/bearssl/inc $(PATH_TOOL)
	$(CC) $(CLANG_FLAGS) $(UB_TOOL)
	$(CC) $(CLANG_FLAGS) $(MCP_TOOL)
	$(CC) $(CLANG_FLAGS) $(SERVICE_TOOL)
	$(CC) $(CLANG_FLAGS) $(FMT_TOOL)
	$(CC) $(CLANG_FLAGS) test/importtool.c
	$(CC) $(CLANG_FLAGS) -Ivendor/bearssl/inc $(CHECK_JSON_TOOL) build/domain.c
	$(CC) $(CLANG_FLAGS) $(TOK_TOOL)
	$(CC) $(CLANG_FLAGS) -Ivendor/sqlite -Ivendor/bearssl/inc $(DB_TOOL) build/domain.c
	$(CC) $(CLANG_FLAGS) -Ivendor/sqlite probe/sqlite-probe.c
	$(CC) $(CLANG_FLAGS) $(TCC_FLAGS) probe/libtcc-probe.c
	$(CC) $(CLANG_FLAGS) probe/hash-probe.c src/db/fr.c src/db/poseidon2.c
	$(CC) $(CLANG_FLAGS) -Ivendor/bearssl/inc probe/tls-probe.c
	$(CC) $(CLANG_FLAGS) -Ivendor/bearssl/inc test/http-fixture.c
	$(CC) $(CLANG_FLAGS) test/nativeubsan.c

check-bearssl-nm: $(BEARSSL_RUN_LIB) $(BEARSSL_CC_LIB)
	@tmp=$$(mktemp -d "$${TMPDIR:-/tmp}/errand-nm.XXXXXXXX") || exit; \
	trap 'rm -rf "$$tmp"' EXIT; \
	export LC_ALL=C; \
	for set in bearssl-run bearssl-cc; do \
	  : >"$$tmp/e"; \
	  if [ "$$set" = "bearssl-run" ]; then \
	    nm -u $(BEARSSL_RUN_OBJ) 2>>"$$tmp/e" | awk 'NF && !/:$$/ { print $$NF }' | sort -u >"$$tmp/us"; \
	    nm -U $(BEARSSL_RUN_OBJ) 2>>"$$tmp/e" | awk 'NF && !/:$$/ { print $$NF }' | sort -u >"$$tmp/ds"; \
	    printf '_memcmp\n_memcpy\n_memmove\n_memset\n_strlen\n' | sort -u >"$$tmp/allow"; \
	  else \
	    nm -u $(BEARSSL_CC_OBJ) 2>>"$$tmp/e" | awk 'NF && !/:$$/ { print $$NF }' | sort -u >"$$tmp/us"; \
	    nm -U $(BEARSSL_CC_OBJ) 2>>"$$tmp/e" | awk 'NF && !/:$$/ { print $$NF }' | sort -u >"$$tmp/ds"; \
	    printf '___memcpy_chk\n___memmove_chk\n___memset_chk\n___stack_chk_fail\n___stack_chk_guard\n_memcmp\n_memcpy\n_memmove\n_memset\n_strlen\n' | sort -u >"$$tmp/allow"; \
	  fi; \
	  comm -23 "$$tmp/us" "$$tmp/ds" >"$$tmp/ext"; \
	  comm -23 "$$tmp/ext" "$$tmp/allow" >"$$tmp/bad"; \
	  if [ ! -s "$$tmp/ds" ] || [ -s "$$tmp/e" ] || [ -s "$$tmp/bad" ]; then \
	    echo "FAIL check-bearssl-nm $$set: disallowed=$$(tr '\n' ' ' <"$$tmp/bad")"; \
	    cat "$$tmp/e"; \
	    exit 1; \
	  fi; \
	done

check-rt-nm: $(RT_LIB) $(RT_FAULT_LIB)
	@tmp=$$(mktemp -d "$${TMPDIR:-/tmp}/errand-rt-nm.XXXXXXXX") || exit; \
	trap 'rm -rf "$$tmp"' EXIT; \
	export LC_ALL=C; \
	nm -g $(RT_LIB) >"$$tmp/rt_g" 2>"$$tmp/e" && \
	nm $(RT_LIB) >"$$tmp/rt_all" 2>>"$$tmp/e" && \
	nm -g $(RT_FAULT_LIB) >"$$tmp/fault_g" 2>>"$$tmp/e" && \
	nm $(RT_FAULT_LIB) >"$$tmp/fault_all" 2>>"$$tmp/e" || { cat "$$tmp/e"; exit 1; }; \
	if [ -s "$$tmp/e" ] || [ ! -s "$$tmp/rt_g" ] || [ ! -s "$$tmp/fault_g" ]; then \
	  echo "FAIL check-rt-nm: nm failed or empty archive"; \
	  cat "$$tmp/e"; \
	  exit 1; \
	fi; \
	awk ' \
	  /:$$/ { mem = $$0; sub(/:$$/, "", mem); sub(/^.*\(/, "", mem); sub(/\)$$/, "", mem); next } \
	  NF >= 2 { \
	    typ = $$(NF - 1); sym = $$NF; sub(/^_/, "", sym); \
	    if (typ == "T" && sym == "rt_run_standalone") has_rt_main = 1; \
	    if (typ == "T" && sym == "run_entry") has_run_entry = 1; \
	    if (typ == "T" && sym == "run_serve") has_run_serve = 1; \
	    if (typ == "T" && sym == "sh_fault_init") bad = bad " T:sh_fault_init(" mem ")"; \
	  } \
	  END { \
	    if (!has_rt_main) bad = bad " missing:rt_run_standalone"; \
	    if (!has_run_entry) bad = bad " missing:run_entry"; \
	    if (!has_run_serve) bad = bad " missing:run_serve"; \
	    if (bad != "") { print "FAIL check-rt-nm librt.a:" bad; exit 1; } \
	  } \
	' "$$tmp/rt_g" && \
	awk ' \
	  /:$$/ { mem = $$0; sub(/:$$/, "", mem); sub(/^.*\(/, "", mem); sub(/\)$$/, "", mem); next } \
	  NF >= 2 { \
	    typ = $$(NF - 1); sym = $$NF; sub(/^_/, "", sym); \
	    if (sym == "rt_module_apply") { \
	      if (mem == "rt_main.o" && typ == "U") has_apply_undef = 1; \
	      else bad = bad " rt_module_apply(" mem ":" typ ")"; \
	    } \
	    if (sym == "script_entry_info" || sym == "serve_entry_info" || sym == "check_program" || sym == "front_load" || \
	        sym == "sqlite3_open_v2" || sym == "tcc_new" || sym == "domain_source" || \
	        sym == "shim_hit" || sym == "fault_rules" || sym == "shim_calls" || \
	        sym == "mcp_run" || sym == "mcp_serve" || sym == "check_summary_print" || \
	        sym == "serve_run" || sym == "serve_step" || sym == "serve_tool" || sym == "query_guest" || \
	        sym == "check_json_run" || sym == "check_json_write" || sym == "check_json_hint" || \
	        sym == "fmt_source" || sym == "fmt_decls") \
	      bad = bad " " sym "(" mem ")"; \
	  } \
	  END { \
	    if (!has_apply_undef) bad = bad " missing:U:rt_module_apply(rt_main.o)"; \
	    if (bad != "") { print "FAIL check-rt-nm librt.a forbidden:" bad; exit 1; } \
	  } \
	' "$$tmp/rt_all" && \
	awk ' \
	  /:$$/ { mem = $$0; sub(/:$$/, "", mem); sub(/^.*\(/, "", mem); sub(/\)$$/, "", mem); next } \
	  NF >= 2 { \
	    typ = $$(NF - 1); sym = $$NF; sub(/^_/, "", sym); \
	    if (typ == "T" && sym == "sh_fault_init") has_fault = 1; \
	  } \
	  END { \
	    if (!has_fault) { print "FAIL check-rt-nm librt-fault.a: missing:T:sh_fault_init"; exit 1; } \
	  } \
	' "$$tmp/fault_g" && \
	awk ' \
	  /:$$/ { mem = $$0; sub(/:$$/, "", mem); sub(/^.*\(/, "", mem); sub(/\)$$/, "", mem); next } \
	  NF >= 2 { \
	    sym = $$NF; sub(/^_/, "", sym); \
	    if (sym == "script_entry_info" || sym == "serve_entry_info" || sym == "check_program" || sym == "front_load" || \
	        sym == "sqlite3_open_v2" || sym == "tcc_new" || sym == "domain_source" || \
	        sym == "mcp_run" || sym == "mcp_serve" || sym == "check_summary_print" || \
	        sym == "serve_run" || sym == "serve_step" || sym == "serve_tool" || sym == "query_guest" || \
	        sym == "check_json_run" || sym == "check_json_write" || sym == "check_json_hint" || \
	        sym == "fmt_source" || sym == "fmt_decls") \
	      bad = bad " " sym "(" mem ")"; \
	  } \
	  END { \
	    if (bad != "") { print "FAIL check-rt-nm librt-fault.a forbidden:" bad; exit 1; } \
	  } \
	' "$$tmp/fault_all"

check: build/langc build/langc-fault build/fronttool build/pathtool build/ubtool build/dbtool build/mcptool build/mcp.tcc.o build/fmttool build/fmt.tcc.o build/checkjsontool build/check_json.tcc.o build/toktool $(RT_LIB) $(RT_FAULT_LIB) build/probe/sqlite-probe build/probe/libtcc-probe build/probe/hash-probe build/probe/tls-probe build/test/http-fixture check-clang check-bearssl-nm check-rt-nm
	sh test/gate.sh
	sh test/review.sh
	build/fronttool
	build/pathtool
	@-$(if $(shell /usr/bin/which ../warrant-gate/build/warrant-advisory),\
		../warrant-gate/build/warrant-advisory errand,\
		echo 'WARNING Warrant errand advisory UNAVAILABLE (build ../warrant-gate first).')

check-required: check
	@build/langc run ../warrant-gate/required.lang enforce errand

tokens-twins: build/langc
	sh test/tokens-twins.sh

ports-diff: build/langc $(RT_LIB)
	build/langc run ports/runner.lang main

clean:
	rm -rf build
