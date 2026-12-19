#include "videobox/parser.h"
#include "videobox/box.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>

#include <optional>
#include <string>
#include <utility>
#include <vector>
#include <cmath>
#include <numeric>
#include <unordered_set>

namespace videobox {

namespace {
/** stsd 中属于解码配置的子 Box */
const std::unordered_set<std::string> kCodecConfigBoxes = {
    "avcC", "hvcC", "vpcC", "av1C", "esds", "dOps", "dac3", "dec3", "dfLa"};

std::string BoxRangeMessage(const std::string& input, const char* box_type,
                            uint64_t data_start, uint64_t file_size) {
  return "box data range out of bounds: " + std::string(box_type) + " in file " + input +
         " at offset " + std::to_string(data_start) + ", file size " + std::to_string(file_size);
}

// BoxHeader::size 为 uint32_t，超过 UINT32_MAX 时饱和写入；下游统一用 header_size + data_size
uint32_t ClampToU32(uint64_t value) {
  return value > 0xFFFFFFFFull ? 0xFFFFFFFFu : static_cast<uint32_t>(value);
}

uint32_t ReadBigEndianU32(const char* bytes) {
  const auto* p = reinterpret_cast<const uint8_t*>(bytes);
  return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
         (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
}

uint64_t ReadBigEndianU64(const char* bytes) {
  const auto* p = reinterpret_cast<const uint8_t*>(bytes);
  return (static_cast<uint64_t>(p[0]) << 56) | (static_cast<uint64_t>(p[1]) << 48) |
         (static_cast<uint64_t>(p[2]) << 40) | (static_cast<uint64_t>(p[3]) << 32) |
         (static_cast<uint64_t>(p[4]) << 24) | (static_cast<uint64_t>(p[5]) << 16) |
         (static_cast<uint64_t>(p[6]) << 8) | static_cast<uint64_t>(p[7]);
}
}  // namespace

Parser::Parser(std::string input) : input_(std::move(input)) {}

Parser::Parser(const uint8_t* data, std::size_t size, std::string label)
    : input_(std::move(label)), memory_source_(true) {
  if (data != nullptr && size != 0) {
    const char* bytes = reinterpret_cast<const char*>(data);
    memory_.assign(bytes, bytes + size);
  }
}

void Parser::SetError(ErrorCode code, const std::string& message) {
  if (error_.ok()) {
    error_ = Status::Error(code, message);
  }
}

std::string Parser::RangeErrorMessage(uint64_t offset, std::size_t len) const {
  return "read out of bounds: file " + input_ + " offset " + std::to_string(offset) +
         " length " + std::to_string(len) + " (prefetch block start " +
         std::to_string(block_.start) + ", block size " + std::to_string(block_.data.size()) +
         ")";
}

Status Parser::open() {
  if (!error_.ok()) {
    return error_;
  }
  if (memory_source_) {
    file_size_ = memory_.size();
    return Status::Ok();
  }
  if (file_.is_open()) {
    return Status::Ok();
  }
  // 必须显式带 in：显式传入 mode 会覆盖 fstream 的默认 in|out
  file_.open(input_, std::ios::in | std::ios::binary);
  if (!file_) {
    SetError(ErrorCode::kIoError, "failed to open input file: " + input_);
    return error_;
  }
  // tellg 只有在文件末尾才能拿到文件大小
  file_.seekg(0, std::ios::end);
  const std::streamoff end = file_.tellg();
  if (end < 0) {
    SetError(ErrorCode::kIoError, "failed to read file size: " + input_);
    return error_;
  }
  file_size_ = static_cast<uint64_t>(end);
  file_.seekg(0, std::ios::beg);
  return Status::Ok();
}

void Parser::close() {
  if (!memory_source_) {
    file_.close();
  }
}

std::vector<char> Parser::read_at(uint64_t offset, std::size_t len) {
  if (!error_.ok()) {
    return {};
  }
  if (memory_source_) {
    if (offset >= file_size_) {
      return {};
    }
    const uint64_t available = file_size_ - offset;
    const std::size_t read_len = static_cast<std::size_t>(std::min<uint64_t>(len, available));
    return std::vector<char>(memory_.begin() + static_cast<std::ptrdiff_t>(offset),
                             memory_.begin() + static_cast<std::ptrdiff_t>(offset + read_len));
  }
  if (!file_.is_open()) {
    SetError(ErrorCode::kIoError, "file is not open: " + input_);
    return {};
  }
  std::size_t read_len = offset + len > file_size_ ? file_size_ - offset : len;
  std::vector<char> buf(read_len);
  file_.clear();
  file_.seekg(offset, std::ios::beg);
  file_.read(buf.data(), static_cast<std::streamsize>(read_len));

  return buf;
}

void Parser::prefetch(uint64_t offset, std::size_t len) {
  if (!error_.ok()) {
    return;
  }
  if (offset < 0 || len <= 0 || offset >= file_size_) {
    return;
  }
  uint64_t size = std::min<uint64_t>(len, file_size_ - offset);
  std::vector<char> buf = read_at(offset, size);
  block_.start = offset;
  block_.data = std::move(buf);
}

std::vector<char> Parser::read_bytes(uint64_t offset, std::size_t len) {
  if (!error_.ok()) {
    return {};
  }
  if (offset < 0 || len <= 0 || offset >= file_size_) {
    SetError(ErrorCode::kParseError, RangeErrorMessage(offset, len));
    return {};
  }
  uint64_t rel = offset - block_.start;
  if (rel < 0 || rel + len > block_.data.size()) {
    SetError(ErrorCode::kParseError, RangeErrorMessage(offset, len));
    return {};
  }

  return std::vector<char>(block_.data.begin() + rel, block_.data.begin() + rel + len);
}

uint8_t Parser::read_uint8(uint64_t offset) {
  const std::vector<char> buf = read_bytes(offset, 1);
  if (buf.size() != 1) {
    return 0;
  }
  return static_cast<uint8_t>(buf[0]);
}

uint16_t Parser::read_uint16(uint64_t offset) {
  const std::vector<char> buf = read_bytes(offset, 2);
  if (buf.size() != 2) {
    return 0;
  }
  return static_cast<uint16_t>(static_cast<uint32_t>(static_cast<uint8_t>(buf[0])) * 0x100 +
                               static_cast<uint32_t>(static_cast<uint8_t>(buf[1])));
}

uint32_t Parser::read_uint32(uint64_t offset) {
  const std::vector<char> buf = read_bytes(offset, 4);
  if (buf.size() != 4) {
    return 0;
  }
  return static_cast<uint32_t>(static_cast<uint8_t>(buf[0])) * 0x1000000 +
         static_cast<uint32_t>(static_cast<uint8_t>(buf[1])) * 0x10000 +
         static_cast<uint32_t>(static_cast<uint8_t>(buf[2])) * 0x100 +
         static_cast<uint32_t>(static_cast<uint8_t>(buf[3]));
}

uint64_t Parser::read_uint64(uint64_t offset) {
  if (!error_.ok()) {
    return 0;
  }
  // 前置校验一次，避免 read_bytes 内部反复检查
  if (offset > file_size_ || file_size_ - offset < 8) {
    SetError(ErrorCode::kParseError, RangeErrorMessage(offset, 8));
    return 0;
  }
  if (offset < block_.start || offset - block_.start + 8 > block_.data.size()) {
    SetError(ErrorCode::kParseError, RangeErrorMessage(offset, 8));
    return 0;
  }

  const uint8_t* p = reinterpret_cast<const uint8_t*>(block_.data.data()) +
                     (offset - block_.start);

  // Big-Endian 手工组装（若协议是小端，去掉 reverse 即可）
  return (uint64_t(p[0]) << 56) | (uint64_t(p[1]) << 48) | (uint64_t(p[2]) << 40) |
         (uint64_t(p[3]) << 32) | (uint64_t(p[4]) << 24) | (uint64_t(p[5]) << 16) |
         (uint64_t(p[6]) << 8) | uint64_t(p[7]);
}

int16_t Parser::read_int16(uint64_t offset) {
  uint16_t value = read_uint16(offset);
  return value >= 0x8000 ? value - 0x10000 : value;
}

int32_t Parser::read_int32(uint64_t offset) {
  uint32_t value = read_uint32(offset);
  return value >= 0x80000000 ? value - 0x100000000 : value;
}

std::string Parser::read_four_char_code(uint64_t offset) {
  std::vector<char> buf = read_bytes(offset, 4);
  if (buf.size() != 4) {
    return "";
  }
  return std::string(buf.begin(), buf.end());
}

std::string Parser::decode_language(uint16_t lang) {
  // mdhd language：3 个 5 bit 字符，各自加 0x60 还原为 ASCII（如 21956 → "und"）
  char code[3] = {
      static_cast<char>(((lang >> 10) & 0x1f) + 0x60),
      static_cast<char>(((lang >> 5) & 0x1f) + 0x60),
      static_cast<char>((lang & 0x1f) + 0x60),
  };
  return std::string(code, sizeof(code));
}

std::string Parser::read_cstring(uint64_t offset, uint64_t max_len) {
  if (!error_.ok()) {
    return "";
  }
  const uint64_t end = std::min(offset + max_len, file_size_);
  if (end <= offset) {
    return "";
  }
  const std::vector<char> bytes = read_bytes(offset, end - offset);
  const auto zero = std::find(bytes.begin(), bytes.end(), '\0');
  return std::string(bytes.begin(), zero);  // 没有 NUL 时 zero == end()，即整段
}

Status Parser::read_box_header(uint64_t offset, BoxHeader& out) {
  if (!error_.ok()) {
    return error_;
  }
  if (offset > file_size_ || file_size_ - offset < DefaultBoxHeaderSize) {
    SetError(ErrorCode::kParseError,
             "box header out of bounds: file " + input_ + " offset " +
                 std::to_string(offset) + " length 8, file size " + std::to_string(file_size_));
    return error_;
  }
  prefetch(offset, BoxHeaderPeekSize);
  BoxHeader header;
  const uint32_t size = read_uint32(offset);
  const std::string type = read_four_char_code(offset + 4);
  if (!error_.ok()) {
    return error_;
  }
  header.type = type;
  header.offset = offset;
  if (size == 1) {
    if (file_size_ - offset < 16) {
      SetError(ErrorCode::kParseError,
               "invalid box header: file " + input_ + " offset " +
                   std::to_string(offset) + " size=1 missing 64-bit largesize");
      return error_;
    }
    const uint64_t size_64 = read_uint64(offset + 8);
    if (!error_.ok()) {
      return error_;
    }
    if (size_64 < 16 || size_64 > file_size_ - offset) {
      SetError(ErrorCode::kParseError,
               "invalid box header: file " + input_ + " offset " +
                   std::to_string(offset) + " size=1 largesize=" + std::to_string(size_64) +
                   " exceeds file size " + std::to_string(file_size_));
      return error_;
    }
    header.header_size = 16;
    header.size = ClampToU32(size_64);
    header.data_start = offset + header.header_size;
    header.data_size = size_64 - header.header_size;
    out = header;
    return Status::Ok();
  }
  if (size == 0) {
    header.header_size = DefaultBoxHeaderSize;
    header.size = ClampToU32(file_size_ - offset);
    header.data_start = offset + header.header_size;
    header.data_size = file_size_ - header.data_start;
    out = header;
    return Status::Ok();
  }
  if (size < DefaultBoxHeaderSize) {
    SetError(ErrorCode::kParseError, "invalid box header: file " + input_ + " offset " +
                                         std::to_string(offset) + " size=" +
                                         std::to_string(size) + " is smaller than 8");
    return error_;
  }
  if (size > file_size_ - offset) {
    SetError(ErrorCode::kParseError,
             "box out of bounds: file " + input_ + " offset " + std::to_string(offset) +
                 " size=" + std::to_string(size) + " exceeds file size " +
                 std::to_string(file_size_));
    return error_;
  }

  // 普通路径：头部固定 8 字节，数据区从 offset + header_size 开始
  uint64_t header_size = DefaultBoxHeaderSize;
  if (type == "uuid") {
    // uuid box：type 之后还有 16 字节 usertype，属于扩展头部
    const uint64_t uuid_header_size = header_size + 16;
    if (size < uuid_header_size) {
      SetError(ErrorCode::kParseError, "invalid uuid box header: file " + input_ + " offset " +
                                           std::to_string(offset) + " size=" +
                                           std::to_string(size) + " is smaller than 24");
      return error_;
    }
    std::vector<char> user_type = read_bytes(offset + header_size, 16);
    if (!error_.ok()) {
      return error_;
    }
    header.user_type = std::string(user_type.begin(), user_type.end());
    header_size = uuid_header_size;
  }
  header.header_size = header_size;
  header.size = ClampToU32(size);
  header.data_start = offset + header_size;
  header.data_size = size - header_size;
  out = header;
  return Status::Ok();
}

Status Parser::parse_box_headers(uint64_t offset, uint64_t end,
                                 std::vector<BoxHeader>& out) {
  if (!error_.ok()) {
    return error_;
  }
  if (end > file_size_) {
    end = file_size_;
  }
  std::vector<BoxHeader> headers;
  uint64_t pos = offset;
  while (pos + DefaultBoxHeaderSize <= end) {
    // 直接用预读块字节判断头部，畸形/残余时不锁存错误，以便保留已解析的前缀
    prefetch(pos, BoxHeaderPeekSize);
    if (block_.start != pos || block_.data.size() < DefaultBoxHeaderSize) {
      if (headers.empty()) {
        SetError(ErrorCode::kParseError,
                 "box header out of bounds: file " + input_ + " offset " +
                     std::to_string(pos) + " length 8, file size " + std::to_string(file_size_));
        return error_;
      }
      break;
    }
    const char* bytes = block_.data.data();
    const uint32_t size_field = ReadBigEndianU32(bytes);
    const std::string type(bytes + 4, 4);
    uint64_t header_size = DefaultBoxHeaderSize;
    uint64_t total_size = 0;
    bool malformed = false;
    if (size_field == 1) {
      if (block_.data.size() < 16) {
        malformed = true;
      } else {
        const uint64_t large_size = ReadBigEndianU64(bytes + 8);
        if (large_size < 16 || large_size > end - pos) {
          malformed = true;
        } else {
          header_size = 16;
          total_size = large_size;
        }
      }
    } else if (size_field == 0) {
      header_size = DefaultBoxHeaderSize;
      total_size = end - pos;
    } else if (size_field < DefaultBoxHeaderSize || size_field > end - pos) {
      malformed = true;
    } else if (type == "uuid") {
      if (size_field < 24 || block_.data.size() < 24) {
        malformed = true;
      } else {
        header_size = 24;
        total_size = size_field;
      }
    } else {
      header_size = DefaultBoxHeaderSize;
      total_size = size_field;
    }
    if (malformed) {
      if (headers.empty()) {
        SetError(ErrorCode::kParseError,
                 "invalid box header: file " + input_ + " offset " + std::to_string(pos) +
                     " size=" + std::to_string(size_field) + " does not fit in range");
        return error_;
      }
      break;
    }
    BoxHeader header;
    header.size = ClampToU32(total_size);
    header.type = type;
    header.header_size = header_size;
    header.offset = pos;
    header.data_start = pos + header_size;
    header.data_size = total_size - header_size;
    if (type == "uuid" && size_field >= 24 && size_field != 0 && size_field != 1) {
      header.user_type.assign(bytes + 8, 16);
    }
    headers.push_back(std::move(header));
    pos += total_size;
  }
  out = std::move(headers);
  return Status::Ok();
}

Status Parser::parse_box_headers(std::vector<BoxHeader>& out) {
  if (!error_.ok()) {
    return error_;
  }
  if (headers_.empty()) {
    std::vector<BoxHeader> parsed;
    const Status status = parse_box_headers(0, file_size_, parsed);
    if (!status.ok()) {
      return status;
    }
    headers_ = std::move(parsed);
  }
  if (!error_.ok()) {
    return error_;
  }
  out = headers_;
  return Status::Ok();
}

Status Parser::find_child(BoxHeader& parent, const std::string& type,
                          std::optional<BoxHeader>& out) {
  if (!error_.ok()) {
    return error_;
  }
  std::vector<BoxHeader> children;
  const Status status =
      parse_box_headers(parent.data_start, parent.data_start + parent.data_size, children);
  if (!status.ok()) {
    return status;
  }
  for (auto& child : children) {
    if (child.type == type) {
      out = child;
      return Status::Ok();
    }
  }
  out = std::nullopt;
  return Status::Ok();
}

Status Parser::find_children(BoxHeader& parent, const std::string& type,
                             std::vector<BoxHeader>& out) {
  if (!error_.ok()) {
    return error_;
  }
  std::vector<BoxHeader> children;
  const Status status =
      parse_box_headers(parent.data_start, parent.data_start + parent.data_size, children);
  if (!status.ok()) {
    return status;
  }
  std::vector<BoxHeader> result;
  for (const auto& child : children) {
    if (child.type == type) {
      result.push_back(child);
    }
  }
  out = std::move(result);
  return Status::Ok();
}

Status Parser::parse_ftyp(BoxHeader& box, std::string& out) {
  if (!error_.ok()) {
    return error_;
  }
  prefetch(box.data_start, box.data_size);
  if (box.data_start + 4 > file_size_) {
    SetError(ErrorCode::kParseError,
             BoxRangeMessage(input_, "ftyp", box.data_start, file_size_));
    return error_;
  }
  std::string brand = read_four_char_code(box.data_start);
  if (!error_.ok()) {
    return error_;
  }
  out = std::move(brand);
  return Status::Ok();
}

Status Parser::parse_elst(BoxHeader& box, std::vector<ElstEntry>& out) {
  if (!error_.ok()) {
    return error_;
  }
  prefetch(box.data_start, box.data_size);
  if (box.data_start + 4 > file_size_) {
    SetError(ErrorCode::kParseError,
             BoxRangeMessage(input_, "elst", box.data_start, file_size_));
    return error_;
  }
  uint8_t version = read_uint8(box.data_start);
  uint32_t channel_count = read_uint32(box.data_start + 4);
  std::vector<ElstEntry> result;
  // version + flags
  uint64_t pos = box.data_start + 8;
  for (uint32_t i = 0; i < channel_count && error_.ok(); i++) {
    ElstEntry entry;

    if (version == 1) {
      uint64_t duration = read_uint64(box.data_start + 8 + i * 12);
      entry.segment_duration = duration;
      pos = pos + 8;
      uint64_t media_time = read_uint64(pos);
      entry.media_time = media_time;
      pos = pos + 8;
    } else {
      entry.segment_duration = read_uint32(pos);
      pos += 4;
      entry.media_time = read_uint32(pos);
      pos += 4;
    }
    entry.rate_integer = read_int16(pos);
    pos += 2;
    entry.rate_fraction = read_int16(pos);
    pos += 2;
    result.push_back(entry);
  }
  if (!error_.ok()) {
    return error_;
  }
  out = std::move(result);
  return Status::Ok();
}

Status Parser::parse_mdhd(BoxHeader& box, Mdhd& out) {
  if (!error_.ok()) {
    return error_;
  }
  prefetch(box.data_start, box.data_size);
  if (box.data_start + 4 > file_size_) {
    SetError(ErrorCode::kParseError,
             BoxRangeMessage(input_, "mdhd", box.data_start, file_size_));
    return error_;
  }
  Mdhd mdhd;
  mdhd.version = read_uint8(box.data_start);
  uint64_t pos = box.data_start + 4;
  if (mdhd.version == 1) {
    uint64_t ctime = read_uint64(pos);
    pos += 8;
    uint64_t mtime = read_uint64(pos);
    pos += 8;
    uint32_t timescale = read_uint32(pos);
    pos += 4;
    uint64_t duration = read_uint64(pos);
    pos += 8;
    mdhd.duration = duration;
    mdhd.timescale = timescale;
    mdhd.ctime = ctime;
    mdhd.mtime = mtime;
  } else {
    mdhd.ctime = read_uint32(pos);
    pos += 4;
    mdhd.mtime = read_uint32(pos);
    pos += 4;
    mdhd.timescale = read_uint32(pos);
    pos += 4;
    mdhd.duration = read_uint32(pos);
    pos += 4;
  }
  uint16_t lang = read_uint16(pos);
  pos += 2;
  mdhd.language = decode_language(lang);
  if (mdhd.timescale > 0) {
    mdhd.duration_seconds = static_cast<double>(mdhd.duration) / mdhd.timescale;
  }
  if (!error_.ok()) {
    return error_;
  }
  out = std::move(mdhd);
  return Status::Ok();
}

Status Parser::parse_hdlr(BoxHeader& box, Hdlr& out) {
  if (!error_.ok()) {
    return error_;
  }
  prefetch(box.data_start, box.data_size);
  if (box.data_start + 4 > file_size_) {
    SetError(ErrorCode::kParseError,
             BoxRangeMessage(input_, "hdlr", box.data_start, file_size_));
    return error_;
  }
  Hdlr hdlr;
  uint64_t pos = box.data_start;
  pos += 8;  // 4 version + flags, 4 pre_defined
  hdlr.type = read_four_char_code(pos);
  pos += 4;
  pos += 12; // reserved
  hdlr.name = read_cstring(pos, box.data_start + box.data_size - pos);
  if (!error_.ok()) {
    return error_;
  }
  out = std::move(hdlr);
  return Status::Ok();
}


Status Parser::parse_stts(BoxHeader &box, std::vector<SttsEntry>& out) {
  if (!error_.ok()) {
    return error_;
  }
  prefetch(box.data_start, box.data_size);
  uint64_t pos = box.data_start + 4;
  uint32_t sample_count = read_uint32(pos);
  pos += 4;
  std::vector<SttsEntry> stts_entries;
  for (uint32_t i = 0; i < sample_count && error_.ok(); i++) {
    SttsEntry stts;
    stts.sample_count = read_uint32(pos);
    pos += 4;
    stts.sample_delta = read_uint32(pos);
    pos += 4;
    stts_entries.push_back(stts);
  }
  if (!error_.ok()) {
    return error_;
  }
  out = std::move(stts_entries);
  return Status::Ok();
}

Status Parser::parse_stsc(BoxHeader &box, std::vector<StscEntry>& out) {
  if (!error_.ok()) {
    return error_;
  }
  prefetch(box.data_start, box.data_size);
  uint64_t pos = box.data_start + 4;
  uint32_t sample_count = read_uint32(pos);
  pos += 4;
  std::vector<StscEntry> stsc_entries;
  for (uint32_t i = 0; i < sample_count && error_.ok(); i++) {
    StscEntry stsc;
    stsc.first_chunk = read_uint32(pos);
    pos += 4;
    stsc.samples_per_chunk = read_uint32(pos);
    pos += 4;
    stsc.sample_description_index = read_uint32(pos);
    pos += 4;
    stsc_entries.push_back(stsc);
  }
  if (!error_.ok()) {
    return error_;
  }
  out = std::move(stsc_entries);
  return Status::Ok();
}

Status Parser::parse_stsz(BoxHeader &box, StszEntry& out) {
  if (!error_.ok()) {
    return error_;
  }
  prefetch(box.data_start, box.data_size);
  uint64_t pos = box.data_start + 4;
  uint32_t sample_size = read_uint32(pos);
  pos += 4;
  uint32_t sample_count = read_uint32(pos);
  pos += 4;
  StszEntry stsz;
  stsz.sample_size = sample_size;
  stsz.sample_count = sample_count;
  if (sample_size == 0) {
    if (!error_.ok()) {
      return error_;
    }
    out = std::move(stsz);
    return Status::Ok();
  }
  std::vector<uint32_t> entry_sizes;
  for (uint32_t i = 0; i < sample_count && error_.ok(); i++) {
    entry_sizes.push_back(read_uint32(pos));
    pos += 4;
  }
  if (!error_.ok()) {
    return error_;
  }
  stsz.entry_sizes = entry_sizes;
  out = std::move(stsz);
  return Status::Ok();
}

Status Parser::parse_stco(BoxHeader &box, std::vector<uint32_t>& out) {
  if (!error_.ok()) {
    return error_;
  }
  prefetch(box.data_start, box.data_size);
  uint64_t pos = box.data_start + 4;
  uint32_t sample_count = read_uint32(pos);
  pos += 4;
  std::vector<uint32_t> samples;
  for (uint32_t i = 0; i < sample_count && error_.ok(); i++) {
    samples.push_back(read_uint32(pos));
    pos += 4;
  }
  if (!error_.ok()) {
    return error_;
  }
  out = std::move(samples);
  return Status::Ok();
}

Status Parser::parse_co64(BoxHeader &box, std::vector<uint64_t>& out) {
  if (!error_.ok()) {
    return error_;
  }
  prefetch(box.data_start, box.data_size);
  uint64_t pos = box.data_start + 4;
  uint32_t sample_count = read_uint32(pos);
  pos += 4;
  std::vector<uint64_t> samples;
  for (uint32_t i = 0; i < sample_count && error_.ok(); i++) {
    samples.push_back(read_uint64(pos));
    pos += 8;
  }
  if (!error_.ok()) {
    return error_;
  }
  out = std::move(samples);
  return Status::Ok();
}

Status Parser::parse_stss(BoxHeader &box, std::vector<uint32_t>& out) {
  if (!error_.ok()) {
    return error_;
  }
  prefetch(box.data_start, box.data_size);
  uint64_t pos = box.data_start + 4;
  uint32_t sample_count = read_uint32(pos);
  pos += 4;
  std::vector<uint32_t> samples;
  for (uint32_t i = 0; i < sample_count && error_.ok(); i++) {
    samples.push_back(read_uint32(pos));
    pos += 4;
  }
  if (!error_.ok()) {
    return error_;
  }
  out = std::move(samples);
  return Status::Ok();
}

Status Parser::parse_trex(BoxHeader &box, Trex& out) {
  if (!error_.ok()) {
    return error_;
  }
  prefetch(box.data_start, box.data_size);
  uint64_t pos = box.data_start + 4;
  Trex trex;
  trex.track_id = read_uint32(pos);
  pos += 4;
  trex.default_sample_description_index = read_uint32(pos);
  pos += 4;
  trex.default_sample_duration = read_uint32(pos);
  pos += 4;
  trex.default_sample_size = read_uint32(pos);
  pos += 4;
  trex.default_sample_flags = read_uint32(pos);
  if (!error_.ok()) {
    return error_;
  }
  out = std::move(trex);
  return Status::Ok();
}

Status Parser::parse_tkhd(BoxHeader &box, Tkhd& out) {
  if (!error_.ok()) {
    return error_;
  }
  prefetch(box.data_start, box.data_size);
  Tkhd tkhd;
  uint64_t pos = box.data_start;
  uint8_t version = read_uint8(pos);
  uint32_t flags = read_uint8(pos + 1) << 16 | read_uint8(pos + 2) << 8 | read_uint8(pos + 3);
  pos += 4;
  tkhd.version = version;
  tkhd.flags = flags;
  if (version == 1) {
    tkhd.ctime = read_uint64(pos);
    pos += 8;
    tkhd.mtime = read_uint64(pos);
    pos += 8;
    tkhd.track_id = read_uint32(pos);
    pos += 4;
    pos += 4; // reserved
    tkhd.duration = read_uint64(pos);
    pos += 8;
  } else {
    tkhd.ctime = read_uint32(pos);
    pos += 4;
    tkhd.mtime = read_uint32(pos);
    pos += 4;
    tkhd.track_id = read_uint32(pos);
    pos += 4;
    pos += 4; // reserved
    tkhd.duration = read_uint32(pos);
    pos += 4;
  }
  pos += 8; // reserved（2 × uint32）
  tkhd.layer = read_int16(pos);
  pos += 2;
  tkhd.alternate_group = read_int16(pos);
  pos += 2;
  tkhd.volume = read_int16(pos) / 256;
  pos+=4;
  std::vector<int32_t> matrix;
  for (uint32_t i = 0; i < 9; i++) {
    int32_t value = read_int32(pos);
    pos += 4;
    matrix.push_back(i== 8 ? value / 1073741824 : value / 65536);
  }
  tkhd.matrix = std::move(matrix);
  tkhd.width = read_uint32(pos) / 65536;
  pos += 4;
  tkhd.height = read_uint32(pos) / 65536;
  if (!error_.ok()) {
    return error_;
  }
  out = std::move(tkhd);
  return Status::Ok();
}

Status Parser::parse_mvhd(BoxHeader& box, Mvhd& out) {
  if (!error_.ok()) {
    return error_;
  }
  prefetch(box.data_start, box.data_size);
  Mvhd mvhd;
  uint64_t pos = box.data_start;
  mvhd.version = read_uint8(pos);
  mvhd.flags = read_uint8(pos + 1) << 16 | read_uint8(pos + 2) << 8 | read_uint8(pos + 3);
  std::cout << "mvhd.version: " << mvhd.version << std::endl;
  std::cout << "mvhd.flags: " << mvhd.flags << std::endl;
  pos += 4;  // version + flags
  if (mvhd.version == 1) {
    mvhd.ctime = static_cast<uint32_t>(read_uint64(pos));
    pos += 8;
    mvhd.mtime = static_cast<uint32_t>(read_uint64(pos));
    pos += 8;
    mvhd.time_scale = read_uint32(pos);
    pos += 4;
    mvhd.duration = static_cast<double>(read_uint64(pos));
    pos += 8;
  } else {
    mvhd.ctime = read_uint32(pos);
    pos += 4;
    mvhd.mtime = read_uint32(pos);
    pos += 4;
    mvhd.time_scale = read_uint32(pos);
    pos += 4;
    mvhd.duration = read_uint32(pos);
    pos += 4;
  }
  mvhd.rate = read_int32(pos) / 65536.0f;  // 16.16 定点
  pos += 4;
  mvhd.volume = read_int16(pos) / 256.0f;  // 8.8 定点
  pos += 2;
  pos += 2;  // reserved
  pos += 8;  // reserved
  for (int i = 0; i < 9; i++) {
    mvhd.matrix.push_back(read_int32(pos) / 65536.0f);
    pos += 4;
  }
  pos += 24;  // pre_defined
  mvhd.next_track_id = read_uint32(pos);
  if (mvhd.time_scale > 0) {
    mvhd.duration_seconds = mvhd.duration / mvhd.time_scale;
  }
  if (!error_.ok()) {
    return error_;
  }
  out = std::move(mvhd);
  return Status::Ok();
}

Status Parser::parse_trak(BoxHeader& box, Trak& out) {
  if (!error_.ok()) {
    return error_;
  }
  Trak trak;
  std::optional<BoxHeader> child;
  Status status = find_child(box, "tkhd", child);
  if (!status.ok()) {
    return status;
  }
  if (child) {
    Tkhd tkhd;
    status = parse_tkhd(*child, tkhd);
    if (!status.ok()) {
      return status;
    }
    trak.tkhd = std::move(tkhd);
  }

  // trak → edts → elst
  status = find_child(box, "edts", child);
  if (!status.ok()) {
    return status;
  }
  if (child) {
    std::optional<BoxHeader> elst;
    status = find_child(*child, "elst", elst);
    if (!status.ok()) {
      return status;
    }
    if (elst) {
      std::vector<ElstEntry> entries;
      status = parse_elst(*elst, entries);
      if (!status.ok()) {
        return status;
      }
      trak.edts.elst = std::move(entries);
    }
  }

  // trak → mdia → mdhd / hdlr / minf → stbl
  status = find_child(box, "mdia", child);
  if (!status.ok()) {
    return status;
  }
  if (child) {
    std::optional<BoxHeader> mdia = child;
    std::optional<BoxHeader> sub;
    status = find_child(*mdia, "mdhd", sub);
    if (!status.ok()) {
      return status;
    }
    if (sub) {
      Mdhd mdhd;
      status = parse_mdhd(*sub, mdhd);
      if (!status.ok()) {
        return status;
      }
      trak.mdia.mdhd = std::move(mdhd);
    }
    status = find_child(*mdia, "hdlr", sub);
    if (!status.ok()) {
      return status;
    }
    if (sub) {
      Hdlr hdlr;
      status = parse_hdlr(*sub, hdlr);
      if (!status.ok()) {
        return status;
      }
      trak.mdia.hdlr = std::move(hdlr);
    }
    status = find_child(*mdia, "minf", sub);
    if (!status.ok()) {
      return status;
    }
    if (sub) {
      std::optional<BoxHeader> minf = sub;
      std::optional<BoxHeader> stbl;
      status = find_child(*minf, "stbl", stbl);
      if (!status.ok()) {
        return status;
      }
      if (stbl) {
        Stbl& data = trak.mdia.minf.stbl;
        std::optional<BoxHeader> track_child;
        status = find_child(*stbl, "stts", track_child);
        if (!status.ok()) {
          return status;
        }
        if (track_child) {
          status = parse_stts(*track_child, data.stts);
          if (!status.ok()) {
            return status;
          }
        }
        status = find_child(*stbl, "stsc", track_child);
        if (!status.ok()) {
          return status;
        }
        if (track_child) {
          status = parse_stsc(*track_child, data.stsc);
          if (!status.ok()) {
            return status;
          }
        }
        status = find_child(*stbl, "stsz", track_child);
        if (!status.ok()) {
          return status;
        }
        if (track_child) {
          status = parse_stsz(*track_child, data.stsz);
          if (!status.ok()) {
            return status;
          }
        }
        status = find_child(*stbl, "stco", track_child);
        if (!status.ok()) {
          return status;
        }
        if (track_child) {
          status = parse_stco(*track_child, data.stco);
          if (!status.ok()) {
            return status;
          }
        }
        status = find_child(*stbl, "co64", track_child);
        if (!status.ok()) {
          return status;
        }
        if (track_child) {
          status = parse_co64(*track_child, data.co64);
          if (!status.ok()) {
            return status;
          }
        }
        status = find_child(*stbl, "stss", track_child);
        if (!status.ok()) {
          return status;
        }
        if (track_child) {
          status = parse_stss(*track_child, data.stss);
          if (!status.ok()) {
            return status;
          }
        }
      }
    }
  }
  if (!error_.ok()) {
    return error_;
  }
  out = std::move(trak);
  return Status::Ok();
}

Status Parser::parse_moov(BoxHeader& box, Moov& out) {
  if (!error_.ok()) {
    return error_;
  }
  Moov moov;
  std::cout << "moov: " << box.type << std::endl;
  std::optional<BoxHeader> mvhd;
  Status status = find_child(box, "mvhd", mvhd);
  if (!status.ok()) {
    return status;
  }
  if (mvhd) {
    std::cout << "mvhd: " << mvhd->type << std::endl;
    Mvhd parsed_mvhd;
    status = parse_mvhd(*mvhd, parsed_mvhd);
    if (!status.ok()) {
      return status;
    }
    moov.mvhd = std::move(parsed_mvhd);
  }
  std::vector<BoxHeader> trak_boxes;
  status = find_children(box, "trak", trak_boxes);
  if (!status.ok()) {
    return status;
  }
  for (BoxHeader& trak_box : trak_boxes) {
    Trak trak;
    status = parse_trak(trak_box, trak);
    if (!status.ok()) {
      return status;
    }
    moov.trak.push_back(std::move(trak));
  }
  if (!error_.ok()) {
    return error_;
  }
  out = std::move(moov);
  return Status::Ok();
}

Status Parser::get_moov(std::optional<BoxHeader>& out) {
  if (!error_.ok()) {
    return error_;
  }
  std::vector<BoxHeader> boxes;
  const Status status = parse_box_headers(boxes);
  if (!status.ok()) {
    return status;
  }
  auto moov_box = std::find_if(boxes.begin(), boxes.end(), [](const auto& box) { return box.type == "moov"; });

  if (moov_box != boxes.end()) {
    out = *moov_box;
  } else {
    out = std::nullopt;
  }
  return Status::Ok();
}

Status Parser::parse_stsd(BoxHeader& box, const std::string& handler_type,
                          std::vector<SampleEntry>& out) {
  if (!error_.ok()) {
    return error_;
  }
  prefetch(box.data_start, box.data_size);
  std::vector<SampleEntry> entries;
  const uint64_t end = box.data_start + box.data_size;
  // sample entry 固定部分：8 头部 + 8(reserved + data_reference_index) + 布局字段
  const uint64_t min_entry_size =
      16 + (handler_type == "vide" ? 70 : (handler_type == "soun" ? 20 : 0));
  uint64_t pos = box.data_start + 4;  // version + flags
  const uint32_t entry_count = read_uint32(pos);
  pos += 4;

  for (uint32_t i = 0; i < entry_count && pos + 16 <= end; i++) {
    const uint32_t entry_size = read_uint32(pos);
    if (entry_size < min_entry_size || pos + entry_size > end) {
      break;
    }
    const uint64_t entry_data_start = pos + 8;
    const uint64_t entry_data_end = pos + entry_size;

    SampleEntry entry;
    entry.format = read_four_char_code(pos + 4);
    entry.data_ref_index = read_uint16(entry_data_start + 6);

    const uint64_t base = entry_data_start + 8;
    uint64_t child_start = base;
    if (handler_type == "vide") {
      // VisualSampleEntry：16 字节固定字段后是宽高
      entry.width = read_uint16(base + 16);
      entry.height = read_uint16(base + 18);
      child_start = base + 70;
    } else if (handler_type == "soun") {
      // AudioSampleEntry：8 字节 reserved + 声道数/采样位深 + 采样率(16.16)
      entry.channel_count = read_uint16(base + 8);
      entry.sample_size = read_uint16(base + 10);
      entry.sample_rate = read_uint32(base + 16) >> 16;
      child_start = base + 20;
    }

    // 解码配置子 Box（avcC/hvcC/vpcC/av1C/esds），只取第一个
    uint64_t child = child_start;
    while (child + 8 <= entry_data_end) {
      const uint32_t child_size = read_uint32(child);
      const std::string child_type = read_four_char_code(child + 4);
      if (child_size < 8 || child + child_size > entry_data_end) {
        break;
      }
      if (kCodecConfigBoxes.count(child_type) > 0) {
        entry.codec_config.type = child_type;
        const std::vector<char> data = read_bytes(child + 8, child_size - 8);
        entry.codec_config.data.assign(data.begin(), data.end());
        break;
      }
      child += child_size;
    }

    entries.push_back(std::move(entry));
    pos = entry_data_end;
  }
  if (!error_.ok()) {
    return error_;
  }
  out = std::move(entries);
  return Status::Ok();
}

Status Parser::get_video_codec(std::optional<VideoCodec>& out) {
  if (!error_.ok()) {
    return error_;
  }
  std::optional<BoxHeader> moov_box;
  Status status = get_moov(moov_box);
  if (!status.ok()) {
    return status;
  }
  if (!moov_box) {
    out = std::nullopt;
    return Status::Ok();
  }

  std::vector<BoxHeader> trak_boxes;
  status = find_children(*moov_box, "trak", trak_boxes);
  if (!status.ok()) {
    return status;
  }
  if (trak_boxes.empty()) {
    out = std::nullopt;
    return Status::Ok();
  }
  for (BoxHeader& trak_box : trak_boxes) {
    std::optional<BoxHeader> mdia;
    status = find_child(trak_box, "mdia", mdia);
    if (!status.ok()) {
      return status;
    }
    if (!mdia) {
      continue;
    }
    std::optional<BoxHeader> hldr_box;
    status = find_child(*mdia, "hdlr", hldr_box);
    if (!status.ok()) {
      return status;
    }
    if (!hldr_box) {
      continue;
    }
    Hdlr hdlr;
    status = parse_hdlr(*hldr_box, hdlr);
    if (!status.ok()) {
      return status;
    }
    if (hdlr.type != "vide") {
      continue;
    }
    std::optional<BoxHeader> minf_box;
    status = find_child(*mdia, "minf", minf_box);
    if (!status.ok()) {
      return status;
    }
    if (!minf_box) {
      continue;
    }
    std::optional<BoxHeader> stbl_box;
    status = find_child(*minf_box, "stbl", stbl_box);
    if (!status.ok()) {
      return status;
    }
    if (!stbl_box) {
      continue;
    }
    std::optional<BoxHeader> stsd_box;
    status = find_child(*stbl_box, "stsd", stsd_box);
    if (!status.ok()) {
      return status;
    }
    if (!stsd_box) {
      continue;
    }
    std::vector<SampleEntry> stsd;
    status = parse_stsd(*stsd_box, "vide", stsd);
    if (!status.ok()) {
      return status;
    }
    if (stsd.empty()) {
      continue;
    }
    const SampleEntry& entry = stsd.front();

    std::optional<BoxHeader> mdhd_box;
    status = find_child(*mdia, "mdhd", mdhd_box);
    if (!status.ok()) {
      return status;
    }
    if (!mdhd_box) {
      continue;
    }
    Mdhd mdhd;
    status = parse_mdhd(*mdhd_box, mdhd);
    if (!status.ok()) {
      return status;
    }

    std::optional<BoxHeader> stts_box;
    status = find_child(*stbl_box, "stts", stts_box);
    if (!status.ok()) {
      return status;
    }
    std::vector<SttsEntry> stts;
    if (stts_box) {
      status = parse_stts(*stts_box, stts);
      if (!status.ok()) {
        return status;
      }
    }
    const uint32_t frame_count = std::accumulate(
        stts.begin(), stts.end(), 0u,
        [](uint32_t acc, const SttsEntry& x) { return acc + x.sample_count; });
    
    const double frame_rate =
        mdhd.duration_seconds > 0 ? frame_count / mdhd.duration_seconds : 0;

    VideoCodec codec;
    codec.format = entry.format;
    const auto it = VIDEO_CODEC_NAMES.find(entry.format);
    codec.codec = it != VIDEO_CODEC_NAMES.end() ? it->second : entry.format;
    codec.width = entry.width;
    codec.height = entry.height;
    codec.duration_ms = static_cast<uint64_t>(mdhd.duration_seconds * 1000);
    codec.frame_rate = std::round(frame_rate * 100) / 100;

    const CodecConfig& config = entry.codec_config;
    if (config.type.empty()) {
      if (!error_.ok()) {
        return error_;
      }
      out = codec;
      return Status::Ok();
    }
    if (config.type == "avcC" && config.data.size() >= 4) {
      // configurationVersion(1) + AVCProfileIndication(1) + compat(1) + AVCLevelIndication(1)
      codec.profile = static_cast<uint8_t>(config.data[1]);
      codec.level = static_cast<uint8_t>(config.data[3]);
    } else if (config.type == "hvcC" && config.data.size() >= 13) {
      // profile_space/tier/profile_idc 在 byte1，general_level_idc 在 byte12
      codec.profile = static_cast<uint8_t>(config.data[1]) & 0x1f;
      codec.level = static_cast<uint8_t>(config.data[12]);
    }
    if (!error_.ok()) {
      return error_;
    }
    out = codec;
    return Status::Ok();
  }
  out = std::nullopt;
  return Status::Ok();
}

Status Parser::parse_top_level_boxes(std::vector<BoxHeader>& out) {
  if (!error_.ok()) {
    return error_;
  }
  std::vector<BoxHeader> boxes;
  uint64_t offset = 0;
  while (offset < file_size_) {
    if (file_size_ - offset < 8) {
      SetError(ErrorCode::kParseError,
               "top-level box trailing bytes shorter than 8: file " + input_ + " offset " +
                   std::to_string(offset) + " length " + std::to_string(file_size_ - offset));
      return error_;
    }
    BoxHeader header;
    const Status status = read_box_header(offset, header);
    if (!status.ok()) {
      return status;
    }
    // 不依赖可能被 clamp 的 BoxHeader.size，用 64 位的 header_size + data_size 计算盒总大小
    const uint64_t box_size = header.header_size + header.data_size;
    if (box_size < header.header_size || box_size > file_size_ - offset) {
      SetError(ErrorCode::kParseError,
               "top-level box out of bounds: file " + input_ + " offset " +
                   std::to_string(offset) + " length " + std::to_string(box_size) +
                   ", file size " + std::to_string(file_size_));
      return error_;
    }
    boxes.push_back(header);
    offset += box_size;
  }
  out = std::move(boxes);
  return Status::Ok();
}

Status Parser::read_range(uint64_t offset, uint64_t length, std::vector<char>& out) {
  if (!error_.ok()) {
    return error_;
  }
  if (!memory_source_ && !file_.is_open()) {
    SetError(ErrorCode::kIoError, "file is not open: " + input_);
    return error_;
  }
  if (length > file_size_ || offset > file_size_ - length) {
    SetError(ErrorCode::kParseError,
             "read range out of bounds: file " + input_ + " offset " +
                 std::to_string(offset) + " length " + std::to_string(length) +
                 ", file size " + std::to_string(file_size_));
    return error_;
  }
  std::vector<char> bytes(static_cast<std::size_t>(length));
  if (length > 0) {
    if (memory_source_) {
      bytes.assign(memory_.begin() + static_cast<std::ptrdiff_t>(offset),
                   memory_.begin() + static_cast<std::ptrdiff_t>(offset + length));
    } else {
      file_.clear();
      file_.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
      if (!file_.read(bytes.data(), static_cast<std::streamsize>(length))) {
        SetError(ErrorCode::kIoError,
                 "failed to read file: file " + input_ + " offset " +
                     std::to_string(offset) + " length " + std::to_string(length));
        return error_;
      }
    }
  }
  out = std::move(bytes);
  return Status::Ok();
}

Status Parser::read_u32(uint64_t offset, uint32_t& out) {
  if (!error_.ok()) {
    return error_;
  }
  prefetch(offset, 4);
  const uint32_t value = read_uint32(offset);
  if (!error_.ok()) {
    return error_;
  }
  out = value;
  return Status::Ok();
}

Status Parser::write_u32(std::vector<char>& buffer, uint64_t offset, uint32_t value) {
  if (offset > buffer.size() || buffer.size() - offset < 4) {
    return Status::Error(ErrorCode::kParseError,
                         "write out of bounds: file " + input_ + " offset " +
                             std::to_string(offset) + " length 4, buffer size " +
                             std::to_string(buffer.size()));
  }
  char* p = buffer.data() + offset;
  p[0] = static_cast<char>((value >> 24) & 0xFF);
  p[1] = static_cast<char>((value >> 16) & 0xFF);
  p[2] = static_cast<char>((value >> 8) & 0xFF);
  p[3] = static_cast<char>(value & 0xFF);
  return Status::Ok();
}

Status Parser::write_u64(std::vector<char>& buffer, uint64_t offset, uint64_t value) {
  if (offset > buffer.size() || buffer.size() - offset < 8) {
    return Status::Error(ErrorCode::kParseError,
                         "write out of bounds: file " + input_ + " offset " +
                             std::to_string(offset) + " length 8, buffer size " +
                             std::to_string(buffer.size()));
  }
  char* p = buffer.data() + offset;
  p[0] = static_cast<char>((value >> 56) & 0xFF);
  p[1] = static_cast<char>((value >> 48) & 0xFF);
  p[2] = static_cast<char>((value >> 40) & 0xFF);
  p[3] = static_cast<char>((value >> 32) & 0xFF);
  p[4] = static_cast<char>((value >> 24) & 0xFF);
  p[5] = static_cast<char>((value >> 16) & 0xFF);
  p[6] = static_cast<char>((value >> 8) & 0xFF);
  p[7] = static_cast<char>(value & 0xFF);
  return Status::Ok();
}

}// namespace videobox