# VideoBox

一个零第三方依赖的 C++20 命令行工具，用于读取 MP4/MOV 容器信息、提取内嵌封面，以及将 `moov` 前置（faststart），让视频支持边下边播。

## 功能

| 命令 | 说明 |
| --- | --- |
| `probe` | 读取容器、时长、码率、音视频流、帧率、标签与 `moov` 前置状态 |
| `cover` | 提取文件内嵌的封面图片（`udta/meta/ilst/covr`），支持 JPEG/PNG/BMP/GIF |
| `faststart` | 将 `moov` 移动到 `mdat` 之前，并重写 `stco/co64` 中的 chunk 偏移 |

项目不依赖 FFmpeg 或任何解码器，只做容器层解析，不进行视频解码或抽帧。

## 构建

要求：

- CMake >= 3.20
- 支持 C++20 的编译器（macOS 上为 AppleClang）

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

产物：

- `build/videobox`：命令行工具
- `build/libvideobox_core.a`：核心静态库

> 版本头 `videobox/version.h` 由 CMake 在 `build/generated/videobox/` 下生成，不要手动创建。

## 使用

```bash
# 查看元数据
./build/videobox probe input.mp4

# 提取内嵌封面
./build/videobox cover input.mp4 --out cover.jpg

# moov 前置（生成新文件，不修改原文件）
./build/videobox faststart input.mp4 output.mp4

./build/videobox --help
./build/videobox --version
```

`probe` 输出示例：

```
容器: mp4
文件大小: 32703 字节
时长: 2000 毫秒
码率: 130812 bps
moov 前置: 否
视频流: H.264 320x240 @30/1
音频流: AAC 44100Hz 1ch
标签 encoder: Lavf61.7.100
```

## 测试

```bash
ctest --test-dir build --output-on-failure
```

`faststart` 建议用真实样片做端到端验证：

```bash
# 前置后解码应无错误，且视频帧内容与原文件一致
ffmpeg -v error -i output.mp4 -f null -
ffmpeg -v error -i input.mp4  -map 0:v -f md5 -
ffmpeg -v error -i output.mp4 -map 0:v -f md5 -
```

## 项目结构

```
.
├── CMakeLists.txt
├── cmake/version.h.in          # 版本头模板
├── include/videobox/           # 公开头文件（已安装）
│   ├── cover.h
│   ├── faststart.h
│   ├── media_info.h
│   ├── probe.h
│   └── status.h
├── src/
│   ├── cli/main.cpp            # 命令行入口与参数解析
│   └── core/
│       ├── mp4.h               # 内部 ISO BMFF 盒子解析工具（不对外）
│       ├── cover.cpp
│       ├── faststart.cpp
│       └── probe.cpp
└── tests/
    └── smoke_test.cpp
```

## 错误处理

库接口不抛异常，统一通过 `videobox::Status` 返回：

| 错误码 | 含义 |
| --- | --- |
| `kOk` | 成功 |
| `kInvalidArgument` | 参数非法（如输入输出同路径、输出已存在且未允许覆盖） |
| `kIoError` | 文件打开/读写失败 |
| `kUnsupportedFormat` | 不支持的容器，或文件没有内嵌封面 |
| `kParseError` | 盒子结构解析失败 |
| `kNotImplemented` | 功能尚未实现 |

## 已知限制

- 仅支持 ISO BMFF 容器（MP4/MOV）；MKV/WebM、AVI 尚未实现
- 封面只支持读取容器内嵌图，不支持从视频流解码抽帧
- `faststart` 的 `co64`（64 位偏移）重写逻辑已实现，但尚未用大于 4GB 的样片实测
- 对完全非 MP4 的文件，`probe` 目前返回 `kParseError` 而非 `kUnsupportedFormat`

## 许可证

MIT，见 [LICENSE](LICENSE)。
