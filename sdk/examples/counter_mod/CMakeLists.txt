cmake_minimum_required(VERSION 3.18.1)
project(counter_mod LANGUAGES CXX)

# Override this path with -DZMOD_SDK_DIR=... when copying the example out of the kit.
set(ZMOD_SDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../.." CACHE PATH "ZMod App SDK directory")
include("${ZMOD_SDK_DIR}/cmake/ZModSDK.cmake")
zmod_add_app_library(counter_app src/app_mod.cpp)
# The standalone kit exports overlay/json.h in include/. Locate it in a source checkout too.
if(EXISTS "${ZMOD_SDK_ROOT}/../module/src/main/cpp/overlay/json.h")
    target_include_directories(counter_app PRIVATE "${ZMOD_SDK_ROOT}/../module/src/main/cpp")
endif()
zmod_add_app_package(counter_app)
