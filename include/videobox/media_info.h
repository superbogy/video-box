#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace videobox {

/**
 * 有理数，用于表示帧率等比例值（例如 30000/1001）。
 */
struct Rational {
  uint32_t numerator = 0;
  uint32_t denominator = 1;
};

/**
 * 视频流信息。
 */
struct VideoStreamInfo {
  std::string codec;         ///< 编码格式，例如 "H.264"、"HEVC"
  uint32_t width = 0;        ///< 显示宽度（像素）
  uint32_t height = 0;       ///< 显示高度（像素）
  Rational frame_rate;       ///< 帧率
  uint64_t bitrate = 0;      ///< 码率（bps），0 表示未知
  uint64_t duration_ms = 0;  ///< 时长（毫秒），0 表示未知
};

/**
 * 音频流信息。
 */
struct AudioStreamInfo {
  std::string codec;         ///< 编码格式，例如 "AAC"
  uint32_t sample_rate = 0;  ///< 采样率（Hz）
  uint32_t channels = 0;     ///< 声道数
  uint64_t bitrate = 0;      ///< 码率（bps），0 表示未知
  uint64_t duration_ms = 0;  ///< 时长（毫秒），0 表示未知
};

/**
 * 视频文件的容器级信息。
 */
struct MediaInfo {
  std::string container;          ///< 容器格式，例如 "mp4"、"mov"、"mkv"
  uint64_t duration_ms = 0;       ///< 总时长（毫秒）
  uint64_t bitrate = 0;           ///< 总码率（bps），0 表示未知
  uint64_t file_size = 0;         ///< 文件大小（字节）
  bool moov_before_mdat = false;  ///< moov 是否位于 mdat 之前（即已可边下边播）
  std::vector<VideoStreamInfo> video_streams;
  std::vector<AudioStreamInfo> audio_streams;
  std::map<std::string, std::string> tags;  ///< 归一化元数据，如 title/artist/creation_time
};

}  // namespace videobox
