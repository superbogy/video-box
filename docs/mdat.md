mdat（Media Data Box）是 MP4 中真正存放媒体数据的 Box，视频、音频的编码帧（ES 数据）都按 sample 顺序堆叠在这里。它通常也是文件中最大的 Box。

与 stbl 等描述性 Box 不同，mdat 没有业务字段，只是 Box Header 加一段原始数据，因此解析时只需要记录它的位置和长度。

```
ftyp
mdat        ← 本文档：媒体数据
moov        ← 常见的非 faststart 布局在 mdat 之后
```

### 1. mdat 数据结构

| 字段      | 字节数 | 说明                                         |
| --------- | ------ | -------------------------------------------- |
| size      | 4      | Box 总长度（含头部）                         |
| type      | 4      | 固定为 `mdat`                                |
| largesize | 8      | 仅当 size == 1 时存在，真正的 64 位长度      |
| data      | 变长   | 媒体数据，长度为 size - headerSize           |

### 2. size 的两种特殊情况

- **size == 0**：表示该 Box 一直延伸到文件末尾，常见于文件最后一个 `mdat`。此时实际长度需要按文件大小推算。
- **size == 1**：表示使用 8 字节的 `largesize` 字段，用于超过 4GB 的 Box。此时头部长度是 16 字节。

这两种情况都会影响 `dataStart` / `dataSize` 的计算，解析头部时必须处理。

### 3. 与 faststart 的关系

faststart 的目标是把 `moov` 从文件尾部移到文件头部，让播放器在下载少量数据后就能开始播放。移动会改变所有位于 `moov` 之后的字节位置，因此：

- `stco` / `co64` 中保存的是**文件绝对偏移**，必须整体加上（或减去）`moov` 移动造成的字节增量；
- 只应调整落在 `mdat` 数据区内的偏移，其它位置的偏移保持不变；
- 写回前要检查 32 位溢出，`stco` 溢出时应改用 `co64` 或直接报错。

因此，要拿到每个 mdat 的 `start` / `size` / `dataStart` / `dataSize`，才能判断某条 chunk 偏移是否属于媒体数据、以及重排后需要修正多少。

### 4. 解析示例

使用 [NodeParser](../lib/node-parser.ts) 解析 mdat：

```ts
const parser = await openNodeParser("./video.mp4");
const mdats = await parser.getMdats();
// [{ start: 40, size: 6609365, dataStart: 48, dataSize: 6609357, end: 6609405 }]

// 也可以解析单个 Box
const mdatBox = (await parser.getBoxHeaders()).find((b) => b.type === "mdat")!;
const mdat = parser.parseMdat(mdatBox);
```

| 字段      | 说明                                   |
| --------- | -------------------------------------- |
| start     | mdat Box 在文件中的起始偏移            |
| size      | mdat Box 总长度（含头部）              |
| dataStart | 媒体数据起始偏移                       |
| dataSize  | 媒体数据长度                           |
| end       | mdat Box 结束偏移（不含），start + size |

实现见 [node-parser.ts](../lib/node-parser.ts) 中的 `parseMdat` 与 `getMdats`，返回类型为 [types.ts](../lib/types.ts) 中的 `MdatInfo`。

### 5. 注意事项

- mdat 可能非常大，解析时只读取头部，**不要**把整个数据区读进内存。
- 一个文件允许出现多个 mdat，`getMdats` 按文件顺序返回全部结果。
- mdat 内部没有索引，sample 的精确位置由 stbl（stsc/stsz/stco/stss）决定；单独解析 mdat 只能得到数据区的大致范围。
- 分片 MP4 中媒体数据可能分散在多个 `moof + mdat` 对中，faststart 的偏移修正逻辑需要逐段处理。
- 偏移修正涉及的 `stco` / `co64` 细节见 [stbl.md](./stbl.md)。

### 相关文档

- [stbl.md](./stbl.md)
- [moov.md](./moov.md)
- [trak.md](./trak.md)
