mvhd（Movie Header Box）是 MP4 文件中 moov 容器下的一个重要 Box，用于描述整个视频文件的全局媒体信息，例如视频时长、时间刻度、播放速率、音量等。

```
moov
 ├── mvhd
 ├── trak
 │    └── ...
 └── mvex
```

### 1. mvhd 数据结构

mvhd 有两个版本：Version 0 和 Version 1。

**Version 0** — `mvhd` Box Header 后面的 Payload：

| 字段              | 字节数 | 说明                   |
| ----------------- | ------ | ---------------------- |
| version           | 1      | 版本号，0              |
| flags             | 3      | 标志位                 |
| creation_time     | 4      | 创建时间               |
| modification_time | 4      | 修改时间               |
| timescale         | 4      | 时间刻度               |
| duration          | 4      | 总时长（刻度单位）     |
| rate              | 4      | 播放速率，16.16 定点数 |
| volume            | 2      | 音量，8.8 定点数       |
| reserved          | 10     | 保留字段               |
| matrix            | 36     | 视频变换矩阵           |
| pre_defined       | 24     | 保留字段               |
| next_track_ID     | 4      | 下一个 Track ID        |

Version 1

主要区别是时间字段使用 64 位：
| 字段 | 字节数 | 说明 |
| ----------------- | ------ | ---------------------- |
| version | 1 | 版本号，1 |
| flags | 3 | 标志位 |
| creation_time | 8 | 创建时间，64 位 |
| modification_time | 8 | 修改时间，64 位 |
| timescale | 4 | 时间刻度 |
| duration | 8 | 总时长（刻度单位），64 位 |
| rate | 4 | 播放速率，16.16 定点数 |
| volume | 2 | 音量，8.8 定点数 |
| reserved | 10 | 保留字段 |
| matrix | 36 | 视频变换矩阵 |
| pre_defined | 24 | 保留字段 |
| next_track_ID | 4 | 下一个 Track ID |

### 2. 重要字段说明

timescale

时间刻度，表示每秒有多少个时间单位。

例如：
timescale = 1000
duration = 120000

视频时长：

duration / timescale = 120 秒
duration

整个 Movie 的持续时间，单位不是秒，而是 timescale。

注意：Version 0 是 uint32，Version 1 是 uint64。

rate

播放速率，16.16 定点数。

默认值：
0x00010000 = 1.0
volume

音量，8.8 定点数。

默认值：
0x0100 = 1.0
matrix

视频变换矩阵，通常用于描述旋转、缩放和坐标变换。

常见默认矩阵：

```
1  0  0
0  1  0
0  0  1
```
