cmake_minimum_required(VERSION 3.24)

project(fast-draw
    VERSION 1.0.0
    DESCRIPTION "fast-draw - a small vector drawing program"
    LANGUAGES C CXX)

if(NOT WIN32 AND NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT APPLE)
    message(FATAL_ERROR "fast-draw builds on Windows, Linux, and macOS.")
endif()

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "fast-draw is 64-bit only; configure with an x64 toolchain.")
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Release builds are compiled for speed. The release preset builds RelWithDebInfo, for its PDBs,
# and CMake's RelWithDebInfo downgrades /O2's implied /Ob2 to /Ob1, which limits inlining to
# functions the source marked inline. Replaced rather than appended, which would leave both on the
# command line and make every compile report D9025, and here, before the libraries below are
# added, so libdesktop and libfiles' C codecs inline fully too - which is why C is enabled here.
if(MSVC)
    foreach(lang C CXX)
        string(REPLACE "/Ob1" "/Ob2" CMAKE_${lang}_FLAGS_RELWITHDEBINFO "${CMAKE_${lang}_FLAGS_RELWITHDEBINFO}")
    endforeach()
endif()

# GCC's Release is CMake's -O3. Its Debug build checks what MSVC's Debug library checks - an index
# past the end - with libstdc++'s assertions, in the libraries below too.
if(NOT MSVC)
    add_compile_definitions($<$<CONFIG:Debug>:_GLIBCXX_ASSERTIONS>)
endif()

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

# libdesktop's and libfiles' pins are in cmake/dd-dependencies.json. A sibling ../libdesktop or ../libfiles checkout
# is built in its place when there is one, so a local edit there reaches this build at once; CI and a fresh clone
# build the pins. Both are declared for this recipe, which keeps their targets out of the default build.
option(DD_SIBLINGS "Build a dependency from the sibling checkout its declaration names, where one exists" ON)
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/dependencies.cmake")

dd_dependency_arguments("${CMAKE_CURRENT_SOURCE_DIR}/cmake/dd-dependencies.json" libdesktop libdesktop_acquisition)
FetchContent_Declare(libdesktop ${libdesktop_acquisition} EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(libdesktop)

# fast-draw only encodes PNG. Keep the shared library's other codec recipes out
# of this build, including document codecs that fast-draw never opens.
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
    src/colour_picker.cpp
    src/colour_picker.h
    src/document.cpp
    src/document.h
    src/draw_obj.cpp
    src/draw_obj.h
    src/file_io.cpp
    src/file_io.h
    src/geometry.h
    src/json_io.cpp
    src/json_io.h
    src/main_window.cpp
    src/main_window.h
    src/path.cpp
    src/path.h
    src/print_backend.h
    src/png_export.cpp
    src/png_export.h
    src/resource.h
    src/shape_palette.cpp
    src/shape_palette.h
    src/shapes.cpp
    src/shapes.h
    src/style.cpp
    src/style.h
    src/style_panel.cpp
    src/style_panel.h
    src/tab_bar.cpp
    src/tab_bar.h
    src/ui.cpp
    src/ui.h
    src/utf8.cpp
    src/utf8.h
    src/view.cpp
    src/view.h
)

target_include_directories(fast-draw-lib PUBLIC src)

if(WIN32)
    # Printing is Windows' printer dialog and printer DC. Elsewhere platform::can_print() is false, the
    # Print command is hidden and the backend prints nothing.
    target_sources(fast-draw-lib PRIVATE src/print_backend.cpp)

    target_compile_definitions(fast-draw-lib PUBLIC
        UNICODE
        _UNICODE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        STRICT
    )
else()
    target_sources(fast-draw-lib PRIVATE src/print_backend_unavailable.cpp)
endif()

if(MSVC)
    target_compile_options(fast-draw-lib PUBLIC
        /W4
        /permissive-
        /utf-8
        /EHsc
        /Zc:__cplusplus
        /Zc:preprocessor
    )
else()
    target_compile_options(fast-draw-lib PUBLIC -Wall -Wextra)
endif()

target_link_libraries(fast-draw-lib PUBLIC
    libdesktop::ui
    libfiles::png
)

libdesktop_add_app(fast-draw
    SOURCES
        src/main.cpp
    ICON        src/res/fast-draw.ico
    DESCRIPTION "fast-draw"
    OUTPUT_NAME fast-draw
)

target_link_libraries(fast-draw PRIVATE fast-draw-lib)

# The executable links libpng and zlib statically, and libraries the system loads into it name the
# same functions: GNU ld would export fast-draw's copies for them to bind to, and libdecor's GTK
# plugin, which brings GTK's own libpng, is refused while png_free is defined twice - leaving a
# Wayland window with no decorations. Nothing looks a symbol up in the executable.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_options(fast-draw PRIVATE LINKER:--exclude-libs,ALL)
endif()

set_target_properties(fast-draw PROPERTIES OUTPUT_NAME "fast-draw")

add_subdirectory(tests)
