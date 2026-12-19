import {
  BoxHeader,
  ElstEntry,
  HdlrInfo,
  IlstDataInfo,
  IlstItemInfo,
  MdatInfo,
  MdhdInfo,
  MetaInfo,
  MinfInfo,
  MoovInfo,
  MvexInfo,
  MvhdInfo,
  SampleEntryInfo,
  StblInfo,
  StscEntry,
  StszInfo,
  SttsEntry,
  TkhdInfo,
  TrakInfo,
  TrexInfo,
  UdtaInfo,
  VideoCodecInfo,
} from "./types";
import { CODEC_CONFIG_BOXES, CONTAINER_BOXES, DEFAULT_BOX_HEADER_SIZE } from "./constants";

/** 读取 Box 头部时预读的字节数：8(size+type) + 8(largesize) + 16(uuid usertype) */
const BOX_HEADER_PEEK_SIZE = 32;

/** sample entry 格式 4cc 到编码名称的映射 */
const VIDEO_CODEC_NAMES: Record<string, string> = {
  avc1: "H.264",
  avc3: "H.264",
  hvc1: "HEVC",
  hev1: "HEVC",
  vp09: "VP9",
  av01: "AV1",
  mp4v: "MPEG-4 Visual",
  encv: "Encrypted Video",
};

/**
 * 随机读取的数据源接口
 *
 * 只要求按绝对位置读取和关闭，因此文件句柄、Blob/File、内存数据、
 * 远程 Range 请求等任意数据源都可以实现后传入，浏览器与 Node 通用。
 */
export interface RandomReader {
  /**
   * 从 position 处读取 length 字节到 buffer 的 offset 位置
   * @returns 实际读取的字节数
   */
  read(
    buffer: Uint8Array,
    offset: number,
    length: number,
    position: number,
  ): Promise<{ bytesRead: number }>;
  /** 释放底层资源 */
  close(): Promise<void>;
}

/** 带数据总长度的随机读取数据源 */
export interface SizedReader extends RandomReader {
  /** 数据总长度 */
  readonly size: number;
}

export class NodeParser {
  private boxHeaders: BoxHeader[] = [];
  /** 数据总长度 */
  readonly fileSize: number;
  /** 当前预读块，字段读取都在该块内同步完成 */
  private block: { start: number; data: Uint8Array } = {
    start: 0,
    data: new Uint8Array(0),
  };

  /**
   * @param reader 随机读取的数据源
   * @param fileSize 数据总长度
   */
  constructor(
    private readonly reader: RandomReader,
    fileSize: number,
  ) {
    this.fileSize = fileSize;
  }

  /** 关闭数据源，解析结束后调用 */
  async close(): Promise<void> {
    await this.reader.close();
  }

  /**
   * 读取 [position, position + length) 到新的 Uint8Array
   * @param position 数据偏移
   * @param length 读取长度
   * @returns 长度为 length 的 Uint8Array
   * @throws 实际读取字节数不足 length
   */
  async readAt(position: number, length: number): Promise<Uint8Array> {
    const buf = new Uint8Array(length);
    const { bytesRead } = await this.reader.read(buf, 0, length, position);
    if (bytesRead !== length) {
      throw new Error(
        `读取失败：偏移 ${position} 处期望 ${length} 字节，实际 ${bytesRead} 字节`,
      );
    }
    return buf;
  }

  /**
   * 预读数据中的一段到缓存块，之后的字段读取都在块内同步完成
   * @param offset 数据偏移
   * @param length 预读长度，超出末尾时自动截断
   */
  private async prefetch(offset: number, length: number): Promise<void> {
    if (offset < 0 || length <= 0 || offset >= this.fileSize) {
      return;
    }
    const size = Math.min(length, this.fileSize - offset);

    const buf = new Uint8Array(size);
    const { bytesRead } = await this.reader.read(buf, 0, size, offset);
    this.block = {
      start: offset,
      data: bytesRead === size ? buf : buf.subarray(0, bytesRead),
    };
  }

  /**
   * 从已预读的缓存块中读取字节（同步）
   * @param offset 数据偏移
   * @param length 读取长度
   * @returns 长度为 length 的 Uint8Array
   * @throws 读取范围超出数据，或所在区域尚未预读
   */
  private readBytes(offset: number, length: number): Uint8Array {
    if (offset < 0 || length < 0 || offset + length > this.fileSize) {
      throw new Error(
        `读取范围 [${offset}, ${offset + length}) 超出数据范围 ${this.fileSize}`,
      );
    }
    if (length === 0) {
      return new Uint8Array(0);
    }
    const { start, data } = this.block;
    const rel = offset - start;
    if (rel < 0 || rel + length > data.length) {
      throw new Error(`偏移 ${offset} 处尚未预读，请先预读该区域`);
    }
    return data.subarray(rel, rel + length);
  }

  readUint8(offset: number): number {
    return this.readBytes(offset, 1)[0];
  }

  readUint16(offset: number): number {
    const b = this.readBytes(offset, 2);
    return b[0] * 0x100 + b[1];
  }

  readUint32(offset: number): number {
    const b = this.readBytes(offset, 4);
    return b[0] * 0x1000000 + b[1] * 0x10000 + b[2] * 0x100 + b[3];
  }

  readInt16(offset: number): number {
    const value = this.readUint16(offset);
    return value >= 0x8000 ? value - 0x10000 : value;
  }

  readInt32(offset: number): number {
    const value = this.readUint32(offset);
    return value >= 0x80000000 ? value - 0x100000000 : value;
  }

  /** 读取 64 位无符号整数 */
  readUint64(offset: number): number {
    // high × 2**32 + low === high << 32 | low
    // JS 的 Number 只有 53 位精度，
    // 直接读 64 位会丢精度。所以常见的做法是分两次读：高位（前 4 字节）+ 低位（后 4 字节），然后用数学方法还原。
    const hi = this.readUint32(offset);
    const lo = this.readUint32(offset + 4);
    return hi * 2 ** 32 + lo;
  }

  toNumber(num: number, field: string) {
    if (num > 0x7fffffff) {
      throw new Error(`${field} out safe integer range`);
    }
    return num;
  }

  readFourCharCode(offset: number): string {
    const b = this.readBytes(offset, 4);
    return String.fromCharCode(b[0], b[1], b[2], b[3]);
  }

  /**
   * 读取指定偏移处的 Box 头部
   * @param offset 文件偏移
   * @returns Box 头部信息
   */
  async readBoxHeader(offset: number): Promise<BoxHeader> {
    await this.prefetch(offset, BOX_HEADER_PEEK_SIZE);
    return this.readBoxHeaderSync(offset);
  }

  /** 在已预读区域内同步解析 Box 头部 */
  private readBoxHeaderSync(offset: number): BoxHeader {
    if (offset + 8 > this.fileSize) {
      throw new Error(`偏移量 ${offset} 超出文件范围 ${this.fileSize}`);
    }
    const rawSize = this.readUint32(offset);
    const type = String.fromCharCode(
      this.readUint8(offset + 4),
      this.readUint8(offset + 5),
      this.readUint8(offset + 6),
      this.readUint8(offset + 7),
    );
    const start = offset;
    let size = rawSize;
    let headerSize = DEFAULT_BOX_HEADER_SIZE;

    if (rawSize === 1) {
      // 64 位扩展大小：size(4) + type(4) + largesize(8)
      size = this.readUint64(offset + 8);
      headerSize = 16;
    } else if (rawSize === 0) {
      // size 为 0 表示该 Box 一直延伸到文件末尾（常见于最后一个 mdat）
      size = this.fileSize - offset;
    } else if (rawSize < DEFAULT_BOX_HEADER_SIZE) {
      throw new Error(`Box "${type}" 的 size (${rawSize}) 小于头部长度`);
    }

    let usertype: Uint8Array | undefined;
    if (type === "uuid") {
      // uuid box：type 之后还有 16 字节 usertype，属于扩展头部
      const uuidHeaderSize = headerSize + 16;
      if (size < uuidHeaderSize) {
        throw new Error(
          `uuid Box 的 size (${size}) 小于头部长度 ${uuidHeaderSize}`,
        );
      }
      usertype = new Uint8Array(this.readBytes(offset + headerSize, 16));
      headerSize = uuidHeaderSize;
    }

    return {
      size,
      type,
      headerSize,
      start,
      dataStart: start + headerSize,
      dataSize: size - headerSize,
      usertype,
    };
  }


  /** 逐个读取 [start, end) 区间内的 Box 头部，不把整个区间读入内存 */
  async parseBoxHeaders(start: number, end: number): Promise<BoxHeader[]> {
    const boxHeaders: BoxHeader[] = [];
    let pos = start;
    while (pos + 8 <= end) {
      let header: BoxHeader;
      try {
        header = await this.readBoxHeader(pos);
      } catch (err) {
        // Match the C++ core: keep the valid prefix and stop on trailing junk.
        if (boxHeaders.length === 0) {
          throw err;
        }
        break;
      }
      if (header.size <= 0 || pos + header.size > end) {
        if (boxHeaders.length === 0) {
          throw new Error(`Box "${header.type}" exceeds parent range`);
        }
        break;
      }
      boxHeaders.push(header);
      pos += Number(header.size);
    }
    return boxHeaders;
  }

  /** 在已预读区域内同步解析 Box 头部列表 */
  private parseBoxHeadersSync(start: number, end: number): BoxHeader[] {
    const boxHeaders: BoxHeader[] = [];
    let pos = start;
    while (pos + 8 <= end) {
      const header = this.readBoxHeaderSync(pos);
      boxHeaders.push(header);
      pos += Number(header.size);
    }
    return boxHeaders;
  }

  async findChild(parent: BoxHeader, type: string): Promise<BoxHeader | undefined> {
    const children = await this.parseBoxHeaders(
      parent.dataStart,
      parent.dataStart + parent.dataSize,
    );
    return children.find((b) => b.type === type);
  }

  /** 查找所有指定类型的直接子 box */
  async findChildren(parent: BoxHeader, type: string): Promise<BoxHeader[]> {
    const children = await this.parseBoxHeaders(
      parent.dataStart,
      parent.dataStart + parent.dataSize,
    );
    return children.filter((b) => b.type === type);
  }

  async parseFtyp(box: BoxHeader) {
    await this.prefetch(box.dataStart, box.dataSize);
    if (box.dataStart + 4 > this.fileSize) return undefined;
    return this.readFourCharCode(box.dataStart);
  }


  async parseElst(box: BoxHeader): Promise<ElstEntry[]> {
    await this.prefetch(box.dataStart, box.dataSize);
    const version = this.readUint8(box.dataStart);
    let p = box.dataStart + 4;
    const count = this.readUint32(p);
    p += 4;
    const entries: ElstEntry[] = [];
    for (let i = 0; i < count; i++) {
      let segmentDuration: number, mediaTime: number;
      if (version === 1) {
        segmentDuration = this.readUint64(p);
        p += 8;
        mediaTime = this.readUint64(p);
        p += 8;
      } else {
        segmentDuration = this.readUint32(p);
        p += 4;
        mediaTime = this.readUint32(p);
        p += 4;
      }
      const mediaRateInteger = this.readInt16(p);
      p += 2;
      const mediaRateFraction = this.readInt16(p);
      p += 2;
      entries.push({
        segmentDuration,
        mediaTime,
        mediaRateInteger,
        mediaRateFraction,
      });
    }
    return entries;
  }

  async parseMdhd(box: BoxHeader): Promise<MdhdInfo> {
    await this.prefetch(box.dataStart, box.dataSize);
    const version = this.readUint8(box.dataStart);
    let p = box.dataStart + 4;
    let creationTime: number,
      modificationTime: number,
      timescale: number,
      duration: number;
    if (version === 1) {
      creationTime = this.readUint64(p);
      p += 8;
      modificationTime = this.readUint64(p);
      p += 8;
      timescale = this.readUint32(p);
      p += 4;
      duration = this.readUint64(p);
      p += 8;
    } else {
      creationTime = this.readUint32(p);
      p += 4;
      modificationTime = this.readUint32(p);
      p += 4;
      timescale = this.readUint32(p);
      p += 4;
      duration = this.readUint32(p);
      p += 4;
    }
    const lang = this.readUint16(p);
    return {
      version,
      ctime: creationTime,
      mtime: modificationTime,
      timescale,
      duration,
      durationSeconds: timescale ? duration / timescale : 0,
      language: this.decodeLanguage(lang),
    };
  }

  async parseHdlr(box: BoxHeader): Promise<HdlrInfo> {
    await this.prefetch(box.dataStart, box.dataSize);
    let p = box.dataStart + 4; // version+flags
    p += 4; // pre_defined
    const handlerType = this.readFourCC(p);
    p += 4;
    p += 12; // reserved[3]
    const name = this.readCString(p, box.dataStart + box.dataSize - p);
    return { handlerType, name };
  }

  async parseStts(box: BoxHeader): Promise<SttsEntry[]> {
    await this.prefetch(box.dataStart, box.dataSize);
    let p = box.dataStart + 4;
    const count = this.readUint32(p);
    p += 4;
    const entries: SttsEntry[] = [];
    for (let i = 0; i < count; i++) {
      entries.push({
        sampleCount: this.readUint32(p),
        sampleDelta: this.readUint32(p + 4),
      });
      p += 8;
    }
    return entries;
  }

  async parseStsc(box: BoxHeader): Promise<StscEntry[]> {
    await this.prefetch(box.dataStart, box.dataSize);
    let p = box.dataStart + 4;
    const count = this.readUint32(p);
    p += 4;
    const entries: StscEntry[] = [];
    for (let i = 0; i < count; i++) {
      entries.push({
        firstChunk: this.readUint32(p),
        samplesPerChunk: this.readUint32(p + 4),
        sampleDescriptionIndex: this.readUint32(p + 8),
      });
      p += 12;
    }
    return entries;
  }

  async parseStsz(box: BoxHeader): Promise<StszInfo> {
    await this.prefetch(box.dataStart, box.dataSize);
    let p = box.dataStart + 4;
    const sampleSize = this.readUint32(p);
    p += 4;
    const sampleCount = this.readUint32(p);
    p += 4;
    if (sampleSize !== 0) return { sampleSize, sampleCount };
    const entrySizes: number[] = [];
    for (let i = 0; i < sampleCount; i++) {
      entrySizes.push(this.readUint32(p));
      p += 4;
    }
    return { sampleSize, sampleCount, entrySizes };
  }

  async parseStco(box: BoxHeader): Promise<number[]> {
    await this.prefetch(box.dataStart, box.dataSize);
    let p = box.dataStart + 4;
    const count = this.readUint32(p);
    p += 4;
    const offsets: number[] = [];
    for (let i = 0; i < count; i++) {
      offsets.push(this.readUint32(p));
      p += 4;
    }
    return offsets;
  }

  async parseCo64(box: BoxHeader): Promise<number[]> {
    await this.prefetch(box.dataStart, box.dataSize);
    let p = box.dataStart + 4;
    const count = this.readUint32(p);
    p += 4;
    const offsets: number[] = [];
    for (let i = 0; i < count; i++) {
      offsets.push(this.readUint64(p));
      p += 8;
    }
    return offsets;
  }

  async parseStss(box: BoxHeader): Promise<number[]> {
    await this.prefetch(box.dataStart, box.dataSize);
    let p = box.dataStart + 4;
    const count = this.readUint32(p);
    p += 4;
    const samples: number[] = [];
    for (let i = 0; i < count; i++) {
      samples.push(this.readUint32(p));
      p += 4;
    }
    return samples;
  }

  async parseTrex(box: BoxHeader): Promise<TrexInfo> {
    await this.prefetch(box.dataStart, box.dataSize);
    const p = box.dataStart + 4;
    return {
      trackId: this.readUint32(p),
      defaultSampleDescriptionIndex: this.readUint32(p + 4),
      defaultSampleDuration: this.readUint32(p + 8),
      defaultSampleSize: this.readUint32(p + 12),
      defaultSampleFlags: this.readUint32(p + 16),
    };
  }

  async parseMoov(moovBox: BoxHeader): Promise<MoovInfo> {
    // mvhd
    const mvhdBox = await this.findChild(moovBox, "mvhd");
    const result: MoovInfo = { tracks: [] };
    if (mvhdBox) {
      result.mvhd = await this.parseMvhd(mvhdBox);
    }
    const trackBoxes = await this.findChildren(moovBox, "trak");
    for (const trakBox of trackBoxes) {
      result.tracks.push(await this.getTrakChildBox(trakBox));
    }

    // moov/udta
    const udtaBox = await this.findChild(moovBox, "udta");
    if (udtaBox) {
      result.udta = await this.parseUdta(udtaBox);
    }
    return result;
  }


  /**
   * 解析 mdat（Media Data Box）
   *
   * 只记录媒体数据区的位置，不读取数据本身。faststart 需要依据这些偏移
   * 判断哪些 stco/co64 条目落在 mdat 内，并在 moov 前移后修正它们。
   */
  parseMdat(box: BoxHeader): MdatInfo {
    if (box.type !== "mdat") {
      throw new Error(`expected mdat box, got "${box.type}"`);
    }
    return {
      start: box.start,
      size: box.size,
      dataStart: box.dataStart,
      dataSize: box.dataSize,
      end: box.start + box.size,
    };
  }

  /** 获取文件中所有 mdat，按出现顺序返回 */
  async getMdats(): Promise<MdatInfo[]> {
    const boxes = await this.getBoxHeaders();
    return boxes
      .filter((box) => box.type === "mdat")
      .map((box) => this.parseMdat(box));
  }

  /**
   * 解析 udta（User Data Box）
   *
   * udta 本身没有字段，只解析其中的 meta 元数据容器。
   *
   * @param box udta Box
   * @returns udta 解析结果
   */
  async parseUdta(box: BoxHeader): Promise<UdtaInfo> {
    const udta: UdtaInfo = {};
    const children = await this.parseBoxHeaders(
      box.dataStart,
      box.dataStart + box.dataSize,
    );
    for (const child of children) {
      if (child.type === "meta") {
        udta.meta = await this.parseMeta(child);
      }
    }
    return udta;
  }

  /**
   * 解析 meta（元数据容器，Full Box）
   *
   * 标准形式的子 Box 从 version/flags 之后开始；部分 QuickTime 文件会省略
   * 这 4 字节，因此先按标准形式解析，找不到 ilst/hdlr 时回退到数据区起点。
   *
   * @param box meta Box
   * @returns meta 解析结果
   */
  async parseMeta(box: BoxHeader): Promise<MetaInfo> {
    const end = box.dataStart + box.dataSize;
    const meta: MetaInfo = {};
    if (end <= box.dataStart) {
      return meta;
    }
    await this.prefetch(box.dataStart, box.dataSize);

    let children = this.parseBoxHeadersSafe(box.dataStart + 4, end);
    if (!children.some((c) => c.type === "ilst" || c.type === "hdlr")) {
      children = this.parseBoxHeadersSafe(box.dataStart, end);
    }

    for (const child of children) {
      if (child.type === "ilst") {
        meta.ilst = await this.parseIlst(child);
      } else if (child.type === "hdlr") {
        meta.hdlr = await this.parseHdlr(child);
      }
    }
    return meta;
  }

  /**
   * 解析 ilst（Item List Box）
   *
   * 每个子 Box 是一个元数据键，键名不是固定白名单；键内通常是 data Box，
   * `----` 自定义键还包含 mean 与 name。
   *
   * @param box ilst Box
   * @returns 元数据键列表
   */
  async parseIlst(box: BoxHeader): Promise<IlstItemInfo[]> {
    await this.prefetch(box.dataStart, box.dataSize);
    const itemBoxes = this.parseBoxHeadersSync(
      box.dataStart,
      box.dataStart + box.dataSize,
    );

    const items: IlstItemInfo[] = [];
    for (const itemBox of itemBoxes) {
      const item: IlstItemInfo = { key: itemBox.type, data: [] };
      const itemEnd = itemBox.dataStart + itemBox.dataSize;
      if (itemEnd <= itemBox.dataStart) {
        items.push(item);
        continue;
      }
      await this.prefetch(itemBox.dataStart, itemBox.dataSize);
      for (const sub of this.parseBoxHeadersSync(itemBox.dataStart, itemEnd)) {
        if (sub.type === "data") {
          item.data.push(this.parseIlstData(sub));
        } else if (sub.type === "mean" || sub.type === "name") {
          // mean / name 都是 Full Box，version/flags 之后是 UTF-8 文本
          item[sub.type] = this.readText(
            sub.dataStart + 4,
            sub.dataStart + sub.dataSize,
          );
        }
      }
      items.push(item);
    }
    return items;
  }

  /**
   * 解析 ilst 项内的 data Box：version+flags(4) + locale(4) + value
   * @param box data Box，数据区必须已预读
   * @returns data Box 的类型、locale 与值
   */
  private parseIlstData(box: BoxHeader): IlstDataInfo {
    if (box.dataSize < 8) {
      return { type: 0, locale: 0, value: new Uint8Array(0) };
    }
    // version(1) + flags(3)，低 24 位即 type indicator
    const type = this.readUint32(box.dataStart) & 0x00ffffff;
    const locale = this.readUint32(box.dataStart + 4);
    const valueStart = box.dataStart + 8;
    const valueEnd = box.dataStart + box.dataSize;
    const value = new Uint8Array(this.readBytes(valueStart, valueEnd - valueStart));
    const info: IlstDataInfo = { type, locale, value };
    if (type === 1) {
      info.text = this.readText(valueStart, valueEnd);
    } else if (type === 2) {
      info.text = this.readText(valueStart, valueEnd, "utf-16be");
    }
    return info;
  }

  /** 在已预读区域内同步解析 Box 头部列表，遇到非法头部时返回空数组 */
  private parseBoxHeadersSafe(start: number, end: number): BoxHeader[] {
    try {
      return this.parseBoxHeadersSync(start, end);
    } catch {
      return [];
    }
  }

  /** 读取 [start, end) 区间并解码为文本 */
  private readText(start: number, end: number, encoding = "utf-8"): string {
    if (end <= start) {
      return "";
    }
    return new TextDecoder(encoding).decode(this.readBytes(start, end - start));
  }

  private parseMvhdCommon(offset: number) {
    let pos = offset;
    const rate = this.readInt32(pos) / 65536;
    pos += 4;
    const volume = this.readInt16(pos) / 256;
    pos += 2;
    pos += 10; // reserved
    const matrix: number[] = [];
    for (let i = 0; i < 9; i++) {
      const value = this.readInt32(pos);
      matrix.push(value / 65536);
      pos += 4;
    }
    pos += 24; // pre_defined
    const nextTrackId = this.readUint32(pos);

    return {
      rate,
      volume,
      matrix,
      nextTrackId,
      offset: pos,
    };
  }

  /** mvhd：版本 0/1 的创建/修改时间、时间刻度、时长 */
  async parseMvhd(box: BoxHeader): Promise<MvhdInfo> {
    await this.prefetch(box.dataStart, box.dataSize);
    const version = this.readUint8(box.dataStart);
    if (version !== 0 && version !== 1) {
      throw new Error(`Unsupported mvhd version: ${version}`);
    }
    let pos = box.dataStart;
    const flags =
      (this.readUint8(box.dataStart + 1) << 16) |
      (this.readUint8(box.dataStart + 2) << 8) |
      this.readUint8(box.dataStart + 3);
    pos += 4; // version(1)+flags(3)
    if (version === 1) {
      const creationTime = this.readUint64(pos);
      pos += 8;
      const modificationTime = this.readUint64(pos);
      pos += 8;
      const timescale = this.readUint32(pos);
      pos += 4;
      const duration = this.readUint64(pos);
      const common = this.parseMvhdCommon(pos);
      return {
        version,
        ctime: creationTime,
        mtime: modificationTime,
        timescale,
        duration,
        flags,
        durationSeconds: timescale ? duration / timescale : 0,
        ...common,
      };
    }

    const creationTime = this.readUint32(pos);
    pos += 4;
    const modificationTime = this.readUint32(pos);
    pos += 4;
    const timescale = this.readUint32(pos);
    pos += 4;
    const duration = this.readUint32(pos);
    pos += 4;

    const common = this.parseMvhdCommon(pos);
    return {
      version,
      flags,
      ctime: creationTime,
      mtime: modificationTime,
      timescale,
      duration,
      durationSeconds: timescale ? duration / timescale : 0,
      ...common,
    };
  }


  // sample table box, container box, 用于描述样本的属性
  async parseStsd(box: BoxHeader, handlerType: string): Promise<SampleEntryInfo[]> {
    await this.prefetch(box.dataStart, box.dataSize);
    let p = box.dataStart + 4;
    const entryCount = this.readUint32(p); p += 4;
    const entries: SampleEntryInfo[] = [];

    for (let i = 0; i < entryCount; i++) {
      const entrySize = this.readUint32(p);
      const format = this.readFourCC(p + 4);
      const entryDataStart = p + 8;
      const entryDataEnd = p + entrySize;
      const dataReferenceIndex = this.readUint16(entryDataStart + 6);
      const info: SampleEntryInfo = { format, dataReferenceIndex };

      let childStart = entryDataStart + 8;

      if (handlerType === 'vide') {
        // VisualSampleEntry: 8(reserved+dataref) 后 16 字节固定字段，再 2+2 宽高
        const base = entryDataStart + 8;
        info.width = this.readUint16(base + 16);
        info.height = this.readUint16(base + 18);
        childStart = base + 70; // 8+16+2+2+4+4+4+2+32+2+2
      } else if (handlerType === 'soun') {
        // AudioSampleEntry: 8(reserved+dataref) + 8(reserved) + 2(ch)+2(ss)+2+2 + 4(rate)
        const base = entryDataStart + 8;
        info.channelCount = this.readUint16(base + 8);
        info.sampleSize = this.readUint16(base + 10);
        info.sampleRate = this.readUint32(base + 16) / 65536;
        childStart = base + 20;
        // 注意：QuickTime 的版本 1/2 音频条目会有额外字段，这里按 ISO BMFF 版本 0 处理
      }

      // 解析编解码配置子 box
      if (childStart < entryDataEnd) {
        let children: BoxHeader[] = [];
        try {
          children = this.parseBoxHeadersSync(childStart, entryDataEnd);
        } catch {
          children = [];
        }
        for (const c of children) {
          if (CODEC_CONFIG_BOXES.has(c.type)) {
            info.codecConfig = {
              type: c.type,
              data: new Uint8Array(this.readBytes(c.dataStart, c.dataSize)),
            };
            break;
          }
        }
      }

      entries.push(info);
      p = entryDataEnd;
    }
    return entries;
  }

  async parseTkhd(box: BoxHeader): Promise<TkhdInfo> {
    await this.prefetch(box.dataStart, box.dataSize);
    let pos = box.dataStart;
    const version = this.readUint8(pos);
    const flags =
      (this.readUint8(pos + 1) << 16) |
      (this.readUint8(pos + 2) << 8) |
      this.readUint8(pos + 3);
    pos += 4; // version(1)+flags(3)
    const tkhdInfo: Partial<TkhdInfo> = {
      version,
      flags,
    };
    if (version === 1) {
      tkhdInfo.ctime = this.readUint64(pos);
      pos += 8;
      tkhdInfo.mtime = this.readUint64(pos);
      pos += 8;
      tkhdInfo.trackId = this.readUint32(pos);
      pos += 4;
      pos += 4; // reserved
      tkhdInfo.duration = this.readUint64(pos);
      pos += 8;
    } else {
      tkhdInfo.ctime = this.readUint32(pos);
      pos += 4;
      tkhdInfo.mtime = this.readUint32(pos);
      pos += 4;
      tkhdInfo.trackId = this.readUint32(pos);
      pos += 4;
      pos += 4; // reserved
      tkhdInfo.duration = this.readUint32(pos);
      pos += 4;
    }
    pos += 8; // reserved
    const layer = this.readInt16(pos);
    pos += 2;
    const alternateGroup = this.readInt16(pos);
    pos += 2;
    const volume = this.readInt16(pos) / 256;
    pos += 2;
    pos += 2; // reserved
    const matrix: number[] = [];
    for (let i = 0; i < 9; i++) {
      const value = this.readInt32(pos);
      pos += 4;
      matrix.push(i === 8 ? value / 1073741824 : value / 65536);
    }

    const width = this.readUint32(pos) / 65536;
    pos += 4;
    const height = this.readUint32(pos) / 65536;

    return {
      ...tkhdInfo,
      version,
      layer,
      alternateGroup,
      volume,
      matrix,
      width,
      height,
    } as TkhdInfo;
  }


  async getBoxHeaders(): Promise<BoxHeader[]> {
    if (this.boxHeaders.length) {
      return this.boxHeaders;
    }
    this.boxHeaders = await this.parseBoxHeaders(0, this.fileSize);
    return this.boxHeaders;
  }

  async getMoov() {
    const boxes = await this.getBoxHeaders();
    const moovBox = boxes.find((b) => b.type === "moov");
    if (!moovBox) {
      return;
    }
    return this.parseMoov(moovBox);
  }

  async getTrakChildBox(trak: BoxHeader): Promise<TrakInfo> {
    const info: TrakInfo = {};

    // trak/tkhd
    const tkhdBox = await this.findChild(trak, "tkhd");
    if (tkhdBox) {
      info.tkhd = await this.parseTkhd(tkhdBox);
    }

    // trak/edts/elst
    const edtsBox = await this.findChild(trak, "edts");
    if (edtsBox) {
      info.edts = {};
      const elstBox = await this.findChild(edtsBox, "elst");
      if (elstBox) {
        info.edts.elst = await this.parseElst(elstBox);
      }
    }

    // trak/udta
    const udtaBox = await this.findChild(trak, "udta");
    if (udtaBox) {
      info.udta = await this.parseUdta(udtaBox);
    }

    // trak/mdia
    const mdiaBox = await this.findChild(trak, "mdia");
    if (!mdiaBox) {
      return info;
    }
    const mdia = (info.mdia = {} as NonNullable<TrakInfo["mdia"]>);

    // trak/mdia/mdhd
    const mdhdBox = await this.findChild(mdiaBox, "mdhd");
    if (mdhdBox) {
      mdia.mdhd = await this.parseMdhd(mdhdBox);
    }

    // trak/mdia/hdlr
    const hdlrBox = await this.findChild(mdiaBox, "hdlr");
    if (hdlrBox) {
      mdia.hdlr = await this.parseHdlr(hdlrBox);
    }

    // trak/mdia/minf
    const minfBox = await this.findChild(mdiaBox, "minf");
    if (!minfBox) {
      return info;
    }
    const minf = (mdia.minf = {} as MinfInfo);

    // trak/mdia/minf/stbl
    const stblBox = await this.findChild(minfBox, "stbl");
    if (!stblBox) {
      return info;
    }
    const stbl: StblInfo = (minf.stbl = {});

    const stsdBox = await this.findChild(stblBox, "stsd");
    if (stsdBox) {
      stbl.stsd = await this.parseStsd(stsdBox, mdia.hdlr?.handlerType ?? "");
    }

    const sttsBox = await this.findChild(stblBox, "stts");
    if (sttsBox) {
      stbl.stts = await this.parseStts(sttsBox);
    }

    const stscBox = await this.findChild(stblBox, "stsc");
    if (stscBox) {
      stbl.stsc = await this.parseStsc(stscBox);
    }

    const stszBox = await this.findChild(stblBox, "stsz");
    if (stszBox) {
      stbl.stsz = await this.parseStsz(stszBox);
    }

    const stcoBox = await this.findChild(stblBox, "stco");
    if (stcoBox) {
      stbl.stco = await this.parseStco(stcoBox);
    }

    const co64Box = await this.findChild(stblBox, "co64");
    if (co64Box) {
      stbl.co64 = await this.parseCo64(co64Box);
    }

    const stssBox = await this.findChild(stblBox, "stss");
    if (stssBox) {
      stbl.stss = await this.parseStss(stssBox);
    }

    return info;
  }

  async getMvex(box: BoxHeader): Promise<MvexInfo | undefined> {
    const mvexBox = await this.findChild(box, 'mvex');
    if (!mvexBox) {
      return;
    }
    const mvex: MvexInfo = { trex: [] };
    for (const trexBox of await this.findChildren(mvexBox, 'trex')) {
      mvex.trex.push(await this.parseTrex(trexBox));
    }

    return mvex;
  }

  async getFtyp() {
    const boxes = await this.getBoxHeaders();
    const ftypBox = boxes.find((b) => b.type === "ftyp");
    if (!ftypBox) {
      return;
    }
    return this.parseFtyp(ftypBox);
  }

  /**
   * 获取第一个视频轨道的编码信息
   *
   * 从 trak/mdia/hdlr 找到 handlerType 为 vide 的轨道，读取 stsd 中的
   * 视频 sample entry（编码格式、宽高），再结合 mdhd/stts 计算时长与平均帧率；
   * 若存在 avcC/hvcC，则一并解析 profile 与 level。
   *
   * @returns 视频编码信息；文件没有视频轨道时返回 undefined
   */
  async getVideoCodec(): Promise<VideoCodecInfo | undefined> {
    const boxes = await this.getBoxHeaders();
    const moovBox = boxes.find((box) => box.type === "moov");
    if (!moovBox) {
      return;
    }

    for (const trakBox of await this.findChildren(moovBox, "trak")) {
      const mdiaBox = await this.findChild(trakBox, "mdia");
      if (!mdiaBox) {
        continue;
      }

      const hdlrBox = await this.findChild(mdiaBox, "hdlr");
      if (!hdlrBox || (await this.parseHdlr(hdlrBox)).handlerType !== "vide") {
        continue;
      }

      const minfBox = await this.findChild(mdiaBox, "minf");
      const stblBox = minfBox && (await this.findChild(minfBox, "stbl"));
      const stsdBox = stblBox && (await this.findChild(stblBox, "stsd"));
      if (!stsdBox) {
        continue;
      }

      const stsd = (await this.parseStsd(stsdBox, "vide"))[0];
      if (!stsd) {
        continue;
      }

      const mdhdBox = await this.findChild(mdiaBox, "mdhd");
      const mdhd = mdhdBox && (await this.parseMdhd(mdhdBox));
      const sttsBox = stblBox && (await this.findChild(stblBox, "stts"));
      const stts = sttsBox ? await this.parseStts(sttsBox) : [];
      const frameCount = stts.reduce((sum, item) => sum + item.sampleCount, 0);
      const frameRate =
        mdhd && mdhd.durationSeconds > 0 ? frameCount / mdhd.durationSeconds : 0;

      const info: VideoCodecInfo = {
        format: stsd.format,
        codec: VIDEO_CODEC_NAMES[stsd.format] ?? stsd.format,
        width: stsd.width ?? 0,
        height: stsd.height ?? 0,
        frameRate: Math.round(frameRate * 100) / 100,
        durationMs: mdhd ? Math.round(mdhd.durationSeconds * 1000) : 0,
      };

      // 从解码配置中补充 profile / level
      const config = stsd.codecConfig;
      if (config?.type === "avcC" && config.data.length >= 4) {
        // configurationVersion(1) + AVCProfileIndication(1) + compat(1) + AVCLevelIndication(1)
        info.profile = config.data[1];
        info.level = config.data[3];
      } else if (config?.type === "hvcC" && config.data.length >= 13) {
        // profile_space/tier/profile_idc 在 byte1，general_level_idc 在 byte12
        info.profile = config.data[1] & 0x1f;
        info.level = config.data[12];
      }

      return info;
    }
  }


  private decodeLanguage(lang: number): string {
    // mdhd language：3 个 5 bit 字符，各自加 0x60 还原为 ASCII（如 21956 → "und"）
    return String.fromCharCode(
      ((lang >> 10) & 0x1f) + 0x60,
      ((lang >> 5) & 0x1f) + 0x60,
      (lang & 0x1f) + 0x60,
    );
  }

  private readFourCC(p: number): string {
    return this.readFourCharCode(p);
  }

  /**
   * Reads a NUL-terminated UTF-8 string starting at offset `p`.
   *
   * Scans at most `maxLength` bytes (clamped to the end of the data) and stops
   * at the first NUL byte; if no NUL is found, the whole range is decoded.
   *
   * @param p - Absolute offset where the string starts
   * @param maxLength - Maximum number of bytes to scan
   * @returns The decoded string, or an empty string when the range is empty
   * @throws If the range is outside the data or has not been prefetched
   */
  private readCString(p: number, maxLength: number): string {
    const end = Math.min(p + maxLength, this.fileSize);
    if (end <= p) {
      return "";
    }
    const bytes = this.readBytes(p, end - p);
    const zero = bytes.indexOf(0);
    return new TextDecoder().decode(
      zero === -1 ? bytes : bytes.subarray(0, zero),
    );
  }
}
