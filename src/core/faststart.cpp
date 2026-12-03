#include "videobox/faststart.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <vector>

#include "mp4.h"

namespace videobox {
namespace {

constexpr std::uint64_t kCopyBufferSize = 1 << 20;
constexpr std::uint64_t kMaxMoovSize = 512ull * 1024 * 1024;

bool CopyRange(std::ifstream& in, std::ofstream& out, std::uint64_t offset,
               std::uint64_t length) {
  in.clear();
  in.seekg(static_cast<std::streamoff>(offset));
  std::vector<char> buffer(kCopyBufferSize);
  while (length > 0) {
    const auto chunk = std::min<std::uint64_t>(length, buffer.size());
    if (!in.read(buffer.data(), static_cast<std::streamsize>(chunk))) {
      return false;
    }
    if (!out.write(buffer.data(), static_cast<std::streamsize>(chunk))) {
      return false;
    }
    length -= chunk;
  }
  return true;
}

bool IsChunkOffsetContainer(std::uint32_t type) {
  return type == mp4::FourCC('t', 'r', 'a', 'k') || type == mp4::FourCC('m', 'd', 'i', 'a') ||
         type == mp4::FourCC('m', 'i', 'n', 'f') || type == mp4::FourCC('s', 't', 'b', 'l');
}

bool IsChunkOffsetInRange(std::uint64_t offset, std::uint64_t shift_start,
                          std::uint64_t shift_end) {
  return offset >= shift_start && offset < shift_end;
}

bool RewriteStco(std::uint8_t* data, std::uint64_t size, std::uint64_t shift_start,
                 std::uint64_t shift_end, std::uint64_t shift) {
  if (size < 8) {
    return false;
  }
  const std::uint32_t count = mp4::ReadU32(data + 4);
  if (size < 8 + static_cast<std::uint64_t>(count) * 4) {
    return false;
  }
  for (std::uint32_t i = 0; i < count; ++i) {
    std::uint8_t* entry = data + 8 + static_cast<std::uint64_t>(i) * 4;
    const std::uint64_t offset = mp4::ReadU32(entry);
    if (!IsChunkOffsetInRange(offset, shift_start, shift_end)) {
      continue;
    }
    const std::uint64_t shifted = offset + shift;
    if (shifted > 0xFFFFFFFFull) {
      return false;
    }
    mp4::WriteU32(entry, static_cast<std::uint32_t>(shifted));
  }
  return true;
}

bool RewriteCo64(std::uint8_t* data, std::uint64_t size, std::uint64_t shift_start,
                 std::uint64_t shift_end, std::uint64_t shift) {
  if (size < 8) {
    return false;
  }
  const std::uint32_t count = mp4::ReadU32(data + 4);
  if (size < 8 + static_cast<std::uint64_t>(count) * 8) {
    return false;
  }
  for (std::uint32_t i = 0; i < count; ++i) {
    std::uint8_t* entry = data + 8 + static_cast<std::uint64_t>(i) * 8;
    const std::uint64_t offset = mp4::ReadU64(entry);
    if (!IsChunkOffsetInRange(offset, shift_start, shift_end)) {
      continue;
    }
    const std::uint64_t shifted = offset + shift;
    if (shifted < offset) {
      return false;
    }
    mp4::WriteU64(entry, shifted);
  }
  return true;
}

// 递归重写 moov 内所有 stco/co64 的 chunk 偏移。
bool RewriteChunkOffsets(std::uint8_t* data, std::uint64_t size, std::uint64_t shift_start,
                         std::uint64_t shift_end, std::uint64_t shift) {
  std::uint8_t* cursor = data;
  std::uint8_t* end = data + size;
  mp4::BoxView box;
  while (mp4::NextBox(cursor, end, box)) {
    if (box.type == mp4::FourCC('s', 't', 'c', 'o')) {
      if (!RewriteStco(box.payload, box.payload_size, shift_start, shift_end, shift)) {
        return false;
      }
    } else if (box.type == mp4::FourCC('c', 'o', '6', '4')) {
      if (!RewriteCo64(box.payload, box.payload_size, shift_start, shift_end, shift)) {
        return false;
      }
    } else if (IsChunkOffsetContainer(box.type)) {
      if (!RewriteChunkOffsets(box.payload, box.payload_size, shift_start, shift_end, shift)) {
        return false;
      }
    }
  }
  return cursor == end;
}

}  // namespace

Status ApplyFaststart(const std::filesystem::path& input, const std::filesystem::path& output,
                      const FaststartOptions& options) {
  std::error_code ec;
  if (!std::filesystem::exists(input, ec)) {
    return Status::Error(ErrorCode::kIoError, "输入文件不存在: " + input.string());
  }

  const auto input_path = std::filesystem::weakly_canonical(input, ec);
  ec.clear();
  const auto output_path = std::filesystem::weakly_canonical(output, ec);
  if (!input_path.empty() && !output_path.empty() && input_path == output_path) {
    return Status::Error(ErrorCode::kInvalidArgument, "输出文件不能与输入文件相同");
  }
  if (std::filesystem::exists(output, ec) && !options.overwrite) {
    return Status::Error(ErrorCode::kInvalidArgument, "输出文件已存在: " + output.string());
  }

  std::ifstream in(input, std::ios::binary);
  if (!in) {
    return Status::Error(ErrorCode::kIoError, "无法打开输入文件: " + input.string());
  }
  const std::uint64_t file_size = std::filesystem::file_size(input, ec);
  if (ec) {
    return Status::Error(ErrorCode::kIoError, "无法读取文件大小: " + input.string());
  }

  std::vector<mp4::StreamBox> boxes;
  if (!mp4::ListTopLevelBoxes(in, file_size, boxes)) {
    return Status::Error(ErrorCode::kParseError, "无法解析 MP4 顶层盒子结构");
  }

  const mp4::StreamBox* moov = nullptr;
  const mp4::StreamBox* mdat = nullptr;
  for (const auto& box : boxes) {
    if (box.type == mp4::FourCC('m', 'o', 'o', 'v') && moov == nullptr) {
      moov = &box;
    } else if (box.type == mp4::FourCC('m', 'd', 'a', 't') && mdat == nullptr) {
      mdat = &box;
    }
  }
  if (moov == nullptr || mdat == nullptr) {
    return Status::Error(ErrorCode::kUnsupportedFormat,
                         "不是受支持的 MP4/MOV 文件（缺少 moov 或 mdat）");
  }
  if (moov->size < 8 || moov->size > kMaxMoovSize) {
    return Status::Error(ErrorCode::kParseError, "moov 盒子大小异常");
  }

  // 已经是 faststart 布局，直接原样复制。
  if (moov->offset < mdat->offset) {
    std::ofstream out(output, std::ios::binary | std::ios::trunc);
    if (!out) {
      return Status::Error(ErrorCode::kIoError, "无法写入输出文件: " + output.string());
    }
    if (!CopyRange(in, out, 0, file_size)) {
      out.close();
      std::filesystem::remove(output, ec);
      return Status::Error(ErrorCode::kIoError, "写入输出文件失败: " + output.string());
    }
    out.close();
    return Status::Ok();
  }

  std::vector<std::uint8_t> moov_data(static_cast<std::size_t>(moov->size));
  in.clear();
  in.seekg(static_cast<std::streamoff>(moov->offset));
  if (!in.read(reinterpret_cast<char*>(moov_data.data()),
               static_cast<std::streamsize>(moov_data.size()))) {
    return Status::Error(ErrorCode::kIoError, "读取 moov 盒子失败");
  }

  // moov 被整体前移到 mdat 之前，位于 [mdat, moov) 区域的数据整体后移 moov->size。
  if (!RewriteChunkOffsets(moov_data.data() + moov->header_size,
                           moov_data.size() - moov->header_size, mdat->offset, moov->offset,
                           moov->size)) {
    return Status::Error(ErrorCode::kUnsupportedFormat,
                         "无法重写 chunk 偏移表（结构异常或偏移超出 32 位范围）");
  }

  const std::uint64_t moov_end = moov->offset + moov->size;
  std::ofstream out(output, std::ios::binary | std::ios::trunc);
  if (!out) {
    return Status::Error(ErrorCode::kIoError, "无法写入输出文件: " + output.string());
  }

  bool ok = CopyRange(in, out, 0, mdat->offset);
  if (ok) {
    out.write(reinterpret_cast<const char*>(moov_data.data()),
              static_cast<std::streamsize>(moov_data.size()));
    ok = !out.fail();
  }
  if (ok) {
    ok = CopyRange(in, out, mdat->offset, moov->offset - mdat->offset);
  }
  if (ok) {
    ok = CopyRange(in, out, moov_end, file_size - moov_end);
  }
  out.close();
  if (!ok) {
    std::filesystem::remove(output, ec);
    return Status::Error(ErrorCode::kIoError, "写入输出文件失败: " + output.string());
  }

  return Status::Ok();
}

}  // namespace videobox
