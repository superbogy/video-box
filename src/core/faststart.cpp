#include "videobox/faststart.h"

namespace videobox {

Status ApplyFaststart(const std::filesystem::path& input,
                      const std::filesystem::path& output,
                      const FaststartOptions& options) {
  (void)input;
  (void)output;
  (void)options;
  // TODO: 顶层盒子遍历 -> 校验 ftyp/moov/mdat -> 计算 moov 前置后的偏移增量
  //       -> 重写 stco/co64 -> 依次写出 ftyp、moov、mdat 及其余盒子。
  return Status::Error(ErrorCode::kNotImplemented, "ApplyFaststart 尚未实现");
}

}  // namespace videobox
