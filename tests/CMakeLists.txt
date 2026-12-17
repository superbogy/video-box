# 统一创建并注册测试目标：链接核心库、注入仓库根目录宏，并补齐内部头文件与 stb 头文件路径。
# 用法：videobox_add_test(<目标名> <源文件>)
function(videobox_add_test target_name source_file)
  add_executable(${target_name} ${source_file})
  target_link_libraries(${target_name} PRIVATE videobox_core)
  target_compile_definitions(${target_name} PRIVATE VIDEOBOX_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
  target_include_directories(${target_name} PRIVATE ${CMAKE_SOURCE_DIR}/src/core)
  target_include_directories(${target_name} SYSTEM PRIVATE ${Stb_INCLUDE_DIR})
  add_test(NAME ${target_name} COMMAND ${target_name})
endfunction()

videobox_add_test(videobox_smoke_test smoke_test.cpp)
videobox_add_test(videobox_image_encode_test image_encode_test.cpp)
