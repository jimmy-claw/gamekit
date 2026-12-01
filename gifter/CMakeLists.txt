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
# wasm3/ is the WASM interpreter (MIT, see wasm3/VENDORED).
logos_module(
    NAME ${MODULE_NAME}
    SOURCES
        src/gamekit_gifter_impl.h
        src/gamekit_gifter_impl.cpp
        src/gifter.h
        src/gifter.cpp
        src/wasm_verifier.h
        src/wasm_verifier.cpp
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
        wasm3/m3_api_libc.h
        wasm3/m3_api_tracer.h
        wasm3/m3_api_wasi.h
        wasm3/m3_api_wasi_host.h
        wasm3/m3_api_wasi_posix.h
        wasm3/m3_api_wasi_win32.h
        wasm3/m3_atomic.h
        wasm3/m3_bind.h
        wasm3/m3_code.h
        wasm3/m3_compile.h
        wasm3/m3_config.h
        wasm3/m3_config_platforms.h
        wasm3/m3_core.h
        wasm3/m3_deterministic.h
        wasm3/m3_env.h
        wasm3/m3_exception.h
        wasm3/m3_exec_atomic.h
        wasm3/m3_exec_defs.h
        wasm3/m3_exec.h
        wasm3/m3_function.h
        wasm3/m3_host.h
        wasm3/m3_host_none.h
        wasm3/m3_host_posix.h
        wasm3/m3_host_win32.h
        wasm3/m3_info.h
        wasm3/m3_math_utils.h
        wasm3/m3_validate.h
        wasm3/m3_wasi.h
        wasm3/wasm3_defs.h
        wasm3/wasm3.h
        wasm3/m3_bind.c
        wasm3/m3_code.c
        wasm3/m3_compile.c
        wasm3/m3_core.c
        wasm3/m3_deterministic.c
        wasm3/m3_env.c
        wasm3/m3_exec.c
        wasm3/m3_function.c
        wasm3/m3_info.c
        wasm3/m3_module.c
        wasm3/m3_parse.c
        wasm3/m3_snapshot.c
        wasm3/m3_validate.c
        wasm3/m3_xxh64.c
    INCLUDE_DIRS src gk wasm3
)

find_path(SODIUM_INCLUDE_DIR sodium.h REQUIRED)
find_library(SODIUM_LIBRARY NAMES sodium libsodium REQUIRED)
target_include_directories(${MODULE_NAME}_module_plugin PRIVATE ${SODIUM_INCLUDE_DIR})
target_link_libraries(${MODULE_NAME}_module_plugin PRIVATE ${SODIUM_LIBRARY})

find_package(CURL REQUIRED)
target_link_libraries(${MODULE_NAME}_module_plugin PRIVATE CURL::libcurl)
