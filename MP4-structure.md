MP4 文件本质上是一种由多个 Box（盒子）组成的二进制容器格式，也称为 ISO BMFF（ISO Base Media File Format）。

它不像普通文本文件那样按行组织，而是通过一系列 Box 描述视频、音频、时间戳、编码参数和实际媒体数据。

理解 MP4 的关键是：

- Box：MP4 最基本的数据结构。
- moov：保存视频、音频的索引和元数据。
- mdat：保存真正的音视频数据。
- trak：描述一条音视频轨道。
- stbl：描述 Sample（媒体帧）的位置、大小和时间信息。
- moof：Fragmented MP4 中描述一个媒体片段的元数据。

### 顶层结构：三大核心 Box

- ftyp — File Type Box 文件格式、兼容性品牌

- moov — Movie Box

  - mvhd — Movie Header
  - trak — Video Track
  - trak — — Audio Track
  - 其他元数据

- mdat — Media Data Box, H.264 / H.265 视频帧、AAC 音频帧等二进制数据

**支持快速网页播放的 MP4，通常会将 moov 放在 mdat 前面。**

1. ftyp (File Type Box)
   文件的“身份证”。它声明了文件的品牌、版本以及兼容性信息，告诉播放器“这是一个 MP4 文件，遵循哪个规范”。

2. moov (Movie Box)
   元数据的中枢，也是你读取 meta 时最需要关注的容器。它本身不包含音视频数据，而是存放了管理这些数据所需的所有“说明书”，例如：

整体时长、时间刻度。

轨道信息（trak）：每个轨道（视频/音频/字幕）的编码格式、分辨率、采样率。

数据索引：告诉播放器，某个时间点的画面，对应的数据在文件中的哪个位置（通过 stco、stsz 等子 Box 实现）。

3. mdat (Media Data Box)
   媒体数据的仓库。这里存放的是经过编码压缩后的真正的视频帧、音频帧数据。mdat 通常很大，且其内部的数据排列顺序由 moov 中的索引信息来定位。

#### 深入 moov：轨道与索引

moov 内部最重要的子容器是 trak（Track Box），一个 trak 代表一条媒体轨道（如一条视频轨、一条音频轨）。每个 trak 内部又嵌套着复杂的索引结构：

tkhd：轨道头，包含轨道的宽高（视频）、音量（音频）等基本信息。

mdia：媒体信息容器，其下的 mdhd 记录该轨道的时长与时间刻度，hdlr 则标明这是视频（vide）还是音频（soun）。

stbl：最核心的索引表。它包含了多个子 Box，共同协作来定位和解析 mdat 中的数据：

stco：记录每个数据块（Chunk）在文件中的偏移量（位置）。

stsz：记录每个样本（Sample，通常一帧）的大小。

stts：记录每个样本的时长（用于计算时间戳）。

🧩 特殊形态：碎片化 MP4 (fMP4)
如果你的文件是用于流媒体传输的碎片化 MP4，结构会有所不同。它不再是一个巨大的 moov + mdat，而是由 moov（初始化信息）加上多个 moof + mdat 对（片段）组成。moof 包含了该片段内样本的元数据，方便流式播放时快速加载。

### Box 的二进制结构

MP4 中每一个 Box 都有统一的基本格式：

```
+---------------------------+
| Size       (4 bytes)      |
+---------------------------+
| Type       (4 bytes)      |
+---------------------------+
| Data       (Size - 8)     |
|                           |
|                           |
+---------------------------+
```

Size = 1：后续 8 字节才是真正的 64 位 Box Size。

Size = 0：Box 延伸到文件末尾。

uuid：特殊 Box，Type 后还有 16 字节 UUID。

大小端：MP4 的整数通常使用 Big Endian。

### MP4 中最常见的 Box 分类

方便你开发 MP4 Parser，可以按下面分类：

| Box 类型 | 分类     | 用途                   |
| -------- | -------- | ---------------------- |
| ftyp     | 根 Box   | 文件类型               |
| moov     | 容器 Box | 视频元数据             |
| mdat     | 数据 Box | 媒体数据               |
| mvhd     | Header   | 视频整体信息           |
| trak     | 容器 Box | 音视频轨道             |
| mdia     | 容器 Box | 媒体信息               |
| minf     | 容器 Box | 媒体描述               |
| stbl     | 容器 Box | Sample 索引            |
| stsd     | 描述 Box | 编码配置               |
| avcC     | 配置 Box | H.264 SPS/PPS          |
| hvcC     | 配置 Box | H.265 VPS/SPS/PPS      |
| esds     | 配置 Box | AAC 等 MPEG-4 音频配置 |
| moof     | 容器 Box | Fragment 元数据        |
| traf     | 容器 Box | Fragment Track 信息    |
| tfdt     | 时间 Box | Fragment 解码起始时间  |
| trun     | 索引 Box | Fragment Sample 信息   |
