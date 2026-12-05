traf（Track Fragment Box）是 moof 下的容器 Box，用于描述一个媒体片段中单条轨道的数据。

traf 本身没有字段，属于 Container Box。一个 moof 通常包含与轨道数相同数量的 traf。

### 1. traf Box 结构

```
moof
└── traf
    ├── tfhd              // Track Fragment Header
    ├── tfdt              // Track Fragment Base Media Decode Time
    ├── trun              // Track Fragment Run，可多条
    ├── sdtp              // Sample Dependency（可选）
    ├── saiz / saio       // 辅助信息大小与偏移（可选）
    └── senc              // 加密辅助信息（可选）
```

### 2. 子 Box 说明

| Box | 作用 | 是否必须 |
| --- | --- | --- |
| tfhd | 轨道 ID 与默认参数、偏移基准 | 必须 |
| tfdt | 本片段第一帧的解码时间 | 通常有 |
| trun | sample 数量、大小、偏移、时长、标志 | 必须，可多条 |

### 3. tfhd 关键 flags

| flag | 含义 |
| --- | --- |
| 0x000001 | 提供 base_data_offset（文件绝对偏移） |
| 0x000002 | 提供 sample_description_index |
| 0x000008 | 提供 default_sample_duration |
| 0x000010 | 提供 default_sample_size |
| 0x000020 | 提供 default_sample_flags |
| 0x020000 | default-base-is-moof，偏移相对 moof 起点 |

### 4. 解析注意

- 未提供 base_data_offset 且设置了 default-base-is-moof 时，trun 的 data_offset 相对 moof 起点。
- 片段内的 sample 时长、大小若在 tfhd/trun 中缺省，则回退到 trex 的默认值。
- tfdt 的 version 0 为 32 位，version 1 为 64 位，时间单位是该轨道的 media timescale。
- traf 与 track_ID 的对应关系由 tfhd 声明，解析时应按 ID 关联到 moov 中的 trak。

相关文档：[moof.md](./moof.md)、[mvex.md](./mvex.md)
