cmake_minimum_required(VERSION 4.0)

set(CLOVER_RUNTIME_MODE "desktop" CACHE STRING "Target CloverCore runtime mode (desktop or headless)")
set_property(CACHE CLOVER_RUNTIME_MODE PROPERTY STRINGS desktop headless)
if (NOT CLOVER_RUNTIME_MODE STREQUAL "desktop" AND NOT CLOVER_RUNTIME_MODE STREQUAL "headless")
    message(FATAL_ERROR "Invalid CLOVER_RUNTIME_MODE='${CLOVER_RUNTIME_MODE}' (expected 'desktop' or 'headless')")
endif ()

if (CLOVER_RUNTIME_MODE STREQUAL "headless" AND WIN32)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")
endif ()

if (NOT DEFINED CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif ()

if (APPLE AND CMAKE_OSX_ARCHITECTURES)
    list(LENGTH CMAKE_OSX_ARCHITECTURES _ob11_osx_arch_count)
    if (_ob11_osx_arch_count GREATER 1)
        message(FATAL_ERROR "Universal macOS builds (CMAKE_OSX_ARCHITECTURES='${CMAKE_OSX_ARCHITECTURES}') are not supported; configure a single arch ('x86_64' or 'arm64').")
    endif ()
endif ()

set(CLOVER_MANIFEST_IN "${CMAKE_CURRENT_SOURCE_DIR}/clover.json.in")
file(READ "${CLOVER_MANIFEST_IN}" CLOVER_MANIFEST)
string(JSON PLUGIN_NAME GET "${CLOVER_MANIFEST}" name)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CLOVER_MANIFEST_IN}")

project(${PLUGIN_NAME} VERSION 1.1.0 LANGUAGES C CXX)

if (NOT CMAKE_CXX_COMPILER_ID MATCHES "^(Apple)?Clang$")
    message(FATAL_ERROR "This plugin must be compiled with Clang (clang-cl on Windows, AppleClang/Clang on macOS, Clang on Linux). Current compiler: ${CMAKE_CXX_COMPILER_ID}")
endif ()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(CLOVER_OB11_BUILD_TESTS "Build CloverOneBot11 unit and protocol tests" OFF)

set(CLOVERCORE_BUILD_DIR "" CACHE PATH "Optional path to a prebuilt local CloverCore build directory")
set(CLOVERCORE_SOURCE_DIR "E:/CloverCore" CACHE PATH "Path to local CloverCore source root (used when CLOVERCORE_BUILD_DIR is set)")
set(CLOVERLOADER_SDK_INCLUDE_DIR "" CACHE PATH "Optional path to local CloverLoader SDK headers (used by non-Windows tests with prebuilt CloverCore)")

set(_USE_PREBUILT_CLOVERCORE FALSE)
if (NOT "${CLOVERCORE_BUILD_DIR}" STREQUAL "")
    find_library(CLOVERCORE_LIBRARY
        NAMES CloverCore CloverCore.so CloverCore.dylib
        PATHS
            "${CLOVERCORE_BUILD_DIR}/src"
            "${CLOVERCORE_BUILD_DIR}/dist/CloverCore"
            "${CLOVERCORE_BUILD_DIR}"
            "${CLOVERCORE_BUILD_DIR}/Release"
            "${CLOVERCORE_BUILD_DIR}/Debug"
        NO_DEFAULT_PATH
    )
    if (NOT CLOVERCORE_LIBRARY)
        message(FATAL_ERROR "CloverCore import library not found in CLOVERCORE_BUILD_DIR='${CLOVERCORE_BUILD_DIR}'")
    endif ()
    if (NOT EXISTS "${CLOVERCORE_SOURCE_DIR}/include/CloverNT/API/CloverNT.hpp")
        message(FATAL_ERROR "CloverCore headers not found at ${CLOVERCORE_SOURCE_DIR}/include")
    endif ()
    set(_USE_PREBUILT_CLOVERCORE TRUE)

    include("${CLOVERCORE_SOURCE_DIR}/cmake/Version.cmake")
    include("${CLOVERCORE_SOURCE_DIR}/cmake/Platform.cmake")
    include("${CLOVERCORE_SOURCE_DIR}/cmake/CompilerOptions.cmake")
    set(LIBCXX_GITHUB_REPO "CloverNT/libcxx-build")
    set(LIBCXX_ABI_NAMESPACE "__Cr")
    include("${CLOVERCORE_SOURCE_DIR}/cmake/Libc++.cmake")
else ()
    include(FetchContent)
    set(CLOVERNT_GENERATE_DTS OFF CACHE BOOL "" FORCE)
    set(CLOVERNT_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(CloverCore
        GIT_REPOSITORY https://github.com/CloverNT/CloverCore.git
        GIT_TAG main
        GIT_SHALLOW TRUE
        EXCLUDE_FROM_ALL
    )
    FetchContent_MakeAvailable(CloverCore)
    set(CLOVERCORE_SOURCE_DIR "${clovercore_SOURCE_DIR}")
endif ()

add_library(clover_ob11_json INTERFACE)
if (TARGET nlohmann_json::nlohmann_json)
    target_link_libraries(clover_ob11_json INTERFACE nlohmann_json::nlohmann_json)
else ()
    set(LOCAL_NLOHMANN_JSON_INCLUDE "${CLOVERCORE_BUILD_DIR}/_deps/nlohmann_json-src/include")
    if (NOT EXISTS "${LOCAL_NLOHMANN_JSON_INCLUDE}/nlohmann/json.hpp")
        set(LOCAL_NLOHMANN_JSON_INCLUDE "${CLOVERCORE_SOURCE_DIR}/build/Release/_deps/nlohmann_json-src/include")
    endif ()
    if (EXISTS "${LOCAL_NLOHMANN_JSON_INCLUDE}/nlohmann/json.hpp")
        target_include_directories(clover_ob11_json SYSTEM INTERFACE "${LOCAL_NLOHMANN_JSON_INCLUDE}")
    else ()
        include(FetchContent)
        FetchContent_Declare(nlohmann_json
            GIT_REPOSITORY https://github.com/nlohmann/json.git
            GIT_TAG v3.12.0
            GIT_SHALLOW TRUE
        )
        FetchContent_MakeAvailable(nlohmann_json)
        target_link_libraries(clover_ob11_json INTERFACE nlohmann_json::nlohmann_json)
    endif ()
endif ()

add_library(clover_ob11_compile_opts INTERFACE)
target_link_libraries(clover_ob11_compile_opts INTERFACE CloverNT::CompileOptions)
target_compile_definitions(clover_ob11_compile_opts INTERFACE
    CLOVER_OB11_VERSION="${PROJECT_VERSION}"
)

if (WIN32)
    target_compile_definitions(clover_ob11_compile_opts INTERFACE
        _CRT_SECURE_NO_WARNINGS
    )
endif ()

if (CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    target_compile_options(clover_ob11_compile_opts INTERFACE
        /W3 /wd4251 /wd4275 /wd4297
    )
else ()
    target_compile_options(clover_ob11_compile_opts INTERFACE -Wall -Wextra)
endif ()

if (APPLE)
    include(CheckCXXSourceCompiles)
    check_cxx_source_compiles("
        #include <thread>
        #include <stop_token>
        int main() { std::jthread t([](std::stop_token){}); return 0; }
    " CLOVER_OB11_HAS_NATIVE_JTHREAD)
    if (NOT CLOVER_OB11_HAS_NATIVE_JTHREAD)
        target_compile_options(clover_ob11_compile_opts INTERFACE -fexperimental-library)
        target_link_options(clover_ob11_compile_opts INTERFACE -fexperimental-library)
    endif ()
endif ()

set(CLOVER_OB11_CORE_SOURCES
    src/Config.cpp
    src/Crypto/Codec.cpp
    src/Protocol/CqCode.cpp
    src/Protocol/WireProto.cpp
    src/Protocol/MessageIdStore.cpp
    src/Protocol/MessageConverter.cpp
    src/Protocol/EventSerializer.cpp
    src/Protocol/QuickOperation.cpp
    src/Protocol/ActionRouter.cpp
    src/Protocol/Actions/MessageActions.cpp
    src/Protocol/Actions/UserAndFriendActions.cpp
    src/Protocol/Actions/GroupActions.cpp
    src/Protocol/Actions/RequestAndFileActions.cpp
    src/Protocol/Actions/SystemAndLlbotActions.cpp
    src/Transport/Socket.cpp
    src/Transport/HttpCodec.cpp
    src/Transport/WebSocketCodec.cpp
    src/Transport/FileUrlRegistry.cpp
    src/Transport/HttpServer.cpp
    src/Transport/ReverseWsClient.cpp
    src/Transport/HttpWebhookClient.cpp
    src/Transport/TransportHub.cpp
)

add_library(CloverOneBot11Core STATIC ${CLOVER_OB11_CORE_SOURCES})
set_target_properties(CloverOneBot11Core PROPERTIES
    C_VISIBILITY_PRESET hidden
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
)
target_include_directories(CloverOneBot11Core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(CloverOneBot11Core PUBLIC clover_ob11_compile_opts clover_ob11_json)
target_use_libcxx(CloverOneBot11Core)

if (_USE_PREBUILT_CLOVERCORE)
    target_include_directories(CloverOneBot11Core SYSTEM PUBLIC "${CLOVERCORE_SOURCE_DIR}/include")
    set(_ob11_loader_sdk_inc "${CLOVERLOADER_SDK_INCLUDE_DIR}")
    if ("${_ob11_loader_sdk_inc}" STREQUAL "" OR NOT EXISTS "${_ob11_loader_sdk_inc}/CloverNT/Runtime/Nt.h")
        foreach (_cand IN ITEMS
            "${CLOVERCORE_BUILD_DIR}/_deps/cloverloadersdk-src/include"
            "E:/CloverLoader-Release/include"
            "E:/CloverLoader/build/ci-stage/sdk/include")
            if (EXISTS "${_cand}/CloverNT/Runtime/Nt.h")
                set(_ob11_loader_sdk_inc "${_cand}")
                break()
            endif ()
        endforeach ()
    endif ()
    if (EXISTS "${_ob11_loader_sdk_inc}/CloverNT/Runtime/Nt.h")
        target_include_directories(CloverOneBot11Core SYSTEM PUBLIC "${_ob11_loader_sdk_inc}")
    else ()
        message(FATAL_ERROR "CloverLoader SDK headers (CloverNT/Runtime/Nt.h) not found; set CLOVERLOADER_SDK_INCLUDE_DIR")
    endif ()
    if (WIN32)
        target_link_libraries(CloverOneBot11Core PUBLIC "${CLOVERCORE_LIBRARY}")
    endif ()
else ()
    if (WIN32)
        target_link_libraries(CloverOneBot11Core PUBLIC CloverNT::Core)
    else ()
        target_include_directories(CloverOneBot11Core SYSTEM PUBLIC
            $<TARGET_PROPERTY:CloverNT::Core,INTERFACE_INCLUDE_DIRECTORIES>
        )
    endif ()
    target_include_directories(CloverOneBot11Core SYSTEM PUBLIC
        $<TARGET_PROPERTY:CloverNT::Runtime,INTERFACE_INCLUDE_DIRECTORIES>
    )
endif ()

if (WIN32)
    target_link_libraries(CloverOneBot11Core PUBLIC ws2_32)
else ()
    find_package(Threads REQUIRED)
    target_link_libraries(CloverOneBot11Core PUBLIC Threads::Threads)
endif ()

add_library(${PROJECT_NAME} SHARED src/Main.cpp)
set_target_properties(${PROJECT_NAME} PROPERTIES
    PREFIX ""
    C_VISIBILITY_PRESET hidden
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    BUILD_WITH_INSTALL_RPATH ON
)
target_link_libraries(${PROJECT_NAME} PRIVATE CloverOneBot11Core)
target_use_libcxx(${PROJECT_NAME})
if (APPLE)
    set_target_properties(${PROJECT_NAME} PROPERTIES
        BUILD_RPATH "@loader_path"
        INSTALL_RPATH "@loader_path"
    )
    target_link_options(${PROJECT_NAME} PRIVATE
        "LINKER:-undefined,dynamic_lookup"
        $<$<NOT:$<CONFIG:Debug>>:LINKER:-dead_strip>
    )
elseif (NOT WIN32)
    target_link_options(${PROJECT_NAME} PRIVATE "LINKER:--exclude-libs,ALL")
endif ()

if (WIN32)
    set(PLUGIN_PLATFORM "windows")
elseif (APPLE)
    set(PLUGIN_PLATFORM "macos")
else ()
    set(PLUGIN_PLATFORM "linux")
endif ()
set(PLUGIN_ENTRY "${PROJECT_NAME}${CMAKE_SHARED_LIBRARY_SUFFIX}")
set(PLUGIN_DIST "${CMAKE_CURRENT_BINARY_DIR}/dist/${PROJECT_NAME}")

configure_file("${CLOVER_MANIFEST_IN}" "${PLUGIN_DIST}/clover.json" @ONLY)

if (APPLE)
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND /usr/bin/codesign --force --sign - --timestamp=none "$<TARGET_FILE:${PROJECT_NAME}>"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${PLUGIN_DIST}"
        COMMAND ${CMAKE_COMMAND} -E rm -f "${PLUGIN_DIST}/${PLUGIN_ENTRY}"
        COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:${PROJECT_NAME}>" "${PLUGIN_DIST}/${PLUGIN_ENTRY}"
        COMMAND /usr/bin/codesign --force --sign - --timestamp=none "${PLUGIN_DIST}/${PLUGIN_ENTRY}"
        VERBATIM
    )
else ()
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${PLUGIN_DIST}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:${PROJECT_NAME}>" "${PLUGIN_DIST}/"
        VERBATIM
    )
endif ()

if (CLOVER_OB11_BUILD_TESTS)
    enable_testing()
    set(LOCAL_GTEST_SOURCE_DIR "E:/CloverLoader-Headless/build/_deps/googletest-src")
    if (NOT EXISTS "${LOCAL_GTEST_SOURCE_DIR}/CMakeLists.txt")
        set(LOCAL_GTEST_SOURCE_DIR "E:/CloverCore/build/libcxx-headless/_deps/googletest-src")
    endif ()
    if (EXISTS "${LOCAL_GTEST_SOURCE_DIR}/CMakeLists.txt")
        set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
        set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
        add_subdirectory("${LOCAL_GTEST_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/_deps/googletest-build" EXCLUDE_FROM_ALL)
    else ()
        include(FetchContent)
        set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
        set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
        FetchContent_Declare(googletest
            GIT_REPOSITORY https://github.com/google/googletest.git
            GIT_TAG v1.15.2
            GIT_SHALLOW TRUE
            EXCLUDE_FROM_ALL
        )
        FetchContent_MakeAvailable(googletest)
    endif ()
    foreach (_gt_tgt IN ITEMS gtest gtest_main gmock gmock_main)
        if (TARGET ${_gt_tgt})
            target_use_libcxx(${_gt_tgt})
            if (CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
                target_compile_options(${_gt_tgt} PRIVATE /WX-)
            endif ()
        endif ()
    endforeach ()

    add_executable(CloverOneBot11Tests tests/OneBot11Tests.cpp)
    target_link_libraries(CloverOneBot11Tests PRIVATE CloverOneBot11Core GTest::gtest_main)
    target_use_libcxx(CloverOneBot11Tests)
    if (NOT WIN32)
        set_target_properties(CloverOneBot11Tests PROPERTIES ENABLE_EXPORTS ON)
        if (_USE_PREBUILT_CLOVERCORE)
            target_link_libraries(CloverOneBot11Tests PRIVATE "${CLOVERCORE_LIBRARY}")
        else ()
            target_link_libraries(CloverOneBot11Tests PRIVATE CloverNT::Core)
        endif ()
    endif ()

    if (APPLE)
        set_target_properties(CloverOneBot11Tests PROPERTIES
            BUILD_RPATH "@executable_path"
            INSTALL_RPATH "@executable_path"
        )
        if (_USE_PREBUILT_CLOVERCORE)
            add_custom_command(TARGET CloverOneBot11Tests POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E rm -f "$<TARGET_FILE_DIR:CloverOneBot11Tests>/CloverCore.dylib"
                COMMAND ${CMAKE_COMMAND} -E copy "${CLOVERCORE_LIBRARY}" "$<TARGET_FILE_DIR:CloverOneBot11Tests>/CloverCore.dylib"
                COMMAND /usr/bin/codesign --force --sign - --timestamp=none "$<TARGET_FILE_DIR:CloverOneBot11Tests>/CloverCore.dylib"
                VERBATIM
            )
        elseif (TARGET CloverCore)
            add_custom_command(TARGET CloverOneBot11Tests POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E rm -f "$<TARGET_FILE_DIR:CloverOneBot11Tests>/CloverCore.dylib"
                COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:CloverCore>" "$<TARGET_FILE_DIR:CloverOneBot11Tests>/CloverCore.dylib"
                COMMAND /usr/bin/codesign --force --sign - --timestamp=none "$<TARGET_FILE_DIR:CloverOneBot11Tests>/CloverCore.dylib"
                VERBATIM
            )
        endif ()
    elseif (WIN32)
        if (_USE_PREBUILT_CLOVERCORE)
            set(_ob11_core_dll "")
            foreach (_cand IN ITEMS
                "${CLOVERCORE_BUILD_DIR}/src/CloverCore.dll"
                "${CLOVERCORE_BUILD_DIR}/dist/CloverCore/CloverCore.dll"
                "${CLOVERCORE_BUILD_DIR}/CloverCore.dll")
                if (EXISTS "${_cand}")
                    set(_ob11_core_dll "${_cand}")
                    break()
                endif ()
            endforeach ()
            if (EXISTS "${_ob11_core_dll}")
                add_custom_command(TARGET CloverOneBot11Tests POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different
                        "${_ob11_core_dll}"
                        "$<TARGET_FILE_DIR:CloverOneBot11Tests>/"
                    VERBATIM
                )
            endif ()
        elseif (TARGET CloverCore)
            add_custom_command(TARGET CloverOneBot11Tests POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "$<TARGET_FILE:CloverCore>"
                    "$<TARGET_FILE_DIR:CloverOneBot11Tests>/"
                VERBATIM
            )
        endif ()

        if (CLOVER_RUNTIME_MODE STREQUAL "headless")
            set(_ob11_default_loader_dir "E:/CloverLoader/build/Release-Headless")
            if (NOT EXISTS "${_ob11_default_loader_dir}/CloverLoader.dll")
                set(_ob11_default_loader_dir "E:/CloverLoader/build/ci-win-headless")
            endif ()
            set(CLOVERLOADER_RUNTIME_DIR "${_ob11_default_loader_dir}" CACHE PATH "Path to built CloverLoader runtime directory")
            set(LOCAL_LOADER_DLL "${CLOVERLOADER_RUNTIME_DIR}/CloverLoader.dll")
            if (_USE_PREBUILT_CLOVERCORE AND EXISTS "${CLOVERCORE_BUILD_DIR}/libnode.dll")
                set(LOCAL_LIBNODE_DLL "${CLOVERCORE_BUILD_DIR}/libnode.dll")
            else ()
                set(LOCAL_LIBNODE_DLL "${CLOVERLOADER_RUNTIME_DIR}/libnode.dll")
            endif ()
        else ()
            set(_ob11_default_loader_dir "E:/CloverLoader/build/Release")
            if (NOT EXISTS "${_ob11_default_loader_dir}/CloverLoader.dll")
                set(_ob11_default_loader_dir "E:/CloverLoader/build/ci-win-desktop")
            endif ()
            set(CLOVERLOADER_RUNTIME_DIR "${_ob11_default_loader_dir}" CACHE PATH "Path to built CloverLoader runtime directory")
            set(LOCAL_LOADER_DLL "${CLOVERLOADER_RUNTIME_DIR}/CloverLoader.dll")
            set(LOCAL_LIBNODE_DLL "")
        endif ()
        if (EXISTS "${LOCAL_LOADER_DLL}")
            add_custom_command(TARGET CloverOneBot11Tests POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${LOCAL_LOADER_DLL}"
                    "$<TARGET_FILE_DIR:CloverOneBot11Tests>/"
                VERBATIM
            )
        endif ()
        if (EXISTS "${LOCAL_LIBNODE_DLL}")
            add_custom_command(TARGET CloverOneBot11Tests POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${LOCAL_LIBNODE_DLL}"
                    "$<TARGET_FILE_DIR:CloverOneBot11Tests>/"
                VERBATIM
            )
        endif ()
    endif ()

    add_test(NAME CloverOneBot11Tests COMMAND CloverOneBot11Tests)
endif ()
