udta（User Data Box）是用于存放用户自定义元数据的容器 Box，常见于 moov 和 trak 下，少数文件放在文件顶层。

udta 本身没有字段，属于 Container Box，子 Box 类型非常自由。

### 1. udta Box 结构

```
moov
└── udta
    ├── cprt              // 版权信息（Full Box）
    ├── meta              // 元数据容器（Full Box）
    │   └── ilst          // 键值列表
    ├── chpl              // 章节（Nero 格式）
    └── ©xxx              // QuickTime 自定义 atom
```

### 2. 子 Box 说明

| Box | 作用 | 说明 |
| --- | --- | --- |
| cprt | 版权声明 | Full Box |
| meta | 元数据入口，内部为 ilst | Full Box，非容器直读 |
| ilst | 标题、作者、封面等键值 | meta 的子 Box |
| chpl | 章节列表 | Nero 扩展 |
| ©nam / ©ART | QuickTime 风格直接挂在 udta 下的元数据 | 旧文件常见 |

### 3. 出现位置

| 位置 | 说明 |
| --- | --- |
| moov/udta | 全片级元数据，最常见 |
| trak/udta | 轨道级元数据，如轨道名 |
| 顶层 udta | 少数封装工具产生，解析时需兼容 |

### 4. 解析注意

- meta 是 Full Box，子 Box 从 payload + 4 开始（部分 QuickTime 文件省略这 4 字节，需回退尝试）。
- ilst 中的键名不是标准 Box 类型白名单，不能按固定列表匹配。
- 元数据也可能以 `©nam` 形式直接挂在 udta 下，属于 QuickTime 风格，与 ilst 风格并存。

相关文档：[ilst.md](./ilst.md)、[moov.md](./moov.md)、[trak.md](./trak.md)
