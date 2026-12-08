trak（Track Box）是 MP4 中 moov 下的容器 Box，用于描述一个独立的媒体轨道（Track）。

一个 MP4 可以有多个 trak，分别对应视频、音频、字幕等媒体轨道。

与 mvhd、tkhd 不同，trak 本身没有固定的数据字段，它是一个 Container Box，内部包含多个子 Box。

### 1. trak Box 结构

典型 MP4 文件：

```
moov
├── mvhd                  // Movie 全局信息
│
├── trak                  // Video Track
│   ├── tkhd              // Track Header
│   ├── edts              // Edit List（可选）
│   │   └── elst
│   └── mdia              // Media 信息
│       ├── mdhd          // Media Header
│       ├── hdlr          // Handler 类型
│       └── minf          // Media Information
│           ├── vmhd      // Video Media Header
│           ├── dinf      // Data Information
│           │   └── dref
│           └── stbl      // Sample Table
│               ├── stsd
│               ├── stts
│               ├── stsc
│               ├── stsz
│               ├── stco
│               └── stss
│
└── trak                  // Audio Track
    ├── tkhd
    └── mdia
        ├── mdhd
        ├── hdlr
        └── minf
            ├── smhd
            ├── dinf
            └── stbl

```

### 2. trak 中重要的 Box

| Box  | 作用                       | 是否必须   |
| ---- | -------------------------- | ---------- |
| tkhd | Track ID、宽高、旋转矩阵   | 必须       |
| edts | 编辑列表，控制媒体时间映射 | 可选       |
| mdia | 媒体信息容器               | 必须       |
| mdhd | 时间刻度、媒体时长         | 必须       |
| hdlr | 媒体类型（视频、音频等）   | 必须       |
| minf | 媒体信息容器               | 必须       |
| vmhd | 视频媒体头                 | Video 使用 |
| smhd | 音频媒体头                 | Audio 使用 |
| dinf | 数据引用信息               | 必须       |
| stbl | Sample Table               | 必须       |

### 3. 如何识别 Video Track 和 Audio Track？

主要通过 hdlr Box 判断。

hdlr 中有一个 handler_type 字段：

| handler_type | 类型     |
| ------------ | -------- |
| vide         | Video    |
| soun         | Audio    |
| hint         | Hint     |
| meta         | Metadata |
| subt         | Subtitle |

例如：

```
Video Track:
hdlr.handler_type = "vide"

Audio Track:
hdlr.handler_type = "soun"
```

### 4. 解析结果结构

`NodeParser.getTrakChildBox` 按盒子层级返回解析结果，字段与 Box 嵌套关系一一对应，不再扁平展开：

```ts
const moov = (await parser.getMoov())!;
const trak = moov.tracks[0];

trak.tkhd; // tkhd
trak.edts?.elst; // edts/elst
trak.mdia?.mdhd; // mdia/mdhd
trak.mdia?.hdlr; // mdia/hdlr
trak.mdia?.minf?.stbl?.stsd; // minf/stbl/stsd
trak.mdia?.minf?.stbl?.stts;
trak.mdia?.minf?.stbl?.stsc;
trak.mdia?.minf?.stbl?.stsz;
trak.mdia?.minf?.stbl?.stco; // 与 co64 二选一
trak.mdia?.minf?.stbl?.co64;
trak.mdia?.minf?.stbl?.stss;
trak.udta; // trak/udta
```

对应类型定义见 [types.ts](../lib/types.ts) 中的 `TrakInfo`、`MinfInfo`、`StblInfo`。可选 Box 缺失时对应字段为 `undefined`。
