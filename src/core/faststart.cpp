#include "videobox/faststart.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

#include "videobox/box.h"
#include "videobox/parser.h"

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

bool IsChunkOffsetContainer(const std::string& type) {
  return type == "trak" || type == "mdia" || type == "minf" || type == "stbl";
}

bool IsChunkOffsetInRange(std::uint64_t offset, std::uint64_t shift_start,
                          std::uint64_t shift_end) {
  return offset >= shift_start && offset < shift_end;
}

bool RewriteStco(Parser& parser, std::vector<char>& moov_data, std::uint64_t moov_offset,
                 BoxHeader& box, std::uint64_t shift_start, std::uint64_t shift_end,
                 std::uint64_t shift) {
  if (box.data_size < 8) {
    return false;
  }
  std::vector<std::uint32_t> offsets;
  if (!parser.parse_stco(box, offsets).ok()) {
    return false;
  }
  for (std::size_t i = 0; i < offsets.size(); ++i) {
    const std::uint64_t offset = offsets[i];
    if (!IsChunkOffsetInRange(offset, shift_start, shift_end)) {
      continue;
    }
    const std::uint64_t shifted = offset + shift;
    if (shifted > 0xFFFFFFFFull) {
      return false;
    }
    const std::uint64_t entry_offset =
        box.data_start + 8 + static_cast<std::uint64_t>(i) * 4 - moov_offset;
    if (!parser.write_u32(moov_data, entry_offset, static_cast<std::uint32_t>(shifted)).ok()) {
      return false;
    }
  }
  return true;
}

bool RewriteCo64(Parser& parser, std::vector<char>& moov_data, std::uint64_t moov_offset,
                 BoxHeader& box, std::uint64_t shift_start, std::uint64_t shift_end,
                 std::uint64_t shift) {
  if (box.data_size < 8) {
    return false;
  }
  std::vector<std::uint64_t> offsets;
  if (!parser.parse_co64(box, offsets).ok()) {
    return false;
  }
  for (std::size_t i = 0; i < offsets.size(); ++i) {
    const std::uint64_t offset = offsets[i];
    if (!IsChunkOffsetInRange(offset, shift_start, shift_end)) {
      continue;
    }
    const std::uint64_t shifted = offset + shift;
    if (shifted < offset) {
      return false;
    }
    const std::uint64_t entry_offset =
        box.data_start + 8 + static_cast<std::uint64_t>(i) * 8 - moov_offset;
    if (!parser.write_u64(moov_data, entry_offset, shifted).ok()) {
      return false;
    }
  }
  return true;
}

// 递归重写 moov 内所有 stco/co64 的 chunk 偏移。
bool RewriteChunkOffsets(Parser& parser, std::vector<char>& moov_data, std::uint64_t moov_offset,
                         BoxHeader& parent, std::uint64_t shift_start, std::uint64_t shift_end,
                         std::uint64_t shift) {
  const std::uint64_t children_end = parent.data_start + parent.data_size;
  std::vector<BoxHeader> children;
  if (!parser.parse_box_headers(parent.data_start, children_end, children).ok()) {
    return false;
  }
  std::uint64_t cursor = parent.data_start;
  for (BoxHeader& box : children) {
    if (box.type == "stco") {
      if (!RewriteStco(parser, moov_data, moov_offset, box, shift_start, shift_end, shift)) {
        return false;
      }
    } else if (box.type == "co64") {
      if (!RewriteCo64(parser, moov_data, moov_offset, box, shift_start, shift_end, shift)) {
        return false;
      }
    } else if (IsChunkOffsetContainer(box.type)) {
      if (!RewriteChunkOffsets(parser, moov_data, moov_offset, box, shift_start, shift_end,
                               shift)) {
        return false;
      }
    }
    cursor = box.data_start + box.data_size;
  }
  // 子盒必须恰好消费完父盒数据区，尾部残余或畸形中断视为结构异常
  return cursor == children_end;
}

}  // namespace

Status ApplyFaststart(const std::filesystem::path& input, const std::filesystem::path& output,
                      const FaststartOptions& options) {
  std::error_code ec;
  if (!std::filesystem::exists(input, ec)) {
    return Status::Error(ErrorCode::kIoError, "input file does not exist: " + input.string());
  }

  const auto input_path = std::filesystem::weakly_canonical(input, ec);
  ec.clear();
  const auto output_path = std::filesystem::weakly_canonical(output, ec);
  if (!input_path.empty() && !output_path.empty() && input_path == output_path) {
    return Status::Error(ErrorCode::kInvalidArgument,
                         "output file must not be the same as input file");
  }
  if (std::filesystem::exists(output, ec) && !options.overwrite) {
    return Status::Error(ErrorCode::kInvalidArgument,
                         "output file already exists: " + output.string());
  }

  std::ifstream in(input, std::ios::binary);
  if (!in) {
    return Status::Error(ErrorCode::kIoError, "failed to open input file: " + input.string());
  }
  const std::uint64_t file_size = std::filesystem::file_size(input, ec);
  if (ec) {
    return Status::Error(ErrorCode::kIoError, "failed to read file size: " + input.string());
  }

  Parser parser(input.string());
  const Status open_status = parser.open();
  if (!open_status.ok()) {
    return open_status;
  }

  std::vector<BoxHeader> boxes;
  // 宽松扫描容忍尾部非盒子数据，与 probe/cover 保持一致；空结果视为首个盒头不可用
  const Status boxes_status = parser.parse_box_headers(boxes);
  if (!boxes_status.ok() || boxes.empty()) {
    return Status::Error(ErrorCode::kParseError, "failed to parse MP4 top-level boxes");
  }

  const BoxHeader* moov = nullptr;
  const BoxHeader* mdat = nullptr;
  for (const auto& box : boxes) {
    if (box.type == "moov" && moov == nullptr) {
      moov = &box;
    } else if (box.type == "mdat" && mdat == nullptr) {
      mdat = &box;
    }
  }
  if (moov == nullptr || mdat == nullptr) {
    return Status::Error(ErrorCode::kUnsupportedFormat,
                         "unsupported MP4/MOV file (missing moov or mdat)");
  }
  const std::uint64_t moov_size = moov->header_size + moov->data_size;
  if (moov_size < 8 || moov_size > kMaxMoovSize) {
    return Status::Error(ErrorCode::kParseError, "invalid moov box size");
  }

  // 已经是 faststart 布局，直接原样复制。
  if (moov->offset < mdat->offset) {
    std::ofstream out(output, std::ios::binary | std::ios::trunc);
    if (!out) {
      return Status::Error(ErrorCode::kIoError, "failed to open output file: " + output.string());
    }
    if (!CopyRange(in, out, 0, file_size)) {
      out.close();
      std::filesystem::remove(output, ec);
      return Status::Error(ErrorCode::kIoError, "failed to write output file: " + output.string());
    }
    out.close();
    return Status::Ok();
  }

  std::vector<char> moov_data;
  if (!parser.read_range(moov->offset, moov_size, moov_data).ok()) {
    return Status::Error(ErrorCode::kIoError, "failed to read moov box");
  }

  // moov 被整体前移到 mdat 之前，位于 [mdat, moov) 区域的数据整体后移 moov_size。
  BoxHeader moov_box = *moov;
  if (!RewriteChunkOffsets(parser, moov_data, moov->offset, moov_box, mdat->offset, moov->offset,
                           moov_size)) {
    return Status::Error(ErrorCode::kUnsupportedFormat,
                         "failed to rewrite chunk offset table "
                         "(invalid structure or offset exceeds 32-bit range)");
  }

  const std::uint64_t moov_end = moov->offset + moov_size;
  std::ofstream out(output, std::ios::binary | std::ios::trunc);
  if (!out) {
    return Status::Error(ErrorCode::kIoError, "failed to open output file: " + output.string());
  }

  bool ok = CopyRange(in, out, 0, mdat->offset);
  if (ok) {
    out.write(moov_data.data(), static_cast<std::streamsize>(moov_data.size()));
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
    return Status::Error(ErrorCode::kIoError, "failed to write output file: " + output.string());
  }

  return Status::Ok();
}

Status ApplyFaststart(const std::uint8_t* data, std::size_t size,
                      std::vector<std::uint8_t>& output) {
  if (data == nullptr && size != 0) {
    return Status::Error(ErrorCode::kInvalidArgument, "input buffer is null");
  }
  Parser parser(data, size);
  const Status open_status = parser.open();
  if (!open_status.ok()) {
    return open_status;
  }

  std::vector<BoxHeader> boxes;
  // Lenient scan: tolerate trailing non-box data, matching probe/cover.
  const Status boxes_status = parser.parse_box_headers(boxes);
  if (!boxes_status.ok() || boxes.empty()) {
    return Status::Error(ErrorCode::kParseError, "failed to parse MP4 top-level boxes");
  }

  const BoxHeader* moov = nullptr;
  const BoxHeader* mdat = nullptr;
  for (const auto& box : boxes) {
    if (box.type == "moov" && moov == nullptr) {
      moov = &box;
    } else if (box.type == "mdat" && mdat == nullptr) {
      mdat = &box;
    }
  }
  if (moov == nullptr || mdat == nullptr) {
    return Status::Error(ErrorCode::kUnsupportedFormat,
                         "unsupported MP4/MOV file (missing moov or mdat)");
  }
  const std::uint64_t moov_size = moov->header_size + moov->data_size;
  if (moov_size < 8 || moov_size > kMaxMoovSize) {
    return Status::Error(ErrorCode::kParseError, "invalid moov box size");
  }

  const std::uint64_t file_size = static_cast<std::uint64_t>(size);
  if (moov->offset < mdat->offset) {
    output.assign(data, data + size);
    return Status::Ok();
  }

  std::vector<char> moov_data;
  const Status read_status = parser.read_range(moov->offset, moov_size, moov_data);
  if (!read_status.ok()) {
    return read_status;
  }

  BoxHeader moov_box = *moov;
  if (!RewriteChunkOffsets(parser, moov_data, moov->offset, moov_box, mdat->offset, moov->offset,
                           moov_size)) {
    return Status::Error(ErrorCode::kUnsupportedFormat,
                         "failed to rewrite chunk offset table "
                         "(invalid structure or offset exceeds 32-bit range)");
  }

  const std::uint64_t moov_end = moov->offset + moov_size;
  output.clear();
  output.reserve(size);
  output.insert(output.end(), data, data + mdat->offset);
  output.insert(output.end(), reinterpret_cast<const std::uint8_t*>(moov_data.data()),
                reinterpret_cast<const std::uint8_t*>(moov_data.data()) + moov_data.size());
  output.insert(output.end(), data + mdat->offset, data + moov->offset);
  output.insert(output.end(), data + moov_end, data + file_size);
  return Status::Ok();
}

}  // namespace videobox
