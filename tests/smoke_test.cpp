#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "videobox/box.h"
#include "videobox/cover.h"
#include "videobox/faststart.h"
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

std::string MakeBox(const std::string& type, const std::string& payload) {
  const auto size = static_cast<std::uint32_t>(8 + payload.size());
  std::string box;
  box.push_back(static_cast<char>((size >> 24) & 0xFF));
  box.push_back(static_cast<char>((size >> 16) & 0xFF));
  box.push_back(static_cast<char>((size >> 8) & 0xFF));
  box.push_back(static_cast<char>(size & 0xFF));
  box += type;
  box += payload;
  return box;
}

std::string BigEndianU32(std::uint32_t value) {
  std::string bytes;
  bytes.push_back(static_cast<char>((value >> 24) & 0xFF));
  bytes.push_back(static_cast<char>((value >> 16) & 0xFF));
  bytes.push_back(static_cast<char>((value >> 8) & 0xFF));
  bytes.push_back(static_cast<char>(value & 0xFF));
  return bytes;
}

std::string ReadFileBytes(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    return {};
  }
  file.seekg(0, std::ios::end);
  const std::streamoff size = file.tellg();
  file.seekg(0, std::ios::beg);
  std::string bytes(static_cast<std::size_t>(size), '\0');
  file.read(bytes.data(), static_cast<std::streamsize>(size));
  return bytes;
}

// 构造 ftyp + moov/udta/meta(full box)/ilst/covr/data 的最小 MP4。
std::string BuildCoverMp4(std::uint32_t data_type, const std::string& image_bytes) {
  const std::string data = MakeBox("data", BigEndianU32(data_type) + BigEndianU32(0) + image_bytes);
  const std::string covr = MakeBox("covr", data);
  const std::string ilst = MakeBox("ilst", covr);
  const std::string meta = MakeBox("meta", std::string(4, '\0') + ilst);
  const std::string udta = MakeBox("udta", meta);
  const std::string moov = MakeBox("moov", udta);
  return MakeBox("ftyp", std::string("isom") + std::string(4, '\0')) + moov;
}

// 构造 ftyp + mdat(16 字节 payload) + moov(trak/mdia/minf/stbl/stco) 的最小 MP4。
std::string BuildFaststartMp4(std::uint32_t chunk_offset) {
  const std::string stco =
      MakeBox("stco", std::string(4, '\0') + BigEndianU32(1) + BigEndianU32(chunk_offset));
  const std::string stbl = MakeBox("stbl", stco);
  const std::string minf = MakeBox("minf", stbl);
  const std::string mdia = MakeBox("mdia", minf);
  const std::string trak = MakeBox("trak", mdia);
  const std::string moov = MakeBox("moov", trak);
  const std::string ftyp = MakeBox("ftyp", std::string("isom") + std::string(4, '\0'));
  const std::string mdat = MakeBox("mdat", "0123456789abcdef");
  return ftyp + mdat + moov;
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

  // Parser 回归用例 6：parse_top_level_boxes 正常路径与异常路径
  const std::filesystem::path top_boxes_path = "/tmp/videobox_smoke_top_boxes.mp4";
  std::filesystem::remove(top_boxes_path);
  const std::string top_boxes_mp4 =
      MakeBox("ftyp", std::string("isom") + std::string(4, '\0')) + MakeBox("moov", "");
  if (!WriteBytes(top_boxes_path, top_boxes_mp4)) {
    std::cerr << "无法写入顶层盒子样例\n";
    return 1;
  }
  {
    videobox::Parser parser(top_boxes_path.string());
    if (!parser.open().ok()) {
      std::cerr << "顶层盒子样例打开失败\n";
      return 1;
    }
    std::vector<videobox::BoxHeader> boxes;
    if (!parser.parse_top_level_boxes(boxes).ok() || boxes.size() != 2 ||
        boxes[0].type != "ftyp" || boxes[1].type != "moov" || boxes[0].offset != 0 ||
        boxes[1].offset != 16 || boxes[1].data_start != 24 || boxes[1].data_size != 0) {
      std::cerr << "parse_top_level_boxes 正常路径异常\n";
      return 1;
    }
  }
  const std::filesystem::path top_boxes_tail_path = "/tmp/videobox_smoke_top_boxes_tail.mp4";
  std::filesystem::remove(top_boxes_tail_path);
  if (!WriteBytes(top_boxes_tail_path, top_boxes_mp4 + "xyz")) {
    std::cerr << "无法写入尾部残余样例\n";
    return 1;
  }
  {
    videobox::Parser parser(top_boxes_tail_path.string());
    if (!parser.open().ok()) {
      std::cerr << "尾部残余样例打开失败\n";
      return 1;
    }
    std::vector<videobox::BoxHeader> boxes;
    const auto status = parser.parse_top_level_boxes(boxes);
    if (status.ok() || status.code() != videobox::ErrorCode::kParseError) {
      std::cerr << "parse_top_level_boxes 尾部残余未返回 kParseError\n";
      return 1;
    }
  }
  const std::filesystem::path top_boxes_over_path = "/tmp/videobox_smoke_top_boxes_over.mp4";
  std::filesystem::remove(top_boxes_over_path);
  if (!WriteBytes(top_boxes_over_path, std::string("\x00\x00\x00\x64" "ftyp", 8))) {
    std::cerr << "无法写入越界盒子样例\n";
    return 1;
  }
  {
    videobox::Parser parser(top_boxes_over_path.string());
    if (!parser.open().ok()) {
      std::cerr << "越界盒子样例打开失败\n";
      return 1;
    }
    std::vector<videobox::BoxHeader> boxes;
    const auto status = parser.parse_top_level_boxes(boxes);
    if (status.ok() || status.code() != videobox::ErrorCode::kParseError) {
      std::cerr << "parse_top_level_boxes 越界盒子未返回 kParseError\n";
      return 1;
    }
  }

  // Parser 回归用例 7：read_range / read_u32 正常与越界
  const std::filesystem::path range_path = "/tmp/videobox_smoke_range.mp4";
  std::filesystem::remove(range_path);
  if (!WriteBytes(range_path, BigEndianU32(0x01020304u) + "abcd")) {
    std::cerr << "无法写入区间读取样例\n";
    return 1;
  }
  {
    videobox::Parser parser(range_path.string());
    if (!parser.open().ok()) {
      std::cerr << "区间读取样例打开失败\n";
      return 1;
    }
    std::vector<char> out;
    if (!parser.read_range(2, 4, out).ok() || std::string(out.begin(), out.end()) != "\x03\x04" "ab") {
      std::cerr << "read_range 正常路径异常\n";
      return 1;
    }
    std::uint32_t value = 0;
    if (!parser.read_u32(0, value).ok() || value != 0x01020304u) {
      std::cerr << "read_u32 正常路径异常\n";
      return 1;
    }
  }
  {
    videobox::Parser parser(range_path.string());
    if (!parser.open().ok()) {
      std::cerr << "区间读取越界样例打开失败\n";
      return 1;
    }
    std::vector<char> out;
    const auto status = parser.read_range(4, 5, out);
    if (status.ok() || status.code() != videobox::ErrorCode::kParseError) {
      std::cerr << "read_range 越界未返回 kParseError\n";
      return 1;
    }
  }
  {
    videobox::Parser parser(range_path.string());
    if (!parser.open().ok()) {
      std::cerr << "read_u32 越界样例打开失败\n";
      return 1;
    }
    std::uint32_t value = 0;
    const auto status = parser.read_u32(6, value);
    if (status.ok() || status.code() != videobox::ErrorCode::kParseError) {
      std::cerr << "read_u32 越界未返回 kParseError\n";
      return 1;
    }
  }

  // Parser 回归用例 8：write_u32 / write_u64 写入大端且越界不写部分字节
  {
    videobox::Parser parser("/tmp/videobox_smoke_write_unused.mp4");
    std::vector<char> buffer(8, '\0');
    if (!parser.write_u32(buffer, 0, 0x01020304u).ok() ||
        std::string(buffer.begin(), buffer.end()) !=
            BigEndianU32(0x01020304u) + std::string(4, '\0')) {
      std::cerr << "write_u32 写入异常\n";
      return 1;
    }
    std::vector<char> buffer64(8, '\0');
    if (!parser.write_u64(buffer64, 0, 0x0102030405060708ull).ok() ||
        std::string(buffer64.begin(), buffer64.end()) !=
            std::string("\x01\x02\x03\x04\x05\x06\x07\x08", 8)) {
      std::cerr << "write_u64 写入异常\n";
      return 1;
    }
    std::vector<char> guard = buffer;
    const auto u32_status = parser.write_u32(guard, 6, 0xFFFFFFFFu);
    const auto u64_status = parser.write_u64(guard, 4, 0xFFFFFFFFFFFFFFFFull);
    if (u32_status.ok() || u32_status.code() != videobox::ErrorCode::kParseError ||
        u64_status.ok() || u64_status.code() != videobox::ErrorCode::kParseError ||
        guard != buffer) {
      std::cerr << "write_u32/write_u64 越界处理异常\n";
      return 1;
    }
  }

  // Cover 回归用例 1：JPEG 内嵌封面成功提取（meta 为 full box）
  const std::filesystem::path cover_jpeg_path = "/tmp/videobox_smoke_cover_jpeg.mp4";
  std::filesystem::remove(cover_jpeg_path);
  const std::string jpeg_bytes = "\xFF\xD8\xFF\xE0" "jpeg-test-cover";
  if (!WriteBytes(cover_jpeg_path, BuildCoverMp4(13, jpeg_bytes))) {
    std::cerr << "无法写入封面 JPEG 样例\n";
    return 1;
  }
  {
    videobox::CoverImage cover;
    const auto status = videobox::ExtractCover(cover_jpeg_path, cover);
    if (!status.ok() || cover.mime_type != "image/jpeg" ||
        std::string(cover.data.begin(), cover.data.end()) != jpeg_bytes || cover.width != 0 ||
        cover.height != 0) {
      std::cerr << "JPEG 封面提取异常\n";
      return 1;
    }
  }

  // Cover 回归用例 2：PNG 内嵌封面成功提取（data type 14）
  const std::filesystem::path cover_png_path = "/tmp/videobox_smoke_cover_png.mp4";
  std::filesystem::remove(cover_png_path);
  const std::string png_bytes = "\x89PNG\r\n\x1a\n" "png-test-cover";
  if (!WriteBytes(cover_png_path, BuildCoverMp4(14, png_bytes))) {
    std::cerr << "无法写入封面 PNG 样例\n";
    return 1;
  }
  {
    videobox::CoverImage cover;
    const auto status = videobox::ExtractCover(cover_png_path, cover);
    if (!status.ok() || cover.mime_type != "image/png" ||
        std::string(cover.data.begin(), cover.data.end()) != png_bytes) {
      std::cerr << "PNG 封面提取异常\n";
      return 1;
    }
  }

  // Cover 回归用例 3：没有内嵌封面 -> kUnsupportedFormat
  const std::filesystem::path cover_none_path = "/tmp/videobox_smoke_cover_none.mp4";
  std::filesystem::remove(cover_none_path);
  const std::string no_cover_mp4 =
      MakeBox("ftyp", std::string("isom") + std::string(4, '\0')) + MakeBox("moov", "");
  if (!WriteBytes(cover_none_path, no_cover_mp4)) {
    std::cerr << "无法写入无封面样例\n";
    return 1;
  }
  {
    videobox::CoverImage cover;
    const auto status = videobox::ExtractCover(cover_none_path, cover);
    if (status.ok() || status.code() != videobox::ErrorCode::kUnsupportedFormat ||
        status.message() != "文件中没有内嵌封面") {
      std::cerr << "无封面文件未返回预期错误\n";
      return 1;
    }
  }

  // Faststart 回归用例 1：moov 后置时前移到 mdat 前并重写 stco
  const std::filesystem::path fs_in_path = "/tmp/videobox_smoke_faststart_in.mp4";
  const std::filesystem::path fs_out_path = "/tmp/videobox_smoke_faststart_out.mp4";
  std::filesystem::remove(fs_in_path);
  std::filesystem::remove(fs_out_path);
  const std::uint32_t old_chunk_offset = 24;
  if (!WriteBytes(fs_in_path, BuildFaststartMp4(old_chunk_offset))) {
    std::cerr << "无法写入 faststart 输入样例\n";
    return 1;
  }
  {
    const auto status = videobox::ApplyFaststart(fs_in_path, fs_out_path);
    if (!status.ok() || !std::filesystem::exists(fs_out_path)) {
      std::cerr << "faststart 重排失败\n";
      return 1;
    }
    videobox::Parser parser(fs_out_path.string());
    if (!parser.open().ok()) {
      std::cerr << "faststart 输出打开失败\n";
      return 1;
    }
    std::vector<videobox::BoxHeader> boxes;
    if (!parser.parse_top_level_boxes(boxes).ok() || boxes.size() != 3 ||
        boxes[0].type != "ftyp" || boxes[1].type != "moov" || boxes[2].type != "mdat") {
      std::cerr << "faststart 输出顶层盒子顺序异常\n";
      return 1;
    }
    const std::uint64_t moov_size =
        boxes[1].data_start + boxes[1].data_size - boxes[1].offset;
    if (moov_size != 60) {
      std::cerr << "faststart 输出 moov 大小异常\n";
      return 1;
    }
    std::optional<videobox::BoxHeader> trak;
    std::optional<videobox::BoxHeader> mdia;
    std::optional<videobox::BoxHeader> minf;
    std::optional<videobox::BoxHeader> stbl;
    std::optional<videobox::BoxHeader> stco;
    if (!parser.find_child(boxes[1], "trak", trak).ok() || !trak.has_value() ||
        !parser.find_child(*trak, "mdia", mdia).ok() || !mdia.has_value() ||
        !parser.find_child(*mdia, "minf", minf).ok() || !minf.has_value() ||
        !parser.find_child(*minf, "stbl", stbl).ok() || !stbl.has_value() ||
        !parser.find_child(*stbl, "stco", stco).ok() || !stco.has_value()) {
      std::cerr << "faststart 输出缺少 stco 路径\n";
      return 1;
    }
    std::vector<std::uint32_t> offsets;
    if (!parser.parse_stco(*stco, offsets).ok() || offsets.size() != 1 ||
        offsets[0] != old_chunk_offset + moov_size) {
      std::cerr << "faststart stco 偏移重写异常\n";
      return 1;
    }
  }

  // Faststart 回归用例 2：已是 faststart 布局时原样复制
  const std::filesystem::path fs_ready_in = "/tmp/videobox_smoke_faststart_ready_in.mp4";
  const std::filesystem::path fs_ready_out = "/tmp/videobox_smoke_faststart_ready_out.mp4";
  std::filesystem::remove(fs_ready_in);
  std::filesystem::remove(fs_ready_out);
  const std::string ready_mp4 =
      MakeBox("ftyp", std::string("isom") + std::string(4, '\0')) + MakeBox("moov", "") +
      MakeBox("mdat", "0123456789abcdef");
  if (!WriteBytes(fs_ready_in, ready_mp4)) {
    std::cerr << "无法写入已是 faststart 样例\n";
    return 1;
  }
  {
    const auto status = videobox::ApplyFaststart(fs_ready_in, fs_ready_out);
    if (!status.ok() || ReadFileBytes(fs_ready_out) != ready_mp4) {
      std::cerr << "已是 faststart 的输出未逐字节一致\n";
      return 1;
    }
  }

  // Faststart 回归用例 3：输出已存在且 overwrite=false -> kInvalidArgument
  const std::filesystem::path fs_exists_out = "/tmp/videobox_smoke_faststart_exists_out.mp4";
  std::filesystem::remove(fs_exists_out);
  if (!WriteBytes(fs_exists_out, "existing")) {
    std::cerr << "无法写入已存在输出样例\n";
    return 1;
  }
  {
    const auto status = videobox::ApplyFaststart(fs_in_path, fs_exists_out);
    if (status.ok() || status.code() != videobox::ErrorCode::kInvalidArgument) {
      std::cerr << "输出已存在时未返回 kInvalidArgument\n";
      return 1;
    }
  }

  std::cout << "videobox " << videobox::kVersion << " smoke test passed\n";
  return 0;
}
