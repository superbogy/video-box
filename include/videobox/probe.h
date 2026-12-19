#pragma once

#include <cstddef>
#include <cstdint>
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

/**
 * Probes container-level metadata from an in-memory MP4/MOV buffer.
 *
 * @param data  Input bytes
 * @param size  Input length in bytes
 * @param info  Filled with container, stream and tag metadata on success
 * @returns Operation status
 * @throws Never throws; errors are reported through Status
 */
Status ProbeMedia(const std::uint8_t* data, std::size_t size, MediaInfo& info);

}  // namespace videobox
