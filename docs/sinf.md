sinf（Protection Scheme Information Box）是用于描述加密/DRM 方案的容器 Box，通常出现在 stsd 的加密样本条目中，或 meta 下的 ipro 中。

sinf 本身没有字段，属于 Container Box。

### 1. sinf Box 结构

```
stsd
└── encv / enca           // 加密样本条目（原 avc1 / mp4a）
    └── sinf
        ├── frma          // Original Format：原始编码格式
        ├── schm          // Scheme Type：保护方案
        └── schi          // Scheme Information：方案参数
```

### 2. 子 Box 说明

| Box | 作用 | 是否必须 |
| --- | --- | --- |
| frma | 声明加密前的原始格式（如 avc1、mp4a） | 必须 |
| schm | 保护方案类型与版本 | 必须 |
| schi | 方案的私有参数容器 | 可选/方案相关 |

### 3. schm 字段

| 字段 | 说明 |
| --- | --- |
| scheme_type | 方案标识，如 cenc、cbcs、iAEC、FairPlay 相关标识 |
| scheme_version | 方案版本 |
| scheme_uri | 方案 URI，可选（flags 为 1 时存在） |

### 4. 解析注意

- 普通未加密文件不会出现 sinf；见到 sinf 就说明该轨道或 item 受保护。
- 加密条目的 FourCC 通常是 encv（视频）或 enca（音频），但解码器需根据 frma 判断真实编码。
- sinf 也可能出现在 ipro 中，用于保护元数据 item（HEIF/AVIF）。
- 本工具不做解密，遇到加密轨道可读取元信息，但不保证可处理媒体数据。

相关文档：[schi.md](./schi.md)、[stbl.md](./stbl.md)、[ipro.md](./ipro.md)
