tref（Track Reference Box）是 trak 下的容器 Box，用于声明当前轨道与其他轨道之间的引用关系。

tref 本身没有字段，属于 Container Box，但其子 Box 的内容不是嵌套 Box，而是 track ID 数组。

### 1. tref Box 结构

```
trak
└── tref
    ├── hint              // 引用的提示轨道
    ├── cdsc              // 关联的描述轨道
    ├── chap              // 章节轨道
    └── sync              // 同步轨道
```

### 2. 常见引用类型

| 子 Box | 含义 |
| --- | --- |
| hint | 提示轨道引用的媒体轨道 |
| cdsc | 内容描述轨道（如字幕、元数据） |
| chap | 章节轨道 |
| sync | 同步轨道 |
| scpt | 脚本轨道 |
| tmcd | 时间码轨道 |

### 3. 数据结构

子 Box 的 payload 是一组 32 位 track_ID：

| 字段 | 字节数 | 说明 |
| --- | --- | --- |
| track_ID | 4 × N | 被引用轨道的 ID 列表 |

例如 `chap` 指向章节轨道时，payload 就是章节轨道的 ID。

### 4. 解析注意

- 子 Box 内不是嵌套 Box，不能用通用递归解析，否则会把 track ID 误读为 Box 头。
- track_ID 需与 mvhd/tkhd 中的轨道 ID 关联，才能找到具体轨道。
- tref 属于可选结构，普通视频文件常不存在。

相关文档：[trak.md](./trak.md)、[moov.md](./moov.md)
