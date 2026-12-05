mvex（Movie Extends Box）是 moov 下的容器 Box，仅在分片 MP4（fMP4）中出现，用于声明各轨道的默认 sample 参数。

mvex 本身没有字段，属于 Container Box。

### 1. mvex Box 结构

```
moov
└── mvex
    ├── mehd              // Movie Extends Header：整体碎片时长
    └── trex              // Track Extends：每个轨道的默认参数，可多条
```

### 2. 子 Box 说明

| Box | 作用 | 是否必须 |
| --- | --- | --- |
| mehd | 整个电影的总时长（分片场景） | 可选 |
| trex | 每个轨道的默认 sample 描述 | 分片文件必须 |

### 3. trex 数据结构

| 字段 | 字节数 | 说明 |
| --- | --- | --- |
| version | 1 | 版本号，通常为 0 |
| flags | 3 | 标志位 |
| track_ID | 4 | 对应 trak 的 ID |
| default_sample_description_index | 4 | 默认样本描述索引，通常为 1 |
| default_sample_duration | 4 | 默认 sample 时长 |
| default_sample_size | 4 | 默认 sample 大小 |
| default_sample_flags | 4 | 默认 sample 标志（是否关键帧等） |

### 4. 解析注意

- 普通（非分片）MP4 没有 mvex。
- 分片文件中，traf/trun 里的字段若缺省，就取对应 trex 的默认值。
- mvex 的存在可以作为「该文件是分片 MP4」的可靠判断依据。

相关文档：[moov.md](./moov.md)、[moof.md](./moof.md)、[traf.md](./traf.md)
