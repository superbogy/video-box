moov（Movie Box）是 MP4 的顶层容器 Box，用于描述整个影片的全局信息，是所有轨道与元数据的根容器。

moov 本身没有业务字段，属于 Container Box，其数据区直接是若干子 Box。

### 1. moov Box 结构

典型 MP4 文件：

```
ftyp
moov
├── mvhd                  // Movie 全局信息（时长、timescale）
├── trak                  // 视频轨道
├── trak                  // 音频轨道
├── mvex                  // 分片 MP4 才有
├── udta                  // 用户数据（版权、封面元数据）
│   └── meta
│       └── ilst
└── free                  // 可选填充
mdat
```

### 2. 子 Box 说明

| Box | 作用 | 是否必须 |
| --- | --- | --- |
| mvhd | 全局时间刻度、总时长、播放速率 | 必须 |
| trak | 一条媒体轨道，可重复出现 | 必须 |
| mvex | 分片 MP4 的默认 sample 参数 | 分片文件必须 |
| udta | 用户自定义元数据 | 可选 |
| meta | 元数据容器（Full Box），常位于 udta 内 | 可选 |
| iods | 对象描述，早期 MP4 使用 | 可选 |
| free / skip | 填充，无意义 | 可选 |

### 3. 与其他 Box 的关系

- moov 的位置决定能否边下边播：位于 mdat 之后时必须下载完整文件才能播放，因此需要 faststart 把 moov 前置。
- moov 内的 stco/co64 记录的是**文件绝对偏移**。移动 moov 后，这些偏移必须整体重算，否则播放器会读到错误位置。
- 一个文件只有一个 moov；分片 MP4 中 moov 只描述整体结构，具体媒体数据在 moof + mdat 中。

### 4. 解析注意

一般先读 ftyp 确认品牌，再定位 moov。若 moov 出现在 mdat 之后，需要从文件头部逐个跳过 Box 才能找到，不能假设它在前部。

相关文档：[trak.md](./trak.md)、[mvhd.md](./mvhd.md)、[mvex.md](./mvex.md)、[udta.md](./udta.md)
