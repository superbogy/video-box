ilst（Item List Box）是 udta/meta 下的容器 Box，用于以键值对形式存放元数据，标题、作者、编码器、封面等都在这里。

ilst 本身没有字段，其子项是「元数据键」，不是固定的 Box 类型。

### 1. ilst Box 结构

```
moov
└── udta
    └── meta              // Full Box
        └── ilst
            ├── ©nam      // 标题
            ├── ©ART      // 艺术家
            ├── ©too      // 编码器
            ├── covr      // 封面
            │   └── data
            ├── trkn      // 音轨号
            ├── disk      // 碟号
            └── ----      // 自定义键（mean + name + data）
```

### 2. 常见键

| 键名 | 含义 | 数据类型 |
| --- | --- | --- |
| ©nam | 标题 | UTF-8 文本 |
| ©ART | 艺术家 | UTF-8 文本 |
| ©alb | 专辑 | UTF-8 文本 |
| ©day | 日期 | UTF-8 文本 |
| ©too | 编码工具 | UTF-8 文本 |
| ©cmt | 注释 | UTF-8 文本 |
| trkn | 音轨号/总数 | 二进制（8 字节） |
| disk | 碟号/总数 | 二进制（6 字节） |
| gnre | 流派 | 文本或数值 |
| covr | 封面图片 | 二进制 |
| ---- | 自定义键 | mean + name + data |

### 3. data Box 结构

每个键下通常有一个 data Box，payload 为：

| 字段 | 字节数 | 说明 |
| --- | --- | --- |
| version | 1 | 版本号 |
| flags | 3 | 数据类型（type indicator） |
| locale | 4 | 语言/地区，通常为 0 |
| value | 变长 | 实际内容 |

常用 type indicator：

| 值 | 类型 |
| --- | --- |
| 1 | UTF-8 文本 |
| 2 | UTF-16BE 文本 |
| 13 | JPEG 图片 |
| 14 | PNG 图片 |
| 27 | BMP 图片 |
| 0 | 二进制（隐式类型） |

### 4. 封面提取

封面位于 `udta/meta/ilst/covr/data`：

1. 定位 moov → udta → meta（跳过 4 字节 version/flags）→ ilst → covr → data
2. 读取 data 的 type indicator 判断图片格式（13 JPEG、14 PNG、27 BMP）
3. 跳过 version/flags（4 字节）与 locale（4 字节），剩余字节即图片原始数据
4. 按格式写入 .jpg / .png / .bmp 文件

注意 covr 可以包含多张图片（多个 data Box），通常第一张是主封面。

### 5. 解析注意

- 键名可能带 `©`（0xA9）字节，读取 FourCC 时要按字节比较，不要按普通字符串处理。
- `----` 自定义键内部是 `mean`、`name`、`data` 三个子 Box，需单独处理。
- meta 的 4 字节 version/flags 偏移在 QuickTime 系文件中可能缺失，解析器应做回退尝试。

相关文档：[udta.md](./udta.md)、[moov.md](./moov.md)
