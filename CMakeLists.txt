cmake_minimum_required(VERSION 3.20)

# 在 project() 之前探测 vcpkg 工具链，保持 `cmake -S . -B build` 的既有用法不变。
if(NOT DEFINED CMAKE_TOOLCHAIN_FILE AND NOT DEFINED ENV{CMAKE_TOOLCHAIN_FILE})
  if(DEFINED ENV{VCPKG_ROOT} AND
     EXISTS "$ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake")
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake"
        CACHE FILEPATH "vcpkg 工具链文件")
  elseif(EXISTS "$ENV{HOME}/.local/share/vcpkg/scripts/buildsystems/vcpkg.cmake")
    set(CMAKE_TOOLCHAIN_FILE "$ENV{HOME}/.local/share/vcpkg/scripts/buildsystems/vcpkg.cmake"
        CACHE FILEPATH "vcpkg 工具链文件")
  endif()
endif()

project(VideoBox
  VERSION 0.1.0
  DESCRIPTION "视频封面与元数据提取、moov 前置（faststart）工具"
  LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Debug CACHE STRING "构建类型" FORCE)
endif()

option(VIDEOBOX_BUILD_TESTS "构建单元测试" ON)
option(VIDEOBOX_BUILD_NODE_ADDON "构建 Node.js N-API 原生扩展" ON)
option(VIDEOBOX_WARNINGS_AS_ERRORS "将编译警告视为错误" OFF)

# 版本头文件由 CMake 生成，避免版本号重复维护
configure_file(
  ${CMAKE_CURRENT_SOURCE_DIR}/cmake/version.h.in
  ${CMAKE_CURRENT_BINARY_DIR}/generated/videobox/version.h
  @ONLY)

# ---------------- 第三方依赖 ----------------
# stb 端口不导出 stb::stb 目标，只提供 FindStb 模块，头文件平铺在 include/ 下。
find_package(Stb REQUIRED)

# ---------------- 核心静态库 ----------------
add_library(videobox_core STATIC
  src/core/cover.cpp
  src/core/faststart.cpp
  src/core/image_encode.cpp
  src/core/parser.cpp
  src/core/probe.cpp)

target_include_directories(videobox_core
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_include_directories(videobox_core SYSTEM PRIVATE ${Stb_INCLUDE_DIR})

# ---------------- 命令行工具 ----------------
add_executable(videobox src/cli/main.cpp)
target_link_libraries(videobox PRIVATE videobox_core)

# ---------------- 编译警告 ----------------
if(MSVC)
  set(VIDEOBOX_WARNING_FLAGS /W4)
  if(VIDEOBOX_WARNINGS_AS_ERRORS)
    list(APPEND VIDEOBOX_WARNING_FLAGS /WX)
  endif()
else()
  set(VIDEOBOX_WARNING_FLAGS -Wall -Wextra -Wpedantic -Wshadow)
  if(VIDEOBOX_WARNINGS_AS_ERRORS)
    list(APPEND VIDEOBOX_WARNING_FLAGS -Werror)
  endif()
endif()
target_compile_options(videobox_core PRIVATE ${VIDEOBOX_WARNING_FLAGS})
target_compile_options(videobox PRIVATE ${VIDEOBOX_WARNING_FLAGS})

# ---------------- Node.js N-API 原生扩展 ----------------
if(VIDEOBOX_BUILD_NODE_ADDON)
  find_program(NODE_EXECUTABLE NAMES node nodejs)
  if(NOT NODE_EXECUTABLE)
    message(FATAL_ERROR "node executable not found; pass -DVIDEOBOX_BUILD_NODE_ADDON=OFF to skip")
  endif()
  if(NOT DEFINED VIDEOBOX_NODE_INCLUDE_DIR OR VIDEOBOX_NODE_INCLUDE_DIR STREQUAL "")
    execute_process(
      COMMAND ${NODE_EXECUTABLE} -p
              "require('path').resolve(process.execPath, '..', '..', 'include', 'node')"
      OUTPUT_VARIABLE VIDEOBOX_NODE_INCLUDE_DIR
      OUTPUT_STRIP_TRAILING_WHITESPACE)
  endif()
  if(NOT EXISTS "${VIDEOBOX_NODE_INCLUDE_DIR}/node_api.h")
    message(FATAL_ERROR
      "node_api.h not found in '${VIDEOBOX_NODE_INCLUDE_DIR}'; set -DVIDEOBOX_NODE_INCLUDE_DIR=<dir>")
  endif()

  add_library(videobox_node MODULE
    src/node/addon.cpp
    src/core/cover.cpp
    src/core/faststart.cpp
    src/core/parser.cpp
    src/core/probe.cpp)
  target_include_directories(videobox_node PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${VIDEOBOX_NODE_INCLUDE_DIR})
  target_compile_options(videobox_node PRIVATE ${VIDEOBOX_WARNING_FLAGS})
  set_target_properties(videobox_node PROPERTIES
    OUTPUT_NAME "videobox"
    PREFIX ""
    SUFFIX ".node"
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/dist
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/dist)
  if(APPLE)
    target_link_options(videobox_node PRIVATE -Wl,-undefined,dynamic_lookup)
  endif()
endif()

# ---------------- 安装规则 ----------------
include(GNUInstallDirs)
install(TARGETS videobox RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(TARGETS videobox_core ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/generated/videobox/version.h
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/videobox)

# ---------------- 测试 ----------------
include(CTest)
if(VIDEOBOX_BUILD_TESTS AND BUILD_TESTING)
  add_subdirectory(tests)
endif()
