edts（Edit Box）是 trak 下的容器 Box，用于通过编辑列表把媒体时间轴映射到播放时间轴。

edts 本身没有字段，属于 Container Box，通常只包含一个 elst。

### 1. edts Box 结构

```
trak
└── edts
    └── elst              // Edit List
```

### 2. elst 数据结构

elst 是 Full Box，payload 先有 version(1) + flags(3)，随后是 entry_count 和条目数组。

**Version 0 条目（20 字节）：**

| 字段 | 字节数 | 说明 |
| --- | --- | --- |
| segment_duration | 4 | 该段在播放时间轴上的时长（movie timescale） |
| media_time | 4 | 该段在媒体时间轴上的起点（media timescale），-1 表示空白 |
| media_rate_integer | 2 | 播放速率整数部分，通常为 1 |
| media_rate_fraction | 2 | 播放速率小数部分，通常为 0 |

**Version 1** 的 segment_duration 与 media_time 均为 8 字节。

### 3. 常见用途

| 场景 | 表现 |
| --- | --- |
| 剪掉开头空白 | 首条 media_time 大于 0，或为 -1 表示插入空白 |
| 音视频对齐 | 音频提前/延后若干毫秒 |
| 章节/剪辑 | 多条条目拼接不同媒体区间 |

### 4. 解析注意

- 若存在 edts/elst，实际播放起点应结合 media_time 计算，不能直接用 stts 的第一个时间戳。
- media_time = -1 表示该段是空白（静音/黑屏），常见于音轨前置延迟。
- 大多数普通文件的 edts 只有一条 entry，且 media_time 为 0，可忽略。
- 计算总时长时，以 mvhd/mdhd 为主，edts 只影响时间轴映射，不改变媒体数据本身。

相关文档：[trak.md](./trak.md)、[mdia.md](./mdia.md)
