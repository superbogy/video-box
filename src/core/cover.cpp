#include "videobox/cover.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "videobox/box.h"
#include "videobox/parser.h"

namespace videobox {
namespace {

const std::uint64_t kMaxMoovSize = 512ull * 1024 * 1024;

const char* MimeTypeFor(std::uint32_t data_type) {
  switch (data_type) {
    case 13:
      return "image/jpeg";
    case 14:
      return "image/png";
    case 27:
      return "image/bmp";
    case 12:
      return "image/gif";
    default:
      return nullptr;
  }
}

std::uint64_t BoxTotalSize(const BoxHeader& box) {
  return box.header_size + box.data_size;
}

// 从 covr 的 data 子盒中取出图片字节；解析错误按“未找到”处理。
bool ExtractFromData(Parser& parser, BoxHeader& data, CoverImage& cover) {
  if (data.data_size < 8) {
    return false;
  }
  std::uint32_t raw_type = 0;
  if (!parser.read_u32(data.data_start, raw_type).ok()) {
    return false;
  }
  const char* mime = MimeTypeFor(raw_type & 0x00FFFFFFu);
  if (mime == nullptr) {
    return false;
  }
  const std::uint64_t value_size = data.data_size - 8;
  if (value_size == 0) {
    return false;
  }
  std::vector<char> bytes;
  if (!parser.read_range(data.data_start + 8, value_size, bytes).ok()) {
    return false;
  }
  cover.mime_type = mime;
  cover.data.clear();
  cover.data.reserve(bytes.size());
  for (const char byte : bytes) {
    cover.data.push_back(static_cast<std::uint8_t>(byte));
  }
  return true;
}

bool ExtractFromCovr(Parser& parser, BoxHeader& covr, CoverImage& cover) {
  std::vector<BoxHeader> data_boxes;
  if (!parser.find_children(covr, "data", data_boxes).ok()) {
    return false;
  }
  for (BoxHeader& data : data_boxes) {
    if (ExtractFromData(parser, data, cover)) {
      return true;
    }
  }
  return false;
}

bool ExtractFromIlst(Parser& parser, BoxHeader& ilst, CoverImage& cover) {
  std::optional<BoxHeader> covr;
  if (!parser.find_child(ilst, "covr", covr).ok() || !covr.has_value()) {
    return false;
  }
  return ExtractFromCovr(parser, *covr, cover);
}

bool ExtractFromMeta(Parser& parser, BoxHeader meta, CoverImage& cover) {
  if (meta.data_size < 8) {
    return false;
  }
  // meta 是 full box：标准形式子盒从 payload + 4 开始，未找到再回退原 payload
  BoxHeader full_box = meta;
  full_box.data_start += 4;
  full_box.data_size -= 4;
  std::optional<BoxHeader> ilst;
  if (!parser.find_child(full_box, "ilst", ilst).ok()) {
    return false;
  }
  if (!ilst.has_value()) {
    if (!parser.find_child(meta, "ilst", ilst).ok() || !ilst.has_value()) {
      return false;
    }
  }
  return ExtractFromIlst(parser, *ilst, cover);
}

bool ExtractFromUdta(Parser& parser, BoxHeader& udta, CoverImage& cover) {
  std::vector<BoxHeader> metas;
  if (!parser.find_children(udta, "meta", metas).ok()) {
    return false;
  }
  for (BoxHeader& meta : metas) {
    if (ExtractFromMeta(parser, meta, cover)) {
      return true;
    }
  }
  return false;
}

Status ExtractCoverWithParser(Parser& parser, CoverImage& cover) {
  std::vector<BoxHeader> boxes;
  // 宽松扫描：容忍尾部非盒子数据（与 probe 一致）；boxes 为空说明首个盒头不可用，防过度宽松
  const Status boxes_status = parser.parse_box_headers(boxes);
  if (!boxes_status.ok() || boxes.empty()) {
    return Status::Error(ErrorCode::kParseError, "failed to parse MP4 top-level boxes");
  }

  const BoxHeader* moov = nullptr;
  for (const auto& box : boxes) {
    if (box.type == "moov") {
      moov = &box;
      break;
    }
  }
  if (moov == nullptr) {
    return Status::Error(ErrorCode::kUnsupportedFormat,
                         "unsupported MP4/MOV file (missing moov)");
  }
  if (BoxTotalSize(*moov) < 8 || BoxTotalSize(*moov) > kMaxMoovSize) {
    return Status::Error(ErrorCode::kParseError, "invalid moov box size");
  }

  std::vector<BoxHeader> moov_children;
  if (parser
          .parse_box_headers(moov->data_start, moov->data_start + moov->data_size, moov_children)
          .ok()) {
    for (BoxHeader& child : moov_children) {
      bool found = false;
      if (child.type == "udta") {
        found = ExtractFromUdta(parser, child, cover);
      } else if (child.type == "meta") {
        found = ExtractFromMeta(parser, child, cover);
      }
      if (found) {
        return Status::Ok();
      }
    }
  }

  return Status::Error(ErrorCode::kUnsupportedFormat, "no embedded cover in file");
}

}  // namespace

Status ExtractCover(const std::filesystem::path& input, CoverImage& cover) {
  Parser parser(input.string());
  const Status open_status = parser.open();
  if (!open_status.ok()) {
    return open_status;
  }
  return ExtractCoverWithParser(parser, cover);
}

Status ExtractCover(const std::uint8_t* data, std::size_t size, CoverImage& cover) {
  if (data == nullptr && size != 0) {
    return Status::Error(ErrorCode::kInvalidArgument, "input buffer is null");
  }
  Parser parser(data, size);
  const Status open_status = parser.open();
  if (!open_status.ok()) {
    return open_status;
  }
  return ExtractCoverWithParser(parser, cover);
}

}  // namespace videobox
