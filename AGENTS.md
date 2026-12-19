# AGENTS.md

给在本仓库中工作的编码助手/代理的约定与速查手册。人类贡献者同样适用。

## 项目速览

- 语言标准：C++20（`CMAKE_CXX_EXTENSIONS OFF`）
- 构建系统：CMake >= 3.20
- 第三方依赖：vcpkg（`vcpkg.json` 仅声明 `stb`，`CMakeLists.txt` 中 `find_package(Stb REQUIRED)`）。`stb` 仅用于 PNG/JPEG 图片编码：`src/core/image_encode.cpp` 引用 `stb_image_write.h`，`tests/image_encode_test.cpp` 引用 `stb_image.h` 校验编码结果，不涉及视频解码。不要引入 FFmpeg、libav* 或其他视频解码/解析库
- 目标：只做 ISO BMFF（MP4/MOV）容器层解析（`probe`）、读取文件内嵌封面（`udta/meta/ilst/covr`）与 `moov` 前置（`faststart`）；不做任何视频解码/抽帧，不提供封面首帧回退，不含 H.264/HEVC/AV1 等视频解码器
- npm 包双环境分发：Node 走 `dist/node.js` + N-API 原生扩展 `dist/videobox.node`（纯 `node_api.h`，无 node-gyp/npm 运行时依赖）；浏览器走 `dist/browser.js`（TypeScript 纯 JS 实现，无 Node 内置模块），由 `package.json` 的 `exports` 条件导出区分
- 内存输入：C++ 核心 `Parser`/`ProbeMedia`/`ExtractCover`/`ApplyFaststart` 均有文件路径与内存缓冲两种重载，原生扩展统一走内存路径处理 `Buffer`

## 常用命令

```bash
cmake -S . -B build            # 首次或修改 CMakeLists.txt 后配置
cmake --build build -j         # 编译（含 Node 原生扩展，输出到 dist/videobox.node）
ctest --test-dir build --output-on-failure   # C++ 测试
./build/videobox probe sample.mp4

npm run build                  # tsc 编译 lib/ → dist/ + CMake 构建（含原生扩展）
npm test                       # build + ctest + Node/浏览器 JS 测试
npm run test:js                # 仅 Node 原生扩展与浏览器 TS 测试
```

- 配置前需有 vcpkg：`VCPKG_ROOT` 指向 vcpkg 安装目录，或使用默认的 `~/.local/share/vcpkg`（`CMakeLists.txt` 在 `project()` 前自动探测 `scripts/buildsystems/vcpkg.cmake` 工具链）
- Node 原生扩展由 CMake 选项 `VIDEOBOX_BUILD_NODE_ADDON`（默认 ON）控制；自动通过 `node` 可执行文件推导 Node 头文件目录（`<prefix>/include/node`），找不到时用 `-DVIDEOBOX_NODE_INCLUDE_DIR=<dir>` 指定，或 `-DVIDEOBOX_BUILD_NODE_ADDON=OFF` 跳过；扩展只编译 `src/node/addon.cpp` 与 4 个核心解析源文件，不依赖 `stb`
- `cmake` 不在 PATH 时，优先检查 `~/.local/bin/cmake`（本机曾以预编译包方式安装到该目录）
- 开启 `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON`（默认已开启），`build/compile_commands.json` 供 clangd 使用
- IDE 使用 clangd，通过根目录 `.clangd` 的 `CompilationDatabase: build` 定位编译数据库；改构建目录结构时同步更新

## 架构地图

| 路径 | 职责 |
| --- | --- |
| `include/videobox/*.h` | 公开 API（会被安装），修改需保持向后兼容并补注释 |
| `include/videobox/mp4.h` | 内部盒子解析工具：大端读写、FourCC、内存/流式盒子遍历 |
| `src/core/parser.cpp` | `Parser`：按需读取盒头并解析 `ftyp/mvhd/trak/tkhd/edts/mdia/mdhd/hdlr/minf/stbl/stsd/stts/stsc/stsz/stss/stco/co64/elst/trex` 等结构 |
| `src/core/probe.cpp` | `ProbeMedia`：`ftyp/mvhd/trak/tkhd/mdhd/hdlr/stsd/stts/udta/meta/ilst` |
| `src/core/cover.cpp` | `ExtractCover`：只读取 `udta/meta/ilst/covr` 内嵌封面；没有内嵌封面返回 `kUnsupportedFormat`，无首帧回退 |
| `src/core/faststart.cpp` | `ApplyFaststart`：顶层盒子重排 + `stco/co64` 偏移重写 |
| `include/videobox/image_encode.h`、`src/core/image_encode.cpp` | 内部 YUV→PNG/JPEG 编码工具（`EncodeYuvFrameToImage`，引用 `stb_image_write.h`）；目前仅由 `tests/image_encode_test.cpp` 使用，未接入 `cover`/CLI |
| `include/videobox/video/frame.h` | 仅保留 `YuvFrame` 数据结构（8bit 4:2:0 平面与色彩矩阵字段），无解码器 |
| `src/cli/main.cpp` | 子命令解析与输出；业务错误统一走 `Status` |
| `src/node/addon.cpp` | N-API 绑定：`probe` / `cover` / `isFaststart` / `faststartBuffer` / `faststartFile`，输入支持文件路径字符串或 `Buffer` |
| `lib/index.ts` | Node 入口：加载 `dist/videobox.node`，把路径/`Uint8Array`/`ArrayBuffer`/`Blob` 归一化并返回 Promise |
| `lib/browser.ts`、`lib/browser-probe.ts` | 浏览器入口与纯 TS 的 probe/boxes/cover/isFaststart 实现，行为需与 C++ 核心保持一致 |
| `lib/{node-parser,web-parser,faststart,types,errors,constants}.ts` | 浏览器端内部解析器、随机读、faststart 重写、公共类型与 `VideoBoxError` |
| `tests/` | `smoke_test.cpp`、`image_encode_test.cpp`（C++）与 `tests/node/`（原生扩展 + 浏览器 TS 测试及合成 MP4 fixture）；新增解析逻辑时补充针对性用例 |

## 编码约定

- 格式以 `.clang-format` 为准（LLVM 基础、2 空格缩进、100 列、指针左对齐）
- 编译警告：`-Wall -Wextra -Wpedantic -Wshadow`。提交前确保零警告
- 错误传递：库接口不抛异常，统一返回 `videobox::Status`；错误信息用中文、带上下文（文件路径、盒子名）
- 不新增未使用的抽象、配置项或兼容层；能复用 `mp4.h` 的遍历工具就不要重复实现
- 新增/修改公开 API、函数签名、依赖、架构或修复重大 Bug 时，同步更新对应文档与头文件注释（JSDoc 风格，含 `@param` / `@returns` / `@throws`）

## ISO BMFF 解析注意事项（易错点）

1. `box.size` 含头部；32 位 `size == 1` 时用 `largesize`（64 位），`size == 0` 表示延伸到文件尾
2. 读到完整盒子缓冲区后，遍历其**子盒子**必须从 `data + header_size` 开始，否则会把盒子自身当成第一个子盒子
3. `meta` 是 full box：标准形式子盒子从 payload + 4 开始；部分 QuickTime 文件省略 4 字节，可做回退尝试
4. `stco/co64` 偏移是文件绝对偏移；`faststart` 只调整落在 `[mdat, moov)` 区间内的偏移，`moov` 之后的盒子位置不变
5. 重写 `stco` 时校验 32 位溢出；溢出应返回错误而不是静默截断
6. 宽高：`tkhd` 为 16.16 定点；视频采样条目 `VisualSampleEntry` 宽高在偏移 32/34，音频 `channelcount` 在 24、采样率 16.16 在 32
7. 大端序：所有整数字段都通过 `mp4::ReadU32/ReadU64` 读取，不要直接强转指针

## 验证流程

改动解析或重写逻辑后，至少做端到端验证：

```bash
ffmpeg -y -f lavfi -i testsrc=size=320x240:rate=30:duration=2 \
       -f lavfi -i sine=frequency=440:duration=2 \
       -c:v libx264 -pix_fmt yuv420p -c:a aac -shortest sample.mp4

./build/videobox probe sample.mp4
./build/videobox faststart sample.mp4 fast.mp4
./build/videobox probe fast.mp4                 # 期望：moov 前置: 是
ffmpeg -v error -i fast.mp4 -f null -           # 期望：无输出
ffmpeg -v error -i sample.mp4 -map 0:v -f md5 -
ffmpeg -v error -i fast.mp4   -map 0:v -f md5 - # 期望：两个 MD5 一致
```

以上 `ffmpeg` 命令仅用于开发期生成样片与人工比对，不是运行时或构建依赖。

封面路径：可用 `-disposition:v:1 attached_pic` 把图片内嵌进 MP4，再验证 `cover` 输出字节与原始图片完全一致。`cover` 只读取容器内嵌封面，文件没有内嵌封面时返回 `kUnsupportedFormat`（消息 `no embedded cover in file`），CLI 退出码 1 且不生成输出文件，例如 `./build/videobox cover files/test1.mp4 --out /tmp/cover.jpg`；不存在首帧解码回退。

## 提交前检查清单

- [ ] `cmake --build build -j` 零警告（含 `videobox_node` 目标）
- [ ] `ctest --test-dir build` 与 `npm run test:js` 通过
- [ ] 新增解析分支有对应验证（真实样片或构造样例）；Node 与浏览器端行为保持一致
- [ ] 公开头文件注释、TypeScript 类型（`lib/types.ts` 等）与 README 同步
- [ ] 没有引入新依赖，没有把 `build/`、`dist/` 产物提交进版本库
