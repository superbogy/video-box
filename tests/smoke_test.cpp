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

// 构造 size==1 的 16 字节 largesize 盒头（8 字节 size/type + 8 字节 largesize）。
std::string MakeLargeBox(const std::string& type, const std::string& payload) {
  const std::uint64_t size = 16 + payload.size();
  std::string box("\x00\x00\x00\x01", 4);
  box += type;
  for (int shift = 56; shift >= 0; shift -= 8) {
    box.push_back(static_cast<char>((size >> shift) & 0xFF));
  }
  box += payload;
  return box;
}

// 构造 moov/udta 使用 largesize 盒头的封面 MP4（内含 meta/ilst/covr/data）。
std::string BuildCoverLargeMp4(std::uint32_t data_type, const std::string& image_bytes) {
  const std::string data =
      MakeBox("data", BigEndianU32(data_type) + BigEndianU32(0) + image_bytes);
  const std::string covr = MakeBox("covr", data);
  const std::string ilst = MakeBox("ilst", covr);
  const std::string meta = MakeBox("meta", std::string(4, '\0') + ilst);
  const std::string udta = MakeLargeBox("udta", meta);
  const std::string moov = MakeBox("moov", udta);
  return MakeBox("ftyp", std::string("isom") + std::string(4, '\0')) + moov;
}

// 构造 moov/trak 使用 largesize 盒头的 faststart MP4。
std::string BuildFaststartLargeMp4(std::uint32_t chunk_offset) {
  const std::string stco =
      MakeBox("stco", std::string(4, '\0') + BigEndianU32(1) + BigEndianU32(chunk_offset));
  const std::string stbl = MakeBox("stbl", stco);
  const std::string minf = MakeBox("minf", stbl);
  const std::string mdia = MakeBox("mdia", minf);
  const std::string trak = MakeLargeBox("trak", mdia);
  const std::string moov = MakeBox("moov", trak);
  const std::string ftyp = MakeBox("ftyp", std::string("isom") + std::string(4, '\0'));
  const std::string mdat = MakeBox("mdat", "0123456789abcdef");
  return ftyp + mdat + moov;
}

// 构造 stbl 内 stco 之后带 3 字节残余的 faststart MP4。
std::string BuildFaststartResidualMp4(std::uint32_t chunk_offset) {
  const std::string stco =
      MakeBox("stco", std::string(4, '\0') + BigEndianU32(1) + BigEndianU32(chunk_offset));
  const std::string stbl = MakeBox("stbl", stco + "xyz");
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
    std::cerr << "version string is empty\n";
    return 1;
  }

  const auto ok = videobox::Status::Ok();
  if (!ok || ok.code() != videobox::ErrorCode::kOk) {
    std::cerr << "unexpected Status::Ok behavior\n";
    return 1;
  }

  const auto error = videobox::Status::Error(videobox::ErrorCode::kIoError, "io failed");
  if (error || error.message() != "io failed") {
    std::cerr << "unexpected Status::Error behavior\n";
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
    std::cerr << "failed to write minimal MP4 sample\n";
    return 1;
  }
  {
    videobox::Parser parser(minimal_path.string());
    if (!parser.open().ok()) {
      std::cerr << "failed to open minimal MP4 sample\n";
      return 1;
    }
    std::vector<videobox::BoxHeader> headers;
    if (!parser.parse_box_headers(headers).ok() || headers.size() != 2 ||
        headers[0].type != "ftyp" || headers[1].type != "moov") {
      std::cerr << "failed to parse top-level boxes of minimal MP4 sample\n";
      return 1;
    }
    std::optional<videobox::BoxHeader> moov;
    if (!parser.get_moov(moov).ok() || !moov.has_value() || moov->type != "moov") {
      std::cerr << "failed to find moov in minimal MP4 sample\n";
      return 1;
    }
    std::string brand;
    if (!parser.parse_ftyp(headers[0], brand).ok() || brand != "isom") {
      std::cerr << "failed to parse_ftyp in minimal MP4 sample\n";
      return 1;
    }
    videobox::Moov parsed;
    if (!parser.parse_moov(*moov, parsed).ok()) {
      std::cerr << "failed to parse_moov in minimal MP4 sample\n";
      return 1;
    }
    std::optional<videobox::VideoCodec> codec;
    if (!parser.get_video_codec(codec).ok() || codec.has_value()) {
      std::cerr << "failed to get_video_codec in minimal MP4 sample\n";
      return 1;
    }
  }

  // Parser 回归用例 2：真实文件（文件缺失时跳过）
  const std::filesystem::path real_file =
      std::filesystem::path(VIDEOBOX_SOURCE_DIR) / "files" / "test1.mp4";
  if (std::filesystem::exists(real_file)) {
    videobox::Parser parser(real_file.string());
    if (!parser.open().ok()) {
      std::cerr << "failed to open real file\n";
      return 1;
    }
    std::vector<videobox::BoxHeader> headers;
    if (!parser.parse_box_headers(headers).ok() || headers.empty()) {
      std::cerr << "failed to parse top-level boxes of real file\n";
      return 1;
    }
    std::optional<videobox::BoxHeader> moov;
    if (!parser.get_moov(moov).ok() || !moov.has_value()) {
      std::cerr << "failed to find moov in real file\n";
      return 1;
    }
    videobox::Moov parsed;
    if (!parser.parse_moov(*moov, parsed).ok()) {
      std::cerr << "failed to parse_moov in real file\n";
      return 1;
    }
    std::optional<videobox::VideoCodec> codec;
    if (!parser.get_video_codec(codec).ok()) {
      std::cerr << "failed to get_video_codec in real file\n";
      return 1;
    }
  } else {
    std::cout << "skipped: files/test1.mp4 does not exist\n";
  }

  // Parser 回归用例 3：文件不存在 -> kIoError
  const std::filesystem::path missing_path = "/tmp/videobox_smoke_missing.mp4";
  std::filesystem::remove(missing_path);
  {
    videobox::Parser parser(missing_path.string());
    const auto status = parser.open();
    if (status.ok() || status.code() != videobox::ErrorCode::kIoError ||
        status.message().find(missing_path.string()) == std::string::npos) {
      std::cerr << "missing file did not return kIoError\n";
      return 1;
    }
  }

  // Parser 回归用例 4：非法 size（size < 8）-> kParseError
  const std::filesystem::path bad_size_path = "/tmp/videobox_smoke_bad_size.mp4";
  std::filesystem::remove(bad_size_path);
  if (!WriteBytes(bad_size_path, std::string("\x00\x00\x00\x04" "ftyp", 8))) {
    std::cerr << "failed to write invalid-size sample\n";
    return 1;
  }
  {
    videobox::Parser parser(bad_size_path.string());
    if (!parser.open().ok()) {
      std::cerr << "failed to open invalid-size sample\n";
      return 1;
    }
    std::vector<videobox::BoxHeader> headers;
    const auto status = parser.parse_box_headers(headers);
    if (status.ok() || status.code() != videobox::ErrorCode::kParseError ||
        status.message().find(bad_size_path.string()) == std::string::npos) {
      std::cerr << "invalid size did not return kParseError\n";
      return 1;
    }
  }

  // Parser 回归用例 5：largesize 越界 -> kParseError
  const std::filesystem::path bad_largesize_path = "/tmp/videobox_smoke_bad_largesize.mp4";
  std::filesystem::remove(bad_largesize_path);
  if (!WriteBytes(bad_largesize_path, std::string("\x00\x00\x00\x01" "ftyp", 8))) {
    std::cerr << "failed to write out-of-bounds largesize sample\n";
    return 1;
  }
  {
    videobox::Parser parser(bad_largesize_path.string());
    if (!parser.open().ok()) {
      std::cerr << "failed to open out-of-bounds largesize sample\n";
      return 1;
    }
    std::vector<videobox::BoxHeader> headers;
    const auto status = parser.parse_box_headers(headers);
    if (status.ok() || status.code() != videobox::ErrorCode::kParseError ||
        status.message().find(bad_largesize_path.string()) == std::string::npos) {
      std::cerr << "out-of-bounds largesize did not return kParseError\n";
      return 1;
    }
  }

  // Parser 回归用例 6：parse_top_level_boxes 正常路径与异常路径
  const std::filesystem::path top_boxes_path = "/tmp/videobox_smoke_top_boxes.mp4";
  std::filesystem::remove(top_boxes_path);
  const std::string top_boxes_mp4 =
      MakeBox("ftyp", std::string("isom") + std::string(4, '\0')) + MakeBox("moov", "");
  if (!WriteBytes(top_boxes_path, top_boxes_mp4)) {
    std::cerr << "failed to write top-level box sample\n";
    return 1;
  }
  {
    videobox::Parser parser(top_boxes_path.string());
    if (!parser.open().ok()) {
      std::cerr << "failed to open top-level box sample\n";
      return 1;
    }
    std::vector<videobox::BoxHeader> boxes;
    if (!parser.parse_top_level_boxes(boxes).ok() || boxes.size() != 2 ||
        boxes[0].type != "ftyp" || boxes[1].type != "moov" || boxes[0].offset != 0 ||
        boxes[1].offset != 16 || boxes[1].data_start != 24 || boxes[1].data_size != 0) {
      std::cerr << "parse_top_level_boxes normal path failed\n";
      return 1;
    }
  }
  const std::filesystem::path top_boxes_tail_path = "/tmp/videobox_smoke_top_boxes_tail.mp4";
  std::filesystem::remove(top_boxes_tail_path);
  if (!WriteBytes(top_boxes_tail_path, top_boxes_mp4 + "xyz")) {
    std::cerr << "failed to write trailing-residual sample\n";
    return 1;
  }
  {
    videobox::Parser parser(top_boxes_tail_path.string());
    if (!parser.open().ok()) {
      std::cerr << "failed to open trailing-residual sample\n";
      return 1;
    }
    std::vector<videobox::BoxHeader> boxes;
    const auto status = parser.parse_top_level_boxes(boxes);
    if (status.ok() || status.code() != videobox::ErrorCode::kParseError) {
      std::cerr << "parse_top_level_boxes did not return kParseError on trailing residual\n";
      return 1;
    }
  }
  const std::filesystem::path top_boxes_over_path = "/tmp/videobox_smoke_top_boxes_over.mp4";
  std::filesystem::remove(top_boxes_over_path);
  if (!WriteBytes(top_boxes_over_path, std::string("\x00\x00\x00\x64" "ftyp", 8))) {
    std::cerr << "failed to write out-of-bounds box sample\n";
    return 1;
  }
  {
    videobox::Parser parser(top_boxes_over_path.string());
    if (!parser.open().ok()) {
      std::cerr << "failed to open out-of-bounds box sample\n";
      return 1;
    }
    std::vector<videobox::BoxHeader> boxes;
    const auto status = parser.parse_top_level_boxes(boxes);
    if (status.ok() || status.code() != videobox::ErrorCode::kParseError) {
      std::cerr << "parse_top_level_boxes did not return kParseError on out-of-bounds box\n";
      return 1;
    }
  }

  // Parser 回归用例 7：read_range / read_u32 正常与越界
  const std::filesystem::path range_path = "/tmp/videobox_smoke_range.mp4";
  std::filesystem::remove(range_path);
  if (!WriteBytes(range_path, BigEndianU32(0x01020304u) + "abcd")) {
    std::cerr << "failed to write range-read sample\n";
    return 1;
  }
  {
    videobox::Parser parser(range_path.string());
    if (!parser.open().ok()) {
      std::cerr << "failed to open range-read sample\n";
      return 1;
    }
    std::vector<char> out;
    if (!parser.read_range(2, 4, out).ok() || std::string(out.begin(), out.end()) != "\x03\x04" "ab") {
      std::cerr << "read_range normal path failed\n";
      return 1;
    }
    std::uint32_t value = 0;
    if (!parser.read_u32(0, value).ok() || value != 0x01020304u) {
      std::cerr << "read_u32 normal path failed\n";
      return 1;
    }
  }
  {
    videobox::Parser parser(range_path.string());
    if (!parser.open().ok()) {
      std::cerr << "failed to open out-of-bounds range-read sample\n";
      return 1;
    }
    std::vector<char> out;
    const auto status = parser.read_range(4, 5, out);
    if (status.ok() || status.code() != videobox::ErrorCode::kParseError) {
      std::cerr << "read_range did not return kParseError on out-of-bounds range\n";
      return 1;
    }
  }
  {
    videobox::Parser parser(range_path.string());
    if (!parser.open().ok()) {
      std::cerr << "failed to open out-of-bounds read_u32 sample\n";
      return 1;
    }
    std::uint32_t value = 0;
    const auto status = parser.read_u32(6, value);
    if (status.ok() || status.code() != videobox::ErrorCode::kParseError) {
      std::cerr << "read_u32 did not return kParseError on out-of-bounds offset\n";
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
      std::cerr << "write_u32 write failed\n";
      return 1;
    }
    std::vector<char> buffer64(8, '\0');
    if (!parser.write_u64(buffer64, 0, 0x0102030405060708ull).ok() ||
        std::string(buffer64.begin(), buffer64.end()) !=
            std::string("\x01\x02\x03\x04\x05\x06\x07\x08", 8)) {
      std::cerr << "write_u64 write failed\n";
      return 1;
    }
    std::vector<char> guard = buffer;
    const auto u32_status = parser.write_u32(guard, 6, 0xFFFFFFFFu);
    const auto u64_status = parser.write_u64(guard, 4, 0xFFFFFFFFFFFFFFFFull);
    if (u32_status.ok() || u32_status.code() != videobox::ErrorCode::kParseError ||
        u64_status.ok() || u64_status.code() != videobox::ErrorCode::kParseError ||
        guard != buffer) {
      std::cerr << "write_u32/write_u64 out-of-bounds handling failed\n";
      return 1;
    }
  }

  // Cover 回归用例 1：JPEG 内嵌封面成功提取（meta 为 full box）
  const std::filesystem::path cover_jpeg_path = "/tmp/videobox_smoke_cover_jpeg.mp4";
  std::filesystem::remove(cover_jpeg_path);
  const std::string jpeg_bytes = "\xFF\xD8\xFF\xE0" "jpeg-test-cover";
  if (!WriteBytes(cover_jpeg_path, BuildCoverMp4(13, jpeg_bytes))) {
    std::cerr << "failed to write JPEG cover sample\n";
    return 1;
  }
  {
    videobox::CoverImage cover;
    const auto status = videobox::ExtractCover(cover_jpeg_path, cover);
    if (!status.ok() || cover.mime_type != "image/jpeg" ||
        std::string(cover.data.begin(), cover.data.end()) != jpeg_bytes || cover.width != 0 ||
        cover.height != 0) {
      std::cerr << "JPEG cover extraction failed\n";
      return 1;
    }
  }

  // Cover 回归用例 2：PNG 内嵌封面成功提取（data type 14）
  const std::filesystem::path cover_png_path = "/tmp/videobox_smoke_cover_png.mp4";
  std::filesystem::remove(cover_png_path);
  const std::string png_bytes = "\x89PNG\r\n\x1a\n" "png-test-cover";
  if (!WriteBytes(cover_png_path, BuildCoverMp4(14, png_bytes))) {
    std::cerr << "failed to write PNG cover sample\n";
    return 1;
  }
  {
    videobox::CoverImage cover;
    const auto status = videobox::ExtractCover(cover_png_path, cover);
    if (!status.ok() || cover.mime_type != "image/png" ||
        std::string(cover.data.begin(), cover.data.end()) != png_bytes) {
      std::cerr << "PNG cover extraction failed\n";
      return 1;
    }
  }

  // Cover 回归用例 3：没有内嵌封面 -> kUnsupportedFormat
  const std::filesystem::path cover_none_path = "/tmp/videobox_smoke_cover_none.mp4";
  std::filesystem::remove(cover_none_path);
  const std::string no_cover_mp4 =
      MakeBox("ftyp", std::string("isom") + std::string(4, '\0')) + MakeBox("moov", "");
  if (!WriteBytes(cover_none_path, no_cover_mp4)) {
    std::cerr << "failed to write no-cover sample\n";
    return 1;
  }
  {
    videobox::CoverImage cover;
    const auto status = videobox::ExtractCover(cover_none_path, cover);
    if (status.ok() || status.code() != videobox::ErrorCode::kUnsupportedFormat ||
        status.message() != "no embedded cover in file") {
      std::cerr << "no-cover file did not return the expected error\n";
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
    std::cerr << "failed to write faststart input sample\n";
    return 1;
  }
  {
    const auto status = videobox::ApplyFaststart(fs_in_path, fs_out_path);
    if (!status.ok() || !std::filesystem::exists(fs_out_path)) {
      std::cerr << "faststart reorder failed\n";
      return 1;
    }
    videobox::Parser parser(fs_out_path.string());
    if (!parser.open().ok()) {
      std::cerr << "failed to open faststart output\n";
      return 1;
    }
    std::vector<videobox::BoxHeader> boxes;
    if (!parser.parse_top_level_boxes(boxes).ok() || boxes.size() != 3 ||
        boxes[0].type != "ftyp" || boxes[1].type != "moov" || boxes[2].type != "mdat") {
      std::cerr << "unexpected top-level box order in faststart output\n";
      return 1;
    }
    const std::uint64_t moov_size =
        boxes[1].data_start + boxes[1].data_size - boxes[1].offset;
    if (moov_size != 60) {
      std::cerr << "unexpected moov size in faststart output\n";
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
      std::cerr << "stco path missing in faststart output\n";
      return 1;
    }
    std::vector<std::uint32_t> offsets;
    if (!parser.parse_stco(*stco, offsets).ok() || offsets.size() != 1 ||
        offsets[0] != old_chunk_offset + moov_size) {
      std::cerr << "faststart stco offset rewrite failed\n";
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
    std::cerr << "failed to write already-faststart sample\n";
    return 1;
  }
  {
    const auto status = videobox::ApplyFaststart(fs_ready_in, fs_ready_out);
    if (!status.ok() || ReadFileBytes(fs_ready_out) != ready_mp4) {
      std::cerr << "already-faststart output is not byte-identical\n";
      return 1;
    }
  }

  // Faststart 回归用例 3：输出已存在且 overwrite=false -> kInvalidArgument
  const std::filesystem::path fs_exists_out = "/tmp/videobox_smoke_faststart_exists_out.mp4";
  std::filesystem::remove(fs_exists_out);
  if (!WriteBytes(fs_exists_out, "existing")) {
    std::cerr << "failed to write existing-output sample\n";
    return 1;
  }
  {
    const auto status = videobox::ApplyFaststart(fs_in_path, fs_exists_out);
    if (status.ok() || status.code() != videobox::ErrorCode::kInvalidArgument) {
      std::cerr << "existing output did not return kInvalidArgument\n";
      return 1;
    }
  }

  // Cover 回归用例 4：moov/udta 使用 size==1 的 64 位 largesize 盒头
  const std::filesystem::path cover_large_path = "/tmp/videobox_smoke_cover_large.mp4";
  std::filesystem::remove(cover_large_path);
  const std::string large_jpeg = "\xFF\xD8\xFF\xE0" "largesize-cover";
  if (!WriteBytes(cover_large_path, BuildCoverLargeMp4(13, large_jpeg))) {
    std::cerr << "failed to write largesize cover sample\n";
    return 1;
  }
  {
    videobox::CoverImage cover;
    const auto status = videobox::ExtractCover(cover_large_path, cover);
    if (!status.ok() || cover.mime_type != "image/jpeg" ||
        std::string(cover.data.begin(), cover.data.end()) != large_jpeg) {
      std::cerr << "largesize cover extraction failed\n";
      return 1;
    }
  }

  // Faststart 回归用例 4：moov/trak 使用 size==1 的 64 位 largesize 盒头
  const std::filesystem::path fs_large_in = "/tmp/videobox_smoke_fs_large_in.mp4";
  const std::filesystem::path fs_large_out = "/tmp/videobox_smoke_fs_large_out.mp4";
  std::filesystem::remove(fs_large_in);
  std::filesystem::remove(fs_large_out);
  if (!WriteBytes(fs_large_in, BuildFaststartLargeMp4(old_chunk_offset))) {
    std::cerr << "failed to write largesize faststart input sample\n";
    return 1;
  }
  {
    const auto status = videobox::ApplyFaststart(fs_large_in, fs_large_out);
    if (!status.ok() || !std::filesystem::exists(fs_large_out)) {
      std::cerr << "largesize faststart reorder failed\n";
      return 1;
    }
    videobox::Parser parser(fs_large_out.string());
    if (!parser.open().ok()) {
      std::cerr << "failed to open largesize faststart output\n";
      return 1;
    }
    std::vector<videobox::BoxHeader> boxes;
    if (!parser.parse_top_level_boxes(boxes).ok() || boxes.size() != 3 ||
        boxes[0].type != "ftyp" || boxes[1].type != "moov" || boxes[2].type != "mdat") {
      std::cerr << "unexpected top-level box order in largesize faststart output\n";
      return 1;
    }
    const std::uint64_t moov_size = boxes[1].header_size + boxes[1].data_size;
    if (moov_size != 68) {
      std::cerr << "unexpected moov size in largesize faststart output\n";
      return 1;
    }
    std::optional<videobox::BoxHeader> trak;
    std::optional<videobox::BoxHeader> mdia;
    std::optional<videobox::BoxHeader> minf;
    std::optional<videobox::BoxHeader> stbl;
    std::optional<videobox::BoxHeader> stco;
    if (!parser.find_child(boxes[1], "trak", trak).ok() || !trak.has_value() ||
        trak->header_size != 16 || !parser.find_child(*trak, "mdia", mdia).ok() ||
        !mdia.has_value() || !parser.find_child(*mdia, "minf", minf).ok() ||
        !minf.has_value() || !parser.find_child(*minf, "stbl", stbl).ok() ||
        !stbl.has_value() || !parser.find_child(*stbl, "stco", stco).ok() ||
        !stco.has_value()) {
      std::cerr << "stco path missing in largesize faststart output\n";
      return 1;
    }
    std::vector<std::uint32_t> offsets;
    if (!parser.parse_stco(*stco, offsets).ok() || offsets.size() != 1 ||
        offsets[0] != old_chunk_offset + moov_size) {
      std::cerr << "largesize faststart stco offset rewrite failed\n";
      return 1;
    }
  }

  // Parser 回归用例 9：顶层 size==0 表示延伸到文件尾
  const std::filesystem::path top_size0_path = "/tmp/videobox_smoke_top_size0.mp4";
  std::filesystem::remove(top_size0_path);
  const std::string size0_mp4 = MakeBox("ftyp", std::string("isom") + std::string(4, '\0')) +
                                std::string("\x00\x00\x00\x00" "mdat", 8) + "abcd";
  if (!WriteBytes(top_size0_path, size0_mp4)) {
    std::cerr << "failed to write top-level size==0 sample\n";
    return 1;
  }
  {
    videobox::Parser parser(top_size0_path.string());
    if (!parser.open().ok()) {
      std::cerr << "failed to open top-level size==0 sample\n";
      return 1;
    }
    std::vector<videobox::BoxHeader> headers;
    if (!parser.parse_top_level_boxes(headers).ok() || headers.size() != 2 ||
        headers[1].type != "mdat" || headers[1].offset != 16 ||
        headers[1].header_size != 8 || headers[1].data_size != 4 ||
        headers[1].data_start + headers[1].data_size != size0_mp4.size()) {
      std::cerr << "failed to parse top-level size==0 sample\n";
      return 1;
    }
  }
  {
    videobox::CoverImage cover;
    const auto status = videobox::ExtractCover(top_size0_path, cover);
    if (status.ok() || status.code() != videobox::ErrorCode::kUnsupportedFormat ||
        status.message() != "unsupported MP4/MOV file (missing moov)") {
      std::cerr << "unexpected ExtractCover error for top-level size==0 sample\n";
      return 1;
    }
  }

  // Faststart 回归用例 5：容器尾部 <8 字节残余必须报错且不生成输出
  const std::filesystem::path fs_residual_in = "/tmp/videobox_smoke_fs_residual_in.mp4";
  const std::filesystem::path fs_residual_out = "/tmp/videobox_smoke_fs_residual_out.mp4";
  std::filesystem::remove(fs_residual_in);
  std::filesystem::remove(fs_residual_out);
  if (!WriteBytes(fs_residual_in, BuildFaststartResidualMp4(old_chunk_offset))) {
    std::cerr << "failed to write container trailing-residual sample\n";
    return 1;
  }
  {
    const auto status = videobox::ApplyFaststart(fs_residual_in, fs_residual_out);
    if (status.ok() || status.code() != videobox::ErrorCode::kUnsupportedFormat ||
        status.message() !=
            "failed to rewrite chunk offset table "
            "(invalid structure or offset exceeds 32-bit range)" ||
        std::filesystem::exists(fs_residual_out)) {
      std::cerr << "container trailing residual did not fail as expected\n";
      return 1;
    }
  }

  // Parser 回归用例 10：顶层 size==1 largesize mdat 被完整计入
  const std::filesystem::path top_large_path = "/tmp/videobox_smoke_top_largesize.mp4";
  std::filesystem::remove(top_large_path);
  const std::string top_large_mp4 =
      MakeBox("ftyp", std::string("isom") + std::string(4, '\0')) +
      MakeLargeBox("mdat", "0123456789abcdef");
  if (!WriteBytes(top_large_path, top_large_mp4)) {
    std::cerr << "failed to write top-level largesize sample\n";
    return 1;
  }
  {
    videobox::Parser parser(top_large_path.string());
    if (!parser.open().ok()) {
      std::cerr << "failed to open top-level largesize sample\n";
      return 1;
    }
    std::vector<videobox::BoxHeader> headers;
    if (!parser.parse_box_headers(headers).ok() || headers.size() != 2 ||
        headers[0].type != "ftyp" || headers[1].type != "mdat" ||
        headers[1].header_size != 16 || headers[1].offset != 16 ||
        headers[1].data_size != 16) {
      std::cerr << "unexpected top-level largesize mdat count\n";
      return 1;
    }
  }

  // Cover 回归用例 5：尾部非法盒头（>=8 字节）仍可提取封面
  const std::filesystem::path cover_tail_junk_path = "/tmp/vb08_cover_tail_junk.mp4";
  std::filesystem::remove(cover_tail_junk_path);
  if (!WriteBytes(cover_tail_junk_path,
                  BuildCoverMp4(13, jpeg_bytes) + std::string("\x00\x00\x00\x04junk", 8))) {
    std::cerr << "failed to write trailing-invalid-box cover sample\n";
    return 1;
  }
  {
    videobox::CoverImage cover;
    const auto status = videobox::ExtractCover(cover_tail_junk_path, cover);
    if (!status.ok() || cover.mime_type != "image/jpeg" ||
        std::string(cover.data.begin(), cover.data.end()) != jpeg_bytes || cover.width != 0 ||
        cover.height != 0) {
      std::cerr << "cover extraction failed for trailing invalid box sample\n";
      return 1;
    }
  }

  // Cover 回归用例 6：尾部 <8 字节残余仍可提取封面
  const std::filesystem::path cover_tail_residual_path = "/tmp/vb08_cover_tail_residual.mp4";
  std::filesystem::remove(cover_tail_residual_path);
  if (!WriteBytes(cover_tail_residual_path, BuildCoverMp4(14, png_bytes) + "xyz")) {
    std::cerr << "failed to write trailing-residual cover sample\n";
    return 1;
  }
  {
    videobox::CoverImage cover;
    const auto status = videobox::ExtractCover(cover_tail_residual_path, cover);
    if (!status.ok() || cover.mime_type != "image/png" ||
        std::string(cover.data.begin(), cover.data.end()) != png_bytes) {
      std::cerr << "cover extraction failed for trailing residual sample\n";
      return 1;
    }
  }

  // Cover 回归用例 7：moov 在 mdat 之后且尾部带非法盒头，仍能找到 moov 并提取封面
  const std::filesystem::path cover_mdat_tail_path = "/tmp/vb08_cover_mdat_tail.mp4";
  std::filesystem::remove(cover_mdat_tail_path);
  const std::string mdat_tail_data =
      MakeBox("data", BigEndianU32(13) + BigEndianU32(0) + jpeg_bytes);
  const std::string mdat_tail_ilst = MakeBox("ilst", MakeBox("covr", mdat_tail_data));
  const std::string mdat_tail_meta = MakeBox("meta", std::string(4, '\0') + mdat_tail_ilst);
  const std::string mdat_tail_moov = MakeBox("moov", MakeBox("udta", mdat_tail_meta));
  const std::string mdat_tail_mp4 =
      MakeBox("ftyp", std::string("isom") + std::string(4, '\0')) +
      MakeBox("mdat", "0123456789abcdef") + mdat_tail_moov +
      std::string("\x00\x00\x00\x04junk", 8);
  if (!WriteBytes(cover_mdat_tail_path, mdat_tail_mp4)) {
    std::cerr << "failed to write moov-last trailing-invalid-box sample\n";
    return 1;
  }
  {
    videobox::CoverImage cover;
    const auto status = videobox::ExtractCover(cover_mdat_tail_path, cover);
    if (!status.ok() || cover.mime_type != "image/jpeg" ||
        std::string(cover.data.begin(), cover.data.end()) != jpeg_bytes) {
      std::cerr << "cover extraction failed for moov-last trailing invalid box sample\n";
      return 1;
    }
  }

  // Cover 回归用例 8：尾部非法盒头但无封面 -> kUnsupportedFormat
  const std::filesystem::path cover_tail_junk_none_path = "/tmp/vb08_cover_tail_junk_none.mp4";
  std::filesystem::remove(cover_tail_junk_none_path);
  const std::string tail_junk_no_cover_mp4 =
      MakeBox("ftyp", std::string("isom") + std::string(4, '\0')) + MakeBox("moov", "") +
      std::string("\x00\x00\x00\x04junk", 8);
  if (!WriteBytes(cover_tail_junk_none_path, tail_junk_no_cover_mp4)) {
    std::cerr << "failed to write trailing-invalid-box no-cover sample\n";
    return 1;
  }
  {
    videobox::CoverImage cover;
    const auto status = videobox::ExtractCover(cover_tail_junk_none_path, cover);
    if (status.ok() || status.code() != videobox::ErrorCode::kUnsupportedFormat ||
        status.message() != "no embedded cover in file") {
      std::cerr << "trailing-invalid-box no-cover file did not return the expected error\n";
      return 1;
    }
  }

  // Cover 回归用例 9：首个盒即非法 -> kParseError
  const std::filesystem::path cover_bad_first_path = "/tmp/vb08_cover_bad_first.mp4";
  std::filesystem::remove(cover_bad_first_path);
  if (!WriteBytes(cover_bad_first_path, std::string("\x00\x00\x00\x04" "ftyp", 8))) {
    std::cerr << "failed to write invalid-first-box sample\n";
    return 1;
  }
  {
    videobox::CoverImage cover;
    const auto status = videobox::ExtractCover(cover_bad_first_path, cover);
    if (status.ok() || status.code() != videobox::ErrorCode::kParseError ||
        status.message() != "failed to parse MP4 top-level boxes") {
      std::cerr << "cover extraction of invalid-first-box file did not return the expected error\n";
      return 1;
    }
  }

  // Cover 回归用例 10：文件不足 8 字节 -> kParseError
  const std::filesystem::path cover_short_path = "/tmp/vb08_cover_short.mp4";
  std::filesystem::remove(cover_short_path);
  if (!WriteBytes(cover_short_path, "abc")) {
    std::cerr << "failed to write shorter-than-8-bytes sample\n";
    return 1;
  }
  {
    videobox::CoverImage cover;
    const auto status = videobox::ExtractCover(cover_short_path, cover);
    if (status.ok() || status.code() != videobox::ErrorCode::kParseError ||
        status.message() != "failed to parse MP4 top-level boxes") {
      std::cerr
          << "cover extraction of file shorter than 8 bytes did not return the expected error\n";
      return 1;
    }
  }

  // Cover 回归用例 11：严格 API parse_top_level_boxes 未因 cover 放宽而改变
  const std::filesystem::path cover_strict_path = "/tmp/vb08_cover_strict.mp4";
  std::filesystem::remove(cover_strict_path);
  if (!WriteBytes(cover_strict_path, BuildCoverMp4(13, jpeg_bytes) + "xyz")) {
    std::cerr << "failed to write strict API control sample\n";
    return 1;
  }
  {
    videobox::Parser parser(cover_strict_path.string());
    if (!parser.open().ok()) {
      std::cerr << "failed to open strict API control sample\n";
      return 1;
    }
    std::vector<videobox::BoxHeader> boxes;
    const auto status = parser.parse_top_level_boxes(boxes);
    if (status.ok() || status.code() != videobox::ErrorCode::kParseError) {
      std::cerr << "parse_top_level_boxes trailing-residual semantics were relaxed\n";
      return 1;
    }
  }

  // Faststart 回归用例 6：moov 后置（非 faststart）+ 尾部非法盒头
  const std::string fs_tail_junk("\x00\x00\x00\x04junk", 8);
  const std::filesystem::path fs_tail_in_path = "/tmp/vb09_fs_tail_junk_in.mp4";
  const std::filesystem::path fs_tail_out_path = "/tmp/vb09_fs_tail_junk_out.mp4";
  std::filesystem::remove(fs_tail_in_path);
  std::filesystem::remove(fs_tail_out_path);
  if (!WriteBytes(fs_tail_in_path, BuildFaststartMp4(old_chunk_offset) + fs_tail_junk)) {
    std::cerr << "failed to write trailing-invalid-box faststart input sample\n";
    return 1;
  }
  {
    const auto status = videobox::ApplyFaststart(fs_tail_in_path, fs_tail_out_path);
    if (!status.ok() || !std::filesystem::exists(fs_tail_out_path)) {
      std::cerr << "trailing-invalid-box faststart reorder failed: " << status.message() << "\n";
      return 1;
    }
    const std::string tail_in_bytes = ReadFileBytes(fs_tail_in_path);
    const std::string tail_out_bytes = ReadFileBytes(fs_tail_out_path);
    if (tail_out_bytes.size() != tail_in_bytes.size() ||
        tail_out_bytes.compare(tail_out_bytes.size() - fs_tail_junk.size(), fs_tail_junk.size(),
                               fs_tail_junk) != 0) {
      std::cerr << "unexpected trailing-invalid-box faststart output size or trailing garbage\n";
      return 1;
    }
    videobox::Parser parser(fs_tail_out_path.string());
    if (!parser.open().ok()) {
      std::cerr << "failed to open trailing-invalid-box faststart output\n";
      return 1;
    }
    std::vector<videobox::BoxHeader> boxes;
    if (!parser.parse_box_headers(boxes).ok() || boxes.size() != 3 ||
        boxes[0].type != "ftyp" || boxes[1].type != "moov" || boxes[2].type != "mdat") {
      std::cerr << "unexpected top-level box order in trailing-invalid-box faststart output\n";
      return 1;
    }
    if (!(boxes[1].offset < boxes[2].offset)) {
      std::cerr << "moov was not moved to front in trailing-invalid-box faststart output\n";
      return 1;
    }
    const std::uint64_t moov_size = boxes[1].data_start + boxes[1].data_size - boxes[1].offset;
    if (boxes[2].offset != boxes[1].data_start + boxes[1].data_size) {
      std::cerr << "unexpected mdat offset in trailing-invalid-box faststart output\n";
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
      std::cerr << "stco path missing in trailing-invalid-box faststart output\n";
      return 1;
    }
    std::vector<std::uint32_t> offsets;
    if (!parser.parse_stco(*stco, offsets).ok() || offsets.size() != 1 ||
        offsets[0] != old_chunk_offset + moov_size) {
      std::cerr << "trailing-invalid-box faststart stco offset rewrite failed\n";
      return 1;
    }
  }

  // Faststart 回归用例 7：已 faststart + 尾部非法盒头 -> 逐字节一致
  const std::filesystem::path fs_ready_junk_in_path = "/tmp/vb09_fs_ready_junk_in.mp4";
  const std::filesystem::path fs_ready_junk_out_path = "/tmp/vb09_fs_ready_junk_out.mp4";
  std::filesystem::remove(fs_ready_junk_in_path);
  std::filesystem::remove(fs_ready_junk_out_path);
  const std::string ready_junk_mp4 =
      MakeBox("ftyp", std::string("isom") + std::string(4, '\0')) + MakeBox("moov", "") +
      MakeBox("mdat", "0123456789abcdef") + fs_tail_junk;
  if (!WriteBytes(fs_ready_junk_in_path, ready_junk_mp4)) {
    std::cerr << "failed to write already-faststart trailing-invalid-box sample\n";
    return 1;
  }
  {
    const auto status = videobox::ApplyFaststart(fs_ready_junk_in_path, fs_ready_junk_out_path);
    if (!status.ok() || !std::filesystem::exists(fs_ready_junk_out_path) ||
        ReadFileBytes(fs_ready_junk_out_path) != ready_junk_mp4) {
      std::cerr << "already-faststart trailing-invalid-box output is not byte-identical\n";
      return 1;
    }
  }

  // Faststart 回归用例 8：已 faststart + 尾部 <8 字节残余 -> 逐字节一致
  const std::filesystem::path fs_ready_residual_in_path = "/tmp/vb09_fs_ready_residual_in.mp4";
  const std::filesystem::path fs_ready_residual_out_path = "/tmp/vb09_fs_ready_residual_out.mp4";
  std::filesystem::remove(fs_ready_residual_in_path);
  std::filesystem::remove(fs_ready_residual_out_path);
  const std::string ready_residual_mp4 =
      MakeBox("ftyp", std::string("isom") + std::string(4, '\0')) + MakeBox("moov", "") +
      MakeBox("mdat", "0123456789abcdef") + "xyz";
  if (!WriteBytes(fs_ready_residual_in_path, ready_residual_mp4)) {
    std::cerr << "failed to write already-faststart trailing-residual sample\n";
    return 1;
  }
  {
    const auto status =
        videobox::ApplyFaststart(fs_ready_residual_in_path, fs_ready_residual_out_path);
    if (!status.ok() || !std::filesystem::exists(fs_ready_residual_out_path) ||
        ReadFileBytes(fs_ready_residual_out_path) != ready_residual_mp4) {
      std::cerr << "already-faststart trailing-residual output is not byte-identical\n";
      return 1;
    }
  }

  // Faststart 回归用例 9：空文件 -> kParseError
  const std::filesystem::path fs_empty_in_path = "/tmp/vb09_fs_empty_in.mp4";
  const std::filesystem::path fs_empty_out_path = "/tmp/vb09_fs_empty_out.mp4";
  std::filesystem::remove(fs_empty_in_path);
  std::filesystem::remove(fs_empty_out_path);
  if (!WriteBytes(fs_empty_in_path, "")) {
    std::cerr << "failed to write empty-file sample\n";
    return 1;
  }
  {
    const auto status = videobox::ApplyFaststart(fs_empty_in_path, fs_empty_out_path);
    if (status.ok() || status.code() != videobox::ErrorCode::kParseError ||
        status.message() != "failed to parse MP4 top-level boxes" ||
        std::filesystem::exists(fs_empty_out_path)) {
      std::cerr << "faststart on empty file did not return the expected error\n";
      return 1;
    }
  }

  // Faststart 回归用例 10：首个盒即非法 -> kParseError
  const std::filesystem::path fs_bad_first_in_path = "/tmp/vb09_fs_bad_first_in.mp4";
  const std::filesystem::path fs_bad_first_out_path = "/tmp/vb09_fs_bad_first_out.mp4";
  std::filesystem::remove(fs_bad_first_in_path);
  std::filesystem::remove(fs_bad_first_out_path);
  if (!WriteBytes(fs_bad_first_in_path, std::string("\x00\x00\x00\x04" "ftyp", 8))) {
    std::cerr << "failed to write invalid-first-box faststart sample\n";
    return 1;
  }
  {
    const auto status = videobox::ApplyFaststart(fs_bad_first_in_path, fs_bad_first_out_path);
    if (status.ok() || status.code() != videobox::ErrorCode::kParseError ||
        status.message() != "failed to parse MP4 top-level boxes" ||
        std::filesystem::exists(fs_bad_first_out_path)) {
      std::cerr << "faststart on invalid-first-box file did not return the expected error\n";
      return 1;
    }
  }

  // Faststart 回归用例 11：缺少 moov/mdat 原消息不变
  const std::filesystem::path fs_missing_moov_in_path = "/tmp/vb09_fs_missing_moov_in.mp4";
  const std::filesystem::path fs_missing_moov_out_path = "/tmp/vb09_fs_missing_moov_out.mp4";
  std::filesystem::remove(fs_missing_moov_in_path);
  std::filesystem::remove(fs_missing_moov_out_path);
  const std::string missing_moov_mp4 =
      MakeBox("ftyp", std::string("isom") + std::string(4, '\0')) +
      MakeBox("mdat", "0123456789abcdef") + fs_tail_junk;
  if (!WriteBytes(fs_missing_moov_in_path, missing_moov_mp4)) {
    std::cerr << "failed to write missing-moov sample\n";
    return 1;
  }
  {
    const auto status = videobox::ApplyFaststart(fs_missing_moov_in_path, fs_missing_moov_out_path);
    if (status.ok() || status.code() != videobox::ErrorCode::kUnsupportedFormat ||
        status.message() != "unsupported MP4/MOV file (missing moov or mdat)" ||
        std::filesystem::exists(fs_missing_moov_out_path)) {
      std::cerr << "faststart on missing-moov file did not return the expected error\n";
      return 1;
    }
  }

  // Faststart 回归用例 12：垃圾位于 mdat 与 moov 之间 -> 扫描停止按缺少 moov 处理
  const std::filesystem::path fs_junk_between_in_path = "/tmp/vb09_fs_junk_between_in.mp4";
  const std::filesystem::path fs_junk_between_out_path = "/tmp/vb09_fs_junk_between_out.mp4";
  std::filesystem::remove(fs_junk_between_in_path);
  std::filesystem::remove(fs_junk_between_out_path);
  const std::string junk_between_mp4 =
      MakeBox("ftyp", std::string("isom") + std::string(4, '\0')) +
      MakeBox("mdat", "0123456789abcdef") + fs_tail_junk + MakeBox("moov", "");
  if (!WriteBytes(fs_junk_between_in_path, junk_between_mp4)) {
    std::cerr << "failed to write garbage-between-mdat-and-moov sample\n";
    return 1;
  }
  {
    const auto status =
        videobox::ApplyFaststart(fs_junk_between_in_path, fs_junk_between_out_path);
    if (status.ok() || status.code() != videobox::ErrorCode::kUnsupportedFormat ||
        status.message() != "unsupported MP4/MOV file (missing moov or mdat)" ||
        std::filesystem::exists(fs_junk_between_out_path)) {
      std::cerr << "faststart on file with garbage between mdat and moov did not return the "
                   "expected error\n";
      return 1;
    }
  }

  // Faststart 回归用例 13：严格 API parse_top_level_boxes 未放宽
  const std::filesystem::path fs_strict_tail_path = "/tmp/vb09_fs_strict_tail.mp4";
  std::filesystem::remove(fs_strict_tail_path);
  if (!WriteBytes(fs_strict_tail_path, BuildFaststartMp4(old_chunk_offset) + fs_tail_junk)) {
    std::cerr << "failed to write trailing-invalid-box strict API sample\n";
    return 1;
  }
  {
    videobox::Parser parser(fs_strict_tail_path.string());
    if (!parser.open().ok()) {
      std::cerr << "failed to open trailing-invalid-box strict API sample\n";
      return 1;
    }
    std::vector<videobox::BoxHeader> boxes;
    const auto status = parser.parse_top_level_boxes(boxes);
    if (status.ok() || status.code() != videobox::ErrorCode::kParseError) {
      std::cerr << "parse_top_level_boxes trailing invalid box semantics were relaxed\n";
      return 1;
    }
  }

  std::cout << "videobox " << videobox::kVersion << " smoke test passed\n";
  return 0;
}
