# AGENTS.md

给在本仓库中工作的编码助手/代理的约定与速查手册。人类贡献者同样适用。

## 项目速览

- 语言标准：C++20（`CMAKE_CXX_EXTENSIONS OFF`）
- 构建系统：CMake >= 3.20
- 第三方依赖：无。不要引入 FFmpeg、libav* 或其他解析库
- 目标：只做 ISO BMFF（MP4/MOV）容器层解析，不做解码

## 常用命令

```bash
cmake -S . -B build            # 首次或修改 CMakeLists.txt 后配置
cmake --build build -j         # 编译
ctest --test-dir build --output-on-failure   # 测试
./build/videobox probe sample.mp4
```

- `cmake` 不在 PATH 时，优先检查 `~/.local/bin/cmake`（本机曾以预编译包方式安装到该目录）
- 开启 `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON`（默认已开启），`build/compile_commands.json` 供 clangd 使用
- IDE 使用 clangd，通过根目录 `.clangd` 的 `CompilationDatabase: build` 定位编译数据库；改构建目录结构时同步更新

## 架构地图

| 路径 | 职责 |
| --- | --- |
| `include/videobox/*.h` | 公开 API（会被安装），修改需保持向后兼容并补注释 |
| `src/core/mp4.h` | 内部盒子解析工具：大端读写、FourCC、内存/流式盒子遍历。头文件形式，不对外暴露 |
| `src/core/probe.cpp` | `ProbeMedia`：`ftyp/mvhd/trak/tkhd/mdhd/hdlr/stsd/stts/udta/meta/ilst` |
| `src/core/cover.cpp` | `ExtractCover`：`udta/meta/ilst/covr` |
| `src/core/faststart.cpp` | `ApplyFaststart`：顶层盒子重排 + `stco/co64` 偏移重写 |
| `src/cli/main.cpp` | 子命令解析与输出；业务错误统一走 `Status` |
| `tests/` | 冒烟测试；新增解析逻辑时补充针对性用例 |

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

封面路径可用 `-disposition:v:1 attached_pic` 把图片内嵌进 MP4，再验证 `cover` 输出字节与原始图片完全一致。

## 提交前检查清单

- [ ] `cmake --build build -j` 零警告
- [ ] `ctest --test-dir build` 通过
- [ ] 新增解析分支有对应验证（真实样片或构造样例）
- [ ] 公开头文件注释与 README 同步
- [ ] 没有引入新依赖，没有把 `build/` 产物提交进版本库
