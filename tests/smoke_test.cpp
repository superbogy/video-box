#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "videobox/box.h"
#include "videobox/parser.h"
#include "videobox/status.h"
#include "videobox/version.h"

namespace {

bool WriteBytes(const std::filesystem::path& path, const std::string& bytes) {
  std::ofstream file(path, std::ios::binary | std::ios::trunc);
  if (!file) {
    return false;
  }
  file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
  return static_cast<bool>(file);
}

}  // namespace

int main() {
  if (std::string_view(videobox::kVersion).empty()) {
    std::cerr << "版本号为空\n";
    return 1;
  }

  const auto ok = videobox::Status::Ok();
  if (!ok || ok.code() != videobox::ErrorCode::kOk) {
    std::cerr << "Status::Ok 行为异常\n";
    return 1;
  }

  const auto error = videobox::Status::Error(videobox::ErrorCode::kIoError, "io failed");
  if (error || error.message() != "io failed") {
    std::cerr << "Status::Error 行为异常\n";
    return 1;
  }

  // Parser 回归用例 1：自构造最小 MP4 的成功路径
  const std::filesystem::path minimal_path = "/tmp/videobox_smoke_minimal.mp4";
  std::filesystem::remove(minimal_path);
  const std::string minimal_mp4(
      "\x00\x00\x00\x10"
      "ftyp"
      "isom"
      "\x00\x00\x00\x00"
      "\x00\x00\x00\x08"
      "moov",
      24);
  if (!WriteBytes(minimal_path, minimal_mp4)) {
    std::cerr << "无法写入最小 MP4 样例\n";
    return 1;
  }
  {
    videobox::Parser parser(minimal_path.string());
    if (!parser.open().ok()) {
      std::cerr << "最小 MP4 打开失败\n";
      return 1;
    }
    std::vector<videobox::BoxHeader> headers;
    if (!parser.parse_box_headers(headers).ok() || headers.size() != 2 ||
        headers[0].type != "ftyp" || headers[1].type != "moov") {
      std::cerr << "最小 MP4 顶层 box 解析异常\n";
      return 1;
    }
    std::optional<videobox::BoxHeader> moov;
    if (!parser.get_moov(moov).ok() || !moov.has_value() || moov->type != "moov") {
      std::cerr << "最小 MP4 查找 moov 异常\n";
      return 1;
    }
    std::string brand;
    if (!parser.parse_ftyp(headers[0], brand).ok() || brand != "isom") {
      std::cerr << "最小 MP4 parse_ftyp 异常\n";
      return 1;
    }
    videobox::Moov parsed;
    if (!parser.parse_moov(*moov, parsed).ok()) {
      std::cerr << "最小 MP4 parse_moov 异常\n";
      return 1;
    }
    std::optional<videobox::VideoCodec> codec;
    if (!parser.get_video_codec(codec).ok() || codec.has_value()) {
      std::cerr << "最小 MP4 get_video_codec 异常\n";
      return 1;
    }
  }

  // Parser 回归用例 2：真实文件（文件缺失时跳过）
  const std::filesystem::path real_file =
      std::filesystem::path(VIDEOBOX_SOURCE_DIR) / "files" / "test1.mp4";
  if (std::filesystem::exists(real_file)) {
    videobox::Parser parser(real_file.string());
    if (!parser.open().ok()) {
      std::cerr << "真实文件打开失败\n";
      return 1;
    }
    std::vector<videobox::BoxHeader> headers;
    if (!parser.parse_box_headers(headers).ok() || headers.empty()) {
      std::cerr << "真实文件顶层 box 解析异常\n";
      return 1;
    }
    std::optional<videobox::BoxHeader> moov;
    if (!parser.get_moov(moov).ok() || !moov.has_value()) {
      std::cerr << "真实文件查找 moov 异常\n";
      return 1;
    }
    videobox::Moov parsed;
    if (!parser.parse_moov(*moov, parsed).ok()) {
      std::cerr << "真实文件 parse_moov 异常\n";
      return 1;
    }
    std::optional<videobox::VideoCodec> codec;
    if (!parser.get_video_codec(codec).ok()) {
      std::cerr << "真实文件 get_video_codec 异常\n";
      return 1;
    }
  } else {
    std::cout << "跳过: files/test1.mp4 不存在\n";
  }

  // Parser 回归用例 3：文件不存在 -> kIoError
  const std::filesystem::path missing_path = "/tmp/videobox_smoke_missing.mp4";
  std::filesystem::remove(missing_path);
  {
    videobox::Parser parser(missing_path.string());
    const auto status = parser.open();
    if (status.ok() || status.code() != videobox::ErrorCode::kIoError ||
        status.message().find(missing_path.string()) == std::string::npos) {
      std::cerr << "不存在文件未返回 kIoError\n";
      return 1;
    }
  }

  // Parser 回归用例 4：非法 size（size < 8）-> kParseError
  const std::filesystem::path bad_size_path = "/tmp/videobox_smoke_bad_size.mp4";
  std::filesystem::remove(bad_size_path);
  if (!WriteBytes(bad_size_path, std::string("\x00\x00\x00\x04" "ftyp", 8))) {
    std::cerr << "无法写入非法 size 样例\n";
    return 1;
  }
  {
    videobox::Parser parser(bad_size_path.string());
    if (!parser.open().ok()) {
      std::cerr << "非法 size 样例打开失败\n";
      return 1;
    }
    std::vector<videobox::BoxHeader> headers;
    const auto status = parser.parse_box_headers(headers);
    if (status.ok() || status.code() != videobox::ErrorCode::kParseError ||
        status.message().find(bad_size_path.string()) == std::string::npos) {
      std::cerr << "非法 size 未返回 kParseError\n";
      return 1;
    }
  }

  // Parser 回归用例 5：largesize 越界 -> kParseError
  const std::filesystem::path bad_largesize_path = "/tmp/videobox_smoke_bad_largesize.mp4";
  std::filesystem::remove(bad_largesize_path);
  if (!WriteBytes(bad_largesize_path, std::string("\x00\x00\x00\x01" "ftyp", 8))) {
    std::cerr << "无法写入 largesize 越界样例\n";
    return 1;
  }
  {
    videobox::Parser parser(bad_largesize_path.string());
    if (!parser.open().ok()) {
      std::cerr << "largesize 越界样例打开失败\n";
      return 1;
    }
    std::vector<videobox::BoxHeader> headers;
    const auto status = parser.parse_box_headers(headers);
    if (status.ok() || status.code() != videobox::ErrorCode::kParseError ||
        status.message().find(bad_largesize_path.string()) == std::string::npos) {
      std::cerr << "largesize 越界未返回 kParseError\n";
      return 1;
    }
  }

  std::cout << "videobox " << videobox::kVersion << " smoke test passed\n";
  return 0;
}
