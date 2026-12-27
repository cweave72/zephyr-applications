cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(pluto_ad9361)

# Protobuf bindings of the RPC callsets. This makes the library app_proto.
include($ENV{WORKSPACE_BASE}/common/scripts/cmake/build_proto.cmake)
nanopb_build_sources(app $ENV{WORKSPACE_BASE}/proto)

target_sources(app PRIVATE src/main.c src/rfic_check.c src/rpc.c)
target_link_libraries(app INTERFACE app_proto)
