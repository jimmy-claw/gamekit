cmake_minimum_required(VERSION 3.14)
project(FourlineCoreModule LANGUAGES CXX)

if(DEFINED ENV{LOGOS_MODULE_BUILDER_ROOT})
    include($ENV{LOGOS_MODULE_BUILDER_ROOT}/cmake/LogosModule.cmake)
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/LogosModule.cmake")
    include(cmake/LogosModule.cmake)
else()
    message(FATAL_ERROR "LogosModule.cmake not found. Set LOGOS_MODULE_BUILDER_ROOT or ensure logos-module-builder is in your flake inputs.")
endif()

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/metadata.json" METADATA_JSON)
string(JSON MODULE_NAME GET ${METADATA_JSON} name)

# gk/ is the game SDK, vendored by sdk/vendor.sh (keep it in sync; don't edit it here). Only the
# transport/board part of the SDK is used: Fourline is not a gamekit claim game.
logos_module(
    NAME ${MODULE_NAME}
    SOURCES
        src/fourline_core_impl.h
        src/fourline_core_impl.cpp
        src/fourline.h
        src/fourline.cpp
        src/fourline_proto.h
        src/fourline_proto.cpp
        src/fourline_room.h
        src/fourline_room.cpp
        src/fourline_tables.h
        src/fourline_tables.cpp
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
        gk/score.h
        gk/score.cpp
        gk/board.h
        gk/board.cpp
        gk/delivery_scores.h
        gk/delivery_scores.cpp
        gk/delivery_health.h
        gk/delivery_node.h
        gk/delivery_node.cpp
        gk/delivery_transport.hpp
        gk/segment_compat.hpp
        gk/claimer.h
        gk/rln_claim.h
        gk/rln_claim.cpp
    INCLUDE_DIRS src gk
)

find_path(SODIUM_INCLUDE_DIR sodium.h REQUIRED)
find_library(SODIUM_LIBRARY NAMES sodium libsodium REQUIRED)
target_include_directories(${MODULE_NAME}_module_plugin PRIVATE ${SODIUM_INCLUDE_DIR})
target_link_libraries(${MODULE_NAME}_module_plugin PRIVATE ${SODIUM_LIBRARY})

find_package(CURL REQUIRED)
target_link_libraries(${MODULE_NAME}_module_plugin PRIVATE CURL::libcurl)
