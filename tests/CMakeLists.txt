add_executable(fast-draw-tests
    fast_draw_tests_main.c
    fd_test_temp.c
    fd_test_temp.h
    dd_test.h
    geometry_tests.c
    json_tests.c
    document_tests.c
    render_tests.c
    png_tests.c
    view_tests.c
    style_panel_tests.c
    tab_bar_tests.c
    reactor_tests.c
)

target_include_directories(fast-draw-tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(fast-draw-tests PRIVATE fast-draw-lib libdesktop::platform libfiles::png libfiles::libpng)
dd_c_target(fast-draw-tests)

foreach(suite IN ITEMS geometry json document render png view style_panel tab_bar reactor)
    add_test(NAME fast-draw-${suite} COMMAND fast-draw-tests "${suite}.*")
    set_tests_properties(fast-draw-${suite} PROPERTIES LABELS "fast-draw;headless")
endforeach()

add_test(NAME dd-h
    COMMAND ${CMAKE_COMMAND} -DROOT=${PROJECT_SOURCE_DIR} -P ${PROJECT_SOURCE_DIR}/cmake/dd-h.cmake)
set_tests_properties(dd-h PROPERTIES LABELS "fast-draw;headless")

# The app's allocator and the test runner's tally are the only exceptions.
add_test(NAME alloc-sites
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${PROJECT_SOURCE_DIR}" "-DDIRS=src;tests"
        "-DALLOWED=src/heap.c;tests/dd_test.h" -P "${PROJECT_SOURCE_DIR}/cmake/alloc-sites.cmake")
set_tests_properties(alloc-sites PROPERTIES LABELS "fast-draw;headless"
    PASS_REGULAR_EXPRESSION "alloc-sites: [1-9][0-9]* C files checked, none allocates outside the base")

# The app's agent session (docs/mcp.md and libdesktop's docs/mcp.md), driven as an agent drives it with its window out
# of sight, and what fast-draw adds to it: open, drawing_new/save/export/inspect, shape_add/update and command tiers.
libdesktop_add_agent_test(fast-draw NAME fast-draw-agent LABELS "fast-draw;headless")
find_package(Python3 3.9 QUIET COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME fast-draw-agent-open
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/agent_open.py" "${libdesktop_SOURCE_DIR}/tools"
                $<TARGET_FILE:fast-draw>)
    set_tests_properties(fast-draw-agent-open PROPERTIES LABELS "fast-draw;headless" TIMEOUT 120)
endif()

if(NOT WIN32)
    set(home "${CMAKE_CURRENT_BINARY_DIR}/offscreen-home")
    file(MAKE_DIRECTORY "${home}/config" "${home}/data" "${home}/cache")
    if(APPLE)
        set(fd_offscreen_env
            "SDL_VIDEODRIVER=dummy;SDL_AUDIO_DRIVER=dummy;XDG_CONFIG_HOME=${home}/config;XDG_DATA_HOME=${home}/data;XDG_CACHE_HOME=${home}/cache")
    else()
        set(fd_offscreen_env
            "SDL_VIDEODRIVER=offscreen;SDL_AUDIO_DRIVER=dummy;XDG_CONFIG_HOME=${home}/config;XDG_DATA_HOME=${home}/data;XDG_CACHE_HOME=${home}/cache")
    endif()
    set_tests_properties(fast-draw-style_panel fast-draw-reactor PROPERTIES ENVIRONMENT "${fd_offscreen_env}")

    add_test(NAME fast-draw-offscreen
        COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/run-until-term.sh" $<TARGET_FILE:fast-draw>)
    set_tests_properties(fast-draw-offscreen PROPERTIES LABELS "fast-draw;headless" TIMEOUT 90
        ENVIRONMENT "${fd_offscreen_env}")
    if(TEST fast-draw-agent)
        set_property(TEST fast-draw-agent APPEND PROPERTY ENVIRONMENT
            "XDG_CONFIG_HOME=${home}/config;XDG_DATA_HOME=${home}/data;XDG_CACHE_HOME=${home}/cache")
    endif()
    if(TEST fast-draw-agent-open)
        set_tests_properties(fast-draw-agent-open PROPERTIES ENVIRONMENT "${fd_offscreen_env}")
    endif()
endif()
