schi（Scheme Information Box）是 sinf 下的容器 Box，用于存放具体保护方案（DRM）的参数。

schi 本身没有字段，属于 Container Box，其子 Box 类型由上层 schm 声明的方案决定。

### 1. schi Box 结构

```
sinf
└── schi
    ├── tenc              // 通用加密参数（CENC）
    ├── iKMS / iSFM       // FairPlay 相关
    └── 其它方案私有 Box
```

### 2. 常见子 Box

| Box | 方案 | 作用 |
| --- | --- | --- |
| tenc | cenc / cbcs | 默认加密算法、IV 大小、KID 等 |
| iKMS | FairPlay | 密钥管理服务信息 |
| iSFM | FairPlay | 签名/补充信息 |

### 3. tenc 字段要点

| 字段 | 说明 |
| --- | --- |
| default_IsProtected | 默认是否加密 |
| default_Per_Sample_IV_Size | 每样本 IV 长度 |
| default_KID | 默认密钥 ID（16 字节） |
| default_constant_IV | IV 大小非 0 时的固定 IV |

### 4. 解析注意

- schi 的格式完全依赖具体 DRM 方案，通用解析器一般只记录其存在与原始字节。
- 处理加密内容需要额外的密钥与解密流程，不属于容器解析范围。
- 未加密文件不会出现 schi。

相关文档：[sinf.md](./sinf.md)
