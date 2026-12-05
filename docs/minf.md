minf（Media Information Box）是 mdia 下的容器 Box，用于描述媒体数据的编码信息、数据位置与采样索引。

minf 本身没有业务字段，属于 Container Box。

### 1. minf Box 结构

```
mdia
└── minf
    ├── vmhd        // 视频媒体头（视频轨道）
    ├── smhd        // 音频媒体头（音频轨道）
    ├── hmhd        // 提示轨道媒体头
    ├── nmhd        // 其他类型（字幕等）
    ├── dinf        // 数据引用信息
    │   └── dref
    └── stbl        // Sample Table
        ├── stsd
        ├── stts
        ├── stsc
        ├── stsz
        ├── stco / co64
        └── stss
```

### 2. 子 Box 说明

| Box | 作用 | 按轨道类型 |
| --- | --- | --- |
| vmhd | 视频图形模式、opcolor | 视频 |
| smhd | 音频平衡（balance） | 音频 |
| hmhd | 提示轨道最大 PDUsize 等 | hint |
| nmhd | 无特定字段的空头 | 字幕/元数据 |
| dinf | 媒体数据引用 | 全部 |
| stbl | 采样表 | 全部 |

### 3. 媒体头与轨道类型的对应

| handler_type | 媒体头 |
| --- | --- |
| vide | vmhd |
| soun | smhd |
| hint | hmhd |
| subt / sbtl | nmhd 或 sthd |
| meta | nmhd |

每个 minf 有且只有一个媒体头，且必须与 hdlr 声明的类型匹配。解析时可据此做一致性校验。

### 4. 解析注意

真正决定「第几帧在文件哪个位置」的是 stbl，而不是 minf 的媒体头。媒体头只提供该类型特有的少量参数，通常不影响播放位置计算。

相关文档：[mdia.md](./mdia.md)、[stbl.md](./stbl.md)、[dinf.md](./dinf.md)
