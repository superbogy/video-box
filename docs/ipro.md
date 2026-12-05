ipro（Item Protection Box）是 meta 下的容器 Box，用于描述元数据 item（条目）的保护信息。

ipro 本身没有字段，属于 Container Box。它主要用于 HEIF/AVIF 等基于 item 的格式。

### 1. ipro Box 结构

```
meta
└── ipro
    ├── sinf              // 保护方案信息
    └── sinf              // 可多条，对应不同 item
```

### 2. 子 Box 说明

| Box | 作用 | 是否必须 |
| --- | --- | --- |
| sinf | 该 item 的保护方案（加密方式、原始格式等） | 至少一条 |

### 3. 与 iprp 的分工

| Box | 负责内容 |
| --- | --- |
| ipro | item 的**保护/加密**信息 |
| iprp | item 的**属性**（尺寸、色彩、旋转等） |

两者都挂在 meta 下，但职责不同，不能混用。

### 4. 解析注意

- 普通 MP4 不会出现 ipro；它在 HEIF 图片序列、部分加密元数据场景中使用。
- sinf 的具体结构参见 sinf.md，ipro 只是外层容器。
- 若 ipro 存在，说明至少有一个 item 受保护，读取其内容需要对应密钥。

相关文档：[sinf.md](./sinf.md)、[iprp.md](./iprp.md)、[udta.md](./udta.md)
