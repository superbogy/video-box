#pragma once

#include <string>
#include <string_view>
#include <utility>

namespace videobox {

/**
 * 统一错误码。
 */
enum class ErrorCode {
  kOk = 0,
  kInvalidArgument,     ///< 参数非法
  kIoError,             ///< 文件读写失败
  kUnsupportedFormat,   ///< 不支持的容器或编码
  kParseError,          ///< 文件结构解析失败
  kNotImplemented,      ///< 功能尚未实现
};

/**
 * 操作结果，替代异常在库接口中传递错误。
 *
 * @example
 * ```cpp
 * const auto status = videobox::ProbeMedia(path, info);
 * if (!status) {
 *   std::cerr << status.message() << "\n";
 * }
 * ```
 */
class Status {
 public:
  Status() noexcept = default;

  [[nodiscard]] bool ok() const noexcept { return code_ == ErrorCode::kOk; }
  explicit operator bool() const noexcept { return ok(); }

  [[nodiscard]] ErrorCode code() const noexcept { return code_; }
  [[nodiscard]] const std::string& message() const noexcept { return message_; }

  static Status Ok() noexcept { return Status(); }

  static Status Error(ErrorCode code, std::string message) {
    Status status;
    status.code_ = code;
    status.message_ = std::move(message);
    return status;
  }

 private:
  ErrorCode code_ = ErrorCode::kOk;
  std::string message_;
};

/**
 * 将错误码转换为可读字符串，便于日志输出。
 */
inline std::string_view ToString(ErrorCode code) noexcept {
  switch (code) {
    case ErrorCode::kOk:
      return "ok";
    case ErrorCode::kInvalidArgument:
      return "invalid_argument";
    case ErrorCode::kIoError:
      return "io_error";
    case ErrorCode::kUnsupportedFormat:
      return "unsupported_format";
    case ErrorCode::kParseError:
      return "parse_error";
    case ErrorCode::kNotImplemented:
      return "not_implemented";
  }
  return "unknown";
}

}  // namespace videobox
