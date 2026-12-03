#include "videobox/cover.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "mp4.h"

namespace videobox {
namespace {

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

// 从 covr 盒子中取出第一张可识别的图片。
bool ExtractFromCovr(std::uint8_t* covr, std::uint64_t size, CoverImage& cover) {
  std::uint8_t* cursor = covr;
  std::uint8_t* end = covr + size;
  mp4::BoxView box;
  while (mp4::NextBox(cursor, end, box)) {
    if (box.type != mp4::FourCC('d', 'a', 't', 'a') || box.payload_size < 8) {
      continue;
    }
    const auto data_type = mp4::ReadU32(box.payload) & 0x00FFFFFFu;
    const char* mime = MimeTypeFor(data_type);
    if (mime == nullptr) {
      continue;
    }
    const std::uint64_t value_size = box.payload_size - 8;
    if (value_size == 0) {
      continue;
    }
    const std::uint8_t* value = box.payload + 8;
    cover.mime_type = mime;
    cover.data.assign(value, value + value_size);
    return true;
  }
  return false;
}

bool ExtractFromIlst(std::uint8_t* ilst, std::uint64_t size, CoverImage& cover) {
  mp4::BoxView covr;
  if (!mp4::FindBox(ilst, size, mp4::FourCC('c', 'o', 'v', 'r'), covr)) {
    return false;
  }
  return ExtractFromCovr(covr.payload, covr.payload_size, cover);
}

bool ExtractFromMeta(std::uint8_t* meta, std::uint64_t size, CoverImage& cover) {
  if (size < 8) {
    return false;
  }
  mp4::BoxView ilst;
  if (mp4::FindBox(meta + 4, size - 4, mp4::FourCC('i', 'l', 's', 't'), ilst) ||
      mp4::FindBox(meta, size, mp4::FourCC('i', 'l', 's', 't'), ilst)) {
    return ExtractFromIlst(ilst.payload, ilst.payload_size, cover);
  }
  return false;
}

bool ExtractFromUdta(std::uint8_t* udta, std::uint64_t size, CoverImage& cover) {
  std::uint8_t* cursor = udta;
  std::uint8_t* end = udta + size;
  mp4::BoxView box;
  while (mp4::NextBox(cursor, end, box)) {
    if (box.type == mp4::FourCC('m', 'e', 't', 'a') &&
        ExtractFromMeta(box.payload, box.payload_size, cover)) {
      return true;
    }
  }
  return false;
}

}  // namespace

Status ExtractCover(const std::filesystem::path& input, CoverImage& cover) {
  std::ifstream file(input, std::ios::binary);
  if (!file) {
    return Status::Error(ErrorCode::kIoError, "无法打开输入文件: " + input.string());
  }

  std::error_code ec;
  const std::uint64_t file_size = std::filesystem::file_size(input, ec);
  if (ec) {
    return Status::Error(ErrorCode::kIoError, "无法读取文件大小: " + input.string());
  }

  std::vector<mp4::StreamBox> boxes;
  if (!mp4::ListTopLevelBoxes(file, file_size, boxes)) {
    return Status::Error(ErrorCode::kParseError, "无法解析 MP4 顶层盒子结构");
  }

  const mp4::StreamBox* moov = nullptr;
  for (const auto& box : boxes) {
    if (box.type == mp4::FourCC('m', 'o', 'o', 'v')) {
      moov = &box;
      break;
    }
  }
  if (moov == nullptr) {
    return Status::Error(ErrorCode::kUnsupportedFormat,
                         "不是受支持的 MP4/MOV 文件（缺少 moov）");
  }
  if (moov->size < 8 || moov->size > 512ull * 1024 * 1024) {
    return Status::Error(ErrorCode::kParseError, "moov 盒子大小异常");
  }

  std::vector<std::uint8_t> moov_data(static_cast<std::size_t>(moov->size));
  file.clear();
  file.seekg(static_cast<std::streamoff>(moov->offset));
  if (!file.read(reinterpret_cast<char*>(moov_data.data()),
                 static_cast<std::streamsize>(moov_data.size()))) {
    return Status::Error(ErrorCode::kIoError, "读取 moov 盒子失败");
  }

  std::uint8_t* cursor = moov_data.data() + moov->header_size;
  std::uint8_t* end = moov_data.data() + moov_data.size();
  mp4::BoxView box;
  while (mp4::NextBox(cursor, end, box)) {
    bool found = false;
    if (box.type == mp4::FourCC('u', 'd', 't', 'a')) {
      found = ExtractFromUdta(box.payload, box.payload_size, cover);
    } else if (box.type == mp4::FourCC('m', 'e', 't', 'a')) {
      found = ExtractFromMeta(box.payload, box.payload_size, cover);
    }
    if (found) {
      return Status::Ok();
    }
  }

  return Status::Error(ErrorCode::kUnsupportedFormat, "文件中没有内嵌封面");
}

}  // namespace videobox
