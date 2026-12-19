#pragma once

#include <cstdint>
#include <vector>

namespace videobox::video {

// 解码输出帧：8bit 4:2:0 三个平面，已按 SPS 裁剪到显示尺寸。
struct YuvFrame {
  int width = 0;                    // 亮度宽度（显示尺寸）
  int height = 0;                   // 亮度高度（显示尺寸）
  int stride_y = 0;                 // 亮度行跨度，>= width
  int stride_uv = 0;                // 色度行跨度，>= (width + 1) / 2
  std::vector<std::uint8_t> y;      // 亮度平面
  std::vector<std::uint8_t> u;      // Cb 平面
  std::vector<std::uint8_t> v;      // Cr 平面
  int matrix_coefficients = -1;     // VUI matrix_coefficients；-1 表示未指定
  bool full_range = false;          // VUI video_full_range_flag
};

}  // namespace videobox::video
