cmake_minimum_required(VERSION 3.14)
project(GamekitGifterModule LANGUAGES C CXX)

if(DEFINED ENV{LOGOS_MODULE_BUILDER_ROOT})
    include($ENV{LOGOS_MODULE_BUILDER_ROOT}/cmake/LogosModule.cmake)
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/LogosModule.cmake")
    include(cmake/LogosModule.cmake)
else()
    message(FATAL_ERROR "LogosModule.cmake not found. Set LOGOS_MODULE_BUILDER_ROOT or ensure logos-module-builder is in your flake inputs.")
endif()

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/metadata.json" METADATA_JSON)
string(JSON MODULE_NAME GET ${METADATA_JSON} name)

# gk/ is the game SDK, vendored by sdk/vendor.sh (keep it in sync; don't edit it here).
# wasmhost/ is the WASM verifier runner and the wasm3 interpreter (MIT, see wasmhost/wasm3/VENDORED), vendored (--wasm).
logos_module(
    NAME ${MODULE_NAME}
    SOURCES
        src/gamekit_gifter_impl.h
        src/gamekit_gifter_impl.cpp
        src/gifter.h
        src/gifter.cpp
        wasmhost/wasm_verifier.h
        wasmhost/wasm_verifier.cpp
        wasmhost/verifier_store.h
        wasmhost/verifier_store.cpp
        gk/game.h
        gk/record.h
        gk/record.cpp
        gk/pow.h
        gk/pow.cpp
        gk/check.h
        gk/check.cpp
        gk/beacon.h
        gk/beacon.cpp
        gk/claim.h
        gk/claim.cpp
        wasmhost/wasm3/m3_api_libc.h
        wasmhost/wasm3/m3_api_tracer.h
        wasmhost/wasm3/m3_api_wasi.h
        wasmhost/wasm3/m3_api_wasi_host.h
        wasmhost/wasm3/m3_api_wasi_posix.h
        wasmhost/wasm3/m3_api_wasi_win32.h
        wasmhost/wasm3/m3_atomic.h
        wasmhost/wasm3/m3_bind.h
        wasmhost/wasm3/m3_code.h
        wasmhost/wasm3/m3_compile.h
        wasmhost/wasm3/m3_config.h
        wasmhost/wasm3/m3_config_platforms.h
        wasmhost/wasm3/m3_core.h
        wasmhost/wasm3/m3_deterministic.h
        wasmhost/wasm3/m3_env.h
        wasmhost/wasm3/m3_exception.h
        wasmhost/wasm3/m3_exec_atomic.h
        wasmhost/wasm3/m3_exec_defs.h
        wasmhost/wasm3/m3_exec.h
        wasmhost/wasm3/m3_function.h
        wasmhost/wasm3/m3_host.h
        wasmhost/wasm3/m3_host_none.h
        wasmhost/wasm3/m3_host_posix.h
        wasmhost/wasm3/m3_host_win32.h
        wasmhost/wasm3/m3_info.h
        wasmhost/wasm3/m3_math_utils.h
        wasmhost/wasm3/m3_validate.h
        wasmhost/wasm3/m3_wasi.h
        wasmhost/wasm3/wasm3_defs.h
        wasmhost/wasm3/wasm3.h
        wasmhost/wasm3/m3_bind.c
        wasmhost/wasm3/m3_code.c
        wasmhost/wasm3/m3_compile.c
        wasmhost/wasm3/m3_core.c
        wasmhost/wasm3/m3_deterministic.c
        wasmhost/wasm3/m3_env.c
        wasmhost/wasm3/m3_exec.c
        wasmhost/wasm3/m3_function.c
        wasmhost/wasm3/m3_info.c
        wasmhost/wasm3/m3_module.c
        wasmhost/wasm3/m3_parse.c
        wasmhost/wasm3/m3_snapshot.c
        wasmhost/wasm3/m3_validate.c
        wasmhost/wasm3/m3_xxh64.c
    INCLUDE_DIRS src gk wasm3
)

find_path(SODIUM_INCLUDE_DIR sodium.h REQUIRED)
find_library(SODIUM_LIBRARY NAMES sodium libsodium REQUIRED)
target_include_directories(${MODULE_NAME}_module_plugin PRIVATE ${SODIUM_INCLUDE_DIR})
target_link_libraries(${MODULE_NAME}_module_plugin PRIVATE ${SODIUM_LIBRARY})

find_package(CURL REQUIRED)
target_link_libraries(${MODULE_NAME}_module_plugin PRIVATE CURL::libcurl)
