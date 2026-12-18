stbl（Sample Table Box）是 minf 下的容器 Box，是 MP4 解析中最核心的结构，用于建立「sample（帧）→ 文件偏移、大小、时长」的完整映射。

stbl 本身没有字段，属于 Container Box。

### 1. stbl Box 结构

```
minf
└── stbl
    ├── stsd      // Sample Description：编码信息
    ├── stts      // Time-to-Sample：每帧时长
    ├── ctts      // Composition Time Offset（可选）
    ├── stsc      // Sample-to-Chunk：chunk 与 sample 的对应
    ├── stsz      // Sample Size：每帧字节数
    ├── stco      // Chunk Offset，32 位
    ├── co64      // Chunk Offset，64 位
    ├── stss      // Sync Sample：关键帧序号
    └── sdtp      // Sample Dependency（可选）
```

### 2. 子 Box 说明

| Box | 作用 | 是否必须 |
| --- | --- | --- |
| stsd | 编码格式（avc1、mp4a 等）与解码参数 | 必须 |
| stts | 每个 sample 的显示时长 | 必须 |
| ctts | B 帧的合成时间偏移 | 有 B 帧时 |
| stsc | 第几个 chunk 包含多少个 sample | 必须 |
| stsz / stz2 | 每个 sample 的字节大小 | 必须 |
| stco / co64 | 每个 chunk 的文件偏移 | 必须（二选一） |
| stss | 可独立解码的帧序号 | 视频通常有 |
| sdtp | 帧依赖关系 | 可选 |

### 3. 定位一帧的流程

1. 由 stsc 确定目标 sample 属于第几个 chunk、在 chunk 内的第几个位置
2. 由 stco/co64 取出该 chunk 的文件偏移
3. 由 stsz 取出 chunk 内前面各 sample 的大小并累加，得到该 sample 的起始偏移
4. 由 stts 累加前面的时长，得到该 sample 的时间戳

### 4. 与 faststart 的关系

stco/co64 中保存的是**文件绝对偏移**。moov 从文件尾部移到头部后，所有位于 moov 之后的媒体数据整体后移（或前移），因此：

```
新偏移 = 旧偏移 + moov 移动造成的字节增量
```

只调整落在 mdat 区间内的偏移，moov 之后的其它 Box 位置不变。写回时需检查 32 位溢出，溢出应改用 co64 或报错。

### 5. 解析注意

- stco 与 co64 互斥，通常只出现一个。
- stsz 的 sample_size 为 0 时表示变长，需要读取 entry_sizes 数组；非 0 时所有 sample 等长。
- stss 缺失表示所有 sample 都是关键帧（常见于纯音频）。
- 分片 MP4 的 stbl 可能为空，sample 信息改由 moof/traf/trun 描述。

相关文档：[minf.md](./minf.md)、[mdia.md](./mdia.md)
