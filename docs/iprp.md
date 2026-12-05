iprp（Item Properties Box）是 meta 下的容器 Box，用于集中管理元数据 item 的属性及其与 item 的关联关系。

iprp 本身没有字段，属于 Container Box，主要出现在 HEIF/AVIF 等基于 item 的格式中。

### 1. iprp Box 结构

```
meta
└── iprp
    ├── ipco              // Item Property Container：属性 Box 集合
    │   ├── ispe
    │   ├── colr
    │   ├── pasp
    │   └── irot
    └── ipma              // Item Property Association（Full Box）
```

### 2. 子 Box 说明

| Box | 作用 | 是否必须 |
| --- | --- | --- |
| ipco | 存放所有属性 Box | 必须 |
| ipma | 记录每个 item 关联了哪些属性 | 必须 |

### 3. ipma 结构要点

ipma 是 Full Box，payload 为：

| 字段 | 说明 |
| --- | --- |
| entry_count | 关联条目数量 |
| item_ID | 对应的 item |
| association_count | 该 item 的属性数量 |
| associations | 属性索引与 essential 标志（1 字节或 2 字节，由 flags 决定） |

属性索引指向 ipco 中子 Box 的顺序位置（从 1 开始）。

### 4. 解析注意

- ipco 是容器，可递归；ipma 是 Full Box，需跳过 4 字节 version/flags。
- 属性索引从 1 开始，0 表示无属性。
- 一个 item 可关联多个属性，例如「尺寸 + 色彩 + 旋转」。
- 普通 MP4 视频没有 iprp，它面向图片/图像序列格式。

相关文档：[ipco.md](./ipco.md)、[ipro.md](./ipro.md)、[udta.md](./udta.md)
