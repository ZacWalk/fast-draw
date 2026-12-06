add_executable(fast-draw-tests
    test_main.cpp
    test_framework.h
    test_json.cpp
    test_geometry.cpp
    test_document.cpp
    test_render.cpp
    test_png.cpp
    test_tab_bar.cpp
    test_view.cpp
    test_style_panel.cpp
    test_reactor.cpp
)

target_link_libraries(fast-draw-tests PRIVATE fast-draw-lib libdesktop::platform libfiles::png libfiles::libpng)

add_test(NAME fast-draw-tests COMMAND fast-draw-tests)
set_tests_properties(fast-draw-tests PROPERTIES LABELS "fast-draw;headless")

# The app's agent session (docs/mcp.md and libdesktop's docs/mcp.md), driven as an agent drives it with its window out of sight, and
# what fast-draw adds to it: the open tool, and what its commands need of a session.
libdesktop_add_agent_test(fast-draw NAME fast-draw-agent LABELS "fast-draw;headless")
find_package(Python3 3.9 QUIET COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME fast-draw-agent-open
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/agent_open.py" "${libdesktop_SOURCE_DIR}/tools"
                $<TARGET_FILE:fast-draw>)
    set_tests_properties(fast-draw-agent-open PROPERTIES LABELS "fast-draw;headless" TIMEOUT 120)
endif()

if(NOT WIN32)
    # The application over SDL's offscreen driver, sent SIGTERM two seconds after it handles it, as
    # the end of a desktop session sends it: its window comes up and it quits cleanly. Folders of
    # its own keep the settings it saves from the user's.
    set(home "${CMAKE_CURRENT_BINARY_DIR}/offscreen-home")
    file(MAKE_DIRECTORY "${home}/config" "${home}/data" "${home}/cache")
    add_test(NAME fast-draw-offscreen
        COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/run-until-term.sh" $<TARGET_FILE:fast-draw>)
    set_tests_properties(fast-draw-offscreen PROPERTIES LABELS "fast-draw;headless" TIMEOUT 90
        ENVIRONMENT "SDL_VIDEODRIVER=offscreen;XDG_CONFIG_HOME=${home}/config;XDG_DATA_HOME=${home}/data;XDG_CACHE_HOME=${home}/cache")
    if(TEST fast-draw-agent)
        set_property(TEST fast-draw-agent APPEND PROPERTY ENVIRONMENT
            "XDG_CONFIG_HOME=${home}/config;XDG_DATA_HOME=${home}/data;XDG_CACHE_HOME=${home}/cache")
    endif()
    if(TEST fast-draw-agent-open)
        set_tests_properties(fast-draw-agent-open PROPERTIES
            ENVIRONMENT "SDL_VIDEODRIVER=offscreen;XDG_CONFIG_HOME=${home}/config;XDG_DATA_HOME=${home}/data;XDG_CACHE_HOME=${home}/cache")
    endif()
endif()
