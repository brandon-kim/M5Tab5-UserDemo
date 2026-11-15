cmake_minimum_required (VERSION 3.10)
project(DesktopBuild)

cmake_policy(SET CMP0077 NEW)
set(CMAKE_CXX_STANDARD 17)

add_definitions(-DPLATFORM_BUILD_DESKTOP)

# This file is included by the repository root CMakeLists.txt. Resolve paths
# from this list file, rather than from CMAKE_CURRENT_SOURCE_DIR, so desktop
# builds work both from the primary checkout and a linked Git worktree.
set(TAB5_PROJECT_ROOT "${CMAKE_CURRENT_LIST_DIR}/../..")
set(TAB5_DEPENDENCIES_DIR "${TAB5_PROJECT_ROOT}/dependencies")

# Mooncake
set(MOONCAKE_BUILD_EXAMPLE OFF)
add_subdirectory("${TAB5_DEPENDENCIES_DIR}/mooncake" ${CMAKE_BINARY_DIR}/mooncake)

# Mooncake log
set(MOONCAKE_LOG_BUILD_EXAMPLE OFF)
add_subdirectory("${TAB5_DEPENDENCIES_DIR}/mooncake_log" ${CMAKE_BINARY_DIR}/mooncake_log)

# Smooth UI toolkit
set(SMOOTH_UI_TOOLKIT_BUILD_EXAMPLE OFF)
add_subdirectory("${TAB5_DEPENDENCIES_DIR}/smooth_ui_toolkit" ${CMAKE_BINARY_DIR}/smooth_ui_toolkit)

# LVGL
set(LV_CONF_INCLUDE_SIMPLE OFF)
set(LV_CONF_PATH "${TAB5_PROJECT_ROOT}/lv_conf.h")
# ---------------------------------------------------------------------------
#  Add LVGL (keep the build minimal: skip bundled demos/examples/ThorVG)
# ---------------------------------------------------------------------------
set(CONFIG_LV_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_BUILD_DEMOS OFF CACHE BOOL "" FORCE)
# set(CONFIG_LV_USE_THORVG_INTERNAL OFF CACHE BOOL "" FORCE)

add_subdirectory("${TAB5_DEPENDENCIES_DIR}/lvgl" ${CMAKE_BINARY_DIR}/lvgl)

# SDL
find_package(SDL2 REQUIRED)
include_directories(PUBLIC ${SDL2_INCLUDE_DIRS})
target_include_directories(lvgl PUBLIC ${SDL2_INCLUDE_DIRS})
#message(STATUS "SDL2_LIBRARIES: ${SDL2_LIBRARIES}")
list(REMOVE_ITEM SDL2_LIBRARIES SDL2::SDL2main)

# CURL for HA HTTP client
find_package(CURL REQUIRED)
include_directories(${CURL_INCLUDE_DIRS})

# libjpeg-turbo for desktop wallpaper decode (mirrors P4 HW JPEG decoder).
# Homebrew keeps it keg-only, so point at its prefix explicitly if present.
find_package(JPEG REQUIRED)
include_directories(${JPEG_INCLUDE_DIRS})

# nlohmann json (header only) — include parent so #include <nlohmann/json.hpp> resolves
#include_directories("${TAB5_DEPENDENCIES_DIR}")
# 1. nlohmann_json 인터페이스 타겟 정의
add_library(nlohmann_json INTERFACE)
# 2. fetch_repos.py가 생성한 폴더 안의 실제 헤더 경로 지정 (상대 경로 주의)
target_include_directories(nlohmann_json INTERFACE 
    "${TAB5_DEPENDENCIES_DIR}/.nlohmann_json/single_include"
)

# App layer
file(GLOB_RECURSE APP_LAYER_SRCS
    "${TAB5_PROJECT_ROOT}/app/*.c"
    "${TAB5_PROJECT_ROOT}/app/*.cc"
    "${TAB5_PROJECT_ROOT}/app/*.cpp"
)
set(APP_LAYER_INCS
    "${TAB5_PROJECT_ROOT}/app/"
    "${CMAKE_CURRENT_LIST_DIR}/compat/"
)

# (exclude any build/ subtree to avoid picking up CMake's own
# CompilerId test sources, which collide on link)
file(GLOB_RECURSE APP_DESKTOP_BUILD_SRCS
    "${CMAKE_CURRENT_LIST_DIR}/*.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/*.cc"
    "${CMAKE_CURRENT_LIST_DIR}/*.c"
)

list(FILTER APP_DESKTOP_BUILD_SRCS EXCLUDE REGEX "build.*/.*")

add_executable(app_desktop_build ${APP_DESKTOP_BUILD_SRCS} ${APP_LAYER_SRCS})

target_include_directories(app_desktop_build PUBLIC
    ${APP_LAYER_INCS}
    "${TAB5_DEPENDENCIES_DIR}/nlohmann_json/single_include"
)

target_link_libraries(app_desktop_build PUBLIC 
    mooncake 
    mooncake_log
    lvgl 
    ${SDL2_LIBRARIES}
    ${CURL_LIBRARIES}
    ${JPEG_LIBRARIES}
    smooth_ui_toolkit
    pthread
    nlohmann_json
)

if(WIN32)
    # The SDL2 VC development package stores headers directly in include/,
    # while LVGL's SDL driver includes them as <SDL2/SDL.h>. The Windows
    # build helper creates this compatibility directory in the build tree.
    target_include_directories(app_desktop_build PRIVATE
        ${CMAKE_BINARY_DIR}/sdl2-headers
    )
endif()

if(UNIX)
    target_link_libraries(app_desktop_build PUBLIC pthread)
endif()

# 设置构建路径
set(CMAKE_BINARY_DIR ${CMAKE_SOURCE_DIR}/build/desktop)

# 确保构建路径存在
file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR})

# 设置生成的可执行文件输出路径
set(EXECUTABLE_OUTPUT_PATH ${CMAKE_BINARY_DIR})

# # 设置生成的库文件输出路径
# set(LIBRARY_OUTPUT_PATH ${CMAKE_BINARY_DIR})
