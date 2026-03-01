cmake_minimum_required(VERSION 3.10)
project(CzasomierzCpp VERSION 0.1.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED True)

# Build without VC++ Redistributable dependency on target machines.
# /MT for Release and /MTd for Debug.
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# Add include directory for nlohmann/json
include_directories(include)
add_executable(${PROJECT_NAME} WIN32 src/main.cpp)

target_compile_definitions(${PROJECT_NAME} PUBLIC UNICODE _UNICODE)

# Link necessary Windows libraries for SAPI and Win32 API
target_link_libraries(${PROJECT_NAME} PRIVATE
    ole32.lib       # For CoInitializeEx
    oleaut32.lib    # For COM automation
    uuid.lib        # For GUIDs
    shell32.lib     # For Shell_NotifyIcon
    sapi.lib        # For SAPI (Speech API)
)

# Set output directory for executables
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
