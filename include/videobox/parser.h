#pragma once

#include <cstdint>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

#include "videobox/box.h"

namespace videobox {

/** 解析时的预读块：字段读取都在该块内完成 */
struct ParserBlock {
  uint64_t start = 0;
  std::vector<char> data;
};

/** 读取 Box 头部时预读的字节数：8(size+type) + 8(largesize) + 16(uuid usertype) */
inline constexpr int BoxHeaderPeekSize = 32;
inline constexpr int DefaultBoxHeaderSize = 8;

/**
 * MP4/MOV（ISO BMFF）盒子解析器
 *
 * 按需读取文件：每次只把一个 Box（或头部）读入预读块，不整文件载入内存。
 * 使用前需先调用 open()，解析结束后调用 close()。
 */
class Parser {
 public:
  explicit Parser(std::string input);

  /** 打开输入文件并记录文件大小，重复调用无副作用 */
  void open();
  /** 关闭文件 */
  void close();

  /** 读取 [offset, offset + len) 的原始字节，超出文件末尾时自动截断 */
  std::vector<char> read_at(uint64_t offset, std::size_t len);
  /** 预读一段数据到缓存块，之后的字段读取都在块内完成 */
  void prefetch(uint64_t offset, std::size_t len);
  /** 从已预读的缓存块中读取字节 */
  std::vector<char> read_bytes(uint64_t offset, std::size_t len);

  uint8_t read_uint8(uint64_t offset);
  uint16_t read_uint16(uint64_t offset);
  uint32_t read_uint32(uint64_t offset);
  uint64_t read_uint64(uint64_t offset);
  int16_t read_int16(uint64_t offset);
  int32_t read_int32(uint64_t offset);

  /** 读取 4 字节 FourCC */
  std::string read_four_char_code(uint64_t offset);
  /** 解码 mdhd 的 language（3 个 5 bit 字符，各加 0x60） */
  std::string decode_language(uint16_t lang);

  /** 读取 offset 处的 Box 头部 */
  BoxHeader read_box_header(uint64_t offset);
  /** 逐个读取 [offset, end) 区间内的 Box 头部 */
  std::vector<BoxHeader> parse_box_headers(uint64_t offset, uint64_t end);
  /** 读取文件顶层 Box，结果缓存在 headers_ 中 */
  std::vector<BoxHeader> parse_box_headers();
  /** 在 parent 的数据区中查找第一个指定类型的子 Box */
  std::optional<BoxHeader> find_child(BoxHeader& parent, std::string type);
  /** 在 parent 的数据区中查找所有指定类型的子 Box */
  std::vector<BoxHeader> find_children(BoxHeader& parent, std::string type);

  std::string parse_ftyp(BoxHeader& box);
  std::vector<ElstEntry> parse_elst(BoxHeader& box);
  Mdhd parse_mdhd(BoxHeader& box);
  Mvhd parse_mvhd(BoxHeader& box);
  Hdlr parse_hdlr(BoxHeader& box);
  /** 解析 stsd 中的 sample entry；handler_type 决定按视频（vide）还是音频（soun）布局解析 */
  std::vector<SampleEntry> parse_stsd(BoxHeader& box, const std::string& handler_type);
  std::string read_cstring(uint64_t offset, uint64_t max_len);
  std::vector<SttsEntry> parse_stts(BoxHeader& box);
  std::vector<StscEntry> parse_stsc(BoxHeader& box);
  StszEntry parse_stsz(BoxHeader& box);
  std::vector<uint32_t> parse_stss(BoxHeader &box);
  std::vector<uint32_t> parse_stco(BoxHeader& box);
  std::vector<uint64_t> parse_co64(BoxHeader &box);
  Trex parse_trex(BoxHeader& box);
  Moov parse_moov(BoxHeader& box);
  Tkhd parse_tkhd(BoxHeader& box);
  Trak parse_trak(BoxHeader &box);
  /** 查找第一个 moov Box */
  std::optional<BoxHeader> get_moov(void);

  std::optional<Ftype> get_ftyp();

  std::optional<VideoCodec> get_video_codec();



 private:
  std::string input_;
  std::vector<BoxHeader> headers_;
  uint64_t file_size_ = 0;
  std::ifstream file_;
  ParserBlock block_;
};

}  // namespace videobox
