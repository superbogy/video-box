#pragma once

#include <cstdint>
#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

#include "videobox/status.h"

namespace videobox {

/**
 * 封面图片数据。
 */
struct CoverImage {
  std::string mime_type;       ///< 图片类型，例如 "image/jpeg"、"image/png"
  uint32_t width = 0;          ///< 宽度（像素），0 表示未解析
  uint32_t height = 0;         ///< 高度（像素），0 表示未解析
  std::vector<uint8_t> data;   ///< 原始图片字节
};

/**
 * 提取视频文件中已内嵌的封面图片。
 *
 * 由于本项目不依赖 FFmpeg 或任何解码器，仅支持读取容器自带的封面
 * （MP4 的 covr 标签、MKV 的附件等），不支持从视频流中解码抽帧。
 * 若文件没有内嵌封面，返回 ErrorCode::kUnsupportedFormat。
 *
 * @param input 输入文件路径
 * @param cover 输出参数，成功时填充封面数据
 * @returns 操作结果
 * @throws 不抛出异常，错误通过 Status 返回
 */
Status ExtractCover(const std::filesystem::path& input, CoverImage& cover);

/**
 * Extracts the embedded cover image from an in-memory MP4/MOV buffer.
 *
 * Only reads `udta/meta/ilst/covr`; returns kUnsupportedFormat with message
 * "no embedded cover in file" when no embedded cover is present.
 *
 * @param data  Input bytes
 * @param size  Input length in bytes
 * @param cover Filled with cover data on success
 * @returns Operation status
 * @throws Never throws; errors are reported through Status
 */
Status ExtractCover(const std::uint8_t* data, std::size_t size, CoverImage& cover);

}  // namespace videobox
