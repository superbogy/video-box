#include "videobox/parser.h"
#include "videobox/box.h"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <locale>
#include <codecvt>
#include <string>

#include <optional>
#include <stdexcept>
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
}  // namespace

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

std::string Parser::read_cstring(uint64_t offset, uint64_t max_len) {
  const uint64_t end = std::min(offset + max_len, file_size_);
  if (end <= offset) {
    return "";
  }
  const std::vector<char> bytes = read_bytes(offset, end - offset);
  const auto zero = std::find(bytes.begin(), bytes.end(), '\0');
  return std::string(bytes.begin(), zero);  // 没有 NUL 时 zero == end()，即整段
}

BoxHeader Parser::read_box_header(uint64_t offset) {
  prefetch(offset, BoxHeaderPeekSize);
  BoxHeader header;
  uint32_t size = read_uint32(offset);
  std::string type = read_four_char_code(offset + 4);
  std::cout << "Box size: " << size << ", type: " << type << std::endl;
  header.size = size;
  header.type = type;
  header.offset = offset;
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

  // 普通路径：头部固定 8 字节，数据区从 offset + header_size 开始
  uint64_t header_size = DefaultBoxHeaderSize;
  if (type == "uuid") {
    // uuid box：type 之后还有 16 字节 usertype，属于扩展头部
    const uint64_t uuid_header_size = header_size + 16;
    if (size < uuid_header_size) {
      throw ("Invalid uuid box size");
    }
    std::vector<char> user_type = read_bytes(offset + header_size, 16);
    header.user_type = std::string(user_type.begin(), user_type.end());
    header_size = uuid_header_size;
  }
  header.header_size = header_size;
  header.data_start = offset + header_size;
  header.data_size = size - header_size;
  return header;
}

std::vector<BoxHeader> Parser::parse_box_headers(uint64_t offset, uint64_t end) {
  std::vector<BoxHeader> headers;
  uint64_t pos = offset;
  while (pos + 8 <= end) {
    BoxHeader header = read_box_header(pos);
    if (header.size < 8) {
      break;  // 异常 size，防止死循环
    }
    headers.push_back(header);
    pos += header.size;
  }
  return headers;
}

std::vector<BoxHeader> Parser::parse_box_headers() {
  if (headers_.empty()) {
    headers_ = parse_box_headers(0, file_size_);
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
    pos += 4;
  }
  uint16_t lang = read_uint16(pos);
  pos += 2;
  mdhd.language = decode_language(lang);
  if (mdhd.timescale > 0) {
    mdhd.duration_seconds = static_cast<double>(mdhd.duration) / mdhd.timescale;
  }
  return mdhd;
}

Hdlr Parser::parse_hdlr(BoxHeader& box) {
  prefetch(box.data_start, box.data_size);
  if (box.data_start + 4 > file_size_) {
    throw ("Invalid box size");
  }
  Hdlr hdlr;
  uint64_t pos = box.data_start;
  pos += 8;  // 4 version + flags, 4 pre_defined
  hdlr.type = read_four_char_code(pos);
  pos += 4;
  pos += 12; // reserved
  hdlr.name = read_cstring(pos, box.data_start + box.data_size - pos);
 
  return hdlr;
}


std::vector<SttsEntry> Parser::parse_stts(BoxHeader &box) {
  prefetch(box.data_start, box.data_size);
  uint64_t pos = box.data_start + 4;
  uint32_t sample_count = read_uint32(pos);
  pos += 4;
  std::vector<SttsEntry> stts_entries;
  for (uint32_t i = 0; i < sample_count; i++) {
    SttsEntry stts;
    stts.sample_count = read_uint32(pos);
    pos += 4;
    stts.sample_delta = read_uint32(pos);
    pos += 4;
    stts_entries.push_back(stts);
  }
  return stts_entries;
}

std::vector<StscEntry> Parser::parse_stsc(BoxHeader &box) {
  prefetch(box.data_start, box.data_size);
  uint64_t pos = box.data_start + 4;
  uint32_t sample_count = read_uint32(pos);
  pos += 4;
  std::vector<StscEntry> stsc_entries;
  for (uint32_t i = 0; i < sample_count; i++) {
    StscEntry stsc;
    stsc.first_chunk = read_uint32(pos);
    pos += 4;
    stsc.samples_per_chunk = read_uint32(pos);
    pos += 4;
    stsc.sample_description_index = read_uint32(pos);
    pos += 4;
    stsc_entries.push_back(stsc);
  }
  return stsc_entries;
}

StszEntry Parser::parse_stsz(BoxHeader &box) {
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
    
    return stsz;
  }
  std::vector<uint32_t> entry_sizes;
  for (uint32_t i = 0; i < sample_count; i++) {
    entry_sizes.push_back(read_uint32(pos));
    pos += 4;
  }
  stsz.entry_sizes = entry_sizes;
  return stsz;
}

std::vector<uint32_t> Parser::parse_stco(BoxHeader &box) {
  prefetch(box.data_start, box.data_size);
  uint64_t pos = box.data_start + 4;
  uint32_t sample_count = read_uint32(pos);
  pos += 4;
  std::vector<uint32_t> samples;
  for (uint32_t i = 0; i < sample_count; i++) {
    samples.push_back(read_uint32(pos));
    pos += 4;
  }
  return samples;
}

std::vector<uint64_t> Parser::parse_co64(BoxHeader &box) {
  prefetch(box.data_start, box.data_size);
  uint64_t pos = box.data_start + 4;
  uint32_t sample_count = read_uint32(pos);
  pos += 4;
  std::vector<uint64_t> samples;
  for (uint32_t i = 0; i < sample_count; i++) {
    samples.push_back(read_uint64(pos));
    pos += 8;
  }
  return samples;
}

std::vector<uint32_t> Parser::parse_stss(BoxHeader &box) {
  prefetch(box.data_start, box.data_size);
  uint64_t pos = box.data_start + 4;
  uint32_t sample_count = read_uint32(pos);
  pos += 4;
  std::vector<uint32_t> samples;
  for (uint32_t i = 0; i < sample_count; i++) {
    samples.push_back(read_uint32(pos));
    pos += 4;
  }
  return samples;
}

Trex Parser::parse_trex(BoxHeader &box) {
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
 
  return trex;
}

Tkhd Parser::parse_tkhd(BoxHeader &box) {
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
  return tkhd;
}

Mvhd Parser::parse_mvhd(BoxHeader& box) {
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
  return mvhd;
}

Trak Parser::parse_trak(BoxHeader& box) {
  Trak trak;

  if (auto tkhd = find_child(box, "tkhd")) {
    trak.tkhd = parse_tkhd(*tkhd);
  }

  // trak → edts → elst
  if (auto edts = find_child(box, "edts")) {
    if (auto elst = find_child(*edts, "elst")) {
      trak.edts.elst = parse_elst(*elst);
    }
  }

  // trak → mdia → mdhd / hdlr / minf → stbl
  if (auto mdia = find_child(box, "mdia")) {
    if (auto mdhd = find_child(*mdia, "mdhd")) {
      trak.mdia.mdhd = parse_mdhd(*mdhd);
    }
    if (auto hdlr = find_child(*mdia, "hdlr")) {
      trak.mdia.hdlr = parse_hdlr(*hdlr);
    }
    if (auto minf = find_child(*mdia, "minf")) {
      if (auto stbl = find_child(*minf, "stbl")) {
        Stbl& data = trak.mdia.minf.stbl;
        if (auto child = find_child(*stbl, "stts")) {
          data.stts = parse_stts(*child);
        }
        if (auto child = find_child(*stbl, "stsc")) {
          data.stsc = parse_stsc(*child);
        }
        if (auto child = find_child(*stbl, "stsz")) {
          data.stsz = parse_stsz(*child);
        }
        if (auto child = find_child(*stbl, "stco")) {
          data.stco = parse_stco(*child);
        }
        if (auto child = find_child(*stbl, "co64")) {
          data.co64 = parse_co64(*child);
        }
        if (auto child = find_child(*stbl, "stss")) {
          data.stss = parse_stss(*child);
        }
      }
    }
  }
  return trak;
}

Moov Parser::parse_moov(BoxHeader& box) {
  Moov moov;
  std::cout << "moov: " << box.type << std::endl;
  if (auto mvhd = find_child(box, "mvhd")) {
    std::cout << "mvhd: " << mvhd->type << std::endl;
    moov.mvhd = parse_mvhd(*mvhd);
  }
  for (BoxHeader& trak_box : find_children(box, "trak")) {
    moov.trak.push_back(parse_trak(trak_box));
  }
  return moov;
}

std::optional<BoxHeader> Parser::get_moov() {
  std::vector<BoxHeader> boxes = parse_box_headers();
  auto moov_box = std::find_if(boxes.begin(), boxes.end(), [](const auto& box) { return box.type == "moov"; });

  if (moov_box != boxes.end()) {
    return *moov_box;
  }
  return std::nullopt;
}

std::vector<SampleEntry> Parser::parse_stsd(BoxHeader& box, const std::string& handler_type) {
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
  return entries;
}

std::optional<VideoCodec> Parser::get_video_codec() {
  auto moov_box = get_moov();
  if (!moov_box) {
    return std::nullopt;
  }

  auto trak_boxes = find_children(*moov_box, "trak");
  if (trak_boxes.empty()) {
    return std::nullopt;
  }
  for (BoxHeader& trak_box : trak_boxes) {
    auto mdia = find_child(trak_box, "mdia");
    if (!mdia) {
      continue;
    }
    auto hldr_box = find_child(*mdia, "hdlr");
    if (!hldr_box) {
      continue;
    }
    auto hdlr = parse_hdlr(*hldr_box);
    if (hdlr.type != "vide") {
      continue;
    }
    auto minf_box = find_child(*mdia, "minf");
    if (!minf_box) {
      continue;
    }
    auto stbl_box = find_child(*minf_box, "stbl");
    if (!stbl_box) {
      continue;
    }
    auto stsd_box = find_child(*stbl_box, "stsd");
    if (!stsd_box) {
      continue;
    }
    const std::vector<SampleEntry> stsd = parse_stsd(*stsd_box, "vide");
    if (stsd.empty()) {
      continue;
    }
    const SampleEntry& entry = stsd.front();

    auto mdhd_box = find_child(*mdia, "mdhd");
    if (!mdhd_box) {
      continue;
    }
    const Mdhd mdhd = parse_mdhd(*mdhd_box);

    auto stts_box = find_child(*stbl_box, "stts");
    const std::vector<SttsEntry> stts =
        stts_box ? parse_stts(*stts_box) : std::vector<SttsEntry>{};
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
      return codec;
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
    return codec;
  }
  return std::nullopt;
}


}// namespace videobox