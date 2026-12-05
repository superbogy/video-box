moof（Movie Fragment Box）是分片 MP4 的顶层容器 Box，用于描述紧随其后的一个媒体片段。

moof 本身没有业务字段，属于 Container Box。一个分片文件通常由多个 `moof + mdat` 对组成。

### 1. moof Box 结构

```
moof
├── mfhd                  // Movie Fragment Header
└── traf                  // Track Fragment，可多条（每个轨道一条）
    ├── tfhd
    ├── tfdt
    └── trun
mdat                      // 该片段的媒体数据
```

### 2. 子 Box 说明

| Box | 作用 | 是否必须 |
| --- | --- | --- |
| mfhd | 片段序号（sequence_number） | 必须 |
| traf | 一条轨道的片段数据 | 必须，可多条 |

### 3. mfhd 字段

| 字段 | 字节数 | 说明 |
| --- | --- | --- |
| version | 1 | 版本号 |
| flags | 3 | 标志位 |
| sequence_number | 4 | 片段序号，从 1 递增 |

### 4. 与普通 MP4 的区别

| 对比项 | moov + mdat | moof + mdat |
| --- | --- | --- |
| sample 索引 | stbl（stco/stsc/stsz） | traf/trun |
| 偏移基准 | 文件绝对偏移 | 通常相对 moof 起点 |
| 适用场景 | 本地播放 | DASH/CMAF、直播、流式 |

### 5. 解析注意

- moof 自身不含媒体数据，只描述紧随其后的 mdat。
- 片段中的偏移语义由 tfhd 的 flags 决定，默认相对 moof 起点（default-base-is-moof），不能直接当文件绝对偏移使用。
- 多个 moof 的 sequence_number 应连续递增，可作为完整性校验。

相关文档：[mvex.md](./mvex.md)、[traf.md](./traf.md)、[mfra.md](./mfra.md)
