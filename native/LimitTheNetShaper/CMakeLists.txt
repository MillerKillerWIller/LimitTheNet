cmake_minimum_required(VERSION 3.20)
project(LimitTheNetShaper CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Statische CRT: eigenstaendige EXE, kein VCRedist-Zwang.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_executable(LimitTheNetShaper
    src/main.cpp
    src/Json.cpp
    src/Journal.cpp
    src/TokenBucket.cpp
    src/ProcessTree.cpp
    src/Sha256.cpp
    src/MonitorShaper.cpp
    src/WinDivertShaper.cpp
    src/ShapingEngine.cpp
    src/PipeServer.cpp
)

target_compile_definitions(LimitTheNetShaper PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
)

if(MSVC)
    target_compile_options(LimitTheNetShaper PRIVATE /W3 /utf-8 /EHsc)
endif()

target_link_libraries(LimitTheNetShaper PRIVATE
    iphlpapi   # GetIfEntry (Adapter-Stats), GetExtendedTcpTable (Verbindungszaehler)
    shell32    # IsUserAnAdmin
    bcrypt     # SHA-256-Pruefung von WinDivert.dll / WinDivert64.sys
    wintrust   # WinVerifyTrust: Authenticode-Signatur der WinDivert-Komponenten
)
