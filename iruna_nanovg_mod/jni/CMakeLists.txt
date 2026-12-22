cmake_minimum_required(VERSION 3.22.1)
project(iruna_nanovg LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Root repo: nanovg/
get_filename_component(REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(DOBBY_DIR "${REPO_ROOT}/external/dobby")

# Menghasilkan libiruna_nanovg.so
add_library(iruna_nanovg SHARED
    render_hook.cpp
    menu.cpp
    ${REPO_ROOT}/src/nanovg.c
)

target_include_directories(iruna_nanovg PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${REPO_ROOT}/src
    ${DOBBY_DIR}/include
)

# Sembunyikan simbol internal; ekspor JNI tetap aman lewat JNIEXPORT
target_compile_options(iruna_nanovg PRIVATE
    -O2
    -fvisibility=hidden
    -fvisibility-inlines-hidden
)

# Batasi simbol library statis (libdobby.a) agar tidak ikut terekspos
target_link_options(iruna_nanovg PRIVATE
    -Wl,--exclude-libs,ALL
)

# Prebuilt libdobby.a (ganti ke dobby.a jika file di folder tidak pakai awalan lib)
add_library(dobby STATIC IMPORTED)
set_target_properties(dobby PROPERTIES
    IMPORTED_LOCATION "${DOBBY_DIR}/libraries/${ANDROID_ABI}/libdobby.a"
)

target_link_libraries(iruna_nanovg PRIVATE
    dobby
    EGL
    GLESv3
    android
    log
    m
)
