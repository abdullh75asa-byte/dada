cmake_minimum_required(VERSION 3.21)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
project(AryaExternal C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0601)

# ---------- source resolution (no globbing: deterministic) ----------
function(pick_source out name)
  foreach(cand
      "${CMAKE_SOURCE_DIR}/${name}"
      "${CMAKE_SOURCE_DIR}/src/${name}"
      "${CMAKE_SOURCE_DIR}/injector/${name}")
    if(EXISTS "${cand}")
      get_filename_component(dir "${cand}" DIRECTORY)
      set(${out} "${cand}" PARENT_SCOPE)
      set(${out}_DIR "${dir}" PARENT_SCOPE)
      message(STATUS "found ${name} -> ${cand}")
      return()
    endif()
  endforeach()
  message(FATAL_ERROR "MISSING SOURCE FILE: ${name}")
endfunction()

pick_source(DLLMAIN  "dllmain.cpp")
pick_source(OVERLAY  "overlay.cpp")
pick_source(LUAF     "lua.cpp")
pick_source(MENUF    "menu.cpp")
pick_source(AUTHF    "auth.cpp")
pick_source(CONFIGF  "config.cpp")
pick_source(INJ      "main.cpp")

if(NOT EXISTS "${CMAKE_SOURCE_DIR}/third_party/imgui/imgui.cpp")
  message(FATAL_ERROR "third_party/imgui missing - run build.bat (step 3 downloads it)")
endif()
if(NOT EXISTS "${CMAKE_SOURCE_DIR}/third_party/minhook/src/hook.c")
  message(FATAL_ERROR "third_party/minhook missing - run build.bat")
endif()

# ---------- deps ----------
set(IMGUI ${CMAKE_SOURCE_DIR}/third_party/imgui)
add_library(imgui STATIC
    ${IMGUI}/imgui.cpp ${IMGUI}/imgui_draw.cpp
    ${IMGUI}/imgui_tables.cpp ${IMGUI}/imgui_widgets.cpp
    ${IMGUI}/backends/imgui_impl_dx11.cpp
    ${IMGUI}/backends/imgui_impl_win32.cpp)
target_include_directories(imgui PUBLIC ${IMGUI} ${IMGUI}/backends)

set(MH ${CMAKE_SOURCE_DIR}/third_party/minhook)
add_library(minhook STATIC
    ${MH}/src/buffer.c ${MH}/src/hook.c
    ${MH}/src/trampoline.c ${MH}/src/hde/hde64.c)
target_include_directories(minhook PUBLIC ${MH}/include ${MH}/src)

add_library(json INTERFACE)
target_include_directories(json INTERFACE ${CMAKE_SOURCE_DIR}/third_party/json)

# ---------- targets ----------
add_library(AryaOverlay SHARED ${DLLMAIN} ${OVERLAY} ${LUAF} ${MENUF} ${AUTHF} ${CONFIGF})
target_include_directories(AryaOverlay PRIVATE
    ${CMAKE_SOURCE_DIR} ${DLLMAIN_DIR} ${OVERLAY_DIR} ${LUAF_DIR} ${MENUF_DIR} ${AUTHF_DIR} ${CONFIGF_DIR})
target_link_libraries(AryaOverlay PRIVATE imgui minhook json d3d11 dxgi winhttp shlwapi psapi)
set_target_properties(AryaOverlay PROPERTIES OUTPUT_NAME "AryaOverlay" PREFIX "")

add_executable(AryaInjector ${INJ})
target_link_libraries(AryaInjector PRIVATE psapi)