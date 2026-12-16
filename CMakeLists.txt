# SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0
#
# CMake build, for MSVC and IDEs. The Makefile is the primary build on
# Linux and macOS; both build the same sources with the same warnings.
#
#   cmake -B build && cmake --build build --config Release
#   cmake -B build -DPLUM_SANITIZE=ON       (GCC/Clang: ASan + UBSan)
#   cmake -B build -DPLUM_LTO=ON            link-time optimisation (MSVC: /GL and /LTCG)
#   cmake -B build -DPLUM_NANBOX=1          a value layout other than the default (src/vm/value.h)
#   cmake -B build -DPLUM_SQLITE=OFF        without SQLite: the sqlite module says it is unavailable
#   cmake -B build -DPLUM_SHARED=ON         also libplum as a shared library (docs/embedding.md)
#   ctest --test-dir build -C Release

cmake_minimum_required(VERSION 3.16)
project(plumlang VERSION 2.6.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

option(PLUM_SANITIZE "Build with AddressSanitizer and UBSan (GCC/Clang)" OFF)
option(PLUM_LTO "Link-time optimisation, for release builds (MSVC: /GL and /LTCG)" OFF)
option(PLUM_SQLITE "Build SQLite (vendor/sqlite) in, for the sqlite module" ON)
option(PLUM_SHARED "Also build libplum, the embedding API, as a shared library" OFF)
if(PLUM_SHARED)
  # everything a shared libplum links in
  set(CMAKE_POSITION_INDEPENDENT_CODE ON)
endif()

# Everything but the command-line front end is a static library, which the
# plum binary and the unit tests both link (src/wasm/bindings.c is built
# only by `make wasm`, with Emscripten).
# The embedding API (src/embed) is libplum's, not plum's.
file(GLOB_RECURSE PLUM_LIB_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/*.c)
list(FILTER PLUM_LIB_SOURCES EXCLUDE REGEX "/src/cli/|/src/embed/|/src/wasm/bindings\\.c$")
file(GLOB_RECURSE PLUM_EMBED_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/embed/*.c)
file(GLOB_RECURSE PLUM_CLI_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/cli/*.c)
file(GLOB_RECURSE PLUM_UNIT_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/tests/unit/*.c)

# Mbed TLS, vendored under vendor/mbedtls (see its README.md): third-party
# code, built with its own, relaxed warnings. Our code sees its headers as
# system headers, so our strict warnings stay on for what we write.
set(PLUM_MBEDTLS ${CMAKE_SOURCE_DIR}/vendor/mbedtls)
set(PLUM_TFPSA ${PLUM_MBEDTLS}/tf-psa-crypto)
file(GLOB PLUM_MBEDTLS_SOURCES CONFIGURE_DEPENDS
  ${PLUM_MBEDTLS}/library/*.c ${PLUM_TFPSA}/core/*.c ${PLUM_TFPSA}/drivers/builtin/src/*.c
  ${PLUM_TFPSA}/dispatch/*.c ${PLUM_TFPSA}/extras/*.c ${PLUM_TFPSA}/platform/*.c
  ${PLUM_TFPSA}/utilities/*.c)
add_library(plum_mbedtls STATIC ${PLUM_MBEDTLS_SOURCES})
target_include_directories(plum_mbedtls SYSTEM PUBLIC
  ${PLUM_MBEDTLS}/include ${PLUM_TFPSA}/include ${PLUM_TFPSA}/drivers/builtin/include
  ${CMAKE_SOURCE_DIR}/src/stdlib/tls)
target_include_directories(plum_mbedtls PRIVATE
  ${PLUM_MBEDTLS}/library ${PLUM_TFPSA}/core ${PLUM_TFPSA}/drivers/builtin/src
  ${PLUM_TFPSA}/dispatch ${PLUM_TFPSA}/extras ${PLUM_TFPSA}/platform ${PLUM_TFPSA}/utilities)
target_compile_definitions(plum_mbedtls PUBLIC
  MBEDTLS_USER_CONFIG_FILE="mbedtls_user_config.h"
  TF_PSA_CRYPTO_USER_CONFIG_FILE="crypto_user_config.h")
if(MSVC)
  target_compile_options(plum_mbedtls PRIVATE /W1 /utf-8)
  target_compile_definitions(plum_mbedtls PRIVATE _CRT_SECURE_NO_WARNINGS)
elseif(PLUM_SANITIZE)
  target_compile_options(plum_mbedtls PRIVATE
    -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
endif()
if(WIN32)
  target_link_libraries(plum_mbedtls PUBLIC bcrypt) # random numbers
endif()

# SQLite, vendored under vendor/sqlite (see its README.md), with the same
# options as the Makefile's SQLITE_DEFS; third-party code, with its own
# warnings. PLUM_SQLITE=OFF leaves it out.
if(PLUM_SQLITE)
  add_library(plum_sqlite STATIC ${CMAKE_SOURCE_DIR}/vendor/sqlite/sqlite3.c)
  target_include_directories(plum_sqlite SYSTEM PUBLIC ${CMAKE_SOURCE_DIR}/vendor/sqlite)
  target_compile_definitions(plum_sqlite PRIVATE
    SQLITE_THREADSAFE=2 SQLITE_OMIT_LOAD_EXTENSION SQLITE_DQS=0 SQLITE_DEFAULT_MEMSTATUS=0
    SQLITE_OMIT_DEPRECATED SQLITE_OMIT_SHARED_CACHE SQLITE_LIKE_DOESNT_MATCH_BLOBS
    SQLITE_TRUSTED_SCHEMA=0 SQLITE_DEFAULT_FOREIGN_KEYS=1 SQLITE_ENABLE_MATH_FUNCTIONS)
  if(MSVC)
    target_compile_options(plum_sqlite PRIVATE /W1 /utf-8)
    target_compile_definitions(plum_sqlite PRIVATE _CRT_SECURE_NO_WARNINGS)
  elseif(PLUM_SANITIZE)
    target_compile_options(plum_sqlite PRIVATE
      -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
  endif()
  find_package(Threads REQUIRED)
  target_link_libraries(plum_sqlite PUBLIC Threads::Threads)
endif()

add_library(plumcore STATIC ${PLUM_LIB_SOURCES})
target_link_libraries(plumcore PUBLIC plum_mbedtls)
if(PLUM_SQLITE)
  target_link_libraries(plumcore PUBLIC plum_sqlite)
else()
  target_compile_definitions(plumcore PUBLIC PLUM_NO_SQLITE)
endif()
set(PLUM_NANBOX "" CACHE STRING "1: NaN-boxed 8-byte values; 0: 16-byte tagged values; empty: the default (src/vm/value.h)")
if(NOT PLUM_NANBOX STREQUAL "")
  target_compile_definitions(plumcore PUBLIC PLUM_NANBOX=${PLUM_NANBOX})
endif()
if(NOT MSVC)
  target_link_libraries(plumcore PUBLIC m) # pow, fmod; part of the C runtime on MSVC
endif()
if(WIN32)
  # Winsock for the net module; Crypt32 for the system's trusted certificates (TLS)
  target_link_libraries(plumcore PUBLIC ws2_32 crypt32)
endif()
# dlopen, for foreign functions (docs/ffi.md); empty where libc has it
target_link_libraries(plumcore PUBLIC ${CMAKE_DL_LIBS})
add_executable(plum ${PLUM_CLI_SOURCES})
add_executable(plum_unit_tests ${PLUM_UNIT_SOURCES})

# libplum: the embedding API of include/plum/embed.h (docs/embedding.md).
# A static library (libplum.a; libplum.lib with MSVC, beside plum.exe),
# which brings plumcore and the vendored libraries with it in CMake
# projects; with PLUM_SHARED, a shared one too (libplum.so or .dylib;
# libplum_shared.dll).
if(MSVC)
  set(PLUM_LIB_NAME libplum)
else()
  set(PLUM_LIB_NAME plum)
endif()
add_library(plum_embed STATIC ${PLUM_EMBED_SOURCES})
set_target_properties(plum_embed PROPERTIES OUTPUT_NAME ${PLUM_LIB_NAME})
target_include_directories(plum_embed PUBLIC ${CMAKE_SOURCE_DIR}/include)
target_link_libraries(plum_embed PUBLIC plumcore)
if(PLUM_SHARED)
  add_library(plum_embed_shared SHARED ${PLUM_EMBED_SOURCES})
  # MSVC: libplum_shared.dll and its import library, beside the static libplum.lib
  if(MSVC)
    set_target_properties(plum_embed_shared PROPERTIES OUTPUT_NAME libplum_shared)
  else()
    set_target_properties(plum_embed_shared PROPERTIES OUTPUT_NAME plum)
  endif()
  target_include_directories(plum_embed_shared PUBLIC ${CMAKE_SOURCE_DIR}/include)
  target_compile_definitions(plum_embed_shared PRIVATE PLUM_SHARED_BUILD INTERFACE PLUM_SHARED)
  target_link_libraries(plum_embed_shared PRIVATE plumcore)
  # It exports the API of embed.h and nothing else: not plum's own
  # functions, nor the vendored SQLite and Mbed TLS, which would clash
  # with a program's own copies and become part of the library's ABI.
  # The list comes from the header; a DLL exports only what PLUM_API
  # marks dllexport already.
  set_target_properties(plum_embed_shared PROPERTIES C_VISIBILITY_PRESET hidden)
  file(STRINGS ${CMAKE_SOURCE_DIR}/include/plum/embed.h PLUM_API_LINES REGEX "^PLUM_API ")
  set(PLUM_API_NAMES "")
  foreach(line ${PLUM_API_LINES})
    string(REGEX MATCH "(plum_[a-z0-9_]*)\\(" match "${line}")
    list(APPEND PLUM_API_NAMES ${CMAKE_MATCH_1})
  endforeach()
  if(APPLE)
    list(TRANSFORM PLUM_API_NAMES PREPEND "_")
    string(REPLACE ";" "\n" PLUM_EXPORTS "${PLUM_API_NAMES}")
    file(WRITE ${CMAKE_BINARY_DIR}/libplum.exports "${PLUM_EXPORTS}\n")
    target_link_options(plum_embed_shared PRIVATE
                        "LINKER:-exported_symbols_list,${CMAKE_BINARY_DIR}/libplum.exports")
  elseif(NOT WIN32)
    string(REPLACE ";" ";\n    " PLUM_EXPORTS "${PLUM_API_NAMES}")
    file(WRITE ${CMAKE_BINARY_DIR}/libplum.map
         "{\n  global:\n    ${PLUM_EXPORTS};\n  local:\n    *;\n};\n")
    target_link_options(plum_embed_shared PRIVATE
                        "LINKER:--version-script=${CMAKE_BINARY_DIR}/libplum.map")
  endif()
endif()
# The example of docs/embedding.md, built only from the public header
add_executable(plum_embed_example examples/embed/main.c)
target_link_libraries(plum_embed_example PRIVATE plum_embed)
target_link_libraries(plum PRIVATE plumcore)
# The same 8 MB stack as Linux and macOS give the main thread; Windows gives
# 1 MB. The parser's nesting limit (E0218) leaves room within either.
if(MSVC)
  target_link_options(plum PRIVATE /STACK:8388608)
elseif(WIN32)
  target_link_options(plum PRIVATE -Wl,--stack,8388608)
endif()
target_link_libraries(plum_unit_tests PRIVATE plumcore plum_embed)

find_package(Git QUIET)
set(PLUM_COMMIT "unknown")
if(GIT_FOUND)
  execute_process(
    COMMAND ${GIT_EXECUTABLE} rev-parse --short HEAD
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    OUTPUT_VARIABLE PLUM_COMMIT_OUT
    OUTPUT_STRIP_TRAILING_WHITESPACE
    RESULT_VARIABLE PLUM_GIT_RESULT
    ERROR_QUIET)
  if(PLUM_GIT_RESULT EQUAL 0)
    set(PLUM_COMMIT ${PLUM_COMMIT_OUT})
  endif()
endif()
target_compile_definitions(plum PRIVATE PLUM_COMMIT="${PLUM_COMMIT}")

set(PLUM_OWN_TARGETS plumcore plum plum_unit_tests plum_embed plum_embed_example)
if(PLUM_SHARED)
  list(APPEND PLUM_OWN_TARGETS plum_embed_shared)
endif()
foreach(target ${PLUM_OWN_TARGETS})
  target_include_directories(${target} PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /WX /utf-8)
    # fopen, strerror: the portable C11 functions are what we want.
    target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
  else()
    target_compile_options(${target} PRIVATE
      -Wall -Wextra -Wpedantic -Werror -Wshadow -Wstrict-prototypes
      -Wmissing-prototypes -Wvla -Wformat=2 -Wundef)
    if(PLUM_SANITIZE)
      target_compile_options(${target} PRIVATE
        -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
      target_link_options(${target} PRIVATE -fsanitize=address,undefined)
    endif()
  endif()
endforeach()

# The release builds for Windows use it (.github/workflows/release.yml).
# Profile-guided optimisation is in the Makefile only (make release-pgo):
# MSVC's needs its own runtime DLL while training, and the ARM64 build is
# cross-compiled, so it cannot be trained on the machine that builds it.
if(PLUM_LTO)
  include(CheckIPOSupported)
  check_ipo_supported(RESULT PLUM_IPO_OK OUTPUT PLUM_IPO_ERROR LANGUAGES C)
  if(PLUM_IPO_OK)
    set_property(TARGET plum_mbedtls ${PLUM_OWN_TARGETS}
                 PROPERTY INTERPROCEDURAL_OPTIMIZATION TRUE)
    if(PLUM_SQLITE)
      set_property(TARGET plum_sqlite PROPERTY INTERPROCEDURAL_OPTIMIZATION TRUE)
    endif()
  else()
    message(WARNING "PLUM_LTO: link-time optimisation is not supported here: ${PLUM_IPO_ERROR}")
  endif()
endif()

# The C library the tests of foreign functions call (tests/ffi.sh).
add_library(plumffi_test SHARED tests/ffi/plumffi.c)
set_target_properties(plumffi_test PROPERTIES OUTPUT_NAME plumffi PREFIX "")

enable_testing()
add_test(NAME unit COMMAND plum_unit_tests)
add_test(NAME embed-example COMMAND plum_embed_example)
find_program(PLUM_SH sh)
if(PLUM_SH)
  add_test(NAME smoke COMMAND ${PLUM_SH} ${CMAKE_SOURCE_DIR}/tests/smoke.sh $<TARGET_FILE:plum>)
  add_test(NAME harness COMMAND ${PLUM_SH} tests/harness/self-test.sh
           WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
  add_test(NAME errors-documented COMMAND ${PLUM_SH} tests/errors-documented.sh
           WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
  add_test(NAME explain COMMAND ${PLUM_SH} tests/explain.sh $<TARGET_FILE:plum>
           WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
  add_test(NAME bytecode-documented COMMAND ${PLUM_SH} tests/bytecode-documented.sh
           WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
  add_test(NAME golden COMMAND ${PLUM_SH} tests/golden.sh $<TARGET_FILE:plum>
           WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
  add_test(NAME stdlib-embedded COMMAND ${PLUM_SH} tests/stdlib-embedded.sh
           WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
  add_test(NAME highlight COMMAND ${PLUM_SH} tests/highlight.sh $<TARGET_FILE:plum>
           WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
  add_test(NAME stdlib-documented COMMAND ${PLUM_SH} tools/stdlib-docs.sh $<TARGET_FILE:plum> --check
           WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
  add_test(NAME examples COMMAND ${PLUM_SH} tests/golden.sh $<TARGET_FILE:plum> examples
           WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
  add_test(NAME ffi COMMAND ${PLUM_SH} tests/ffi.sh $<TARGET_FILE:plum> $<TARGET_FILE:plumffi_test>
           WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
  add_test(NAME fmt COMMAND ${PLUM_SH} tests/fmt-check.sh $<TARGET_FILE:plum>
           WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
  add_test(NAME repl COMMAND ${PLUM_SH} tests/repl.sh $<TARGET_FILE:plum>
           WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
  add_test(NAME reference COMMAND ${PLUM_SH} tests/reference.sh $<TARGET_FILE:plum>
           WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
  add_test(NAME doc COMMAND ${PLUM_SH} tests/doc.sh $<TARGET_FILE:plum>
           WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
  add_test(NAME orchard COMMAND ${PLUM_SH} tests/orchard.sh $<TARGET_FILE:plum>
           WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
  add_test(NAME doctor COMMAND ${PLUM_SH} tests/doctor.sh $<TARGET_FILE:plum>
           WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
  add_test(NAME upgrade COMMAND ${PLUM_SH} tests/upgrade.sh $<TARGET_FILE:plum>
           WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
  add_test(NAME lsp COMMAND ${PLUM_SH} tests/lsp.sh $<TARGET_FILE:plum>
           WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
endif()
