#pragma once

#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

// 内部使用的 ISO BMFF（MP4/MOV）盒子解析工具，不属于公开头文件。
namespace videobox::mp4 {

inline std::uint16_t ReadU16(const std::uint8_t* p) {
  return static_cast<std::uint16_t>((static_cast<std::uint32_t>(p[0]) << 8) | p[1]);
}

inline std::uint32_t ReadU32(const std::uint8_t* p) {
  return (static_cast<std::uint32_t>(p[0]) << 24) | (static_cast<std::uint32_t>(p[1]) << 16) |
         (static_cast<std::uint32_t>(p[2]) << 8) | static_cast<std::uint32_t>(p[3]);
}

inline std::uint64_t ReadU64(const std::uint8_t* p) {
  return (static_cast<std::uint64_t>(ReadU32(p)) << 32) | ReadU32(p + 4);
}

inline void WriteU32(std::uint8_t* p, std::uint32_t value) {
  p[0] = static_cast<std::uint8_t>(value >> 24);
  p[1] = static_cast<std::uint8_t>(value >> 16);
  p[2] = static_cast<std::uint8_t>(value >> 8);
  p[3] = static_cast<std::uint8_t>(value);
}

inline void WriteU64(std::uint8_t* p, std::uint64_t value) {
  WriteU32(p, static_cast<std::uint32_t>(value >> 32));
  WriteU32(p + 4, static_cast<std::uint32_t>(value));
}

constexpr std::uint32_t FourCC(char a, char b, char c, char d) {
  return (static_cast<std::uint32_t>(static_cast<unsigned char>(a)) << 24) |
         (static_cast<std::uint32_t>(static_cast<unsigned char>(b)) << 16) |
         (static_cast<std::uint32_t>(static_cast<unsigned char>(c)) << 8) |
         static_cast<std::uint32_t>(static_cast<unsigned char>(d));
}

inline std::string ToFourCC(std::uint32_t type) {
  std::string text(4, ' ');
  text[0] = static_cast<char>(type >> 24);
  text[1] = static_cast<char>(type >> 16);
  text[2] = static_cast<char>(type >> 8);
  text[3] = static_cast<char>(type);
  return text;
}

// 内存中某个盒子的视图。
struct BoxView {
  std::uint32_t type = 0;
  std::uint8_t* payload = nullptr;
  std::uint64_t payload_size = 0;
  std::uint64_t size = 0;
};

// 在 [cursor, end) 范围内读取下一个盒子；失败时返回 false。
inline bool NextBox(std::uint8_t*& cursor, std::uint8_t* end, BoxView& box) {
  if (end - cursor < 8) {
    return false;
  }
  std::uint64_t size = ReadU32(cursor);
  const std::uint32_t type = ReadU32(cursor + 4);
  std::uint64_t header_size = 8;
  if (size == 1) {
    if (end - cursor < 16) {
      return false;
    }
    size = ReadU64(cursor + 8);
    header_size = 16;
  } else if (size == 0) {
    size = static_cast<std::uint64_t>(end - cursor);
  }
  const auto remaining = static_cast<std::uint64_t>(end - cursor);
  if (size < header_size || size > remaining) {
    return false;
  }
  box.type = type;
  box.payload = cursor + header_size;
  box.payload_size = size - header_size;
  box.size = size;
  cursor += size;
  return true;
}

// 在 data 指向的盒子序列中查找直接子盒子。
inline bool FindBox(std::uint8_t* data, std::uint64_t size, std::uint32_t type, BoxView& out) {
  if (data == nullptr || size < 8) {
    return false;
  }
  std::uint8_t* cursor = data;
  std::uint8_t* end = data + size;
  BoxView box;
  while (NextBox(cursor, end, box)) {
    if (box.type == type) {
      out = box;
      return true;
    }
  }
  return false;
}

// 文件中的顶层盒子位置信息。
struct StreamBox {
  std::uint32_t type = 0;
  std::uint64_t offset = 0;
  std::uint64_t header_size = 0;
  std::uint64_t size = 0;
};

// 从文件流读取 offset 处的盒子头。
inline bool ReadStreamBox(std::ifstream& file, std::uint64_t offset, std::uint64_t file_size,
                          StreamBox& box) {
  if (offset > file_size || file_size - offset < 8) {
    return false;
  }
  std::uint8_t header[16] = {};
  file.clear();
  file.seekg(static_cast<std::streamoff>(offset));
  if (!file.read(reinterpret_cast<char*>(header), 8)) {
    return false;
  }
  std::uint64_t size = ReadU32(header);
  const std::uint32_t type = ReadU32(header + 4);
  std::uint64_t header_size = 8;
  if (size == 1) {
    if (file_size - offset < 16 || !file.read(reinterpret_cast<char*>(header + 8), 8)) {
      return false;
    }
    size = ReadU64(header + 8);
    header_size = 16;
  } else if (size == 0) {
    size = file_size - offset;
  }
  if (size < header_size || size > file_size - offset) {
    return false;
  }
  box.type = type;
  box.offset = offset;
  box.header_size = header_size;
  box.size = size;
  return true;
}

// 顺序列出文件的全部顶层盒子；容忍尾部非盒子数据，仅在首个盒子畸形时失败。
inline bool ListTopLevelBoxes(std::ifstream& file, std::uint64_t file_size,
                              std::vector<StreamBox>& boxes) {
  boxes.clear();
  std::uint64_t offset = 0;
  while (offset < file_size) {
    StreamBox box;
    if (!ReadStreamBox(file, offset, file_size, box) || box.size == 0) {
      return !boxes.empty();
    }
    boxes.push_back(box);
    offset += box.size;
  }
  return true;
}

// 从内存缓冲区读取 offset 处的盒子头。
inline bool ReadMemoryBox(const std::uint8_t* data, std::uint64_t file_size, std::uint64_t offset,
                          StreamBox& box) {
  if (data == nullptr || offset > file_size || file_size - offset < 8) {
    return false;
  }
  const std::uint8_t* p = data + offset;
  std::uint64_t size = ReadU32(p);
  const std::uint32_t type = ReadU32(p + 4);
  std::uint64_t header_size = 8;
  if (size == 1) {
    if (file_size - offset < 16) {
      return false;
    }
    size = ReadU64(p + 8);
    header_size = 16;
  } else if (size == 0) {
    size = file_size - offset;
  }
  if (size < header_size || size > file_size - offset) {
    return false;
  }
  box.type = type;
  box.offset = offset;
  box.header_size = header_size;
  box.size = size;
  return true;
}

// 顺序列出内存缓冲区的全部顶层盒子；容忍尾部非盒子数据，仅在首个盒子畸形时失败。
inline bool ListTopLevelBoxes(const std::uint8_t* data, std::uint64_t file_size,
                              std::vector<StreamBox>& boxes) {
  boxes.clear();
  std::uint64_t offset = 0;
  while (offset < file_size) {
    StreamBox box;
    if (!ReadMemoryBox(data, file_size, offset, box) || box.size == 0) {
      return !boxes.empty();
    }
    boxes.push_back(box);
    offset += box.size;
  }
  return true;
}

}  // namespace videobox::mp4
