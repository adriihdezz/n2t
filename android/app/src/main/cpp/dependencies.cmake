include(FetchContent)
FetchContent_Declare(lz4
    URL https://github.com/lz4/lz4/releases/download/v1.11.1/lz4-1.11.1.tar.gz
    URL_HASH SHA256=683fed08a844ad012196381e40badf80c0bbe4962959761416d41c9e67d77ec7)
FetchContent_Declare(zstd
    URL https://github.com/meta/zstd/releases/download/v1.6.0/zstd-1.6.0.tar.gz
    URL_HASH SHA256=2ba599ae2a257976278e7e71e998433a387bfd18aa7b78678229fd5d84f5e9b8)
FetchContent_Declare(sodium
    URL https://download.libsodium.org/libsodium/releases/libsodium-1.0.23.tar.gz
    URL_HASH SHA256=7a43b97568d3a6b6dbfe1ccef8f13a7a0a04d8ec06499c0353014d5bfe47adf4)
FetchContent_Populate(lz4)
FetchContent_Populate(zstd)
FetchContent_Populate(sodium)

add_library(lz4 STATIC ${lz4_SOURCE_DIR}/lib/lz4.c)
target_include_directories(lz4 PUBLIC ${lz4_SOURCE_DIR}/lib)

file(GLOB zstd_sources
    ${zstd_SOURCE_DIR}/lib/common/*.c
    ${zstd_SOURCE_DIR}/lib/compress/*.c
    ${zstd_SOURCE_DIR}/lib/decompress/*.c)
add_library(zstd STATIC ${zstd_sources})
target_include_directories(zstd PUBLIC ${zstd_SOURCE_DIR}/lib)
target_compile_definitions(zstd PRIVATE ZSTD_DISABLE_ASM)

# Use the NDK driver for configure probes as well as compilation.
find_program(MAKE_EXECUTABLE make REQUIRED)
get_filename_component(ndk_bin "${CMAKE_C_COMPILER}" DIRECTORY)
set(sodium_prefix "${sodium_BINARY_DIR}/install")
set(sodium_library "${sodium_prefix}/lib/libsodium.a")
file(MAKE_DIRECTORY "${sodium_prefix}/include")
add_custom_command(OUTPUT "${sodium_library}"
    COMMAND ${CMAKE_COMMAND} -E env
        "CC=${ndk_bin}/aarch64-linux-android${ANDROID_PLATFORM_LEVEL}-clang"
        "AR=${CMAKE_AR}" "RANLIB=${CMAKE_RANLIB}" "CFLAGS=-O2 -fPIC"
        "${sodium_SOURCE_DIR}/configure" --host=aarch64-linux-android
        "--prefix=${sodium_prefix}" --disable-shared --enable-static --with-pic
    COMMAND ${MAKE_EXECUTABLE} -j4 install
    DEPENDS "${sodium_SOURCE_DIR}/configure"
    WORKING_DIRECTORY "${sodium_BINARY_DIR}"
    VERBATIM)
add_custom_target(build_sodium DEPENDS "${sodium_library}")
add_library(sodium STATIC IMPORTED)
set_target_properties(sodium PROPERTIES IMPORTED_LOCATION "${sodium_library}"
    INTERFACE_INCLUDE_DIRECTORIES "${sodium_prefix}/include")
add_dependencies(sodium build_sodium)
