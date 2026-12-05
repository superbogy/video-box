mfra（Movie Fragment Random Access Box）是分片 MP4 的顶层容器 Box，位于文件末尾，提供各片段的随机访问索引。

mfra 本身没有字段，属于 Container Box。

### 1. mfra Box 结构

```
mfra
├── tfra                  // Track Fragment Random Access，可多条（每个轨道一条）
└── mfro                  // Movie Fragment Random Access Offset
```

### 2. 子 Box 说明

| Box | 作用 | 是否必须 |
| --- | --- | --- |
| tfra | 该轨道各片段的随机访问点 | 至少一条 |
| mfro | 记录 mfra 自身的大小 | 必须，且必须是最后一个子 Box |

### 3. tfra 结构要点

| 字段 | 说明 |
| --- | --- |
| track_ID | 对应轨道 |
| length_size_of_traf_num | 记录 traf 序号所需字节数减 1 |
| length_size_of_trun_num | 记录 trun 序号所需字节数减 1 |
| length_size_of_sample_num | 记录 sample 序号所需字节数减 1 |
| number_of_entry | 条目数量 |
| entries | 时间、moof 偏移、traf/trun/sample 序号 |

### 4. mfro 字段

| 字段 | 字节数 | 说明 |
| --- | --- | --- |
| version | 1 | 版本号 |
| flags | 3 | 标志位 |
| size | 4 | mfra Box 的总大小 |

### 5. 解析注意

- mfra 只出现在分片 MP4 中（DASH/CMAF 常见），普通 MP4 没有。
- 它是随机访问的加速索引，不影响解码正确性；流式播放通常忽略。
- tfra 的偏移是文件的绝对偏移。
- mfro 的 size 可用于校验文件尾部是否完整。

相关文档：[moof.md](./moof.md)、[traf.md](./traf.md)
