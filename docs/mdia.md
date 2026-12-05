mdia（Media Box）是 trak 下的容器 Box，用于描述一条轨道的媒体层信息，包括该轨道自己的时间刻度、媒体类型和媒体数据索引。

mdia 本身没有字段，作为 Container Box 直接包含子 Box。

### 1. mdia Box 结构

```
trak
└── mdia
    ├── mdhd              // Media Header：时间刻度、媒体时长、语言
    ├── hdlr              // Handler：vide / soun / subt ...
    └── minf              // Media Information：编码与 sample 索引
        ├── vmhd / smhd   // 视频/音频媒体头
        ├── dinf
        └── stbl
```

### 2. 子 Box 说明

| Box | 作用 | 是否必须 |
| --- | --- | --- |
| mdhd | 该轨道的时间刻度与媒体时长 | 必须 |
| hdlr | 轨道类型与处理器名称 | 必须 |
| minf | 媒体信息容器 | 必须 |

### 3. mdhd 与 mvhd 的区别

| 对比项 | mvhd | mdhd |
| --- | --- | --- |
| 作用范围 | 整个电影 | 单条轨道 |
| timescale | movie timescale | media timescale |
| duration | 电影总时长 | 该轨道媒体时长 |

两者 timescale 通常不同。例如视频轨道常用 90000 或 12800，音频常用采样率，而 movie timescale 常为 1000。计算秒数时必须用各自对应的 timescale 做除法：

```
轨道时长（秒） = mdhd.duration / mdhd.timescale
电影时长（秒） = mvhd.duration / mvhd.timescale
```

### 4. 解析注意

- 判断轨道是视频还是音频，应读取 hdlr 的 handler_type，而不是根据子 Box 名称猜测。
- mdhd 的 version 0 使用 32 位时间字段，version 1 使用 64 位。
- 某些文件 mvhd 时长与各轨道时长不完全一致，这是编辑列表（edts/elst）或封装工具造成的，属于正常现象。

相关文档：[trak.md](./trak.md)、[minf.md](./minf.md)、[edts.md](./edts.md)
