cmake_minimum_required(VERSION 3.18.1)
project(studio_mod LANGUAGES CXX)
include("${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/ZModSDK.cmake")
zmod_add_app_library(studio_app src/app_mod.cpp)
# The exported kit supplies these two JSON headers in its include directory.
if (EXISTS "${ZMOD_SDK_ROOT}/../module/src/main/cpp/overlay/json.h")
    target_include_directories(studio_app PRIVATE "${ZMOD_SDK_ROOT}/../module/src/main/cpp")
endif()
zmod_add_app_package(studio_app)
