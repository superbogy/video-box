#include "videobox/cover.h"

namespace videobox {

Status ExtractCover(const std::filesystem::path& input, CoverImage& cover) {
  (void)input;
  (void)cover;
  // TODO: 解析 MP4/MOV 的 meta/ilst/covr，或 MKV 的附件（Attachment），
  //       返回原始图片字节及 MIME 类型；无内嵌封面时返回 kUnsupportedFormat。
  return Status::Error(ErrorCode::kNotImplemented, "ExtractCover 尚未实现");
}

}  // namespace videobox
