#include "videobox/parser.h"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace videobox {

Parser::Parser(std::string input) : input_(std::move(input)) {}

void Parser::open() {
  if (file_.is_open()) {
    return;
  }
  // 必须显式带 in：显式传入 mode 会覆盖 fstream 的默认 in|out
  file_.open(input_, std::ios::in | std::ios::binary);
  if (!file_) {
    throw std::runtime_error("Failed to open file: " + input_);
  }
  // tellg 只有在文件末尾才能拿到文件大小
  file_.seekg(0, std::ios::end);
  const std::streamoff end = file_.tellg();
  if (end < 0) {
    throw std::runtime_error("Failed to determine file size: " + input_);
  }
  file_size_ = static_cast<uint64_t>(end);
  file_.seekg(0, std::ios::beg);
}

void Parser::close() {
  file_.close();
}

std::vector<char> Parser::read_at(uint64_t offset, std::size_t len) {
  std::size_t read_len = offset + len > file_size_ ? file_size_ - offset : len;
  std::vector<char> buf(read_len);
  file_.clear();
  file_.seekg(offset, std::ios::beg);
  file_.read(buf.data(), static_cast<std::streamsize>(read_len));

  return buf;
}

void Parser::prefetch(uint64_t offset, std::size_t len) {
  if (offset < 0 || len <= 0 || offset >= file_size_) {
    return;
  }
  uint64_t size = std::min<uint64_t>(len, file_size_ - offset);
  std::vector<char> buf = read_at(offset, size);
  block_.start = offset;
  block_.data = std::move(buf);
}

std::vector<char> Parser::read_bytes(uint64_t offset, std::size_t len) {
  if (offset < 0 || len <= 0 || offset >= file_size_) {
    throw ("Invalid offset or len");
  }
  uint64_t rel = offset - block_.start;
  if (rel < 0 || rel + len > block_.data.size()) {
    throw ("Invalid offset or len");
  }

  return std::vector<char>(block_.data.begin() + rel, block_.data.begin() + rel + len);
}

uint8_t Parser::read_uint8(uint64_t offset) {
  return static_cast<uint8_t>(read_bytes(offset, 1)[0]);
}

uint16_t Parser::read_uint16(uint64_t offset) {
  const std::vector<char> buf = read_bytes(offset, 2);
  return static_cast<uint16_t>(static_cast<uint32_t>(static_cast<uint8_t>(buf[0])) * 0x100 +
                               static_cast<uint32_t>(static_cast<uint8_t>(buf[1])));
}

uint32_t Parser::read_uint32(uint64_t offset) {
  const std::vector<char> buf = read_bytes(offset, 4);
  return static_cast<uint32_t>(static_cast<uint8_t>(buf[0])) * 0x1000000 +
         static_cast<uint32_t>(static_cast<uint8_t>(buf[1])) * 0x10000 +
         static_cast<uint32_t>(static_cast<uint8_t>(buf[2])) * 0x100 +
         static_cast<uint32_t>(static_cast<uint8_t>(buf[3]));
}

uint64_t Parser::read_uint64(uint64_t offset) {
  // 前置校验一次，避免 read_bytes 内部反复检查
  if (offset > file_size_ || file_size_ - offset < 8) {
    throw std::out_of_range("read_uint64: out of range");
  }
  if (offset < block_.start || offset - block_.start + 8 > block_.data.size()) {
    throw std::out_of_range("read_uint64: outside block");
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

BoxHeader Parser::read_box_header(uint64_t offset) {
  prefetch(offset, BoxHeaderPeekSize);
  BoxHeader header;
  uint32_t size = read_uint32(offset);
  std::string type = read_four_char_code(offset + 4);
  std::cout << "Box size: " << size << ", type: " << type << std::endl;
  header.size = size;
  header.type = type;
  if (size == 1) {
    uint64_t size_64 = read_uint64(offset + 8);
    header.header_size = 16;
    uint64_t data_start = offset + header.header_size;
    uint64_t data_size = size_64 - header.header_size;
    header.data_start = data_start;
    header.data_size = data_size;
    return header;
  } else if (size == 0) {
    header.header_size = 8;
    header.size = file_size_ - offset;
    header.data_start = offset + header.header_size;
    header.data_size = header.size - header.header_size;
    return header;
  }

  if (size < DefaultBoxHeaderSize) {
    throw ("Invalid box size");
  }

  if (type == "uuid") {
    // uuid box：4 字节 type 后跟 16 字节 usertype
    int type_size = 4;
    if (offset + type_size + 16 > file_size_) {
      return header;
    }
    std::vector<char> user_type = read_bytes(offset + type_size, 16);
    header.user_type = std::string(user_type.begin(), user_type.end());
  }
  return header;
}

std::vector<BoxHeader> Parser::parse_box_headers(uint64_t offset, uint64_t end) {
  uint64_t pos = offset;
  while (pos + 8 <= end) {
    BoxHeader header = read_box_header(pos);
    headers_.push_back(header);
    pos += header.size;
  }
  return headers_;
}

std::vector<BoxHeader> Parser::parse_box_headers() {
  if (headers_.empty()) {
    parse_box_headers(0, file_size_);
  }
  return headers_;
}

std::optional<BoxHeader> Parser::find_child(BoxHeader& parent, std::string type) {
  std::vector<BoxHeader> children =
      parse_box_headers(parent.data_start, parent.data_start + parent.data_size);
  for (auto& child : children) {
    if (child.type == type) {
      return child;
    }
  }
  return std::nullopt;
}

std::vector<BoxHeader> Parser::find_children(BoxHeader& parent, std::string type) {
  std::vector<BoxHeader> children =
      parse_box_headers(parent.data_start, parent.data_start + parent.data_size);
  std::vector<BoxHeader> result;
  for (const auto& child : children) {
    if (child.type == type) {
      result.push_back(child);
    }
  }
  return result;
}

std::string Parser::parse_ftyp(BoxHeader& box) {
  prefetch(box.data_start, box.data_size);
  if (box.data_start + 4 > file_size_) {
    throw ("Invalid box size");
  }
  return read_four_char_code(box.data_start);
}

std::vector<ElstEntry> Parser::parse_elst(BoxHeader& box) {
  prefetch(box.data_start, box.data_size);
  if (box.data_start + 4 > file_size_) {
    throw ("Invalid box size");
  }
  uint8_t version = read_uint8(box.data_start);
  uint32_t channel_count = read_uint32(box.data_start + 4);
  std::vector<ElstEntry> result;
  // version + flags
  uint64_t pos = box.data_start + 8;
  for (uint32_t i = 0; i < channel_count; i++) {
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
  return result;
}

Mdhd Parser::parse_mdhd(BoxHeader& box) {
  prefetch(box.data_start, box.data_size);
  if (box.data_start + 4 > file_size_) {
    throw ("Invalid box size");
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
  }
  uint16_t lang = read_uint16(pos);
  pos += 2;
  mdhd.language = decode_language(lang);
  return mdhd;
}

}  // namespace videobox
