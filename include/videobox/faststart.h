#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <vector>

#include "videobox/status.h"

namespace videobox {

/**
 * faststart 转换选项。
 */
struct FaststartOptions {
  bool overwrite = false;  ///< 输出文件已存在时是否覆盖
};

/**
 * 将 MP4/MOV 的 moov 盒子移动到 mdat 之前，使文件支持边下边播与分段播放。
 *
 * 实现时需要在移动 moov 后重写 chunk 偏移（stco/co64），
 * 并保持 moov 内部其余盒子结构不变。当前仅规划支持 ISO BMFF 容器。
 *
 * @param input   输入文件路径
 * @param output  输出文件路径，不能与 input 相同
 * @param options 转换选项
 * @returns 操作结果
 * @throws 不抛出异常，错误通过 Status 返回
 */
Status ApplyFaststart(const std::filesystem::path& input,
                      const std::filesystem::path& output,
                      const FaststartOptions& options = {});

/**
 * Rewrites an in-memory MP4/MOV buffer with `moov` placed before `mdat`.
 *
 * When `moov` already precedes `mdat`, the input is copied unchanged.
 *
 * @param data   Input bytes
 * @param size   Input length in bytes
 * @param output Filled with the faststart buffer on success
 * @returns Operation status
 * @throws Never throws; errors are reported through Status
 */
Status ApplyFaststart(const std::uint8_t* data, std::size_t size,
                      std::vector<std::uint8_t>& output);

}  // namespace videobox
