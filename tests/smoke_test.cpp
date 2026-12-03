#include <iostream>
#include <string_view>

#include "videobox/status.h"
#include "videobox/version.h"

int main() {
  if (std::string_view(videobox::kVersion).empty()) {
    std::cerr << "版本号为空\n";
    return 1;
  }

  const auto ok = videobox::Status::Ok();
  if (!ok || ok.code() != videobox::ErrorCode::kOk) {
    std::cerr << "Status::Ok 行为异常\n";
    return 1;
  }

  const auto error = videobox::Status::Error(videobox::ErrorCode::kIoError, "io failed");
  if (error || error.message() != "io failed") {
    std::cerr << "Status::Error 行为异常\n";
    return 1;
  }

  std::cout << "videobox " << videobox::kVersion << " smoke test passed\n";
  return 0;
}
