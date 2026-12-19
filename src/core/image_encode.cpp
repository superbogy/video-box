#include "videobox/image_encode.h"

#include <climits>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

namespace videobox {
namespace {

// 亮度之外的分量系数，顺序为 R/Cr、G/Cb、G/Cr、B/Cb。
struct ChromaCoefficients {
  double r_cr;
  double g_cb;
  double g_cr;
  double b_cb;
};

constexpr ChromaCoefficients kBt709{1.793, 0.213, 0.533, 2.112};
constexpr ChromaCoefficients kBt601{1.596, 0.391, 0.813, 2.018};

void AppendBytes(void* context, void* data, int size) {
  auto* out = static_cast<std::vector<std::uint8_t>*>(context);
  const auto* bytes = static_cast<const std::uint8_t*>(data);
  out->insert(out->end(), bytes, bytes + size);
}

std::uint8_t ClampToByte(double value) {
  const long rounded = std::lround(value);
  if (rounded <= 0) {
    return 0;
  }
  if (rounded >= 255) {
    return 255;
  }
  return static_cast<std::uint8_t>(rounded);
}

Status ValidateFrame(const video::YuvFrame& frame) {
  if (frame.width <= 0 || frame.height <= 0) {
    return Status::Error(ErrorCode::kInvalidArgument, "YUV 帧宽高必须为正数");
  }
  if (static_cast<long long>(frame.width) * 3 > INT_MAX) {
    return Status::Error(ErrorCode::kInvalidArgument, "YUV 帧宽度超出图片编码器支持范围");
  }
  if (frame.stride_y < frame.width) {
    return Status::Error(ErrorCode::kInvalidArgument, "YUV 帧亮度行跨度小于宽度");
  }
  if (frame.stride_uv < (frame.width + 1) / 2) {
    return Status::Error(ErrorCode::kInvalidArgument, "YUV 帧色度行跨度小于色度宽度");
  }
  const std::size_t luma_size = static_cast<std::size_t>(frame.stride_y) *
                                static_cast<std::size_t>(frame.height);
  const std::size_t chroma_size = static_cast<std::size_t>(frame.stride_uv) *
                                  static_cast<std::size_t>((frame.height + 1) / 2);
  if (frame.y.size() < luma_size) {
    return Status::Error(ErrorCode::kInvalidArgument, "YUV 帧亮度平面数据过短");
  }
  if (frame.u.size() < chroma_size) {
    return Status::Error(ErrorCode::kInvalidArgument, "YUV 帧 Cb 平面数据过短");
  }
  if (frame.v.size() < chroma_size) {
    return Status::Error(ErrorCode::kInvalidArgument, "YUV 帧 Cr 平面数据过短");
  }
  return Status::Ok();
}

void ConvertYuvToRgb(const video::YuvFrame& frame, std::vector<std::uint8_t>& rgb) {
  bool use_bt709 = true;
  if (frame.matrix_coefficients == 5 || frame.matrix_coefficients == 6) {
    use_bt709 = false;
  } else if (frame.matrix_coefficients == -1) {
    use_bt709 = frame.height >= 720;
  }
  const ChromaCoefficients& coefficients = use_bt709 ? kBt709 : kBt601;

  const double y_scale = frame.full_range ? 1.0 : 1.164;
  const double y_offset = frame.full_range ? 0.0 : 16.0;

  const auto width = static_cast<std::size_t>(frame.width);
  const auto stride_y = static_cast<std::size_t>(frame.stride_y);
  const auto stride_uv = static_cast<std::size_t>(frame.stride_uv);

  for (int row = 0; row < frame.height; ++row) {
    const auto row_index = static_cast<std::size_t>(row);
    const std::uint8_t* y_row = frame.y.data() + row_index * stride_y;
    const std::uint8_t* u_row = frame.u.data() + (row_index / 2) * stride_uv;
    const std::uint8_t* v_row = frame.v.data() + (row_index / 2) * stride_uv;
    std::uint8_t* out_row = rgb.data() + row_index * width * 3;

    for (std::size_t col = 0; col < width; ++col) {
      const double luma = y_scale * (static_cast<double>(y_row[col]) - y_offset);
      const double cb = static_cast<double>(u_row[col / 2]) - 128.0;
      const double cr = static_cast<double>(v_row[col / 2]) - 128.0;
      out_row[col * 3] = ClampToByte(luma + coefficients.r_cr * cr);
      out_row[col * 3 + 1] = ClampToByte(luma - coefficients.g_cb * cb - coefficients.g_cr * cr);
      out_row[col * 3 + 2] = ClampToByte(luma + coefficients.b_cb * cb);
    }
  }
}

}  // namespace

Status EncodeYuvFrameToImage(const video::YuvFrame& frame, ImageFormat format, int jpeg_quality,
                             std::vector<std::uint8_t>& out, std::string& mime_type) {
  if (const Status status = ValidateFrame(frame); !status) {
    return status;
  }
  if (jpeg_quality < 1 || jpeg_quality > 100) {
    return Status::Error(ErrorCode::kInvalidArgument, "JPEG 质量必须在 [1, 100] 范围内");
  }

  const char* mime = nullptr;
  switch (format) {
    case ImageFormat::kPng:
      mime = "image/png";
      break;
    case ImageFormat::kJpeg:
      mime = "image/jpeg";
      break;
    default:
      return Status::Error(ErrorCode::kInvalidArgument, "不支持的图片编码格式");
  }

  std::vector<std::uint8_t> rgb(static_cast<std::size_t>(frame.width) *
                                static_cast<std::size_t>(frame.height) * 3);
  ConvertYuvToRgb(frame, rgb);

  // 先写入局部缓冲，编码失败时不改动调用方的 out 与 mime_type。
  std::vector<std::uint8_t> encoded;
  int written = 0;
  if (format == ImageFormat::kPng) {
    written = stbi_write_png_to_func(AppendBytes, &encoded, frame.width, frame.height, 3,
                                     rgb.data(), frame.width * 3);
  } else {
    written = stbi_write_jpg_to_func(AppendBytes, &encoded, frame.width, frame.height, 3,
                                     rgb.data(), jpeg_quality);
  }
  if (written == 0) {
    return Status::Error(ErrorCode::kIoError, "图片编码失败（stb_image_write 返回失败）");
  }

  out = std::move(encoded);
  mime_type = mime;
  return Status::Ok();
}

}  // namespace videobox
