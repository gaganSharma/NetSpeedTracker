cmake_minimum_required(VERSION 3.20)

project(NetSpeedTaskbar
    VERSION 1.0.0
    DESCRIPTION "Native Windows Taskbar Network Speed Widget"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Core library shared by the executable and unit tests
add_library(netspeed_core STATIC
    src/app/AppController.cpp
    src/config/ConfigManager.cpp
    src/taskbar/TaskbarDocker.cpp
    src/telemetry/TelemetryEngine.cpp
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
        dwmapi
        user32
        gdi32
        advapi32
)

if(MSVC)
    target_compile_options(netspeed_core PRIVATE /W4 /EHsc /permissive-)
    set_property(TARGET netspeed_core PROPERTY
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
    )
elseif(MINGW)
    target_compile_options(netspeed_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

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

# Zero-dependency unit tests
include(CTest)
if(BUILD_TESTING)
    add_executable(netspeed_tests
        tests/test_main.cpp
        tests/test_telemetry.cpp
    )
    target_link_libraries(netspeed_tests PRIVATE netspeed_core)

    if(MSVC)
        target_compile_options(netspeed_tests PRIVATE /W4 /EHsc /permissive-)
        set_property(TARGET netspeed_tests PROPERTY
            MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
        )
    elseif(MINGW)
        target_compile_options(netspeed_tests PRIVATE -Wall -Wextra -Wpedantic)
        target_link_options(netspeed_tests PRIVATE -static-libgcc -static-libstdc++)
    endif()

    add_test(NAME TelemetryTests COMMAND netspeed_tests)
endif()
