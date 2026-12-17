#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include "videobox/cover.h"
#include "videobox/faststart.h"
#include "videobox/media_info.h"
#include "videobox/probe.h"
#include "videobox/status.h"
#include "videobox/version.h"
#include "videobox/parser.h"
#include "videobox/box.h"

namespace {

void PrintUsage(std::ostream& os) {
  os << "videobox " << videobox::kVersion << "\n\n"
     << "用法:\n"
     << "  videobox probe <input>                 输出容器、流与标签元数据\n"
     << "  videobox cover <input> --out <file>    提取内嵌封面\n"
     << "  videobox faststart <input> <output>    将 moov 前置以支持分段播放\n"
     << "  videobox --version | --help\n";
}

int Fail(const videobox::Status& status) {
  std::cerr << "错误: " << status.message() << " (" << videobox::ToString(status.code())
            << ")\n";
  return 1;
}

int FailUsage(std::string_view detail) {
  std::cerr << "错误: " << detail << "\n";
  PrintUsage(std::cerr);
  return 2;
}

// void PrintMediaInfo(const videobox::MediaInfo& info) {
//   std::cout << "容器: " << info.container << "\n"
//             << "文件大小: " << info.file_size << " 字节\n"
//             << "时长: " << info.duration_ms << " 毫秒\n"
//             << "码率: " << info.bitrate << " bps\n"
//             << "moov 前置: " << (info.moov_before_mdat ? "是" : "否") << "\n";

//   for (const auto& stream : info.video_streams) {
//     std::cout << "视频流: " << stream.codec << " " << stream.width << "x" << stream.height
//               << " @" << stream.frame_rate.numerator << "/" << stream.frame_rate.denominator
//               << "\n";
//   }
//   for (const auto& stream : info.audio_streams) {
//     std::cout << "音频流: " << stream.codec << " " << stream.sample_rate << "Hz "
//               << stream.channels << "ch\n";
//   }
//   for (const auto& [key, value] : info.tags) {
//     std::cout << "标签 " << key << ": " << value << "\n";
//   }
// }

int RunProbe(const std::filesystem::path& input) {
  std::cout << "开始探查文件: " << input.string() << std::endl;
  videobox::Parser parser(input);
  const auto open_status = parser.open();
  if (!open_status.ok()) {
    return Fail(open_status);
  }
  std::vector<videobox::BoxHeader> boxes;
  const auto headers_status = parser.parse_box_headers(boxes);
  if (!headers_status.ok()) {
    return Fail(headers_status);
  }
  std::cout << "总 box 数量: " << boxes.size() << std::endl;
  std::optional<videobox::BoxHeader> moov_box;
  const auto moov_status = parser.get_moov(moov_box);
  if (!moov_status.ok()) {
    return Fail(moov_status);
  }
  if (moov_box.has_value()) {
    std::cout << "moov: " << moov_box->type << std::endl;
    videobox::Moov moov;
    const auto parse_status = parser.parse_moov(*moov_box, moov);
    if (!parse_status.ok()) {
      return Fail(parse_status);
    }
    std::optional<videobox::VideoCodec> codec;
    const auto codec_status = parser.get_video_codec(codec);
    if (!codec_status.ok()) {
      return Fail(codec_status);
    }
    if (codec.has_value()) {
       std::cout << "视频编码器: " << codec.value().format << " " << codec->codec << " " << codec.value().width << "x" << codec.value().height << "n";
    }
   



  }



 
  return 0;
}

int RunCover(const std::filesystem::path& input, const std::filesystem::path& output) {
  videobox::CoverImage cover;
  const auto status = videobox::ExtractCover(input, cover);
  if (!status.ok()) {
    return Fail(status);
  }

  std::ofstream file(output, std::ios::binary);
  if (!file) {
    return Fail(videobox::Status::Error(videobox::ErrorCode::kIoError,
                                        "无法写入输出文件: " + output.string()));
  }
  file.write(reinterpret_cast<const char*>(cover.data.data()),
             static_cast<std::streamsize>(cover.data.size()));
  if (!file) {
    return Fail(videobox::Status::Error(videobox::ErrorCode::kIoError,
                                        "写入输出文件失败: " + output.string()));
  }

  std::cout << "封面已保存: " << output.string() << " (" << cover.mime_type << ", "
            << cover.data.size() << " 字节)\n";
  return 0;
}

int RunFaststart(const std::filesystem::path& input, const std::filesystem::path& output) {
  const auto status = videobox::ApplyFaststart(input, output, videobox::FaststartOptions{});
  if (!status.ok()) {
    return Fail(status);
  }
  std::cout << "已生成 faststart 文件: " << output.string() << "\n";
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  const std::vector<std::string> args(argv + 1, argv + argc);

  if (args.empty()) {
    PrintUsage(std::cout);
    return 2;
  }

  const std::string& command = args[0];
  if (command == "--help" || command == "-h") {
    PrintUsage(std::cout);
    return 0;
  }
  if (command == "--version" || command == "-v") {
    std::cout << "videobox " << videobox::kVersion << "\n";
    return 0;
  }

  if (command == "probe") {
    if (args.size() != 2) {
      return FailUsage("probe 需要且只接受一个输入文件");
    }
    return RunProbe(args[1]);
  }

  if (command == "cover") {
    if (args.size() != 4 || args[2] != "--out") {
      return FailUsage("cover 的用法为: videobox cover <input> --out <file>");
    }
    return RunCover(args[1], args[3]);
  }

  if (command == "faststart") {
    if (args.size() != 3) {
      return FailUsage("faststart 的用法为: videobox faststart <input> <output>");
    }
    return RunFaststart(args[1], args[2]);
  }

  return FailUsage("未知命令: " + command);
}
