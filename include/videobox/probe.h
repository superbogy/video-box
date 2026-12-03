#pragma once

#include <filesystem>

#include "videobox/media_info.h"
#include "videobox/status.h"

namespace videobox {

/**
 * 读取视频文件的容器级元数据，不做解码。
 *
 * 规划支持：MP4/MOV（ISO BMFF），后续按需扩展 MKV/WebM、AVI。
 *
 * @param input 输入文件路径
 * @param info  输出参数，成功时填充容器、流信息与标签
 * @returns 操作结果
 * @throws 不抛出异常，错误通过 Status 返回
 */
Status ProbeMedia(const std::filesystem::path& input, MediaInfo& info);

}  // namespace videobox
