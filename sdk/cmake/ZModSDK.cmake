# ZMod CMake helper for third-party C++20 mod developers.
# Usage:
#   include(/path/to/sdk/cmake/ZModSDK.cmake)
#   zmod_add_app_library(my_app_mod src/app_mod.cpp)
#   zmod_add_root_library(my_root_mod src/root_mod.cpp)

get_filename_component(ZMOD_SDK_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

if (NOT TARGET zmod_sdk)
    add_library(zmod_sdk INTERFACE)
    target_include_directories(zmod_sdk INTERFACE "${ZMOD_SDK_ROOT}/include")
    target_compile_features(zmod_sdk INTERFACE cxx_std_20)
endif ()

function(_zmod_configure_shared target_name output_name)
    target_link_libraries(${target_name} PRIVATE zmod_sdk)
    set_target_properties(${target_name} PROPERTIES
        PREFIX ""
        OUTPUT_NAME "${output_name}"
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON
    )
    if (ANDROID)
        set_target_properties(${target_name} PROPERTIES NO_SONAME YES)
        target_link_libraries(${target_name} PRIVATE log)
        target_link_options(${target_name} PRIVATE "-Wl,-z,max-page-size=16384")
    endif ()
endfunction()

function(zmod_add_app_library target_name)
    add_library(${target_name} SHARED ${ARGN})
    _zmod_configure_shared(${target_name} "app")
endfunction()

function(zmod_add_root_library target_name)
    add_library(${target_name} SHARED ${ARGN})
    _zmod_configure_shared(${target_name} "root")
endfunction()

# Opt-in Android packaging. Re-read the manifest and assets even when the
# shared library was already up to date. No writes to the source directory.
function(zmod_add_app_package target_name)
    if (NOT ANDROID)
        return()
    endif()
    find_package(Python3 3.9 REQUIRED COMPONENTS Interpreter)
    set(packer "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../tools/zmod-pack.py")
    set(archive "${CMAKE_CURRENT_BINARY_DIR}/${target_name}-${ANDROID_ABI}.zmod")
    add_custom_target(${target_name}_package
        COMMAND "${Python3_EXECUTABLE}" "${packer}" "${CMAKE_CURRENT_SOURCE_DIR}"
                --app "$<TARGET_FILE:${target_name}>" --output "${archive}"
        DEPENDS ${target_name}
        BYPRODUCTS "${archive}"
        VERBATIM)
endfunction()
