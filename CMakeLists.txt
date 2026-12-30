cmake_minimum_required(VERSION 3.19)
project(GameTest C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# ---------------------------------------------------------------------------
# Options
# ---------------------------------------------------------------------------

option(GMT_BUILD_TESTS    "Build integration tests" OFF)
option(GMT_BUILD_SHARED   "Build as a shared library" OFF)
option(GMT_BUILD_EXAMPLE  "Build example"             ON)
option(GMT_BUILD_TOOL    "Build auxiliary tool"       ON)

# ---------------------------------------------------------------------------
# Library target
# ---------------------------------------------------------------------------
set(GMT_SOURCES
    src/Assert.c
    src/GameTest.c
    src/InputState.c
    src/Log.c
    src/Memory.c
    src/Pin.c
    src/Record.c
    src/Signal.c
    src/Track.c
    src/Util.c
)

if(WIN32)
    list(APPEND GMT_SOURCES src/PlatformWin32.c)
    set(GMT_TOOL_PLATFORM tool/ToolPlatformWin32.c)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(Threads REQUIRED)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(GMT_LINUX REQUIRED IMPORTED_TARGET x11 xi xtst libevdev)
    list(APPEND GMT_SOURCES src/PlatformLinux.c)
    set(GMT_TOOL_PLATFORM tool/ToolPlatformLinux.c)
else()
    message(FATAL_ERROR "GameTest supports Windows and Linux")
endif()

if(GMT_BUILD_SHARED)
    add_library(GameTest SHARED ${GMT_SOURCES})
    target_compile_definitions(GameTest
        PRIVATE GMT_SHARED GMT_EXPORTS
        PUBLIC  GMT_SHARED
    )
else()
    add_library(GameTest STATIC ${GMT_SOURCES})
endif()

target_include_directories(GameTest PUBLIC include/)

if(WIN32)
    target_link_libraries(GameTest PRIVATE comdlg32 psapi winmm)
else()
    target_link_libraries(GameTest PRIVATE Threads::Threads PkgConfig::GMT_LINUX m)
endif()

# ---------------------------------------------------------------------------
# Examples
# ---------------------------------------------------------------------------

if(GMT_BUILD_EXAMPLE)
    find_package(OpenGL REQUIRED)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        option(GMT_EXAMPLE_WAYLAND "Build Snake with native Wayland and X11" ON)
        if(GMT_EXAMPLE_WAYLAND)
            find_package(glfw3 3.4 QUIET)
        else()
            find_package(glfw3 3.3 QUIET)
        endif()
        set(GLFW_BUILD_WAYLAND ${GMT_EXAMPLE_WAYLAND})
    endif()
    if(NOT TARGET glfw)
        include(FetchContent)
        set(GLFW_BUILD_DOCS     OFF CACHE BOOL "" FORCE)
        set(GLFW_BUILD_TESTS    OFF CACHE BOOL "" FORCE)
        set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
        FetchContent_Declare(
            glfw
            GIT_REPOSITORY https://github.com/glfw/glfw.git
            GIT_TAG        3.4
        )
        FetchContent_MakeAvailable(glfw)
    endif()

    add_executable(GameTest-Game "example/Game.c")
    target_link_libraries(GameTest-Game PRIVATE GameTest glfw OpenGL::GL)
endif()

# ---------------------------------------------------------------------------
# Tools
# ---------------------------------------------------------------------------

if(GMT_BUILD_TOOL)
    add_executable(GameTest-Tool
        tool/Tool.c
        ${GMT_TOOL_PLATFORM}
    )
endif()

# ---------------------------------------------------------------------------
# Integration tests
# ---------------------------------------------------------------------------

if(GMT_BUILD_TESTS)
    enable_testing()
    add_executable(GameTest-InputTest tests/ApplicationInput.c)
    target_link_libraries(GameTest-InputTest PRIVATE GameTest)
    add_test(NAME application-input COMMAND GameTest-InputTest)
endif()

if(GMT_BUILD_TESTS AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_executable(GameTest-GamepadTest tests/LinuxGamepads.c)
    target_link_libraries(GameTest-GamepadTest PRIVATE GameTest)
    add_executable(GameTest-LinuxTest tests/Linux.c)
    target_link_libraries(GameTest-LinuxTest PRIVATE GameTest PkgConfig::GMT_LINUX)
    add_test(NAME linux-input COMMAND xvfb-run -a $<TARGET_FILE:GameTest-LinuxTest>)
    set_tests_properties(linux-input PROPERTIES ENVIRONMENT "GMT_TEST_XVFB=1")
    if(GMT_BUILD_EXAMPLE)
        set(fixture "${CMAKE_CURRENT_SOURCE_DIR}/example/tests/playing.gmt")
        add_test(NAME snake-x11 COMMAND xvfb-run -a sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/Replay.sh
            $<TARGET_FILE:GameTest-Game> "${fixture}")
        set_tests_properties(snake-x11 PROPERTIES PASS_REGULAR_EXPRESSION "Final score: 5")
        if(GMT_EXAMPLE_WAYLAND)
            add_test(NAME snake-wayland COMMAND xvfb-run -a sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/Wayland.sh
                $<TARGET_FILE:GameTest-Game> "${fixture}")
            set_tests_properties(snake-wayland PROPERTIES PASS_REGULAR_EXPRESSION "Final score: 5")
        endif()
    endif()
    if(GMT_BUILD_TOOL)
        add_test(NAME linux-runner COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/Runner.sh
            $<TARGET_FILE:GameTest-Tool> $<TARGET_FILE:GameTest-LinuxTest>)
    endif()
endif()
