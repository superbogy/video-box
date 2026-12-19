#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

#include "videobox/image_encode.h"
#include "videobox/video/frame.h"

namespace {

int g_failures = 0;

#define CHECK(condition)                                                             \
  do {                                                                              \
    if (!(condition)) {                                                             \
      std::cerr << "check failed: " #condition " (" << __FILE__ << ":" << __LINE__  \
                << ")\n";                                                           \
      ++g_failures;                                                                 \
    }                                                                               \
  } while (false)

struct Rgb {
  int r = 0;
  int g = 0;
  int b = 0;
};

int RoundClamp(double value) {
  const long rounded = std::lround(value);
  if (rounded < 0) {
    return 0;
  }
  if (rounded > 255) {
    return 255;
  }
  return static_cast<int>(rounded);
}

// 按任务约定的公式独立计算期望颜色，不复用被测实现。
Rgb ExpectedColor(const videobox::video::YuvFrame& frame, int x, int y) {
  bool bt709 = true;
  if (frame.matrix_coefficients == 5 || frame.matrix_coefficients == 6) {
    bt709 = false;
  } else if (frame.matrix_coefficients == -1) {
    bt709 = frame.height >= 720;
  }
  const double y_scale = frame.full_range ? 1.0 : 1.164;
  const double y_offset = frame.full_range ? 0.0 : 16.0;

  const auto luma_index = static_cast<std::size_t>(y) * frame.stride_y + x;
  const auto chroma_index = static_cast<std::size_t>(y / 2) * frame.stride_uv + (x / 2);
  const double luma = y_scale * (static_cast<double>(frame.y[luma_index]) - y_offset);
  const double cb = static_cast<double>(frame.u[chroma_index]) - 128.0;
  const double cr = static_cast<double>(frame.v[chroma_index]) - 128.0;

  if (bt709) {
    return {RoundClamp(luma + 1.793 * cr), RoundClamp(luma - 0.213 * cb - 0.533 * cr),
            RoundClamp(luma + 2.112 * cb)};
  }
  return {RoundClamp(luma + 1.596 * cr), RoundClamp(luma - 0.391 * cb - 0.813 * cr),
          RoundClamp(luma + 2.018 * cb)};
}

// 构造合成渐变帧；行跨度带填充，填充区写入 0xEE，用于暴露跨度处理错误。
videobox::video::YuvFrame MakeGradientFrame(int width, int height, int matrix, bool full_range) {
  videobox::video::YuvFrame frame;
  frame.width = width;
  frame.height = height;
  frame.stride_y = width + 8;
  frame.stride_uv = (width + 1) / 2 + 4;
  frame.matrix_coefficients = matrix;
  frame.full_range = full_range;

  const int chroma_width = (width + 1) / 2;
  const int chroma_height = (height + 1) / 2;
  frame.y.assign(static_cast<std::size_t>(frame.stride_y) * height, 0xEE);
  frame.u.assign(static_cast<std::size_t>(frame.stride_uv) * chroma_height, 0xEE);
  frame.v.assign(static_cast<std::size_t>(frame.stride_uv) * chroma_height, 0xEE);

  for (int row = 0; row < height; ++row) {
    for (int col = 0; col < width; ++col) {
      frame.y[static_cast<std::size_t>(row) * frame.stride_y + col] =
          static_cast<std::uint8_t>((col * 3 + row * 5) & 0xFF);
    }
  }
  for (int row = 0; row < chroma_height; ++row) {
    for (int col = 0; col < chroma_width; ++col) {
      const auto index = static_cast<std::size_t>(row) * frame.stride_uv + col;
      frame.u[index] = static_cast<std::uint8_t>((col * 7 + row * 11 + 40) & 0xFF);
      frame.v[index] = static_cast<std::uint8_t>(255 - ((col * 5 + row * 9 + 17) & 0xFF));
    }
  }
  return frame;
}

std::uint32_t ReadBigEndian32(const std::vector<std::uint8_t>& data, std::size_t offset) {
  return (static_cast<std::uint32_t>(data[offset]) << 24) |
         (static_cast<std::uint32_t>(data[offset + 1]) << 16) |
         (static_cast<std::uint32_t>(data[offset + 2]) << 8) |
         static_cast<std::uint32_t>(data[offset + 3]);
}

void VerifyPngLossless(const videobox::video::YuvFrame& frame, const std::string& label) {
  std::vector<std::uint8_t> png;
  std::string mime;
  const auto status =
      videobox::EncodeYuvFrameToImage(frame, videobox::ImageFormat::kPng, 90, png, mime);
  if (!status) {
    std::cerr << "FAIL: " << label << " PNG encoding returned error: " << status.message() << "\n";
    ++g_failures;
    return;
  }
  CHECK(mime == "image/png");
  CHECK(png.size() > 33);

  const std::uint8_t signature[8] = {0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A};
  for (std::size_t i = 0; i < 8; ++i) {
    if (png.size() <= i || png[i] != signature[i]) {
      std::cerr << "FAIL: " << label << " invalid PNG signature\n";
      ++g_failures;
      return;
    }
  }
  if (png.size() < 24 || png[12] != 'I' || png[13] != 'H' || png[14] != 'D' ||
      png[15] != 'R') {
    std::cerr << "FAIL: " << label << " missing IHDR chunk\n";
    ++g_failures;
    return;
  }
  CHECK(ReadBigEndian32(png, 16) == static_cast<std::uint32_t>(frame.width));
  CHECK(ReadBigEndian32(png, 20) == static_cast<std::uint32_t>(frame.height));

  int decoded_width = 0;
  int decoded_height = 0;
  int components = 0;
  stbi_uc* decoded = stbi_load_from_memory(png.data(), static_cast<int>(png.size()),
                                           &decoded_width, &decoded_height, &components, 3);
  if (decoded == nullptr) {
    std::cerr << "FAIL: " << label << " PNG decode failed: " << stbi_failure_reason() << "\n";
    ++g_failures;
    return;
  }
  CHECK(decoded_width == frame.width);
  CHECK(decoded_height == frame.height);
  CHECK(components == 3);

  int mismatches = 0;
  for (int y = 0; y < frame.height && mismatches < 5; ++y) {
    for (int x = 0; x < frame.width; ++x) {
      const std::size_t offset = (static_cast<std::size_t>(y) * frame.width + x) * 3;
      const Rgb expected = ExpectedColor(frame, x, y);
      if (decoded[offset] != expected.r || decoded[offset + 1] != expected.g ||
          decoded[offset + 2] != expected.b) {
        std::cerr << "FAIL: " << label << " pixel (" << x << "," << y << ") actual ("
                  << static_cast<int>(decoded[offset]) << ","
                  << static_cast<int>(decoded[offset + 1]) << ","
                  << static_cast<int>(decoded[offset + 2]) << ") expected (" << expected.r << ","
                  << expected.g << "," << expected.b << ")\n";
        ++mismatches;
        ++g_failures;
        break;
      }
    }
  }
  stbi_image_free(decoded);
}

void VerifyJpeg(const videobox::video::YuvFrame& frame) {
  std::vector<std::uint8_t> jpeg;
  std::string mime;
  const auto status =
      videobox::EncodeYuvFrameToImage(frame, videobox::ImageFormat::kJpeg, 85, jpeg, mime);
  if (!status) {
    std::cerr << "FAIL: JPEG encoding returned error: " << status.message() << "\n";
    ++g_failures;
    return;
  }
  CHECK(mime == "image/jpeg");
  CHECK(jpeg.size() > 0);
  CHECK(jpeg.size() >= 2 && jpeg[0] == 0xFF && jpeg[1] == 0xD8);

  int decoded_width = 0;
  int decoded_height = 0;
  int components = 0;
  stbi_uc* decoded = stbi_load_from_memory(jpeg.data(), static_cast<int>(jpeg.size()),
                                           &decoded_width, &decoded_height, &components, 3);
  if (decoded == nullptr) {
    std::cerr << "FAIL: JPEG decode failed: " << stbi_failure_reason() << "\n";
    ++g_failures;
    return;
  }
  CHECK(decoded_width == frame.width);
  CHECK(decoded_height == frame.height);
  stbi_image_free(decoded);
}

void VerifyInvalidArguments() {
  const auto frame = MakeGradientFrame(64, 48, -1, false);
  std::vector<std::uint8_t> out = {0x01, 0x02};
  std::string mime = "keep";

  const auto expect_invalid = [&](const videobox::video::YuvFrame& candidate,
                                  videobox::ImageFormat format, int quality) {
    const auto status = videobox::EncodeYuvFrameToImage(candidate, format, quality, out, mime);
    CHECK(status.code() == videobox::ErrorCode::kInvalidArgument);
    // 失败时不得修改调用方的输出参数。
    CHECK(out.size() == 2 && out[0] == 0x01 && out[1] == 0x02);
    CHECK(mime == "keep");
  };

  auto zero_width = frame;
  zero_width.width = 0;
  expect_invalid(zero_width, videobox::ImageFormat::kPng, 90);

  auto short_luma = frame;
  short_luma.y.resize(frame.y.size() - 1);
  expect_invalid(short_luma, videobox::ImageFormat::kPng, 90);

  auto short_chroma = frame;
  short_chroma.v.clear();
  expect_invalid(short_chroma, videobox::ImageFormat::kPng, 90);

  auto bad_stride = frame;
  bad_stride.stride_y = frame.width - 1;
  expect_invalid(bad_stride, videobox::ImageFormat::kPng, 90);

  expect_invalid(frame, videobox::ImageFormat::kJpeg, 0);
  expect_invalid(frame, videobox::ImageFormat::kJpeg, 101);
  expect_invalid(frame, static_cast<videobox::ImageFormat>(99), 90);
}

}  // namespace

int main() {
  // 未指定矩阵且高度 < 720：BT.601 有限范围。
  VerifyPngLossless(MakeGradientFrame(64, 48, -1, false), "64x48 BT.601 limited range");
  // 奇数宽高：校验色度平面 (width+1)/2 与 (height+1)/2 的处理。
  VerifyPngLossless(MakeGradientFrame(33, 49, 6, false), "33x49 BT.601 limited range");
  // matrix_coefficients == 1：BT.709 有限范围。
  VerifyPngLossless(MakeGradientFrame(64, 48, 1, false), "64x48 BT.709 limited range");
  // 全范围 BT.709。
  VerifyPngLossless(MakeGradientFrame(64, 48, 1, true), "64x48 BT.709 full range");
  // 未指定矩阵且高度 >= 720：按 BT.709 处理。
  VerifyPngLossless(MakeGradientFrame(16, 720, -1, false), "16x720 BT.709 limited range");
  // 其他矩阵取值：一律按 BT.709 处理，不受高度影响。
  VerifyPngLossless(MakeGradientFrame(64, 48, 0, false), "64x48 other matrix BT.709 limited range");

  VerifyJpeg(MakeGradientFrame(64, 48, -1, false));

  VerifyInvalidArguments();

  if (g_failures != 0) {
    std::cerr << "image_encode_test failed, " << g_failures << " failure(s)\n";
    return 1;
  }
  std::cout << "image_encode_test passed\n";
  return 0;
}
