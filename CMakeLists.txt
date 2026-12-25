cmake_minimum_required(VERSION 3.24)

project(fast-draw
    VERSION 1.1.0
    DESCRIPTION "fast-draw - a small vector drawing program"
    LANGUAGES C)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT WIN32 AND NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT APPLE)
    message(FATAL_ERROR "fast-draw builds on Windows, Linux, and macOS.")
endif()

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "fast-draw is 64-bit only; configure with an x64 toolchain.")
endif()

option(DD_SANITIZE "Instrument the application, tests and dependencies with AddressSanitizer" OFF)
if(DD_SANITIZE)
    if(MSVC)
        string(REGEX REPLACE "/RTC[1csu]+" "" CMAKE_C_FLAGS_DEBUG "${CMAKE_C_FLAGS_DEBUG}")
        add_compile_options(/fsanitize=address)
        add_link_options(/INCREMENTAL:NO)
    elseif(CMAKE_C_COMPILER_ID STREQUAL "GNU")
        add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
        add_link_options(-fsanitize=address,undefined)
    else()
        add_compile_options(-fsanitize=address -fno-omit-frame-pointer)
        add_link_options(-fsanitize=address)
    endif()
endif()

# Release builds are compiled for speed. The release preset builds RelWithDebInfo for its PDBs, and CMake's
# RelWithDebInfo downgrades /O2's implied /Ob2 to /Ob1, limiting inlining to functions marked inline. Replaced rather
# than appended (which triggers D9025), and before the libraries below are added, so libdesktop and libfiles inline
# fully too.
if(MSVC)
    string(REPLACE "/Ob1" "/Ob2" CMAKE_C_FLAGS_RELWITHDEBINFO "${CMAKE_C_FLAGS_RELWITHDEBINFO}")
endif()

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/dd-c.cmake")

enable_testing()

# ---------------------------------------------------------------------------
# Shared libraries: libdesktop owns the platform, rendering and UI boundary;
# libfiles owns the PNG codec and its zlib dependency.
# ---------------------------------------------------------------------------
include(FetchContent)

set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)
set(BUILD_SHARED_LIBS OFF)
set(BUILD_TESTING OFF)

option(DD_SIBLINGS "Build a dependency from the sibling checkout its declaration names, where one exists" ON)
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/dependencies.cmake")

dd_dependency_arguments("${CMAKE_CURRENT_SOURCE_DIR}/cmake/dd-dependencies.json" libdesktop libdesktop_acquisition)
FetchContent_Declare(libdesktop ${libdesktop_acquisition} EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(libdesktop)

# fast-draw only encodes PNG. Keep the shared library's other codec recipes out of this build.
set(LIBFILES_JPEG OFF)
set(LIBFILES_PNG ON)
set(LIBFILES_WEBP OFF)
set(LIBFILES_HEIF OFF)
set(LIBFILES_JXL OFF)
set(LIBFILES_RAW OFF)
set(LIBFILES_GIF OFF)
set(LIBFILES_TIFF OFF)

dd_dependency_arguments("${CMAKE_CURRENT_SOURCE_DIR}/cmake/dd-dependencies.json" libfiles libfiles_acquisition)
FetchContent_Declare(libfiles ${libfiles_acquisition} EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(libfiles)

# ---------------------------------------------------------------------------
# Everything except the entry point lives in a static library so the tests can
# link against the same code the application uses.
# ---------------------------------------------------------------------------
add_library(fast-draw-lib STATIC
    src/agent.c
    src/app.c
    src/document.c
    src/fd.h
    src/fd_app.h
    src/geometry.c
    src/heap.c
    src/jobs.c
    src/json.c
    src/object.c
    src/path.c
    src/png.c
    src/render.c
    src/style.c
    src/view.c
)

target_include_directories(fast-draw-lib PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include" src)
target_compile_definitions(fast-draw-lib PRIVATE FD_VERSION="${PROJECT_VERSION}")

if(WIN32)
    target_sources(fast-draw-lib PRIVATE src/print_win.c src/text_win.c)
    target_compile_definitions(fast-draw-lib PRIVATE
        UNICODE
        _UNICODE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        STRICT
    )
elseif(APPLE)
    target_sources(fast-draw-lib PRIVATE src/print_none.c src/text_macos.c)
else()
    target_sources(fast-draw-lib PRIVATE src/print_none.c src/text_linux.c)
endif()

dd_c_target(fast-draw-lib)

target_link_libraries(fast-draw-lib PUBLIC
    libdesktop::platform
    libdesktop::ui
    libdesktop::sys
    libfiles::png
    PRIVATE
    libdesktop::draw_native
)

libdesktop_add_app(fast-draw
    SOURCES     src/main.c
    ICON        src/res/fast-draw.ico
    DESCRIPTION "fast-draw"
    OUTPUT_NAME fast-draw
)

target_link_libraries(fast-draw PRIVATE fast-draw-lib)
dd_c_target(fast-draw)

# The executable links libpng and zlib statically, and libraries the system loads into it name the
# same functions: GNU ld would export fast-draw's copies for them to bind to, and libdecor's GTK
# plugin, which brings GTK's own libpng, is refused while png_free is defined twice - leaving a
# Wayland window with no decorations. Nothing looks a symbol up in the executable.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_options(fast-draw PRIVATE LINKER:--exclude-libs,ALL)
endif()

set_target_properties(fast-draw PROPERTIES OUTPUT_NAME "fast-draw")
if(DD_SANITIZE)
    set_target_properties(fast-draw PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/exe"
        RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_CURRENT_BINARY_DIR}/exe")
endif()

add_subdirectory(tests)
