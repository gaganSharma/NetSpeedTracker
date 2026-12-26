cmake_minimum_required(VERSION 3.20)

project(NetSpeedTaskbar
    VERSION 1.6.0
    DESCRIPTION "Native Windows Taskbar Network Speed Widget"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Core library shared by the GUI executable, CLI command center, and unit tests
add_library(netspeed_core STATIC
    src/app/AppController.cpp
    src/cli/DashboardStats.cpp
    src/config/ConfigManager.cpp
    src/taskbar/TaskbarDocker.cpp
    src/telemetry/HostLookupStore.cpp
    src/telemetry/NetworkActivityMonitor.cpp
    src/telemetry/TelemetryEngine.cpp
    src/todo/TodoStore.cpp
    src/ui/FlyoutMenu.cpp
    src/ui/WidgetRenderer.cpp
)

target_include_directories(netspeed_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${CMAKE_CURRENT_SOURCE_DIR}/resources
)

target_compile_definitions(netspeed_core
    PUBLIC
        UNICODE
        _UNICODE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
)

# Zero runtime dependencies: link strictly against native Windows system libraries
target_link_libraries(netspeed_core
    PUBLIC
        iphlpapi
        ws2_32
        dwmapi
        user32
        gdi32
        advapi32
)

# CLI Command Center & Dashboard library (shared by netspeed-ctl and unit tests)
add_library(netspeed_cli_core STATIC
    src/cli/SparklineRenderer.cpp
    src/cli/ConsoleSession.cpp
    src/cli/CommandCenter.cpp
)

target_link_libraries(netspeed_cli_core PUBLIC netspeed_core)

foreach(lib_target IN ITEMS netspeed_core netspeed_cli_core)
    if(MSVC)
        target_compile_options(${lib_target} PRIVATE /W4 /EHsc /permissive-)
        set_property(TARGET ${lib_target} PROPERTY
            MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
        )
    elseif(MINGW)
        target_compile_options(${lib_target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endforeach()

# Main Win32 GUI executable
add_executable(NetSpeedTaskbar WIN32
    src/main.cpp
    resources/NetSpeedTaskbar.rc
)

target_link_libraries(NetSpeedTaskbar PRIVATE netspeed_core)

if(MSVC)
    target_compile_options(NetSpeedTaskbar PRIVATE /W4 /EHsc /permissive-)
    set_property(TARGET NetSpeedTaskbar PROPERTY
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
    )
    # Manifest is embedded via resources/NetSpeedTaskbar.rc
    target_link_options(NetSpeedTaskbar PRIVATE /SUBSYSTEM:WINDOWS /MANIFEST:NO)
elseif(MINGW)
    target_compile_options(NetSpeedTaskbar PRIVATE -Wall -Wextra -Wpedantic)
    target_link_options(NetSpeedTaskbar PRIVATE -municode -mwindows -static-libgcc -static-libstdc++)
endif()

# Native Shell Command Center & Live Telemetry Dashboard CLI
add_executable(netspeed-ctl
    src/cli/main_cli.cpp
    resources/netspeed-ctl.rc
)

target_link_libraries(netspeed-ctl PRIVATE netspeed_cli_core)

if(MSVC)
    target_compile_options(netspeed-ctl PRIVATE /W4 /EHsc /permissive-)
    set_property(TARGET netspeed-ctl PROPERTY
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
    )
    target_link_options(netspeed-ctl PRIVATE /SUBSYSTEM:CONSOLE)
elseif(MINGW)
    target_compile_options(netspeed-ctl PRIVATE -Wall -Wextra -Wpedantic)
    target_link_options(netspeed-ctl PRIVATE -municode -static-libgcc -static-libstdc++)
endif()

# Zero-dependency unit tests
include(CTest)
if(BUILD_TESTING)
    add_executable(netspeed_tests
        tests/test_main.cpp
        tests/test_telemetry.cpp
        tests/test_host_lookup.cpp
        tests/test_network_activity.cpp
        tests/test_cli.cpp
        tests/test_taskbar.cpp
        tests/test_renderer.cpp
        tests/test_flyout.cpp
        tests/test_todo.cpp
        tests/test_config.cpp
        tests/test_app.cpp
    )
    target_link_libraries(netspeed_tests PRIVATE netspeed_cli_core)

    if(MSVC)
        target_compile_options(netspeed_tests PRIVATE /W4 /EHsc /permissive-)
        set_property(TARGET netspeed_tests PROPERTY
            MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
        )
    elseif(MINGW)
        target_compile_options(netspeed_tests PRIVATE -Wall -Wextra -Wpedantic)
        target_link_options(netspeed_tests PRIVATE -static-libgcc -static-libstdc++)
    endif()

    add_test(NAME NetSpeedUnitTests COMMAND netspeed_tests)
endif()
