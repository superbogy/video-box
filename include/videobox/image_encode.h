#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "videobox/video/frame.h"
#include "videobox/image.h"
#include "videobox/status.h"

namespace videobox {

/**
 * 将解码得到的 YUV 4:2:0 帧编码为 PNG 或 JPEG 图片。
 *
 * 色彩矩阵优先取 VUI 的 matrix_coefficients：1 用 BT.709，5/6 用 BT.601，
 * 未指定（-1）时按高度猜测（高度 >= 720 用 BT.709，否则 BT.601），其余取值按 BT.709 处理。
 * 色度按最近邻上采样（色度坐标 = 亮度坐标 / 2）。
 *
 * @param frame        解码输出帧，三个平面需满足各自的行跨度约束
 * @param format       输出图片格式
 * @param jpeg_quality JPEG 质量，取值 [1, 100]；PNG 编码时忽略该参数，但仍需合法
 * @param out          输出参数，成功时填充图片字节；失败时保持不变
 * @param mime_type    输出参数，成功时为 "image/png" 或 "image/jpeg"；失败时保持不变
 * @returns 操作结果；入参非法返回 kInvalidArgument，编码失败返回 kIoError
 * @throws 不抛出异常，错误通过 Status 返回
 */
Status EncodeYuvFrameToImage(const video::YuvFrame& frame, ImageFormat format, int jpeg_quality,
                             std::vector<std::uint8_t>& out, std::string& mime_type);

}  // namespace videobox
