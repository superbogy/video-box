ipco（Item Property Container Box）是 iprp 下的容器 Box，用于存放各种 item 属性 Box，供 ipma 按索引引用。

ipco 本身没有字段，属于 Container Box，其子 Box 的顺序决定属性索引。

### 1. ipco Box 结构

```
meta
└── iprp
    └── ipco
        ├── ispe          // 图像空间尺寸
        ├── colr          // 色彩信息
        ├── pasp          // 像素宽高比
        ├── pixi          // 位深
        ├── irot          // 旋转
        ├── imir          // 镜像
        ├── av1C / hvcC    // 编码配置
        └── auxC          // 辅助类型
```

### 2. 常见属性 Box

| Box | 作用 | 字段要点 |
| --- | --- | --- |
| ispe | 图像尺寸 | width、height |
| colr | 色彩空间 | colour_type、原色、传输特性、矩阵 |
| pasp | 像素宽高比 | hSpacing、vSpacing |
| pixi | 通道位深 | num_channels、bits_per_channel |
| irot | 旋转 | angle（0/90/180/270） |
| imir | 镜像 | axis |
| av1C / hvcC | 编码配置 | 原始编解码器配置 |
| auxC | 辅助图类型 | aux_type |

### 3. 索引规则

ipco 的子 Box **没有名字索引**，ipma 通过「第几个子 Box」来引用。因此解析 ipco 时必须保持子 Box 的原始顺序：

```
属性索引 1 → ipco 第 1 个子 Box
属性索引 2 → ipco 第 2 个子 Box
```

### 4. 解析注意

- 不能对 ipco 子 Box 做排序或过滤后重建索引，否则 ipma 的关联会错位。
- ipco 中可以有多个同类属性（例如两条 colr），由 ipma 决定每个 item 使用哪一条。
- 这些属性主要用于 HEIF/AVIF 图片，普通 MP4 视频不涉及。

相关文档：[iprp.md](./iprp.md)、[ipro.md](./ipro.md)
