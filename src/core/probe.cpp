#include "videobox/probe.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <numeric>
#include <string>
#include <utility>
#include <vector>

#include "videobox/mp4.h"

namespace videobox {
namespace {

std::string ContainerName(std::uint32_t brand) {
  if (brand == mp4::FourCC('q', 't', ' ', ' ')) {
    return "mov";
  }
  return "mp4";
}

std::string CodecName(std::uint32_t format) {
  switch (format) {
    case mp4::FourCC('a', 'v', 'c', '1'):
    case mp4::FourCC('a', 'v', 'c', '3'):
      return "H.264";
    case mp4::FourCC('h', 'v', 'c', '1'):
    case mp4::FourCC('h', 'e', 'v', '1'):
      return "HEVC";
    case mp4::FourCC('m', 'p', '4', 'v'):
      return "MPEG-4 Visual";
    case mp4::FourCC('v', 'p', '0', '9'):
      return "VP9";
    case mp4::FourCC('a', 'v', '0', '1'):
      return "AV1";
    case mp4::FourCC('m', 'p', '4', 'a'):
      return "AAC";
    case mp4::FourCC('a', 'l', 'a', 'c'):
      return "ALAC";
    case mp4::FourCC('O', 'p', 'u', 's'):
      return "Opus";
    case mp4::FourCC('a', 'c', '-', '3'):
      return "AC-3";
    case mp4::FourCC('e', 'c', '-', '3'):
      return "E-AC-3";
    case mp4::FourCC('.', 'm', 'p', '3'):
    case mp4::FourCC('m', 'p', '3', ' '):
      return "MP3";
    case mp4::FourCC('t', 'w', 'o', 's'):
      return "PCM (big-endian)";
    case mp4::FourCC('s', 'o', 'w', 't'):
      return "PCM (little-endian)";
    default:
      return mp4::ToFourCC(format);
  }
}

std::uint64_t ToMilliseconds(std::uint64_t value, std::uint32_t timescale) {
  if (timescale == 0) {
    return 0;
  }
  return value / timescale * 1000 + value % timescale * 1000 / timescale;
}

std::string Utf16BeToUtf8(const std::uint8_t* data, std::uint64_t size) {
  std::string text;
  for (std::uint64_t i = 0; i + 1 < size; i += 2) {
    std::uint32_t code_point = mp4::ReadU16(data + i);
    if (code_point >= 0xD800 && code_point <= 0xDBFF && i + 3 < size) {
      const std::uint32_t low = mp4::ReadU16(data + i + 2);
      if (low >= 0xDC00 && low <= 0xDFFF) {
        code_point = 0x10000 + ((code_point - 0xD800) << 10) + (low - 0xDC00);
        i += 2;
      }
    }
    if (code_point < 0x80) {
      text.push_back(static_cast<char>(code_point));
    } else if (code_point < 0x800) {
      text.push_back(static_cast<char>(0xC0 | (code_point >> 6)));
      text.push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
    } else if (code_point < 0x10000) {
      text.push_back(static_cast<char>(0xE0 | (code_point >> 12)));
      text.push_back(static_cast<char>(0x80 | ((code_point >> 6) & 0x3F)));
      text.push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
    } else {
      text.push_back(static_cast<char>(0xF0 | (code_point >> 18)));
      text.push_back(static_cast<char>(0x80 | ((code_point >> 12) & 0x3F)));
      text.push_back(static_cast<char>(0x80 | ((code_point >> 6) & 0x3F)));
      text.push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
    }
  }
  return text;
}

std::string TagKey(std::uint32_t type) {
  switch (type) {
    case mp4::FourCC('\xA9', 'n', 'a', 'm'):
      return "title";
    case mp4::FourCC('\xA9', 'A', 'R', 'T'):
      return "artist";
    case mp4::FourCC('a', 'A', 'R', 'T'):
      return "album_artist";
    case mp4::FourCC('\xA9', 'a', 'l', 'b'):
      return "album";
    case mp4::FourCC('\xA9', 'd', 'a', 'y'):
      return "creation_time";
    case mp4::FourCC('\xA9', 'c', 'm', 't'):
      return "comment";
    case mp4::FourCC('\xA9', 'g', 'e', 'n'):
      return "genre";
    case mp4::FourCC('\xA9', 't', 'o', 'o'):
      return "encoder";
    case mp4::FourCC('\xA9', 'w', 'r', 't'):
      return "composer";
    default:
      return {};
  }
}

std::string DecodeIlstText(std::uint32_t data_type, const std::uint8_t* value,
                           std::uint64_t size) {
  if (data_type == 1) {
    return std::string(reinterpret_cast<const char*>(value), static_cast<std::size_t>(size));
  }
  if (data_type == 2) {
    return Utf16BeToUtf8(value, size);
  }
  return {};
}

void ParseIlst(std::uint8_t* data, std::uint64_t size,
               std::map<std::string, std::string>& tags) {
  std::uint8_t* cursor = data;
  std::uint8_t* end = data + size;
  mp4::BoxView item;
  while (mp4::NextBox(cursor, end, item)) {
    const std::string key = TagKey(item.type);
    if (key.empty()) {
      continue;
    }
    mp4::BoxView data_box;
    if (!mp4::FindBox(item.payload, item.payload_size, mp4::FourCC('d', 'a', 't', 'a'), data_box) ||
        data_box.payload_size < 8) {
      continue;
    }
    const auto data_type = mp4::ReadU32(data_box.payload) & 0x00FFFFFFu;
    std::string text = DecodeIlstText(data_type, data_box.payload + 8, data_box.payload_size - 8);
    if (!text.empty()) {
      tags[key] = std::move(text);
    }
  }
}

void ParseMeta(std::uint8_t* payload, std::uint64_t size,
               std::map<std::string, std::string>& tags) {
  if (payload == nullptr || size < 8) {
    return;
  }
  // meta 是 full box，标准形式带 4 字节 version/flags；部分 QuickTime 文件省略。
  mp4::BoxView ilst;
  if (mp4::FindBox(payload + 4, size - 4, mp4::FourCC('i', 'l', 's', 't'), ilst) ||
      mp4::FindBox(payload, size, mp4::FourCC('i', 'l', 's', 't'), ilst)) {
    ParseIlst(ilst.payload, ilst.payload_size, tags);
  }
}

void ParseUdta(std::uint8_t* data, std::uint64_t size, std::map<std::string, std::string>& tags) {
  std::uint8_t* cursor = data;
  std::uint8_t* end = data + size;
  mp4::BoxView box;
  while (mp4::NextBox(cursor, end, box)) {
    if (box.type == mp4::FourCC('m', 'e', 't', 'a')) {
      ParseMeta(box.payload, box.payload_size, tags);
    }
  }
}

struct TrackInfo {
  bool is_video = false;
  bool is_audio = false;
  std::uint32_t codec = 0;
  std::uint32_t width = 0;
  std::uint32_t height = 0;
  std::uint32_t sample_rate = 0;
  std::uint32_t channels = 0;
  std::uint32_t timescale = 0;
  std::uint64_t duration = 0;
  std::uint64_t frame_count = 0;
  std::uint64_t frame_ticks = 0;
};

void ParseStsd(const mp4::BoxView& stsd, TrackInfo& track) {
  if (stsd.payload_size < 16) {
    return;
  }
  const std::uint32_t entry_count = mp4::ReadU32(stsd.payload + 4);
  if (entry_count == 0) {
    return;
  }
  std::uint8_t* entry = stsd.payload + 8;
  const std::uint64_t entry_size = mp4::ReadU32(entry);
  if (entry_size < 8 || entry_size > stsd.payload_size - 8) {
    return;
  }
  track.codec = mp4::ReadU32(entry + 4);
  if (track.is_video && entry_size >= 36) {
    track.width = mp4::ReadU16(entry + 32);
    track.height = mp4::ReadU16(entry + 34);
  } else if (track.is_audio && entry_size >= 36) {
    track.channels = mp4::ReadU16(entry + 24);
    track.sample_rate = mp4::ReadU32(entry + 32) >> 16;
  }
}

void ParseStts(const mp4::BoxView& stts, TrackInfo& track) {
  if (stts.payload_size < 8) {
    return;
  }
  const std::uint32_t entry_count = mp4::ReadU32(stts.payload + 4);
  if (stts.payload_size < 8 + static_cast<std::uint64_t>(entry_count) * 8) {
    return;
  }
  for (std::uint32_t i = 0; i < entry_count; ++i) {
    const std::uint8_t* entry = stts.payload + 8 + i * 8;
    const std::uint64_t count = mp4::ReadU32(entry);
    const std::uint64_t delta = mp4::ReadU32(entry + 4);
    track.frame_count += count;
    track.frame_ticks += count * delta;
  }
}

void ParseStbl(std::uint8_t* data, std::uint64_t size, TrackInfo& track) {
  std::uint8_t* cursor = data;
  std::uint8_t* end = data + size;
  mp4::BoxView box;
  while (mp4::NextBox(cursor, end, box)) {
    if (box.type == mp4::FourCC('s', 't', 's', 'd')) {
      ParseStsd(box, track);
    } else if (box.type == mp4::FourCC('s', 't', 't', 's')) {
      ParseStts(box, track);
    }
  }
}

void ParseMinf(std::uint8_t* data, std::uint64_t size, TrackInfo& track) {
  std::uint8_t* cursor = data;
  std::uint8_t* end = data + size;
  mp4::BoxView box;
  while (mp4::NextBox(cursor, end, box)) {
    if (box.type == mp4::FourCC('s', 't', 'b', 'l')) {
      ParseStbl(box.payload, box.payload_size, track);
    }
  }
}

void ParseMdia(std::uint8_t* data, std::uint64_t size, TrackInfo& track) {
  std::uint8_t* cursor = data;
  std::uint8_t* end = data + size;
  mp4::BoxView box;
  while (mp4::NextBox(cursor, end, box)) {
    if (box.type == mp4::FourCC('m', 'd', 'h', 'd') && box.payload_size >= 20) {
      const std::uint8_t version = box.payload[0];
      if (version == 1 && box.payload_size >= 32) {
        track.timescale = mp4::ReadU32(box.payload + 20);
        track.duration = mp4::ReadU64(box.payload + 24);
      } else {
        track.timescale = mp4::ReadU32(box.payload + 12);
        track.duration = mp4::ReadU32(box.payload + 16);
      }
    } else if (box.type == mp4::FourCC('h', 'd', 'l', 'r') && box.payload_size >= 12) {
      const std::uint32_t handler = mp4::ReadU32(box.payload + 8);
      track.is_video = handler == mp4::FourCC('v', 'i', 'd', 'e');
      track.is_audio = handler == mp4::FourCC('s', 'o', 'u', 'n');
    }
  }
  // hdlr 解析完成后再读采样表，才能区分视频/音频采样条目布局。
  cursor = data;
  while (mp4::NextBox(cursor, end, box)) {
    if (box.type == mp4::FourCC('m', 'i', 'n', 'f')) {
      ParseMinf(box.payload, box.payload_size, track);
    }
  }
}

void ParseTrak(const mp4::BoxView& trak, TrackInfo& track) {
  std::uint8_t* cursor = trak.payload;
  std::uint8_t* end = trak.payload + trak.payload_size;
  mp4::BoxView box;
  while (mp4::NextBox(cursor, end, box)) {
    if (box.type == mp4::FourCC('t', 'k', 'h', 'd') && box.payload_size >= 84) {
      if (box.payload[0] == 1 && box.payload_size >= 96) {
        track.width = mp4::ReadU32(box.payload + 88) >> 16;
        track.height = mp4::ReadU32(box.payload + 92) >> 16;
      } else {
        track.width = mp4::ReadU32(box.payload + 76) >> 16;
        track.height = mp4::ReadU32(box.payload + 80) >> 16;
      }
    } else if (box.type == mp4::FourCC('m', 'd', 'i', 'a')) {
      ParseMdia(box.payload, box.payload_size, track);
    }
  }
}

Rational ComputeFrameRate(std::uint64_t frames, std::uint64_t ticks, std::uint32_t timescale) {
  Rational rate;
  if (frames == 0 || ticks == 0 || timescale == 0) {
    return rate;
  }
  std::uint64_t numerator = frames * timescale;
  std::uint64_t denominator = ticks;
  const std::uint64_t divisor = std::gcd(numerator, denominator);
  numerator /= divisor;
  denominator /= divisor;
  if (numerator > 0xFFFFFFFFu || denominator > 0xFFFFFFFFu) {
    return rate;
  }
  rate.numerator = static_cast<std::uint32_t>(numerator);
  rate.denominator = static_cast<std::uint32_t>(denominator);
  return rate;
}

Status FillMediaInfo(std::vector<std::uint8_t>& moov_data, std::uint64_t moov_header_size,
                     std::uint32_t brand, std::uint64_t file_size, bool moov_before_mdat,
                     MediaInfo& info) {
  std::uint32_t movie_timescale = 0;
  std::uint64_t movie_duration = 0;
  std::vector<TrackInfo> tracks;
  std::map<std::string, std::string> tags;

  std::uint8_t* cursor = moov_data.data() + moov_header_size;
  std::uint8_t* end = moov_data.data() + moov_data.size();
  mp4::BoxView box;
  while (mp4::NextBox(cursor, end, box)) {
    if (box.type == mp4::FourCC('m', 'v', 'h', 'd') && box.payload_size >= 20) {
      if (box.payload[0] == 1 && box.payload_size >= 32) {
        movie_timescale = mp4::ReadU32(box.payload + 20);
        movie_duration = mp4::ReadU64(box.payload + 24);
      } else {
        movie_timescale = mp4::ReadU32(box.payload + 12);
        movie_duration = mp4::ReadU32(box.payload + 16);
      }
    } else if (box.type == mp4::FourCC('t', 'r', 'a', 'k')) {
      TrackInfo track;
      ParseTrak(box, track);
      tracks.push_back(track);
    } else if (box.type == mp4::FourCC('u', 'd', 't', 'a')) {
      ParseUdta(box.payload, box.payload_size, tags);
    } else if (box.type == mp4::FourCC('m', 'e', 't', 'a')) {
      ParseMeta(box.payload, box.payload_size, tags);
    }
  }

  info.container = ContainerName(brand);
  info.file_size = file_size;
  info.duration_ms = ToMilliseconds(movie_duration, movie_timescale);
  info.bitrate = info.duration_ms == 0 ? 0 : file_size * 8 * 1000 / info.duration_ms;
  info.moov_before_mdat = moov_before_mdat;
  info.video_streams.clear();
  info.audio_streams.clear();
  info.tags = std::move(tags);

  for (const auto& track : tracks) {
    if (track.is_video) {
      VideoStreamInfo stream;
      stream.codec = CodecName(track.codec);
      stream.width = track.width;
      stream.height = track.height;
      stream.frame_rate = ComputeFrameRate(track.frame_count, track.frame_ticks, track.timescale);
      stream.duration_ms = ToMilliseconds(track.duration, track.timescale);
      info.video_streams.push_back(std::move(stream));
    } else if (track.is_audio) {
      AudioStreamInfo stream;
      stream.codec = CodecName(track.codec);
      stream.sample_rate = track.sample_rate;
      stream.channels = track.channels;
      stream.duration_ms = ToMilliseconds(track.duration, track.timescale);
      info.audio_streams.push_back(std::move(stream));
    }
  }

  return Status::Ok();
}

struct TopLevelSelection {
  const mp4::StreamBox* moov = nullptr;
  const mp4::StreamBox* mdat = nullptr;
  const mp4::StreamBox* ftyp = nullptr;
};

TopLevelSelection SelectTopLevelBoxes(const std::vector<mp4::StreamBox>& boxes) {
  TopLevelSelection selection;
  for (const auto& box : boxes) {
    if (box.type == mp4::FourCC('m', 'o', 'o', 'v') && selection.moov == nullptr) {
      selection.moov = &box;
    } else if (box.type == mp4::FourCC('m', 'd', 'a', 't') && selection.mdat == nullptr) {
      selection.mdat = &box;
    } else if (box.type == mp4::FourCC('f', 't', 'y', 'p') && selection.ftyp == nullptr) {
      selection.ftyp = &box;
    }
  }
  return selection;
}

Status ValidateSelection(const TopLevelSelection& selection) {
  if (selection.moov == nullptr || selection.mdat == nullptr) {
    return Status::Error(ErrorCode::kUnsupportedFormat,
                         "unsupported MP4/MOV file (missing moov or mdat)");
  }
  if (selection.moov->size < 8 || selection.moov->size > 512ull * 1024 * 1024) {
    return Status::Error(ErrorCode::kParseError, "invalid moov box size");
  }
  return Status::Ok();
}

}  // namespace

Status ProbeMedia(const std::filesystem::path& input, MediaInfo& info) {
  std::ifstream file(input, std::ios::binary);
  if (!file) {
    return Status::Error(ErrorCode::kIoError, "failed to open input file: " + input.string());
  }

  std::error_code ec;
  const std::uint64_t file_size = std::filesystem::file_size(input, ec);
  if (ec) {
    return Status::Error(ErrorCode::kIoError, "failed to read file size: " + input.string());
  }

  std::vector<mp4::StreamBox> boxes;
  if (!mp4::ListTopLevelBoxes(file, file_size, boxes)) {
    return Status::Error(ErrorCode::kParseError, "failed to parse MP4 top-level boxes");
  }

  const TopLevelSelection selection = SelectTopLevelBoxes(boxes);
  const Status selection_status = ValidateSelection(selection);
  if (!selection_status.ok()) {
    return selection_status;
  }
  const mp4::StreamBox* moov = selection.moov;
  const mp4::StreamBox* mdat = selection.mdat;
  const mp4::StreamBox* ftyp = selection.ftyp;

  std::uint32_t brand = 0;
  if (ftyp != nullptr && ftyp->size >= 12 && ftyp->size <= 1024 * 1024) {
    std::vector<std::uint8_t> ftyp_data(static_cast<std::size_t>(ftyp->size));
    file.clear();
    file.seekg(static_cast<std::streamoff>(ftyp->offset));
    if (file.read(reinterpret_cast<char*>(ftyp_data.data()),
                  static_cast<std::streamsize>(ftyp_data.size()))) {
      brand = mp4::ReadU32(ftyp_data.data() + ftyp->header_size);
    }
  }

  std::vector<std::uint8_t> moov_data(static_cast<std::size_t>(moov->size));
  file.clear();
  file.seekg(static_cast<std::streamoff>(moov->offset));
  if (!file.read(reinterpret_cast<char*>(moov_data.data()),
                 static_cast<std::streamsize>(moov_data.size()))) {
    return Status::Error(ErrorCode::kIoError, "failed to read moov box");
  }

  return FillMediaInfo(moov_data, moov->header_size, brand, file_size, moov->offset < mdat->offset,
                       info);
}

Status ProbeMedia(const std::uint8_t* data, std::size_t size, MediaInfo& info) {
  if (data == nullptr && size != 0) {
    return Status::Error(ErrorCode::kInvalidArgument, "input buffer is null");
  }
  const std::uint64_t file_size = static_cast<std::uint64_t>(size);
  std::vector<mp4::StreamBox> boxes;
  if (!mp4::ListTopLevelBoxes(data, file_size, boxes)) {
    return Status::Error(ErrorCode::kParseError, "failed to parse MP4 top-level boxes");
  }

  const TopLevelSelection selection = SelectTopLevelBoxes(boxes);
  const Status selection_status = ValidateSelection(selection);
  if (!selection_status.ok()) {
    return selection_status;
  }
  const mp4::StreamBox* moov = selection.moov;
  const mp4::StreamBox* mdat = selection.mdat;
  const mp4::StreamBox* ftyp = selection.ftyp;

  std::uint32_t brand = 0;
  if (ftyp != nullptr && ftyp->size >= 12 && ftyp->size <= 1024 * 1024 &&
      ftyp->header_size + 4 <= ftyp->size) {
    brand = mp4::ReadU32(data + ftyp->offset + ftyp->header_size);
  }

  std::vector<std::uint8_t> moov_data(data + moov->offset, data + moov->offset + moov->size);
  return FillMediaInfo(moov_data, moov->header_size, brand, file_size, moov->offset < mdat->offset,
                       info);
}

}  // namespace videobox
