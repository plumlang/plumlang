# SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0
#
# Build Plumlang.
#
#   make                  release build -> ./plum
#   make release-lto      release build with link-time optimisation (-flto)
#   make release-pgo      ...and profile-guided optimisation: build instrumented,
#                         train on bench/ and examples/ (tools/pgo-train.sh), rebuild
#                         with the profile. For release binaries (bench/README.md)
#   make debug            debug build (-O0 -g)
#   make sanitize         debug build under AddressSanitizer + UBSan
#   make lib              the embedding library, build/MODE/libplum.a, with the API of
#                         include/plum/embed.h (docs/embedding.md)
#   make embed-example    build examples/embed against it, run it, check its output
#   make test             unit, smoke, harness, golden, formatter, REPL, package and language server
#                         tests, and the WebAssembly build's if there is one (make wasm)
#   make sanitize test    the tests, under the sanitizers
#   make errors-embed     regenerate src/cli/explain_text.c from docs/errors.md (plum explain)
#   make ffi-shapes       regenerate src/stdlib/ffi_shapes.c, the C calls of foreign functions
#   make golden-update    rewrite golden expectations from actual output (and the REPL's)
#   make format           format the C sources with clang-format
#   make format-check     fail if anything is not formatted
#   make clean
#   make fuzz             build the fuzz targets (tests/fuzz) and run each one
#                         for FUZZ_TIME seconds (default 60): make fuzz FUZZ_TIME=600
#   make fuzz-build       only build them, into build/fuzz/fuzz-NAME
#   make wasm             the WebAssembly build for the browser playground:
#                         build/wasm/plum.js and plum.wasm (docs/playground.md)
#   make NANBOX=1 ...     any of these with NaN-boxed 8-byte values instead of the
#                         default 16-byte ones (src/vm/value.h, bench/README.md)
#   make SQLITE=0 ...     any of these without SQLite (vendor/sqlite): the sqlite
#                         module then says it is unavailable. The WebAssembly
#                         build is always without it
#
# The fuzz targets need clang with libFuzzer (FUZZ_CC=clang, the default)
# on Linux or macOS; nothing else in the build depends on them. Crashes
# land in build/fuzz/crashes/NAME; see tests/fuzz/README.md.
#
# Each mode builds into its own directory under build/, and ./plum is a copy
# of the last binary built.

CC      ?= cc
FUZZ_CC   ?= clang
FUZZ_TIME ?= 60
FUZZ_TARGETS := lexer parser check run json format http inflate bigint regex decimal yaml xml markdown template websocket
STD     := -std=c11
WARN    := -Wall -Wextra -Wpedantic -Werror -Wshadow -Wstrict-prototypes \
           -Wmissing-prototypes -Wvla -Wformat=2 -Wundef
INCLUDE := -Iinclude -Isrc

COMMIT  := $(shell git rev-parse --short HEAD 2>/dev/null || echo unknown)
DEFS    := -DPLUM_COMMIT=\"$(COMMIT)\"

# NANBOX=1 or NANBOX=0 builds with that value layout (src/vm/value.h, #121)
# instead of the default, into a build directory of its own.
ifneq ($(NANBOX),)
  DEFS += -DPLUM_NANBOX=$(NANBOX)
  LAYOUT := -nanbox$(NANBOX)
endif

# make wasm: Emscripten's emcc if it is on the PATH, or else this image
# (docker), pinned so every build is the same.
EMSDK_IMAGE ?= emscripten/emsdk:6.0.13
EMCC        ?= emcc
WASM_JOBS   ?= 2

ifneq ($(filter fuzz fuzz-build,$(MAKECMDGOALS)),)
  MODE := fuzz
  CC := $(FUZZ_CC)
else ifneq ($(filter wasm,$(MAKECMDGOALS)),)
  MODE := wasm
  CC := $(EMCC)
else ifneq ($(filter sanitize,$(MAKECMDGOALS)),)
  MODE := sanitize
else ifneq ($(filter debug,$(MAKECMDGOALS)),)
  MODE := debug
else
  MODE := release
endif

# SQLite, vendored under vendor/sqlite (see its README.md), for the sqlite
# module; built the same way, with its own options. SQLITE=0 leaves it out
# (and the WebAssembly build always does): the module is still there, but
# says it is unavailable. One connection is only ever used by one thread
# at a time (an isolate runs on one thread at a time), which is SQLite's
# multi-thread mode.
SQLITE ?= 1
ifeq ($(MODE),wasm)
  SQLITE := 0
endif
SQLITE_DEFS := -DSQLITE_THREADSAFE=2 -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_DQS=0 \
               -DSQLITE_DEFAULT_MEMSTATUS=0 -DSQLITE_OMIT_DEPRECATED -DSQLITE_OMIT_SHARED_CACHE \
               -DSQLITE_LIKE_DOESNT_MATCH_BLOBS -DSQLITE_TRUSTED_SCHEMA=0 \
               -DSQLITE_DEFAULT_FOREIGN_KEYS=1 -DSQLITE_ENABLE_MATH_FUNCTIONS
ifeq ($(SQLITE),0)
  DEFS += -DPLUM_NO_SQLITE
  ifneq ($(MODE),wasm)
    LAYOUT := $(LAYOUT)-nosqlite
  endif
endif

ifeq ($(MODE),release)
  OPT := -O2 -DNDEBUG
else ifeq ($(MODE),debug)
  OPT := -O0 -g3
else ifeq ($(MODE),wasm)
  # Without Mbed TLS's TLS layer: there are no sockets in the browser
  # (src/stdlib/tls.c stubs it). Its crypto stays, for the hash module.
  OPT := -O2 -DNDEBUG -DPLUM_NO_TLS
else ifeq ($(MODE),sanitize)
  OPT := -O1 -g3 -fno-omit-frame-pointer -fsanitize=address,undefined \
         -fno-sanitize-recover=all
  LDSAN := -fsanitize=address,undefined
else
  # FUZZ_CFLAGS instrument the code, FUZZ_LDFLAGS link the sanitizers, and
  # LIB_FUZZING_ENGINE links the fuzzing engine (libFuzzer here; OSS-Fuzz
  # sets its own, and FUZZ_LD to its C++ compiler: tests/fuzz/oss-fuzz-build.sh).
  FUZZ_CFLAGS ?= -O1 -g3 -fno-omit-frame-pointer -fsanitize=fuzzer-no-link,address,undefined \
                 -fno-sanitize-recover=all
  FUZZ_LDFLAGS ?= -fsanitize=address,undefined
  LIB_FUZZING_ENGINE ?= -fsanitize=fuzzer
  # Smaller largest values (vm/value.h), to stay within the fuzzer's memory,
  # and smaller regex programs (src/stdlib/regex.c), to stay within its time
  OPT := $(FUZZ_CFLAGS) '-DPLUM_MAX_STRING=((size_t)1 << 24)' \
         '-DPLUM_MAX_LIST=((size_t)1 << 20)' -DPLUM_REGEX_MAX_PROGRAM=2000
  LDSAN := $(FUZZ_LDFLAGS) $(LIB_FUZZING_ENGINE)
endif

# LTO=1: link-time optimisation. PGO=gen builds a binary that records a
# profile as it runs; PGO=use rebuilds with it. With LTO=1 they are the
# steps of `make release-pgo`, in a build directory of their own.
# GCC writes one .gcda per object, next to it; Clang writes .profraw files
# that llvm-profdata merges into one .profdata (LLVM_PROFDATA=llvm-profdata-18
# where it has a version suffix).
IS_CLANG := $(shell $(CC) --version 2>/dev/null | grep -q clang && echo yes)
PGO_DIR  := build/pgo$(LAYOUT)
ifeq ($(shell uname -s 2>/dev/null),Darwin)
  LLVM_PROFDATA ?= xcrun llvm-profdata
else
  LLVM_PROFDATA ?= llvm-profdata
endif
ifeq ($(MODE)$(LTO),release1)
  OPT += -flto
endif
ifeq ($(MODE)$(PGO),releasegen)
  ifeq ($(IS_CLANG),yes)
    OPT += -fprofile-generate=$(CURDIR)/$(PGO_DIR)/profiles
  else
    OPT += -fprofile-generate
  endif
else ifeq ($(MODE)$(PGO),releaseuse)
  ifeq ($(IS_CLANG),yes)
    # The unit tests' main is not the main that was trained: a mismatch
    # is reported (and the count dropped), not an error.
    OPT += -fprofile-use=$(CURDIR)/$(PGO_DIR)/plum.profdata -Wno-backend-plugin
  else
    # Code the training never ran is optimised as usual, not for size;
    # objects with no profile (the unit tests) are not an error.
    OPT += -fprofile-use -fprofile-partial-training -Wno-missing-profile
  endif
endif
ifeq ($(MODE),release)
  LDOPT := $(OPT)
endif

# Mbed TLS, vendored under vendor/mbedtls (see its README.md). It is built
# with its own, relaxed warnings; our code sees its headers as system
# headers, so our strict warnings stay on for what we write.
MBEDTLS   := vendor/mbedtls
TFPSA     := $(MBEDTLS)/tf-psa-crypto
TLS_DEFS  := -DMBEDTLS_USER_CONFIG_FILE=\"mbedtls_user_config.h\" \
             -DTF_PSA_CRYPTO_USER_CONFIG_FILE=\"crypto_user_config.h\"
TLS_INCLUDE := -isystem $(MBEDTLS)/include -isystem $(TFPSA)/include \
               -isystem $(TFPSA)/drivers/builtin/include -Isrc/stdlib/tls
VENDOR_INCLUDE := -I$(MBEDTLS)/include -I$(MBEDTLS)/library -I$(TFPSA)/include \
                  -I$(TFPSA)/drivers/builtin/include -I$(TFPSA)/core \
                  -I$(TFPSA)/drivers/builtin/src -I$(TFPSA)/dispatch -I$(TFPSA)/extras \
                  -I$(TFPSA)/platform -I$(TFPSA)/utilities -Isrc/stdlib/tls
# Each function in a section of its own, so the linker drops what plum
# never calls (about 120 KB of the library). -fno-common: Mbed TLS has
# tentative definitions (mbedtls_cipher_supported), which would otherwise
# be common symbols, and macOS's ld -r keeps those global in libplum.
VENDOR_CFLAGS := $(STD) $(OPT) $(VENDOR_INCLUDE) $(TLS_DEFS) -ffunction-sections \
                 -fdata-sections -fno-common -MMD -MP
ifeq ($(MODE),wasm)
  LDGC :=
else ifeq ($(shell uname -s 2>/dev/null),Darwin)
  LDGC := -Wl,-dead_strip
else
  LDGC := -Wl,--gc-sections
endif

CFLAGS  += $(STD) $(WARN) $(OPT) $(INCLUDE) $(TLS_INCLUDE) -isystem vendor/sqlite $(TLS_DEFS) \
           $(DEFS) -MMD -MP
LDFLAGS += $(LDSAN) $(LDGC) $(LDOPT)
LDLIBS  += -lm
# SQLite's mutexes: part of the C library on glibc 2.34 and later, musl
# and macOS, but a library of their own on older systems.
ifneq ($(SQLITE),0)
  ifneq ($(OS),Windows_NT)
    ifneq ($(shell uname -s 2>/dev/null),Darwin)
      LDLIBS += -lpthread
    endif
  endif
endif
# dlopen, for foreign functions (docs/ffi.md); part of libc in glibc 2.34
# and later, and in musl
ifeq ($(shell uname -s 2>/dev/null),Linux)
ifneq ($(MODE),wasm)
LDLIBS  += -ldl
endif
endif
ifeq ($(OS),Windows_NT)
# Winsock for the net module; BCrypt (random numbers) and Crypt32 (the
# system's trusted certificates) for TLS
LDLIBS  += -lws2_32 -lbcrypt -lcrypt32
# the 8 MB stack Linux and macOS give, not Windows' 1 MB
LDFLAGS += -Wl,--stack,8388608
endif

BUILD   := build/$(MODE)$(LAYOUT)
ifneq ($(PGO),)
  BUILD := $(PGO_DIR)
else ifeq ($(MODE)$(LTO),release1)
  BUILD := build/release-lto$(LAYOUT)
endif
ifeq ($(MODE),wasm)
  BUILD := build/wasm-obj$(LAYOUT)
endif
# SQLite optimised for size in release builds: a third smaller (about
# 360 KB) than at -O2, for a little speed.
ifeq ($(MODE),release)
  SQLITE_OPT := -Os
endif
$(BUILD)/vendor/sqlite/sqlite3.o: VENDOR_CFLAGS += $(SQLITE_DEFS) $(SQLITE_OPT)
# Everything but the command-line front end is the library the unit tests
# link against; src/wasm/bindings.c is for Emscripten only. The embedding
# API (src/embed) is in libplum and the unit tests, not in plum itself.
LIB_SRCS  := $(shell find src -name '*.c' ! -path 'src/cli/*' ! -path 'src/embed/*' \
               ! -path 'src/wasm/bindings.c' | sort)
EMBED_SRCS := $(shell find src/embed -name '*.c' | sort)
CLI_SRCS  := $(shell find src/cli -name '*.c' | sort)
UNIT_SRCS := $(shell find tests/unit -name '*.c' | sort)
VENDOR_SRCS := $(sort $(wildcard $(MBEDTLS)/library/*.c $(TFPSA)/core/*.c \
                 $(TFPSA)/drivers/builtin/src/*.c $(TFPSA)/dispatch/*.c $(TFPSA)/extras/*.c \
                 $(TFPSA)/platform/*.c $(TFPSA)/utilities/*.c))
ifneq ($(SQLITE),0)
  VENDOR_SRCS += vendor/sqlite/sqlite3.c
endif
ifeq ($(MODE),wasm)
  LIB_SRCS += src/wasm/bindings.c
  VENDOR_SRCS := $(filter $(TFPSA)/%,$(VENDOR_SRCS))
endif
LIB_OBJS  := $(LIB_SRCS:%.c=$(BUILD)/%.o) $(VENDOR_SRCS:%.c=$(BUILD)/%.o)
CLI_OBJS  := $(CLI_SRCS:%.c=$(BUILD)/%.o)
UNIT_OBJS := $(UNIT_SRCS:%.c=$(BUILD)/%.o)
EMBED_OBJS := $(EMBED_SRCS:%.c=$(BUILD)/%.o)
OBJS      := $(LIB_OBJS) $(CLI_OBJS) $(UNIT_OBJS) $(EMBED_OBJS) \
             $(FUZZ_TARGETS:%=$(BUILD)/tests/fuzz/fuzz_%.o)
BIN       := $(BUILD)/plum
UNIT_BIN  := $(BUILD)/unit-tests
LIBPLUM   := $(BUILD)/libplum.a
EMBED_EXAMPLE := $(BUILD)/embed-example
PLUM      := ./plum

FUZZ_BINS := $(FUZZ_TARGETS:%=$(BUILD)/fuzz-%)

.PHONY: all release release-lto release-pgo debug sanitize fuzz fuzz-build wasm lib embed-example test golden-update bytecode-doc stdlib-doc stdlib-embed errors-embed ffi-shapes format format-check clean

# Always refresh ./plum, so it is the binary of the mode asked for even when
# another mode's copy is newer.
all release debug sanitize: $(BIN)
	@cp $(BIN) $(PLUM)
	@echo "built $(PLUM) ($(MODE))"

release-lto:
	@$(MAKE) --no-print-directory LTO=1 all

# Instrument, train, rebuild: the profile is thrown away with build/pgo.
# PGO_TRAIN is the training script, run with the instrumented ./plum.
PGO_TRAIN ?= sh tools/pgo-train.sh
PGO_LTO   ?= 1
# Clang instruments before it optimises, so the profile is the same with
# or without LTO; its instrumented build is made without, which is quicker.
ifeq ($(IS_CLANG),yes)
  PGO_GEN_LTO ?= 0
else
  PGO_GEN_LTO ?= $(PGO_LTO)
endif
release-pgo:
	rm -rf $(PGO_DIR)
	@$(MAKE) --no-print-directory LTO=$(PGO_GEN_LTO) PGO=gen all
	$(PGO_TRAIN) $(PLUM)
ifeq ($(IS_CLANG),yes)
	$(LLVM_PROFDATA) merge -o $(PGO_DIR)/plum.profdata $(PGO_DIR)/profiles/*.profraw
endif
	find $(PGO_DIR) -name '*.o' -exec rm -f {} +
	rm -f $(PGO_DIR)/plum
	@$(MAKE) --no-print-directory LTO=$(PGO_LTO) PGO=use all

$(BIN): $(LIB_OBJS) $(CLI_OBJS)
	$(CC) $^ $(LDFLAGS) $(LDLIBS) -o $@

$(UNIT_BIN): $(LIB_OBJS) $(EMBED_OBJS) $(UNIT_OBJS)
	$(CC) $^ $(LDFLAGS) $(LDLIBS) -o $@

# libplum.a: the library and everything it needs (Mbed TLS, SQLite) in one
# archive. Programs link it with LDLIBS: -lm, and on Linux -ldl and
# -lpthread, on Windows -lws2_32 -lbcrypt -lcrypt32.
lib: $(LIBPLUM)
	@echo "built $(LIBPLUM) ($(MODE))"

#
# Only the API of include/plum/embed.h is global in it. Its objects are
# linked into one first (ld -r), and every other symbol is made local:
# plum's own functions, and the vendored SQLite and Mbed TLS, which would
# otherwise clash with (or take the place of) a program's own copies. Not
# with LTO=1, whose objects aren't machine code yet.
LIBPLUM_SYMS := $(BUILD)/libplum.syms
OBJCOPY ?= objcopy

$(LIBPLUM_SYMS): include/plum/embed.h
	@mkdir -p $(@D)
	sed -n 's/^PLUM_API [^(]*[ *]\(plum_[a-z0-9_]*\)(.*/\1/p' $< > $@

$(LIBPLUM): $(LIB_OBJS) $(EMBED_OBJS) $(LIBPLUM_SYMS)
	@rm -f $@ $(BUILD)/libplum.o
ifeq ($(shell uname -s 2>/dev/null),Darwin)
	sed 's/^/_/' $(LIBPLUM_SYMS) > $(LIBPLUM_SYMS).macho
	$(CC) -r -nostdlib -Wl,-exported_symbols_list,$(LIBPLUM_SYMS).macho \
	    $(LIB_OBJS) $(EMBED_OBJS) -o $(BUILD)/libplum.o
else
	$(LD) -r $(LIB_OBJS) $(EMBED_OBJS) -o $(BUILD)/libplum.o
	$(OBJCOPY) --keep-global-symbols=$(LIBPLUM_SYMS) $(BUILD)/libplum.o
endif
	$(AR) rcs $@ $(BUILD)/libplum.o
	@rm -f $(BUILD)/libplum.o

# The embedding example, built as any program using libplum would be: the
# public header and the archive, nothing from src/.
$(EMBED_EXAMPLE): examples/embed/main.c include/plum/embed.h $(LIBPLUM)
	$(CC) $(STD) $(WARN) $(OPT) -Iinclude examples/embed/main.c $(LIBPLUM) $(LDFLAGS) \
	    $(LDLIBS) -o $@

embed-example: $(EMBED_EXAMPLE)
	@sh tests/embed-symbols.sh $(LIBPLUM) $(LIBPLUM_SYMS)
	@$(EMBED_EXAMPLE) > $(BUILD)/embed-example.out
	@tr -d '\r' < $(BUILD)/embed-example.out | diff examples/embed/expected.out -
	@echo "embed-example: ok"

# OSS-Fuzz links with its C++ compiler, for engines written in C++.
FUZZ_LD ?= $(CC)
$(BUILD)/fuzz-%: $(LIB_OBJS) $(BUILD)/tests/fuzz/fuzz_%.o
	$(FUZZ_LD) $^ $(LDFLAGS) $(LDLIBS) -o $@

fuzz-build: $(FUZZ_BINS)

fuzz: fuzz-build
	@sh tests/fuzz/run.sh $(BUILD) $(FUZZ_TIME) $(FUZZ_TARGETS)

# The WebAssembly build: an ES module (plum.js) that loads plum.wasm, with
# the JavaScript API of src/wasm/api.js. No files are bundled; memory grows
# as needed up to 256 MB (a run's own limit is lower: src/wasm/playground.h).
WASM_DIR := build/wasm
WASM_EXPORTS := _plum_wasm_run,_plum_wasm_check,_plum_wasm_format,_plum_wasm_free,_plum_wasm_version,_malloc,_free
WASM_LDFLAGS := -O2 -sMODULARIZE=1 -sEXPORT_ES6=1 -sEXPORT_NAME=createPlum \
                -sENVIRONMENT=web,worker,node -sFILESYSTEM=0 \
                -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=32MB -sMAXIMUM_MEMORY=256MB \
                -sSTACK_SIZE=8MB -sEXPORTED_FUNCTIONS=$(WASM_EXPORTS) \
                -sEXPORTED_RUNTIME_METHODS=UTF8ToString,stringToUTF8,lengthBytesUTF8 \
                --post-js src/wasm/api.js

ifeq ($(shell command -v $(EMCC) 2>/dev/null),)
wasm:
	docker run --rm -v "$(CURDIR):/src" -w /src -u "$$(id -u):$$(id -g)" -e HOME=/tmp \
	    $(EMSDK_IMAGE) make wasm -j$(WASM_JOBS) COMMIT=$(COMMIT)
else
wasm: $(WASM_DIR)/plum.js
	@ls -l $(WASM_DIR)/plum.js $(WASM_DIR)/plum.wasm
endif

$(WASM_DIR)/plum.js: $(LIB_OBJS) src/wasm/api.js
	@mkdir -p $(WASM_DIR)
	$(CC) $(LIB_OBJS) $(WASM_LDFLAGS) -o $@

# Third-party code first: make 3.81 (macOS) takes the first rule that matches.
$(BUILD)/vendor/%.o: vendor/%.c
	@mkdir -p $(dir $@)
	@echo "  CC (vendor) $<"
	@$(CC) $(VENDOR_CFLAGS) -c $< -o $@

$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

test: all $(UNIT_BIN)
	@$(UNIT_BIN)
	@sh tests/smoke.sh $(PLUM)
	@CC="$(CC)" sh tests/ffi.sh $(PLUM)
	@sh tests/harness/self-test.sh
	@sh tests/errors-documented.sh
	@sh tests/explain.sh $(PLUM)
	@sh tests/bytecode-documented.sh
	@sh tools/stdlib-docs.sh $(PLUM) --check
	@sh tests/stdlib-embedded.sh
	@sh tests/symbols.sh $(BUILD) $(BIN)
	@sh tests/highlight.sh $(PLUM)
	@sh tests/golden.sh $(PLUM)
	@sh tests/golden.sh $(PLUM) examples
	@sh tests/fmt-check.sh $(PLUM)
	@sh tests/repl.sh $(PLUM)
	@sh tests/reference.sh $(PLUM)
	@sh tests/doc.sh $(PLUM)
	@sh tests/orchard.sh $(PLUM)
	@sh tests/doctor.sh $(PLUM)
	@sh tests/upgrade.sh $(PLUM)
	@sh tests/lsp.sh $(PLUM)
	@sh tests/wasm.sh $(PLUM)

# Regenerate the instruction table in docs/bytecode.md from opcodes.h.
bytecode-doc:
	@mkdir -p build
	@sh tools/bytecode-table.sh > build/opcodes.md
	@awk 'BEGIN { while ((getline line < "build/opcodes.md") > 0) table = table line "\n" } \
	      /<!-- opcodes:end -->/ { printf "%s", table; skip = 0 } \
	      !skip { print } \
	      /<!-- opcodes:begin -->/ { skip = 1 }' docs/bytecode.md > build/bytecode.md
	@mv build/bytecode.md docs/bytecode.md
	@echo "docs/bytecode.md updated"

# Build the modules written in Plumlang into the binary.
stdlib-embed:
	@sh tools/embed-stdlib.sh > src/stdlib/embedded.c
	@echo "src/stdlib/embedded.c updated"

# Build the explanations of docs/errors.md into the binary (plum explain).
errors-embed:
	@sh tools/embed-errors.sh > src/cli/explain_text.c
	@echo "src/cli/explain_text.c updated"

# Write the C call of every shape of foreign function (docs/ffi.md).
ffi-shapes:
	@sh tools/ffi-shapes.sh > src/stdlib/ffi_shapes.c
	@echo "src/stdlib/ffi_shapes.c updated"

# Regenerate the reference tables in docs/stdlib with plum doc --stdlib --format table.
stdlib-doc: all
	@sh tools/stdlib-docs.sh $(PLUM)

# Rewrite the golden expectations from actual output (review the diff!).
golden-update: all
	@UPDATE=1 sh tests/golden.sh $(PLUM)
	@UPDATE=1 sh tests/golden.sh $(PLUM) examples
	@UPDATE=1 sh tests/repl.sh $(PLUM)
	@UPDATE=1 sh tests/lsp.sh $(PLUM)

# Ours only: vendor/ keeps its upstream formatting.
C_FILES := $(shell find src include tests/unit tests/fuzz examples/embed -name '*.c' -o -name '*.h' | sort)
C_FILES := $(filter-out src/stdlib/embedded.c src/cli/explain_text.c src/stdlib/ffi_shapes.c,$(C_FILES)) # generated, html_entities

format:
	clang-format -i $(C_FILES)

format-check:
	clang-format --dry-run --Werror $(C_FILES)

clean:
	rm -rf build $(PLUM)

-include $(OBJS:.o=.d)
