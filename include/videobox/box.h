#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <unordered_map>
namespace videobox {

  struct BoxHeader {
    uint32_t size = 0;
    std::string type;
    uint64_t header_size = 0;
    uint64_t offset = 0;
    uint64_t data_start = 0;
    uint64_t data_size = 0;
    std::string user_type;
  };

  struct BoxNode {
    BoxHeader header;
    std::vector<BoxNode> children;
  };

  struct Ftype {
    std::string major_brand;
    std::string minor_version;
    std::string  compatible_brands;
  };

  struct Mvhd {
    uint32_t version = 0;
    uint32_t flags = 0;
    uint32_t ctime = 0;
    uint32_t mtime = 0;
    uint32_t time_scale = 0;
    double duration = 0;
    double duration_seconds = 0.0;
    float rate = 0.0f;
    float volume = 0.0f;
    uint32_t next_track_id = 0;
    std::vector<float> matrix;
  };

  struct Tkhd {
    uint32_t version = 0;
    uint32_t flags = 0;
    uint64_t ctime = 0;
    uint64_t mtime = 0;
    uint32_t track_id = 0;
    uint64_t duration = 0;
    double duration_seconds = 0.0;
    int16_t layer = 0;
    int16_t alternate_group = 0;
    double volume = 0.0;
    std::vector<int32_t> matrix;
    uint32_t width = 0;
    uint32_t height = 0;
    bool enabled = false;
    bool in_movie = false;
    bool in_preview = false;
  };

   struct ElstEntry {
    uint64_t segment_duration = 0;
    uint64_t media_time = 0;
    uint64_t rate_integer ;
    uint64_t rate_fraction ;
  };

  struct Mdhd {
    uint32_t version = 0;
    uint64_t ctime = 0;
    uint64_t mtime = 0;
    uint32_t timescale = 0;
    uint64_t duration = 0;
    double duration_seconds = 0.0;
    std::string language;
  };

  struct Hdlr {
    std::string type;
    std::string name;
  };

  struct CodecConfig {
    std::string type;
    std::vector<int8_t> data;
  };

  struct SampleEntry {
    std::string format;
    uint32_t data_ref_index = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t channel_count = 0;
    uint32_t sample_size = 0;
    uint32_t sample_rate = 0;
    CodecConfig codec_config;
  };

  struct SttsEntry {
    uint32_t sample_count = 0;
    uint32_t sample_delta = 0;
  };

  struct StscEntry {
    uint32_t first_chunk = 0;
    uint32_t samples_per_chunk = 0;
    uint32_t sample_description_index = 0;
  };

  struct StszEntry {
    uint32_t sample_size = 0;
    uint32_t sample_count = 0;
    std::vector<uint32_t> entry_sizes;
  };

  struct Trex {
    uint32_t track_id = 0;
    uint32_t default_sample_description_index = 0;
    uint32_t default_sample_duration = 0;
    uint32_t default_sample_size = 0;
    uint32_t default_sample_flags = 0;
  };

  struct IlistData {
    uint32_t type;
    uint32_t locale;
    std::vector<int8_t> value;
    std::string text;
  };

  struct IlistItem {
    std::string key;
    std::string mean;
    std::string name;
    std::vector<IlistData> data;

  };

  struct Udta {
    std::vector<IlistItem> meta;
  };

  struct Meta {
    Hdlr hdlr;
    std::vector<IlistItem> ilst;
  };

  struct Stbl {
    std::vector<SampleEntry> stsd;
    std::vector<SttsEntry> stts;
    std::vector<StscEntry> stsc;
    StszEntry stsz;
    std::vector<uint32_t> stco;
    std::vector<uint64_t> co64;
    std::vector<uint32_t> stss;
  };

  struct Minf {
    Stbl stbl;
  };


  struct Edts {
    std::vector<ElstEntry> elst;
  };


  struct Mdia {
    Mdhd mdhd;
    Hdlr hdlr;
    Minf minf;
  };

  struct Trak {
    Tkhd tkhd;
    Meta meta;
    Edts edts;
    Udta udta;
    Mdia mdia;
  };

  struct Mvex {
    std::vector<Trex> trex;
  };

  struct Moov {
    Mvhd mvhd;
    std::vector<Trak> trak;
    Mvex mvex;
    Udta udta;
  };

  struct VideoCodec {
    std::string format;
    std::string codec;
    uint32_t width = 0;
    uint32_t height = 0;
    uint64_t duration_ms = 0;
    double frame_rate = 0;
    uint32_t profile = 0;
    uint32_t level = 0;
  };

  inline const std::unordered_map<std::string, std::string> VIDEO_CODEC_NAMES = {
    {"avc1", "H.264"},
    {"avc3", "H.264"},
    {"hvc1", "HEVC"},
    {"hev1", "HEVC"},
    {"vp09", "VP9"},
    {"av01", "AV1"},
    {"mp4v", "MPEG-4 Visual"},
    {"encv", "Encrypted Video"},
  };

}