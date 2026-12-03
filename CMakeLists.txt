cmake_minimum_required(VERSION 3.24)
project(FFXVNative VERSION 1.1.1 LANGUAGES C CXX)

if(NOT WIN32)
    message(FATAL_ERROR "FFXVNative is a Windows x64 in-process plugin.")
endif()
if(CMAKE_SIZEOF_VOID_P EQUAL 4)
    message(FATAL_ERROR "FFXVNative requires a 64-bit toolchain.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
include(FetchContent)

FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.91.9b
    GIT_SHALLOW TRUE)
FetchContent_Declare(minhook
    GIT_REPOSITORY https://github.com/TsudaKageyu/minhook.git
    GIT_TAG v1.3.4
    GIT_SHALLOW TRUE)
FetchContent_Declare(lua
    URL https://www.lua.org/ftp/lua-5.4.9.tar.gz
    URL_HASH SHA256=2335b6c582a52654f94612bf10d2f4672805d05329aa6568b1d8cd9e5c6fb8e6
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(imgui minhook lua)

file(GLOB LUA_SOURCES CONFIGURE_DEPENDS "${lua_SOURCE_DIR}/src/*.c")
list(FILTER LUA_SOURCES EXCLUDE REGEX "/(lua|luac|onelua)\\.c$")
add_library(ffxv_lua STATIC ${LUA_SOURCES})
target_include_directories(ffxv_lua PUBLIC "${lua_SOURCE_DIR}/src")
set_target_properties(ffxv_lua PROPERTIES POSITION_INDEPENDENT_CODE ON)

set(FFXV_NATIVE_SOURCES
    src/loader/dllmain.cpp
    src/loader/dinput8_proxy.cpp
    src/loader/dinput8.def
    src/core/App.cpp
    src/config/Config.cpp
    src/hotkeys/HotkeyManager.cpp
    src/lua/LuaEngine.cpp
    src/plugins/PluginManager.cpp
    src/render/D3D11Hook.cpp
    src/runtime/CoordinateResolver.cpp
    src/runtime/GameTime.cpp
    src/runtime/FFXVRuntime.cpp
    src/runtime/WeatherApi.cpp
    src/runtime/Wth2Resource.cpp
    src/presets/PresetStore.cpp
    src/ui/LocalizedNames.cpp
    src/ui/Overlay.cpp
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp)

add_library(FFXVNative SHARED ${FFXV_NATIVE_SOURCES})
target_include_directories(FFXVNative PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/data
    ${imgui_SOURCE_DIR}
    ${imgui_SOURCE_DIR}/backends
    ${minhook_SOURCE_DIR}/include
    ${lua_SOURCE_DIR}/src)

if(TARGET minhook)
    set(FFXV_MINHOOK_TARGET minhook)
elseif(TARGET libMinHook)
    set(FFXV_MINHOOK_TARGET libMinHook)
else()
    message(FATAL_ERROR "MinHook target was not created by its upstream CMake project.")
endif()

target_link_libraries(FFXVNative PRIVATE ffxv_lua ${FFXV_MINHOOK_TARGET} d3d11 dxgi user32 shell32 ole32)
target_compile_definitions(FFXVNative PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
if(MSVC)
    target_compile_options(FFXVNative PRIVATE /utf-8 /permissive- /W4 /EHsc)
endif()
set_target_properties(FFXVNative PROPERTIES
    OUTPUT_NAME "dinput8"
    PREFIX ""
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/dist"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_BINARY_DIR}/dist"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/dist"
    RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${CMAKE_BINARY_DIR}/dist")

# DirectInput proxy name used by FFXV for zero-click in-process auto-loading.
# The product/UI name remains FFXV Native Environment Editor; dinput8.dll is only
# the Windows/FFXV bootstrap filename.
add_custom_command(TARGET FFXVNative POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:FFXVNative>/FFXVNative"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/FFXVNative" "$<TARGET_FILE_DIR:FFXVNative>/FFXVNative"
    COMMENT "Preparing dinput8.dll and FFXVNative folder")
