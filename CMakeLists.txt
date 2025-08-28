cmake_minimum_required(VERSION 3.10)

# Build System
# --------------------------------

set(PROJECT_NAME CallstackDebugName)

project(${PROJECT_NAME} VERSION 1.0)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED True)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Packages
# --------------------------------

find_package(Vulkan REQUIRED)

include(FetchContent)

# Also requires one of: libbfd (gnu binutils), libdwarf, libdw (elfutils)
FetchContent_Declare(backward
    GIT_REPOSITORY https://github.com/bombela/backward-cpp
    GIT_TAG master  # or a version tag, such as v1.6
    SYSTEM          # optional, the Backward include directory will be treated as system directory
)
FetchContent_MakeAvailable(backward)

# Executable 
# --------------------------------

add_library(${PROJECT_NAME} SHARED Source/Implementation.cpp)

# Link
# --------------------------------

target_link_libraries(${PROJECT_NAME} PRIVATE Vulkan::Vulkan Backward::Interface)