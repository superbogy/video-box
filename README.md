# VideoBox

一个 C++20 命令行工具，只做 ISO BMFF（MP4/MOV）容器层解析：读取容器信息（`probe`）、读取文件内嵌封面（`cover`，`udta/meta/ilst/covr`），以及将 `moov` 前置（`faststart`），让视频支持边下边播。构建依赖 vcpkg 与 `stb`（`stb` 仅用于 PNG/JPEG 图片编码，不涉及视频解码）。

不做任何视频解码/抽帧，不提供封面首帧回退，不含 H.264/HEVC/AV1 等视频解码器。

## 功能

| 命令 | 说明 |
| --- | --- |
| `probe` | 读取容器、时长、码率、音视频流、帧率、标签与 `moov` 前置状态 |
| `cover` | 提取文件内嵌的封面图片（`udta/meta/ilst/covr`），支持 JPEG/PNG/BMP/GIF；无内嵌封面时报错，不生成输出文件 |
| `faststart` | 将 `moov` 移动到 `mdat` 之前，并重写 `stco/co64` 中的 chunk 偏移 |

项目不依赖 FFmpeg 或任何视频解码器，只做容器层解析，不做视频解码或抽帧，也不提供封面首帧回退。

`cover` 只读取容器内嵌封面：文件没有内嵌封面时返回 `kUnsupportedFormat`（消息 `文件中没有内嵌封面`），CLI 打印错误并以退出码 1 结束；不存在首帧解码回退，也没有 `--no-fallback` 等开关。

## 构建

要求：

- CMake >= 3.20
- 支持 C++20 的编译器（macOS 上为 AppleClang）
- vcpkg：`VCPKG_ROOT` 指向 vcpkg 安装目录，或使用默认的 `~/.local/share/vcpkg`（`CMakeLists.txt` 在 `project()` 前自动探测 vcpkg 工具链，无需手动指定 `CMAKE_TOOLCHAIN_FILE`）
- 第三方依赖 `stb`（`vcpkg.json` 仅声明 `stb`，`CMakeLists.txt` 中 `find_package(Stb REQUIRED)`）：仅用于 PNG/JPEG 图片编码，不涉及视频解码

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

当前注册两个测试：`videobox_smoke_test`（`tests/smoke_test.cpp`）与 `videobox_image_encode_test`（`tests/image_encode_test.cpp`）。

`faststart` 建议用真实样片做端到端验证：

```bash
# 前置后解码应无错误，且视频帧内容与原文件一致
ffmpeg -v error -i output.mp4 -f null -
ffmpeg -v error -i input.mp4  -map 0:v -f md5 -
ffmpeg -v error -i output.mp4 -map 0:v -f md5 -
```

以上 `ffmpeg` 命令仅用于开发期生成样片与人工比对，不是运行时或构建依赖。

## 项目结构

```
.
├── CMakeLists.txt
├── cmake/version.h.in          # 版本头模板
├── vcpkg.json                  # vcpkg 依赖清单（仅 stb）
├── include/videobox/           # 公开头文件（已安装）
│   ├── box.h
│   ├── cover.h
│   ├── faststart.h
│   ├── image.h
│   ├── media_info.h
│   ├── parser.h
│   ├── probe.h
│   └── status.h
├── src/
│   ├── cli/main.cpp            # 命令行入口与参数解析
│   └── core/
│       ├── cover.cpp           # 内嵌封面提取
│       ├── faststart.cpp       # moov 前置
│       ├── image_encode.h      # YUV→PNG/JPEG 编码（内部工具）
│       ├── image_encode.cpp
│       ├── mp4.h               # 内部 ISO BMFF 盒子解析工具（不对外）
│       ├── parser.cpp          # 盒子与轨道结构解析
│       ├── probe.cpp           # 容器元数据探查
│       └── video/
│           └── frame.h         # YuvFrame 数据结构（无解码器）
└── tests/
    ├── CMakeLists.txt
    ├── smoke_test.cpp
    └── image_encode_test.cpp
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
- 封面只支持读取容器内嵌封面（`udta/meta/ilst/covr`），无首帧解码回退；文件没有内嵌封面时返回 `kUnsupportedFormat`，CLI 退出码 1
- `faststart` 的 `co64`（64 位偏移）重写逻辑已实现，但尚未用大于 4GB 的样片实测
- 对完全非 MP4 的文件，`probe` 目前返回 `kParseError` 而非 `kUnsupportedFormat`

## 许可证

MIT，见 [LICENSE](LICENSE)。
