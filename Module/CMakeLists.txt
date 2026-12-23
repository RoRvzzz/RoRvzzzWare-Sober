cmake_minimum_required(VERSION 3.16)
project(sober_module LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

set(SOBER_SRC ${CMAKE_CURRENT_SOURCE_DIR}/src)
set(LUAU_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/luau)

file(GLOB LUAU_COMPILER_SRC
  ${LUAU_DIR}/Ast/src/*.cpp
  ${LUAU_DIR}/Bytecode/src/*.cpp
  ${LUAU_DIR}/Common/src/*.cpp
  ${LUAU_DIR}/Compiler/src/*.cpp
)
add_library(luau_compiler STATIC ${LUAU_COMPILER_SRC})
target_include_directories(luau_compiler SYSTEM PUBLIC
  ${LUAU_DIR}/Common/include ${LUAU_DIR}/Ast/src ${LUAU_DIR}/Bytecode/include ${LUAU_DIR}/Compiler/include
)
target_compile_options(luau_compiler PRIVATE -fvisibility=hidden -w)

set(PORT_SRC ${CMAKE_CURRENT_SOURCE_DIR}/port/src)
set(IMGUI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/proton/imgui)
set(VK_HEADERS ${CMAKE_CURRENT_SOURCE_DIR}/third_party/vulkan-headers/include)
find_package(PkgConfig REQUIRED)
pkg_check_modules(DBUS REQUIRED IMPORTED_TARGET dbus-1)
pkg_check_modules(WAYLAND_CLIENT REQUIRED IMPORTED_TARGET wayland-client)

add_library(orion_vklayer SHARED ${CMAKE_CURRENT_SOURCE_DIR}/vklayer/orion_vklayer.cpp)
target_compile_definitions(orion_vklayer PRIVATE ORION_VKLAYER_STANDALONE)
target_include_directories(orion_vklayer PRIVATE ${PORT_SRC} ${VK_HEADERS})
target_compile_options(orion_vklayer PRIVATE -fvisibility=hidden -Wall -Wextra)
target_link_libraries(orion_vklayer PRIVATE ${CMAKE_DL_LIBS})
set_target_properties(orion_vklayer PROPERTIES LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/vklayer)
set(ORION_VKLAYER_SO ${CMAKE_BINARY_DIR}/vklayer/liborion_vklayer.so)

add_library(orion_platform STATIC
  ${PORT_SRC}/port/hook.cpp
  ${PORT_SRC}/port/dl_watch.cpp
  ${PORT_SRC}/port/keymap.cpp
  ${PORT_SRC}/port/wl_input.cpp
  ${PORT_SRC}/port/wl_clipboard.cpp
  ${PORT_SRC}/port/proto/ext-data-control-v1.c
  ${PORT_SRC}/port/vk_overlay.cpp
  ${PORT_SRC}/port/notify.cpp
  ${PORT_SRC}/port/paths.cpp
  ${PORT_SRC}/port/overlay_boot.cpp
  ${IMGUI_DIR}/imgui.cpp
  ${IMGUI_DIR}/imgui_draw.cpp
  ${IMGUI_DIR}/imgui_tables.cpp
  ${IMGUI_DIR}/imgui_widgets.cpp
)
target_include_directories(orion_platform PUBLIC ${PORT_SRC} ${IMGUI_DIR} ${VK_HEADERS})
target_compile_options(orion_platform PRIVATE -fvisibility=hidden)
target_link_libraries(orion_platform PUBLIC PkgConfig::DBUS PkgConfig::WAYLAND_CLIENT ${CMAKE_DL_LIBS})

set(PROTON_TP ${CMAKE_CURRENT_SOURCE_DIR}/third_party/proton)
file(GLOB_RECURSE ORION_PORT_SRC CONFIGURE_DEPENDS ${PORT_SRC}/*.cpp)
foreach(f hook dl_watch keymap wl_input wl_clipboard vk_overlay notify paths overlay_boot)
  list(REMOVE_ITEM ORION_PORT_SRC ${PORT_SRC}/port/${f}.cpp)
endforeach()
file(GLOB CPR_SRC ${PROTON_TP}/cpr/src/*.cpp)
file(GLOB LUAU_VM_SRC ${LUAU_DIR}/VM/src/*.cpp)
find_package(CURL REQUIRED)
pkg_check_modules(ZSTD REQUIRED IMPORTED_TARGET libzstd)

add_library(luau_vm STATIC ${LUAU_VM_SRC})
target_include_directories(luau_vm SYSTEM PUBLIC ${LUAU_DIR}/VM/include ${LUAU_DIR}/VM/src ${LUAU_DIR}/Common/include ${LUAU_DIR})
target_compile_options(luau_vm PRIVATE -fvisibility=hidden -w)
target_compile_definitions(luau_vm PRIVATE LUAU_VM_INTERNAL_OPCODES=1)

set(ORION_RVAS_REAL ${PORT_SRC}/core/roblox/offsets/android_rvas.hpp)
set(ORION_RVAS_STAGED ${CMAKE_CURRENT_SOURCE_DIR}/../RoRvzzzWare/android_rvas.hpp)
set(ORION_RVAS_FWD_DIR ${CMAKE_BINARY_DIR}/rvas_fwd)
if(NOT EXISTS ${ORION_RVAS_REAL})
  if(NOT EXISTS ${ORION_RVAS_STAGED})
    message(FATAL_ERROR "android_rvas.hpp not found (looked in ${ORION_RVAS_REAL} and ${ORION_RVAS_STAGED})")
  endif()
  file(WRITE ${ORION_RVAS_FWD_DIR}/core/roblox/offsets/android_rvas.hpp
       "#pragma once\n#include \"${ORION_RVAS_STAGED}\"\n")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${ORION_RVAS_STAGED})
endif()

file(READ ${PROTON_TP}/imgui/addons/TextEditor.cpp ORION_TE)
string(REPLACE "#include <excpt.h>" "#include \"port/seh.hpp\"" ORION_TE "${ORION_TE}")
string(REPLACE "__try" "SOBER_TRY" ORION_TE "${ORION_TE}")
string(REPLACE "__except (EXCEPTION_EXECUTE_HANDLER)" "SOBER_EXCEPT" ORION_TE "${ORION_TE}")
string(REPLACE "#include \"TextEditor.h\"" "#include \"${PROTON_TP}/imgui/addons/TextEditor.h\"" ORION_TE "${ORION_TE}")
string(REPLACE "#include \"../imgui.h\"" "#include \"${PROTON_TP}/imgui/imgui.h\"" ORION_TE "${ORION_TE}")
file(WRITE ${CMAKE_BINARY_DIR}/gen/TextEditor_linux.cpp "${ORION_TE}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${PROTON_TP}/imgui/addons/TextEditor.cpp)

add_library(orion_port STATIC ${ORION_PORT_SRC} ${CPR_SRC} ${CMAKE_BINARY_DIR}/gen/TextEditor_linux.cpp)
target_include_directories(orion_port BEFORE PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/port/compat)
target_include_directories(orion_port PRIVATE
  ${PORT_SRC} ${ORION_RVAS_FWD_DIR} ${SOBER_SRC} ${CMAKE_CURRENT_SOURCE_DIR}/third_party ${LUAU_DIR}
  ${PROTON_TP}/cpr/include ${PROTON_TP}/zstd/include ${PROTON_TP}/nlohmann ${PROTON_TP}
)
target_compile_definitions(orion_port PRIVATE ORION_VERSION="v1.0.0 [Sober]" CURL_STATICLIB_NOT_USED)
target_compile_options(orion_port PRIVATE -fvisibility=hidden -w)
target_link_libraries(orion_port PUBLIC orion_platform luau_vm luau_compiler CURL::libcurl PkgConfig::ZSTD)

add_library(sober_module SHARED
  ${SOBER_SRC}/platform/linux_entry.cpp
  ${SOBER_SRC}/platform/overlay_probe.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/vklayer/orion_vklayer.cpp
  ${SOBER_SRC}/platform/rbx_module.cpp
  ${SOBER_SRC}/platform/mem_patch.cpp
  ${SOBER_SRC}/platform/reexec_guard.cpp
  ${SOBER_SRC}/platform/shutdown_trace.cpp
  ${SOBER_SRC}/vm/luau_bridge.cpp
)

target_include_directories(sober_module PRIVATE ${SOBER_SRC})

target_compile_options(sober_module PRIVATE
  -m64 -fno-plt -fvisibility=hidden -Wall -Wextra
)

find_package(Threads REQUIRED)
target_link_libraries(sober_module PRIVATE -Wl,--whole-archive orion_port -Wl,--no-whole-archive luau_compiler orion_platform ${CMAKE_DL_LIBS} Threads::Threads)
target_link_options(sober_module PRIVATE -Wl,--export-dynamic-symbol=orion_vk_hooks)

set(TOVEK_FETCH ${CMAKE_CURRENT_SOURCE_DIR}/fetch-tovek.sh)
execute_process(COMMAND bash ${TOVEK_FETCH} ${CMAKE_BINARY_DIR} RESULT_VARIABLE TOVEK_FETCH_RESULT)
if(NOT TOVEK_FETCH_RESULT EQUAL 0)
  message(FATAL_ERROR "Could not fetch the Tovek decompiler")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${TOVEK_FETCH})

set_target_properties(sober_module PROPERTIES
  OUTPUT_NAME roblox_module
  PREFIX "lib"
)
