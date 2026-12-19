// ------------------------- Public API types -------------------------

/** Frame rate as an exact rational number (matching the C++ core). */
export interface Rational {
  numerator: number;
  denominator: number;
}

export interface VideoStreamInfo {
  /** Human-readable codec name, e.g. "H.264", "HEVC", "VP9". */
  codec: string;
  width: number;
  height: number;
  frameRate: Rational;
  /** Stream bitrate in bit/s; 0 when unknown. */
  bitrate: number;
  durationMs: number;
}

export interface AudioStreamInfo {
  /** Human-readable codec name, e.g. "AAC", "ALAC". */
  codec: string;
  sampleRate: number;
  channels: number;
  /** Stream bitrate in bit/s; 0 when unknown. */
  bitrate: number;
  durationMs: number;
}

/** Container-level metadata extracted without decoding media samples. */
export interface MediaInfo {
  /** "mp4" or "mov". */
  container: string;
  fileSize: number;
  durationMs: number;
  /** Overall bitrate in bit/s; 0 when duration is unknown. */
  bitrate: number;
  /** True when the moov box is placed before mdat (faststart layout). */
  moovBeforeMdat: boolean;
  videoStreams: VideoStreamInfo[];
  audioStreams: AudioStreamInfo[];
  /** Lower-cased metadata tags, e.g. title, artist, encoder. */
  tags: Record<string, string>;
}

/** Embedded cover image extracted from `udta/meta/ilst/covr`. */
export interface CoverInfo {
  /** MIME type, e.g. "image/jpeg" or "image/png". */
  mimeType: string;
  /** Image width in pixels; 0 when not available. */
  width: number;
  /** Image height in pixels; 0 when not available. */
  height: number;
  /** Raw image bytes. */
  data: Uint8Array;
}

export interface FaststartFileOptions {
  /** Overwrite an existing output file (default false). */
  overwrite?: boolean;
}

/** A single MP4/MOV box in the nested box tree returned by `boxes()`. */
export interface BoxNode {
  /** FourCC box type, e.g. "ftyp", "moov", "mvhd". */
  type: string;
  /** Box start offset in bytes (includes the header). */
  start: number;
  /** Payload start offset in bytes. */
  dataStart: number;
  /** Total box size in bytes (header + payload). */
  size: number;
  /** Payload size in bytes. */
  dataSize: number;
  /** Box header size in bytes (8 or 16). */
  headerSize: number;
  /** Nested child boxes keyed by type; repeated types are arrays. */
  [childType: string]: BoxNode | BoxNode[] | string | number;
}

/** Nested top-level box tree; repeated top-level types are arrays. */
export type BoxTree = Record<string, BoxNode | BoxNode[]>;

/** Binary inputs accepted by both entries. */
export type DataInput = Uint8Array | ArrayBuffer | Blob;
/** Inputs accepted by the browser entry. */
export type BrowserInput = DataInput;
/** Inputs accepted by the Node.js entry (a file path or binary data). */
export type NodeInput = string | DataInput;

// ------------------------- Internal parser types -------------------------

/** 视频轨道的编码信息 */
export interface VideoCodecInfo {
  /** sample entry 格式 4cc，如 avc1、hvc1 */
  format: string;
  /** 编码名称，如 H.264、HEVC */
  codec: string;
  width: number;
  height: number;
  /** 平均帧率（fps），无法计算时为 0 */
  frameRate: number;
  /** 轨道时长（毫秒） */
  durationMs: number;
  /** H.264 的 profile_idc / HEVC 的 general_profile_idc */
  profile?: number;
  /** H.264 的 level_idc / HEVC 的 general_level_idc */
  level?: number;
}

export interface MoovInfo {
  mvhd?: MvhdInfo;
  tracks: TrakInfo[];
  mvex?: MvexInfo;
  udta?: UdtaInfo;
}

export interface MvhdInfo {
  version: number;
  flags?: number;
  ctime: number;
  mtime: number;
  timescale: number;
  duration: number;
  durationSeconds: number;
  rate: number;
  volume: number;
  nextTrackId: number;
  matrix: number[];
}

export interface TkhdInfo {
  version: number;
  flags?: number;
  ctime: number;
  mtime: number;
  trackId: number;
  duration: number;
  layer: number;
  alternateGroup: number;
  volume: number;
  matrix: number[];
  width: number;
  height: number;
  enabled: boolean;
  inMovie: boolean;
  inPreview: boolean;
}

export interface StblInfo {
  stsd?: SampleEntryInfo[];
  stts?: SttsEntry[];
  stsc?: StscEntry[];
  stsz?: StszInfo;
  stco?: number[];
  co64?: number[];
  stss?: number[];
}

export interface MinfInfo {
  stbl?: StblInfo;
}

export interface TrakInfo {
  tkhd?: TkhdInfo;
  edts?: {
    /** 编辑时间戳 */
    elst?: ElstEntry[];
  };
  mdia?: {
    mdhd?: MdhdInfo;
    hdlr?: HdlrInfo;
    minf?: MinfInfo;
  };
  udta?: UdtaInfo;
}

/** ilst 项内 data Box 的值 */
export interface IlstDataInfo {
  /** type indicator：1 UTF-8、2 UTF-16BE、13 JPEG、14 PNG、27 BMP、0 二进制 */
  type: number;
  /** locale / 语言，通常为 0 */
  locale: number;
  /** 原始值字节 */
  value: Uint8Array;
  /** type 为 1（UTF-8）或 2（UTF-16BE）时解码出的文本 */
  text?: string;
}

/** ilst 中的一个元数据键 */
export interface IlstItemInfo {
  /** 键名 4cc，如 ©nam、covr、---- */
  key: string;
  /** 自定义键（----）的 mean */
  mean?: string;
  /** 自定义键（----）的 name */
  name?: string;
  /** data Box 列表，covr 可能包含多张图片 */
  data: IlstDataInfo[];
}

/** meta（元数据容器，Full Box） */
export interface MetaInfo {
  hdlr?: HdlrInfo;
  ilst?: IlstItemInfo[];
}

/** udta（用户数据） */
export interface UdtaInfo {
  meta?: MetaInfo;
}

export interface ElstEntry {
  segmentDuration: number;
  mediaTime: number;
  mediaRateInteger: number;
  mediaRateFraction: number;
}

export interface MdhdInfo {
  version: number;
  ctime: number;
  mtime: number;
  timescale: number;
  duration: number;
  durationSeconds: number;
  language: string;
}

export interface HdlrInfo {
  handlerType: string;
  name: string;
}

export interface SampleEntryInfo {
  format: string;
  dataReferenceIndex: number;
  width?: number;
  height?: number;
  channelCount?: number;
  sampleSize?: number;
  sampleRate?: number;
  /** 视频编码配置子 box（avcC/hvcC/vpcC/av1C）的原始数据 */
  codecConfig?: { type: string; data: Uint8Array };
}

export interface SttsEntry {
  sampleCount: number;
  sampleDelta: number;
}

export interface StscEntry {
  firstChunk: number;
  samplesPerChunk: number;
  sampleDescriptionIndex: number;
}

export interface StszInfo {
  sampleSize: number; // 0 表示变长，需读 entrySizes
  sampleCount: number;
  entrySizes?: number[];
}

export interface MvexInfo {
  trex: TrexInfo[];
}

export interface TrexInfo {
  trackId: number;
  defaultSampleDescriptionIndex: number;
  defaultSampleDuration: number;
  defaultSampleSize: number;
  defaultSampleFlags: number;
}

export interface BoxHeader {
  size: number;
  type: string;
  /** 头部长度：8 或 16（size==1 时） */
  headerSize: number;
  /** 该 Box 在父 buffer 中的起始偏移 */
  start: number;
  /** 数据区起始偏移 = start + headerSize */
  dataStart: number;
  /** 数据区长度 = size - headerSize */
  dataSize: number;
  /** 若为 uuid box，则为其扩展类型 */
  usertype?: Uint8Array;
}

/** mdat（Media Data Box）的数据区位置信息 */
export interface MdatInfo {
  /** mdat Box 在文件中的起始偏移 */
  start: number;
  /** mdat Box 总长度（含头部） */
  size: number;
  /** 媒体数据起始偏移 */
  dataStart: number;
  /** 媒体数据长度 */
  dataSize: number;
  /** mdat Box 结束偏移（不含），= start + size */
  end: number;
}
