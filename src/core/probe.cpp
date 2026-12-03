#include "videobox/probe.h"

namespace videobox {

Status ProbeMedia(const std::filesystem::path& input, MediaInfo& info) {
  (void)input;
  (void)info;
  // TODO: 解析 ISO BMFF 盒子，读取 ftyp / moov(mvhd, trak, udta) 与 mdat 位置，
  //       填充 MediaInfo（容器、时长、码率、音视频流、标签、moov 是否前置）。
  return Status::Error(ErrorCode::kNotImplemented, "ProbeMedia 尚未实现");
}

}  // namespace videobox
