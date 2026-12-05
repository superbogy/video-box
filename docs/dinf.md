dinf（Data Information Box）是 minf 下的容器 Box，用于声明媒体数据的位置（本文件内或外部 URL）。

dinf 本身没有字段，属于 Container Box，通常只包含一个 dref。

### 1. dinf Box 结构

```
minf
└── dinf
    └── dref              // Data Reference Box（Full Box）
        └── url  / urn     // 数据引用条目
```

### 2. dref 数据结构

dref 是 Full Box：

| 字段 | 字节数 | 说明 |
| --- | --- | --- |
| version | 1 | 版本号，通常为 0 |
| flags | 3 | 标志位 |
| entry_count | 4 | 条目数量 |
| entries | 变长 | 若干 url 或 urn 条目 |

url / urn 条目本身也是 Full Box，前 4 字节为 version + flags。

### 3. url 条目的 flags 含义

| flags | 含义 |
| --- | --- |
| 1 | 数据就在本文件中，location 字段为空 |
| 0 | 数据在外部，location 为 URL 字符串 |

绝大多数 MP4 的 dref 只有一条 flags = 1 的 url 条目，表示自包含文件。

### 4. 解析注意

- dref 是 Full Box，不能直接按 Container Box 递归，需先跳过 4 字节。
- 读取 stbl 中的偏移之前，可先确认 dref 指向本文件，否则 stco/co64 的偏移没有意义。
- 本工具只处理自包含文件，外部数据引用（flags = 0）应视为不支持。

相关文档：[minf.md](./minf.md)、[stbl.md](./stbl.md)
