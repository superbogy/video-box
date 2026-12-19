#pragma once

#include <cstddef>
#include <cstdint>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

#include "videobox/box.h"
#include "videobox/status.h"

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
  /**
   * Constructs a parser over an in-memory buffer.
   *
   * The buffer contents are copied, so the caller may release `data` right
   * after construction. The parser is treated as already opened: calling
   * open() is a no-op that succeeds.
   *
   * @param data  Raw MP4/MOV bytes
   * @param size  Buffer length in bytes
   * @param label Name used in error messages (defaults to "<memory>")
   */
  Parser(const std::uint8_t* data, std::size_t size, std::string label = "<memory>");

  /**
   * 打开输入文件并记录文件大小，重复调用无副作用。
   *
   * @returns Ok 表示文件已打开；失败返回 kIoError，消息包含输入文件路径
   * 不抛出异常，错误通过 Status 返回
   */
  Status open();
  /** 关闭文件 */
  void close();

  /** 读取 [offset, offset + len) 的原始字节，超出文件末尾时自动截断 */
  std::vector<char> read_at(uint64_t offset, std::size_t len);
  /** 预读一段数据到缓存块，之后的字段读取都在块内完成 */
  void prefetch(uint64_t offset, std::size_t len);
  /**
   * 从已预读的缓存块中读取字节。
   *
   * 失败时置位内部错误并返回空 vector；错误由返回 Status 的公开方法上报。
   */
  std::vector<char> read_bytes(uint64_t offset, std::size_t len);

  /**
   * 读取 1 字节无符号整数。
   *
   * 失败时置位内部错误并返回 0；错误由返回 Status 的公开方法上报。
   */
  uint8_t read_uint8(uint64_t offset);
  /**
   * 读取 2 字节大端无符号整数。
   *
   * 失败时置位内部错误并返回 0；错误由返回 Status 的公开方法上报。
   */
  uint16_t read_uint16(uint64_t offset);
  /**
   * 读取 4 字节大端无符号整数。
   *
   * 失败时置位内部错误并返回 0；错误由返回 Status 的公开方法上报。
   */
  uint32_t read_uint32(uint64_t offset);
  /**
   * 读取 8 字节大端无符号整数。
   *
   * 失败时置位内部错误并返回 0；错误由返回 Status 的公开方法上报。
   */
  uint64_t read_uint64(uint64_t offset);
  /**
   * 读取 2 字节大端有符号整数。
   *
   * 失败时置位内部错误并返回 0；错误由返回 Status 的公开方法上报。
   */
  int16_t read_int16(uint64_t offset);
  /**
   * 读取 4 字节大端有符号整数。
   *
   * 失败时置位内部错误并返回 0；错误由返回 Status 的公开方法上报。
   */
  int32_t read_int32(uint64_t offset);

  /**
   * 读取 4 字节 FourCC。
   *
   * 失败时置位内部错误并返回空串；错误由返回 Status 的公开方法上报。
   */
  std::string read_four_char_code(uint64_t offset);
  /** 解码 mdhd 的 language（3 个 5 bit 字符，各加 0x60） */
  std::string decode_language(uint16_t lang);

  /**
   * 读取 offset 处的 Box 头部，以文件大小为边界。
   *
   * size 字段按原始语义处理：size == 1 时读取 16 字节头部与 64 位 largesize，
   * 要求 largesize >= 16 且不超出文件；size == 0 表示延伸到文件尾，data_size 按
   * 64 位计算（BoxHeader::size 仅为 uint32_t 饱和值，不得用于计算盒总大小）。
   *
   * @param offset 头部起始文件偏移
   * @param out    输出参数，成功时写入解析结果
   * @returns Ok 表示成功；失败返回 kParseError，消息包含输入文件路径、偏移与 size
   * 不抛出异常，错误通过 Status 返回
   */
  Status read_box_header(uint64_t offset, BoxHeader& out);
  /**
   * 逐个读取 [offset, end) 区间内的 Box 头部，以 end 为边界。
   *
   * size == 0 在子盒场景表示延伸到 end；size == 1 使用 16 字节头部与 largesize，
   * 要求 largesize >= 16 且不超出 end；普通盒要求 size >= 8 且不超出 end。
   * 畸形/越界盒若前面已解析到有效盒则停止扫描并返回 Ok（out 为已解析前缀），
   * 若首个盒即畸形/越界则返回 kParseError；不足 8 字节残余同样停止扫描。
   *
   * @param offset 区间起始文件偏移
   * @param end    区间结束文件偏移
   * @param out    输出参数，成功时写入解析到的头部列表
   * @returns Ok 表示成功；首个盒非法时返回 kParseError，消息包含输入文件路径与偏移
   * 不抛出异常，错误通过 Status 返回
   */
  Status parse_box_headers(uint64_t offset, uint64_t end, std::vector<BoxHeader>& out);
  /**
   * 读取文件顶层 Box，结果缓存在 headers_ 中。
   *
   * @param out 输出参数，成功时写入顶层 Box 头部列表
   * @returns Ok 表示成功（无顶层 Box 时 out 为空）；失败返回 kParseError
   * 不抛出异常，错误通过 Status 返回
   */
  Status parse_box_headers(std::vector<BoxHeader>& out);
  /**
   * 在 parent 的数据区中查找第一个指定类型的子 Box。
   *
   * @param parent 父 Box
   * @param type   子 Box 类型（FourCC）
   * @param out    输出参数，未找到时为 std::nullopt
   * @returns Ok 表示查找完成（未找到亦为 Ok）；失败返回 kParseError
   * 不抛出异常，错误通过 Status 返回
   */
  Status find_child(BoxHeader& parent, const std::string& type, std::optional<BoxHeader>& out);
  /**
   * 在 parent 的数据区中查找所有指定类型的子 Box。
   *
   * @param parent 父 Box
   * @param type   子 Box 类型（FourCC）
   * @param out    输出参数，未找到时为空 vector
   * @returns Ok 表示查找完成（未找到亦为 Ok）；失败返回 kParseError
   * 不抛出异常，错误通过 Status 返回
   */
  Status find_children(BoxHeader& parent, const std::string& type,
                       std::vector<BoxHeader>& out);

  /**
   * 解析 ftyp 盒子的主品牌。
   *
   * @param box ftyp Box
   * @param out 输出参数，成功时写入 4 字节品牌
   * @returns Ok 表示成功；失败返回 kParseError，消息包含输入文件路径与偏移
   * 不抛出异常，错误通过 Status 返回
   */
  Status parse_ftyp(BoxHeader& box, std::string& out);
  /**
   * 解析 elst 盒子的编辑列表。
   *
   * @param box elst Box
   * @param out 输出参数，成功时写入条目列表
   * @returns Ok 表示成功；失败返回 kParseError，消息包含输入文件路径与偏移
   * 不抛出异常，错误通过 Status 返回
   */
  Status parse_elst(BoxHeader& box, std::vector<ElstEntry>& out);
  /**
   * 解析 mdhd 盒子的媒体头。
   *
   * @param box mdhd Box
   * @param out 输出参数，成功时写入解析结果
   * @returns Ok 表示成功；失败返回 kParseError，消息包含输入文件路径与偏移
   * 不抛出异常，错误通过 Status 返回
   */
  Status parse_mdhd(BoxHeader& box, Mdhd& out);
  /**
   * 解析 mvhd 盒子的影片头。
   *
   * @param box mvhd Box
   * @param out 输出参数，成功时写入解析结果
   * @returns Ok 表示成功；失败返回 kParseError
   * 不抛出异常，错误通过 Status 返回
   */
  Status parse_mvhd(BoxHeader& box, Mvhd& out);
  /**
   * 解析 hdlr 盒子的处理器类型与名称。
   *
   * @param box hdlr Box
   * @param out 输出参数，成功时写入解析结果
   * @returns Ok 表示成功；失败返回 kParseError，消息包含输入文件路径与偏移
   * 不抛出异常，错误通过 Status 返回
   */
  Status parse_hdlr(BoxHeader& box, Hdlr& out);
  /**
   * 解析 stsd 中的 sample entry；handler_type 决定按视频（vide）还是音频（soun）布局解析。
   *
   * @param box          stsd Box
   * @param handler_type 轨道处理器类型
   * @param out          输出参数，成功时写入 sample entry 列表
   * @returns Ok 表示成功；失败返回 kParseError
   * 不抛出异常，错误通过 Status 返回
   */
  Status parse_stsd(BoxHeader& box, const std::string& handler_type,
                    std::vector<SampleEntry>& out);
  /**
   * 读取以 NUL 结尾的字符串。
   *
   * 失败时置位内部错误并返回空串；错误由返回 Status 的公开方法上报。
   */
  std::string read_cstring(uint64_t offset, uint64_t max_len);
  /**
   * 解析 stts 盒子的时间到采样表。
   *
   * @param box stts Box
   * @param out 输出参数，成功时写入条目列表
   * @returns Ok 表示成功；失败返回 kParseError
   * 不抛出异常，错误通过 Status 返回
   */
  Status parse_stts(BoxHeader& box, std::vector<SttsEntry>& out);
  /**
   * 解析 stsc 盒子的采样到块表。
   *
   * @param box stsc Box
   * @param out 输出参数，成功时写入条目列表
   * @returns Ok 表示成功；失败返回 kParseError
   * 不抛出异常，错误通过 Status 返回
   */
  Status parse_stsc(BoxHeader& box, std::vector<StscEntry>& out);
  /**
   * 解析 stsz 盒子的采样大小表。
   *
   * @param box stsz Box
   * @param out 输出参数，成功时写入解析结果
   * @returns Ok 表示成功；失败返回 kParseError
   * 不抛出异常，错误通过 Status 返回
   */
  Status parse_stsz(BoxHeader& box, StszEntry& out);
  /**
   * 解析 stss 盒子的同步样本表。
   *
   * @param box stss Box
   * @param out 输出参数，成功时写入样本序号列表
   * @returns Ok 表示成功；失败返回 kParseError
   * 不抛出异常，错误通过 Status 返回
   */
  Status parse_stss(BoxHeader& box, std::vector<uint32_t>& out);
  /**
   * 解析 stco 盒子的 32 位块偏移表。
   *
   * @param box stco Box
   * @param out 输出参数，成功时写入块偏移列表
   * @returns Ok 表示成功；失败返回 kParseError
   * 不抛出异常，错误通过 Status 返回
   */
  Status parse_stco(BoxHeader& box, std::vector<uint32_t>& out);
  /**
   * 解析 co64 盒子的 64 位块偏移表。
   *
   * @param box co64 Box
   * @param out 输出参数，成功时写入块偏移列表
   * @returns Ok 表示成功；失败返回 kParseError
   * 不抛出异常，错误通过 Status 返回
   */
  Status parse_co64(BoxHeader& box, std::vector<uint64_t>& out);
  /**
   * 解析 trex 盒子的轨道扩展默认值。
   *
   * @param box trex Box
   * @param out 输出参数，成功时写入解析结果
   * @returns Ok 表示成功；失败返回 kParseError
   * 不抛出异常，错误通过 Status 返回
   */
  Status parse_trex(BoxHeader& box, Trex& out);
  /**
   * 解析 moov 盒子的影片头与轨道。
   *
   * @param box moov Box
   * @param out 输出参数，成功时写入解析结果
   * @returns Ok 表示成功；失败返回首个失败点的错误
   * 不抛出异常，错误通过 Status 返回
   */
  Status parse_moov(BoxHeader& box, Moov& out);
  /**
   * 解析 tkhd 盒子的轨道头。
   *
   * @param box tkhd Box
   * @param out 输出参数，成功时写入解析结果
   * @returns Ok 表示成功；失败返回 kParseError
   * 不抛出异常，错误通过 Status 返回
   */
  Status parse_tkhd(BoxHeader& box, Tkhd& out);
  /**
   * 解析 trak 盒子的轨道信息。
   *
   * @param box trak Box
   * @param out 输出参数，成功时写入解析结果
   * @returns Ok 表示成功；失败返回首个失败点的错误
   * 不抛出异常，错误通过 Status 返回
   */
  Status parse_trak(BoxHeader& box, Trak& out);
  /**
   * 查找第一个 moov Box。
   *
   * @param out 输出参数，未找到时为 std::nullopt
   * @returns Ok 表示查找完成（未找到亦为 Ok）；失败返回 kParseError
   * 不抛出异常，错误通过 Status 返回
   */
  Status get_moov(std::optional<BoxHeader>& out);

  /**
   * 查找 ftyp Box。
   *
   * @param out 输出参数，未找到时为 std::nullopt（当前无实现，保持为空）
   * @returns Status 结果
   * 不抛出异常，错误通过 Status 返回
   */
  Status get_ftyp(std::optional<Ftype>& out);

  /**
   * 查找首个视频轨道的编码信息。
   *
   * @param out 输出参数，未找到时为 std::nullopt
   * @returns Ok 表示查找完成（未找到亦为 Ok）；失败返回首个失败点的错误
   * 不抛出异常，错误通过 Status 返回
   */
  Status get_video_codec(std::optional<VideoCodec>& out);

  /**
   * 从偏移 0 开始严格解析全部顶层 Box，结果按文件顺序写入 out。
   *
   * 每个 Box 需满足 size >= header_size 且结束位置不超过文件大小：size == 1 时用
   * largesize（不小于 16），size == 0 表示延伸到文件尾；必须恰好消费到文件大小，
   * 存在尾部不足 8 字节的残余或越界 Box 均返回错误。
   *
   * @param out 输出参数，成功时按文件顺序写入全部顶层 Box 头部
   * @returns Ok 表示成功；失败返回 kParseError，消息包含输入文件路径与偏移/长度
   * 不抛出异常，错误通过 Status 返回
   */
  Status parse_top_level_boxes(std::vector<BoxHeader>& out);
  /**
   * 读取文件区间 [offset, offset + length) 的原始字节。
   *
   * @param offset 起始文件偏移
   * @param length 需要读取的字节数
   * @param out    输出参数，成功时 out.size() == length
   * @returns Ok 表示成功；区间溢出或超出文件大小返回 kParseError，I/O 失败返回 kIoError
   * 不抛出异常，错误通过 Status 返回
   */
  Status read_range(uint64_t offset, uint64_t length, std::vector<char>& out);
  /**
   * 按文件偏移读取 4 字节大端无符号整数（内部先预读所需字节）。
   *
   * @param offset 起始文件偏移
   * @param out    输出参数，成功后写入读取结果
   * @returns Ok 表示成功；越界或不在预读块内返回 kParseError
   * 不抛出异常，错误通过 Status 返回
   */
  Status read_u32(uint64_t offset, uint32_t& out);
  /**
   * 向调用方内存缓冲区写入大端 4 字节无符号整数，不访问文件。
   *
   * @param buffer 目标缓冲区
   * @param offset 写入位置（相对 buffer 起始）
   * @param value  待写入的整数
   * @returns Ok 表示成功；offset + 4 超出 buffer.size() 返回 kParseError，不写入部分字节
   * 不抛出异常，错误通过 Status 返回
   */
  Status write_u32(std::vector<char>& buffer, uint64_t offset, uint32_t value);
  /**
   * 向调用方内存缓冲区写入大端 8 字节无符号整数，不访问文件。
   *
   * @param buffer 目标缓冲区
   * @param offset 写入位置（相对 buffer 起始）
   * @param value  待写入的整数
   * @returns Ok 表示成功；offset + 8 超出 buffer.size() 返回 kParseError，不写入部分字节
   * 不抛出异常，错误通过 Status 返回
   */
  Status write_u64(std::vector<char>& buffer, uint64_t offset, uint64_t value);

 private:
  /** 仅在尚未处于错误态时记录首个错误 */
  void SetError(ErrorCode code, const std::string& message);
  /** 拼接越界读取的错误消息（含输入路径、偏移、预读块起点与块大小） */
  std::string RangeErrorMessage(uint64_t offset, std::size_t len) const;

  std::string input_;
  std::vector<BoxHeader> headers_;
  uint64_t file_size_ = 0;
  bool memory_source_ = false;
  std::vector<char> memory_;
  std::ifstream file_;
  ParserBlock block_;
  /** 锁存的首个错误，不提供重置 */
  Status error_;
};

}  // namespace videobox
