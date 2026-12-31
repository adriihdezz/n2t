cmake_minimum_required(VERSION 3.22.1)
project(n2t_android LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_VISIBILITY_PRESET hidden)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
include(dependencies.cmake)

get_filename_component(root "${CMAKE_CURRENT_SOURCE_DIR}/../../../../.." ABSOLUTE)
file(GLOB platform_sources CONFIGURE_DEPENDS
    ${root}/platform/posix/*.c
    ${root}/platform/linux/*.c)
add_library(n2t_android SHARED
    n2t_jni.c
    ${platform_sources}
    ${root}/libn2t/n2t_client.c
    ${root}/libn2t/n2t_transport.c
    ${root}/libn2t/n2t_crypto.c
    ${root}/libn2t/n2t_frame.c
    ${root}/libn2t/n2t_ring.c
    ${root}/libn2t/n2t_compress.c
    ${root}/libn2t/n2t_draw.c
    ${root}/libn2t/n2t_ws.c
    ${root}/protocol/n2t_proto.c)
target_include_directories(n2t_android PRIVATE ${root}/libn2t ${root}/protocol ${root}/platform)
target_link_libraries(n2t_android PRIVATE lz4 zstd sodium m)
target_link_options(n2t_android PRIVATE -Wl,--exclude-libs,ALL)
