stsd（Sample Description Box）位于 stbl 下，用于声明该轨道每个 sample 的编码格式与解码参数。它是 stbl 中唯一描述「数据本身是什么」的 Box，其它 stts / stsc / stsz 等只描述「数据在哪、多大、多久」。

stsd 本身是一个 FullBox 容器，后面紧跟 `entry_count` 个 sample entry。视频轨道使用 VisualSampleEntry（如 `avc1`），音频轨道使用 AudioSampleEntry（如 `mp4a`）。

```
minf
└── stbl
    ├── stsd            ← 本文档
    │   ├── entry_count
    │   ├── sample_entry[0]  // avc1 / hvc1 / mp4a ...
    │   │   └── avcC / esds ...  // 解码配置子 box
    │   └── sample_entry[n]
    ├── stts
    ├── stsc
    ├── stsz
    └── stco / co64
```

### 1. stsd 数据结构

stsd 是 FullBox，version 通常为 0，flags 为 0。Box Header 之后的 Payload：

| 字段        | 字节数 | 说明                       |
| ----------- | ------ | -------------------------- |
| version     | 1      | 版本号，通常为 0           |
| flags       | 3      | 标志位，通常为 0           |
| entry_count | 4      | sample entry 的个数，通常 ≥ 1 |

### 2. sample entry 公共头部

每个 sample entry 自身也是一个 Box，先有 8 字节的 Box Header，再是 8 字节的公共字段：

| 字段                | 字节数 | 说明                                       |
| ------------------- | ------ | ------------------------------------------ |
| size                | 4      | 该 entry 的总长度，用于定位下一个 entry     |
| format              | 4      | 4 字符编码类型，如 `avc1`、`mp4a`           |
| reserved            | 6      | 保留字段，0                                |
| data_reference_index| 2      | 指向 dinf/dref 中的数据引用，通常为 1      |

`data_reference_index` 标识媒体数据的位置。绝大多数文件的媒体数据就在当前文件中，取值为 1；大于 1 时表示数据在外部文件，需要结合 dref 解析。

### 3. VisualSampleEntry（视频）

当 format 为视频编码类型时，公共头部之后是 70 字节的固定字段，然后才是解码配置子 box：

| 字段            | 字节数 | 说明                                       |
| --------------- | ------ | ------------------------------------------ |
| pre_defined     | 2      | 保留字段，0                                |
| reserved        | 2      | 保留字段，0                                |
| pre_defined     | 12     | 保留字段，0                                |
| width           | 2      | 显示宽度（像素）                           |
| height          | 2      | 显示高度（像素）                           |
| horizresolution | 4      | 水平分辨率，16.16 定点数，通常 0x00480000  |
| vertresolution  | 4      | 垂直分辨率，16.16 定点数，通常 0x00480000  |
| reserved        | 4      | 保留字段，0                                |
| frame_count     | 2      | 一个 sample 内的帧数，通常为 1             |
| compressorname   | 32     | 压缩器名称，首字节为长度                   |
| depth           | 2      | 颜色深度，通常 0x0018                      |
| pre_defined     | 2      | 保留字段，-1（0xFFFF）                     |
| 子 box          | 变长   | avcC / hvcC / vpcC / av1C 等解码配置       |

`width` / `height` 是**显示尺寸**，不一定等于编码尺寸。例如编码分辨率为 1088 时，显示高度可能是 1080；真实编码尺寸应以 `avcC` / `hvcC` 中的 SPS 为准。

### 4. AudioSampleEntry（音频）

当 format 为音频编码类型时，公共头部之后是 20 字节的固定字段：

| 字段        | 字节数 | 说明                                         |
| ----------- | ------ | -------------------------------------------- |
| reserved    | 8      | 保留字段，0                                  |
| channelcount| 2      | 声道数                                       |
| samplesize  | 2      | 采样位宽，常见 16                            |
| pre_defined | 2      | 保留字段，0                                  |
| reserved    | 2      | 保留字段，0                                  |
| samplerate  | 4      | 采样率，16.16 定点数，实际值 = 字段值 / 65536 |
| 子 box      | 变长   | esds / dOps / dac3 等解码配置                |

QuickTime 的 AudioSampleEntry 还有 version 1 和 version 2 两种扩展格式，会在固定字段后额外插入 16 或 36 字节。ISO BMFF 的 MP4 文件一般使用 version 0。

### 5. 常见 format 取值

| format | 类型  | 说明                                             |
| ------ | ----- | ------------------------------------------------ |
| avc1   | 视频  | H.264/AVC，参数集在 avcC 中                       |
| avc3   | 视频  | H.264/AVC，参数集可内联在码流中                   |
| hvc1   | 视频  | H.265/HEVC，参数集在 hvcC 中                      |
| hev1   | 视频  | H.265/HEVC，参数集可内联在码流中                  |
| vp09   | 视频  | VP9，配置在 vpcC 中                               |
| av01   | 视频  | AV1，配置在 av1C 中                               |
| mp4v   | 视频  | MPEG-4 Visual，配置在 esds 中                     |
| encv   | 视频  | 加密视频，原始格式在 sinf/schi/encv 中描述        |
| mp4a   | 音频  | AAC，配置在 esds 中的 AudioSpecificConfig         |
| opus   | 音频  | Opus，配置在 dOps 中                              |
| ac-3 / ec-3 | 音频 | Dolby AC-3 / E-AC-3，配置在 dac3 / dec3 中  |
| alac   | 音频  | Apple Lossless                                    |
| enca   | 音频  | 加密音频，原始格式在 sinf 中描述                  |

### 6. 解码配置子 box

| 子 box | 所属编码 | 内容                                             |
| ------ | -------- | ------------------------------------------------ |
| avcC   | H.264    | SPS/PPS、profile、level、NAL 长度字段宽度         |
| hvcC   | H.265    | VPS/SPS/PPS、profile、tier、level                 |
| vpcC   | VP9      | profile、bit depth、chroma subsampling            |
| av1C   | AV1      | profile、level、色度信息                          |
| esds   | MPEG-4 / AAC | ES_Descriptor，内部含 DecoderSpecificInfo（AAC 的 AudioSpecificConfig） |
| sinf   | 加密轨道 | 原始格式（frma）、方案类型（schm）、密钥 ID（tenc）等 |

`esds` 不是简单的二进制块：它由一串 Descriptor 组成，需要按 tag + length 逐层解析，AAC 的采样率索引、声道配置都在最内层的 AudioSpecificConfig 中。

### 7. 解析示例

使用 [NodeParser](../lib/node-parser.ts) 解析 `stsd`：

```ts
const parser = await openNodeParser("./video.mp4");
// trakBox 为 moov 下的 trak，handlerType 由 hdlr 得到（"vide" / "soun"）
const mdiaBox = (await parser.findChild(trakBox, "mdia"))!;
const minfBox = (await parser.findChild(mdiaBox, "minf"))!;
const stblBox = (await parser.findChild(minfBox, "stbl"))!;
const stsdBox = (await parser.findChild(stblBox, "stsd"))!;
const entries = await parser.parseStsd(stsdBox, "vide");
// [{ format: "avc1", dataReferenceIndex: 1, width: 1080, height: 1920, codecConfig: {...} }]
```

对应实现见 [node-parser.ts](../lib/node-parser.ts) 中的 `parseStsd`：

1. 跳过 `version + flags`，读取 `entry_count`；
2. 对每个 entry 读取 `size` 与 `format`，按 `size` 定位下一个 entry；
3. 根据 `handlerType` 解析视频或音频的固定字段；
4. 在 entry 剩余字节中扫描子 box，保存解码配置的原始数据到 `codecConfig`。

返回值结构定义见 [types.ts](../lib/types.ts) 中的 `SampleEntryInfo`。

### 8. 注意事项

- 一个 stsd 可以有多个 entry，常见于自适应码率文件。stsc 中的 `sample_description_index` 是 **1 起始**的下标，指向对应 entry。
- 加密轨道（`encv` / `enca`）不能直接按原始编码解析，需要先看 `sinf` 中的 `frma` 得到真实格式，再取 `schm` / `tenc` 做解密。
- `width` / `height` 是显示尺寸，精确的编码尺寸与 profile/level 需要解析 `avcC` / `hvcC`。
- 部分文件会出现 `stsd` 为空或 `entry_count = 0`，此时无法得知编码，应视作无效轨道或分片文件。
- `parseStsd` 通过 `CODEC_CONFIG_BOXES` 识别配置子 box（`avcC` / `hvcC` / `vpcC` / `av1C` / `esds` 等），并把原始字节保存在 `codecConfig` 中；`getVideoCodec` 会基于它解析 H.264 / HEVC 的 profile 与 level。

### 相关文档

- [stbl.md](./stbl.md)
- [minf.md](./minf.md)
- [hdlr.md](./hdlr.md)
- [trak.md](./trak.md)
- [dinf.md](./dinf.md)
- [sinf.md](./sinf.md)
- [schi.md](./schi.md)
