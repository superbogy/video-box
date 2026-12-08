/** 判断某个 Box 是否为容器（其子 Box 从数据区开始） */
export const CONTAINER_BOXES = new Set([
  'moov',
  'trak',
  'mdia',
  'minf',
  'stbl',
  'edts',
  'dinf',
  'mvex',
  'moof',
  'traf',
  'mfra',
  'udta',
  'ilst',
  'sinf',
  'schi',
  'tref',
  'ipro',
  'iprp',
  'ipco',
]);

export const DEFAULT_BOX_HEADER_SIZE = 8;

/** 常见解码配置 Box（sample entry 的子 Box） */
export const CODEC_CONFIG_BOXES = new Set([
  "avcC",
  "hvcC",
  "vpcC",
  "av1C",
  "esds",
  "dOps",
  "dac3",
  "dec3",
  "dfLa",
]);
