tkhd（Track Header Box）是 MP4 中 moov/trak 下的一个 Box，用于描述当前媒体轨道（Track）的基本属性，包括 Track ID、播放时长、音量、旋转矩阵、视频宽高等。

一个 MP4 可以包含多个 Track，例如视频、音频、字幕，每个 Track 都有自己的 tkhd。

### 1. tkhd 数据结构

```
moov
 ├── mvhd
 ├── trak
 │    ├── tkhd
 │    └── mdia
 ├── trak
 │    ├── tkhd
 │    └── mdia
 └── mvex

```

tkhd 有 Version 0 和 Version 1 两种格式。

**Version 0** — Box Header 后面的 Payload：

| 字段              | 字节数 | 说明          |
| ----------------- | ------ | ------------- |
| version           | 1      | 版本号        |
| flags             | 3      | Track 标志    |
| creation_time     | 4      | 创建时间      |
| modification_time | 4      | 修改时间      |
| track_ID          | 4      | Track 唯一 ID |
| reserved          | 4      | 保留字段      |
| duration          | 4      | Track 时长    |
| reserved          | 8      | 保留字段      |
| layer             | 2      | 视频层级      |
| alternate_group   | 2      | 备用轨道组    |
| volume            | 2      | 音量          |
| reserved          | 2      | 保留字段      |
| matrix            | 36     | 变换矩阵      |
| width             | 4      | 视频宽度      |
| height            | 4      | 视频高度      |

**Version 1**

Version 1 将时间字段扩展为 64 位：

| 字段              | 字节数 | 说明              |
| ----------------- | ------ | ----------------- |
| version           | 1      | 版本号，1         |
| flags             | 3      | Track 标志        |
| creation_time     | 8      | 创建时间，64 位   |
| modification_time | 8      | 修改时间，64 位   |
| track_ID          | 4      | Track 唯一 ID     |
| reserved          | 4      | 保留字段          |
| duration          | 8      | Track 时长，64 位 |
| reserved          | 8      | 保留字段          |
| layer             | 2      | 视频层级          |
| alternate_group   | 2      | 备用轨道组        |
| volume            | 2      | 音量              |
| reserved          | 2      | 保留字段          |
| matrix            | 36     | 变换矩阵          |
| width             | 4      | 视频宽度          |
| height            | 4      | 视频高度          |

### 2. 重要字段说明

1. track_ID

每个 Track 的唯一标识符。

例如：

```
Video Track: track_ID = 1
Audio Track: track_ID = 2
Subtitle Track: track_ID = 3

```

这个 ID 非常重要，在 fMP4 中，tfhd 的 track_ID 就是用来关联对应的 Track。 2. duration

当前 Track 的持续时间。

注意：它的时间单位使用 mvhd.timescale，不是 mdhd.timescale。
\[
Duration = \frac{tkhd.duration}{mvhd.timescale}
\]

3. volume

音量，8.8 定点数。

```
0x0100 = 1.0
0x0000 = 0.0
```

视频 Track 通常为 0，音频 Track 通常为 1.0。 4. matrix

9 个 32-bit 定点数构成的变换矩阵。
常见用途：

- 视频旋转 90°
- 视频旋转 180°
- 视频旋转 270°
- 缩放
- 平移
  例如常见的 90° 旋转矩阵：

```
0  1  0
-1 0  0
0  0  1
```

5. width / height

视频轨道的宽高，使用 16.16 定点数。

例如：

```
width  = 1920 << 16
height = 1080 << 16
```

实际读取时：

```js
const width = view.getUint32(offset) / 65536;
```

音频 Track 通常这两个字段为 0。
