hdlr（Handler Reference Box）用于声明当前媒体数据的「处理类型」，即说明这条轨道里装的是视频、音频、字幕还是元数据，同时给出一个可供人阅读的 handler 名称。

```
moov
 ├── trak
 │    └── mdia
 │         ├── mdhd
 │         ├── hdlr   ← 本文档
 │         └── minf
 └── ...
```

除了 `mdia`，`hdlr` 也会出现在 `meta` 盒子里（例如 iTunes 元数据），格式完全一致，只是表示的是元数据 handler。

### 1. hdlr 数据结构

hdlr 是 FullBox，版本固定为 0，flags 固定为 0。Box Header 之后的 Payload：

| 字段           | 字节数 | 说明                                         |
| -------------- | ------ | -------------------------------------------- |
| version        | 1      | 版本号，0                                    |
| flags          | 3      | 标志位，0                                    |
| pre_defined    | 4      | 保留字段，0                                  |
| handler_type   | 4      | 4 字符类型码，见下表                         |
| reserved       | 12     | 保留字段，通常为 0                           |
| name           | 变长   | handler 名称，以 `\0` 结尾的 UTF-8 字符串    |

### 2. handler_type 常见取值

| 取值   | 含义                                         |
| ------ | -------------------------------------------- |
| vide   | 视频轨道                                     |
| soun   | 音频轨道                                     |
| hint   | 提示（hint）轨道，用于流媒体                  |
| meta   | 元数据轨道                                   |
| mdir   | 元数据 handler（`meta` 盒子内使用）           |
| auxv   | 辅助视频                                     |
| subt   | 字幕                                         |
| sbtl   | 字幕（QuickTime 习惯用法）                    |
| text   | 文本                                         |
| clcp   | 闭路字幕                                     |
| url    | 资源引用                                     |

实际判断轨道用途时，应以 `handler_type` 为准，不要依赖 `name` 的文本内容。

### 3. name 字段的两种写法

- **ISO BMFF**：以 `\0` 结尾的 UTF-8 字符串，例如 `VideoHandler`、`SoundHandler`。
- **QuickTime**：部分文件使用 Pascal 字符串，即第一个字节表示长度，其后才是内容，且不一定以 `\0` 结尾。

解析时建议读取到 Box 末尾或遇到 `\0` 为止，并兼容首字节为长度的旧式写法。

### 4. 解析示例

使用 [NodeParser](../lib/node-parser.ts) 解析 `hdlr`：

```ts
const parser = await openNodeParser("./video.mp4");
const mdiaBox = (await parser.findChild(trakBox, "mdia"))!;
const hdlrBox = (await parser.findChild(mdiaBox, "hdlr"))!;
const hdlr = await parser.parseHdlr(hdlrBox);
// { handlerType: "vide", name: "VideoHandler" }
```

对应实现见 [node-parser.ts](../lib/node-parser.ts) 中的 `parseHdlr`：跳过 `version+flags` 与 `pre_defined`，读取 4 字节 `handler_type`，再跳过 12 字节 `reserved`，最后按 C 字符串读取 `name`。

### 5. 注意事项

- `hdlr` 的 `size` 必须被正确读取，`name` 的长度依赖 Box 边界，不能越界读取。
- 有的文件 `name` 为空字符串，只剩一个 `\0`，属于合法情况。
- `hdlr` 只描述轨道类型，不等于编码格式；具体编码要看 `stsd` 中的 sample entry（如 `avc1`、`mp4a`）。
- `meta` 下的 `hdlr` 通常是 `mdir`，其后往往跟着 `ilst` 元数据列表。

### 相关文档

- [mdia.md](./mdia.md)
- [minf.md](./minf.md)
- [ilst.md](./ilst.md)
- [trak.md](./trak.md)
