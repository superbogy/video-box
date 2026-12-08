import {
  BoxHeader,
  ElstEntry,
  HdlrInfo,
  MdatInfo,
  MdhdInfo,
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
  VideoCodecInfo,
} from "./types";
import { CONTAINER_BOXES, CODEC_CONFIG_BOXES, DEFAULT_BOX_HEADER_SIZE } from "./constants";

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

export class Parser {
  private boxHeaders: BoxHeader[] = [];
  constructor(private readonly view: DataView) { }

  readUint(offset: number, bytes: 1 | 2 | 4) {
    if (bytes === 1) {
      return this.view.getUint8(offset);
    }
    if (bytes === 2) {
      return this.view.getUint16(offset, false);
    }
    return this.view.getUint32(offset, false);
  }

  /** 读取 64 位无符号整数 */
  readUint64(offset: number): number {
    // high × 2**32 + low === high << 32 | low
    // JS 的 Number 只有 53 位精度，
    // 直接 getUint64 读 64 位会丢精度。所以常见的做法是分两次读：高位（前 4 字节）+ 低位（后 4 字节），然后用数学方法还原。
    const hi = this.view.getUint32(offset, false);
    const lo = this.view.getUint32(offset + 4, false);
    return hi * 2 ** 32 + lo;
  }

  toNumber(num: number, field: string) {
    if (num > 0x7fffffff) {
      throw new Error(`${field} out safe integer range`);
    }
    return num;
  }

  readFourCharCode(offset: number): string {
    return String.fromCharCode(
      this.view.getUint8(offset),
      this.view.getUint8(offset + 1),
      this.view.getUint8(offset + 2),
      this.view.getUint8(offset + 3),
    );
  }

  readBoxHeader(offset: number): BoxHeader {
    if (offset + 8 > this.view.byteLength) {
      throw new Error(`偏移量 ${offset} 超出文件范围 ${this.view.byteLength}`);
    }
    const size = this.view.getUint32(offset, false);
    const type = String.fromCharCode(
      this.view.getUint8(offset + 4),
      this.view.getUint8(offset + 5),
      this.view.getUint8(offset + 6),
      this.view.getUint8(offset + 7),
    );
    const start = offset;
    const headerSize = DEFAULT_BOX_HEADER_SIZE;
    const dataStart = start + headerSize;
    const dataSize = size - headerSize;
    const header: BoxHeader = {
      size,
      type: type.toString(),
      headerSize,
      start,
      dataStart,
      dataSize,
      usertype: undefined,
    };
    if (size === 1) {
      // 64 位扩展大小：size(4) + type(4) + largesize(8)
      const size64 = this.readUint64(offset + 8);
      const headerSize = 16;
      const dataStart = start + headerSize;
      const dataSize = size64 - headerSize;
      return {
        ...header,
        size: size64,
        headerSize,
        dataStart,
        dataSize,
      };
    } else if (size === 0) {
      // size 为 0 表示该 Box 一直延伸到文件末尾（常见于最后一个 mdat）
      const boxSize = this.view.byteLength - offset;
      return {
        ...header,
        size: boxSize,
        dataStart,
        dataSize: boxSize - headerSize,
      };
    }
    if (size < DEFAULT_BOX_HEADER_SIZE) {
      throw new Error(`Box "${type}" 的 size (${size}) 小于头部长度`);
    }
    if (type === "uuid") {
      // uuid box：4 字节 type 后跟 16 字节 usertype
      if (offset + headerSize + 16 > this.view.byteLength) {
        return header;
      }
      const usertype = new Uint8Array(
        this.view.buffer,
        this.view.byteOffset + offset + headerSize,
        16,
      );
      return {
        ...header,
        size,
        usertype,
        headerSize: headerSize + 16,
      };
    }
    return header;
  }


  parseBoxHeaders(start: number, end: number) {
    const boxHeaders: BoxHeader[] = [];
    let pos = start;
    while (pos + 8 <= end) {
      const header = this.readBoxHeader(pos);
      boxHeaders.push(header);
      pos += Number(header.size);
    }
    return boxHeaders;
  }

  findChild(parent: BoxHeader, type: string): BoxHeader | undefined {
    return this.parseBoxHeaders(
      parent.dataStart,
      parent.dataStart + parent.dataSize,
    ).find((b) => b.type === type);
  }

  /** 查找所有指定类型的直接子 box */
  findChildren(parent: BoxHeader, type: string): BoxHeader[] {
    return this.parseBoxHeaders(
      parent.dataStart,
      parent.dataStart + parent.dataSize,
    ).filter((b) => b.type === type);
  }

  parseElst(box: BoxHeader): ElstEntry[] {
    const version = this.view.getUint8(box.dataStart);
    let p = box.dataStart + 4;
    const count = this.view.getUint32(p, false);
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
        segmentDuration = this.view.getUint32(p, false);
        p += 4;
        mediaTime = this.view.getUint32(p, false);
        p += 4;
      }
      const mediaRateInteger = this.view.getInt16(p, false);
      p += 2;
      const mediaRateFraction = this.view.getInt16(p, false);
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

  parseMdhd(box: BoxHeader): MdhdInfo {
    const version = this.view.getUint8(box.dataStart);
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
      timescale = this.view.getUint32(p, false);
      p += 4;
      duration = this.readUint64(p);
      p += 8;
    } else {
      creationTime = this.view.getUint32(p, false);
      p += 4;
      modificationTime = this.view.getUint32(p, false);
      p += 4;
      timescale = this.view.getUint32(p, false);
      p += 4;
      duration = this.view.getUint32(p, false);
      p += 4;
    }
    const lang = this.view.getUint16(p, false);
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

  parseHdlr(box: BoxHeader): HdlrInfo {
    let p = box.dataStart + 4; // version+flags
    p += 4; // pre_defined
    const handlerType = this.readFourCC(p);
    p += 4;
    p += 12; // reserved[3]
    const name = this.readCString(p, box.dataStart + box.dataSize - p);
    return { handlerType, name };
  }

  parseStts(box: BoxHeader): SttsEntry[] {
    let p = box.dataStart + 4;
    const count = this.view.getUint32(p, false);
    p += 4;
    const entries: SttsEntry[] = [];
    for (let i = 0; i < count; i++) {
      entries.push({
        sampleCount: this.view.getUint32(p, false),
        sampleDelta: this.view.getUint32(p + 4, false),
      });
      p += 8;
    }
    return entries;
  }

  parseStsc(box: BoxHeader): StscEntry[] {
    let p = box.dataStart + 4;
    const count = this.view.getUint32(p, false);
    p += 4;
    const entries: StscEntry[] = [];
    for (let i = 0; i < count; i++) {
      // entries.push({
      //   firstChunk: this.view.getUint32(p, false),
      //   samplesPerChunk: this.view.getUint32(p + 4, false),
      //   sampleDescriptionIndex: this.view.getUint32(p + 8, false),
      // });
      p += 12;
    }
    return entries;
  }

  parseStsz(box: BoxHeader): StszInfo {
    let p = box.dataStart + 4;
    const sampleSize = this.view.getUint32(p, false);
    p += 4;
    const sampleCount = this.view.getUint32(p, false);
    p += 4;
    if (sampleSize !== 0) return { sampleSize, sampleCount };
    const entrySizes: number[] = [];
    for (let i = 0; i < sampleCount; i++) {
      entrySizes.push(this.view.getUint32(p, false));
      p += 4;
    }
    return { sampleSize, sampleCount, entrySizes };
  }

  parseStco(box: BoxHeader): number[] {
    let p = box.dataStart + 4;
    const count = this.view.getUint32(p, false);
    p += 4;
    const offsets: number[] = [];
    for (let i = 0; i < count; i++) {
      offsets.push(this.view.getUint32(p, false));
      p += 4;
    }
    return offsets;
  }

  parseCo64(box: BoxHeader): number[] {
    let p = box.dataStart + 4;
    const count = this.view.getUint32(p, false);
    p += 4;
    const offsets: number[] = [];
    for (let i = 0; i < count; i++) {
      offsets.push(this.readUint64(p));
      p += 8;
    }
    return offsets;
  }

  parseStss(box: BoxHeader): number[] {
    let p = box.dataStart + 4;
    const count = this.view.getUint32(p, false);
    p += 4;
    const samples: number[] = [];
    for (let i = 0; i < count; i++) {
      samples.push(this.view.getUint32(p, false));
      p += 4;
    }
    return samples;
  }

  parseTrex(box: BoxHeader): TrexInfo {
    const p = box.dataStart + 4;
    return {
      trackId: this.view.getUint32(p, false),
      defaultSampleDescriptionIndex: this.view.getUint32(p + 4, false),
      defaultSampleDuration: this.view.getUint32(p + 8, false),
      defaultSampleSize: this.view.getUint32(p + 12, false),
      defaultSampleFlags: this.view.getUint32(p + 16, false),
    };
  }

  parseMoov(moovBox: BoxHeader) {
    // mvhd
    const mvhdBox = this.findChild(moovBox, "mvhd");
    console.log("parseMoov@mvhdBox", mvhdBox);
    if (mvhdBox) {
      const mvhd = this.parseMvhd(mvhdBox);
      console.log("mvhd", mvhd);
    }
    const trackBoxes = this.findChildren(moovBox, "trak");
    console.log("trackBoxes", trackBoxes);
    const result: MoovInfo = { tracks: [] };
    for (const trakBox of trackBoxes) {
      const tracks = this.getTrakChildBox(trakBox);
      console.log("track", tracks);
      result.tracks.push(tracks);
    }
    return result;
  }

  parseFtyp(box: BoxHeader) {
    if (box.dataStart + 4 > this.view.byteLength) return undefined;
    return this.readFourCharCode(box.dataStart);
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
  getMdats(): MdatInfo[] {
    return this.getBoxHeaders()
      .filter((box) => box.type === "mdat")
      .map((box) => this.parseMdat(box));
  }

  private parseMvhdCommon(offset: number) {
    let pos = offset;
    const rate = this.view.getInt32(pos) / 65536;
    pos += 4;
    const volume = this.view.getInt16(pos) / 256;
    pos += 2;
    pos += 10; // reserved
    const matrix: number[] = [];
    for (let i = 0; i < 9; i++) {
      const value = this.view.getInt32(pos);
      matrix.push(value / 65536);
      pos += 4;
    }
    pos += 24; // pre_defined
    const nextTrackId = this.view.getUint32(pos);

    return {
      rate,
      volume,
      matrix,
      nextTrackId,
      offset: pos,
    };
  }

  /** mvhd：版本 0/1 的创建/修改时间、时间刻度、时长 */
  parseMvhd(box: BoxHeader): MvhdInfo {
    const version = this.view.getUint8(box.dataStart);
    if (version !== 0 && version !== 1) {
      throw new Error(`Unsupported mvhd version: ${version}`);
    }
    let pos = box.dataStart;
    const flags =
      (this.view.getUint8(box.dataStart + 1) << 16) |
      (this.view.getUint8(box.dataStart + 2) << 8) |
      this.view.getUint8(box.dataStart + 3);
    pos += 4; // version(1)+flags(3)
    if (version === 1) {
      const creationTime = this.readUint64(pos);
      pos += 8;
      const modificationTime = this.readUint64(pos);
      pos += 8;
      const timescale = this.view.getUint32(pos, false);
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

    const creationTime = this.view.getUint32(pos, false);
    pos += 4;
    const modificationTime = this.view.getUint32(pos, false);
    pos += 4;
    const timescale = this.view.getUint32(pos, false);
    pos += 4;
    const duration = this.view.getUint32(pos, false);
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

  private parseTrakCommon(offset: number) {
    let pos = offset;
    const layer = this.view.getInt32(pos);
    pos += 2;
    const alternateGroup = this.view.getUint32(pos, false);
    pos += 2;
    const volume = this.view.getInt32(pos);
    pos += 2;
    const reserved3 = this.view.getInt16(pos);
    pos += 2;
    const matrix: number[] = [];

    for (let i = 0; i < 9; i++) {
      const value = this.view.getInt32(pos);
      // Matrix 中第 9 个元素使用 2.30 定点数
      matrix.push(i === 8 ? value / 1073741824 : value / 65536);
      pos += 4;
    }
    const width = this.view.getUint32(pos, false) / 65536;
    pos += 4;
    const height = this.view.getUint32(pos, false) / 65536;
    pos += 4;
    return {
      layer,
      alternateGroup,
      volume,
      reserved3,
      matrix,
      width,
      height,
      pos,
    };
  }

  // 用于描述当前媒体轨道（Track）的基本属性，包括 Track ID、播放时长、音量、旋转矩阵、视频宽高等
  // parseTrak(box: BoxHeader) {
  //   let pos = box.dataStart;
  //   const version = this.view.getUint8(pos);
  //   if (version !== 0 && version !== 1) {
  //     throw new Error(`Unsupported trak version: ${version}`);
  //   }
  //   const flags =
  //     (this.view.getUint8(pos + 1) << 16) |
  //     (this.view.getUint8(pos + 2) << 8) |
  //     this.view.getUint8(pos + 3);
  //   // version(1)+flags(3)
  //   pos += 4;
  //   if (version === 1) {
  //     const ctime = this.readUint64(pos);
  //     pos += 8;
  //     const mtime = this.readUint64(pos);
  //     pos += 8;
  //     const trackId = this.view.getUint32(pos, false);
  //     pos += 4;
  //     const reserved = this.view.getInt32(pos);
  //     pos += 4;
  //     const duration = this.readUint64(pos);
  //     pos += 8;
  //     const reserved2 = this.view.getInt32(pos);
  //     pos += 8;
  //     const common = this.parseTrakCommon(pos);
  //     return {
  //       trackId,
  //       duration,
  //       ctime,
  //       mtime,
  //       flags,
  //       ...common,
  //     };
  //   } else {
  //     const ctime = this.view.getUint32(pos, false);
  //     pos += 4;
  //     const mtime = this.view.getInt32(pos);
  //     pos += 4;
  //     const trackId = this.view.getUint32(pos, false);
  //     pos += 4;
  //     const duration = this.readUint64(pos);
  //     pos += 4;
  //     const reserved2 = this.view.getInt32(pos);
  //     pos += 8;
  //     const common = this.parseTrakCommon(pos);
  //     return {
  //       trackId,
  //       duration,
  //       ctime,
  //       mtime,
  //       flags,
  //       ...common,
  //     };
  //   }
  // }


  // sample table box, container box, 用于描述样本的属性
  parseStsd(box: BoxHeader, handlerType: string): SampleEntryInfo[] {
    let p = box.dataStart + 4;
    const entryCount = this.view.getUint32(p, false); p += 4;
    const entries: SampleEntryInfo[] = [];

    for (let i = 0; i < entryCount; i++) {
      const entrySize = this.view.getUint32(p, false);
      const format = this.readFourCC(p + 4);
      const entryDataStart = p + 8;
      const entryDataEnd = p + entrySize;
      const dataReferenceIndex = this.view.getUint16(entryDataStart + 6, false);
      const info: SampleEntryInfo = { format, dataReferenceIndex };

      let childStart = entryDataStart + 8;

      if (handlerType === 'vide') {
        // VisualSampleEntry: 8(reserved+dataref) 后 16 字节固定字段，再 2+2 宽高
        const base = entryDataStart + 8;
        info.width = this.view.getUint16(base + 16, false);
        info.height = this.view.getUint16(base + 18, false);
        childStart = base + 70; // 8+16+2+2+4+4+4+2+32+2+2
      } else if (handlerType === 'soun') {
        // AudioSampleEntry: 8(reserved+dataref) + 8(reserved) + 2(ch)+2(ss)+2+2 + 4(rate)
        const base = entryDataStart + 8;
        info.channelCount = this.view.getUint16(base + 8, false);
        info.sampleSize = this.view.getUint16(base + 10, false);
        info.sampleRate = this.view.getUint32(base + 16, false) / 65536;
        childStart = base + 20;
        // 注意：QuickTime 的版本 1/2 音频条目会有额外字段，这里按 ISO BMFF 版本 0 处理
      }

      // 解析编解码配置子 box
      if (childStart < entryDataEnd) {
        const children = this.parseBoxHeaders(childStart, entryDataEnd);
        for (const c of children) {
          if (CODEC_CONFIG_BOXES.has(c.type)) {
            info.codecConfig = {
              type: c.type,
              data: new Uint8Array(this.view.buffer, this.view.byteOffset + c.dataStart, c.dataSize),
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

  parseTkhd(box: BoxHeader): TkhdInfo {
    let pos = box.dataStart;
    const version = this.view.getUint8(pos);
    const flags =
      (this.view.getUint8(pos + 1) << 16) |
      (this.view.getUint8(pos + 2) << 8) |
      this.view.getUint8(pos + 3);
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
      tkhdInfo.trackId = this.view.getUint32(pos, false);
      pos += 4;
      pos += 4; // reserved
      tkhdInfo.duration = this.readUint64(pos);
      pos += 8;
    } else {
      tkhdInfo.ctime = this.view.getUint32(pos, false);
      pos += 4;
      tkhdInfo.mtime = this.view.getUint32(pos);
      pos += 4;
      tkhdInfo.trackId = this.view.getUint32(pos, false);
      pos += 4;
      pos += 4; // reserved
      tkhdInfo.duration = this.view.getUint32(pos, false);
      pos += 4;
    }
    pos += 4; // reserved
    const layer = this.view.getInt16(pos, false);
    pos += 2;
    const alternateGroup = this.view.getInt16(pos, false);
    pos += 2;
    const volume = this.view.getInt16(pos, false) / 256;
    pos += 2;
    pos += 2; // reserved
    const matrix: number[] = [];
    for (let i = 0; i < 9; i++) {
      const value = this.view.getInt32(pos);
      pos += 4;
      matrix.push(i === 8 ? value / 1073741824 : value / 65536);
    }

    const width = this.view.getUint32(pos, false) / 65536;
    pos += 4;
    const height = this.view.getUint32(pos, false) / 65536;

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


  getBoxHeaders(): BoxHeader[] {
    if (this.boxHeaders.length) {
      return this.boxHeaders;
    }
    this.boxHeaders = this.parseBoxHeaders(0, this.view.byteLength);
    return this.boxHeaders;
  }

  getMoov() {
    const moovBox = this.getBoxHeaders().find((b) => b.type === "moov");
    if (!moovBox) {
      return;
    }
    const moov = this.parseMoov(moovBox);
    return moov;
  }

  getTrakChildBox(trak: BoxHeader): TrakInfo {
    const info: TrakInfo = {};

    // trak/tkhd
    const tkhdBox = this.findChild(trak, "tkhd");
    if (tkhdBox) {
      info.tkhd = this.parseTkhd(tkhdBox);
    }

    // trak/edts/elst
    const edtsBox = this.findChild(trak, "edts");
    if (edtsBox) {
      info.edts = {};
      const elstBox = this.findChild(edtsBox, "elst");
      if (elstBox) {
        info.edts.elst = this.parseElst(elstBox);
      }
    }

    // trak/mdia
    const mdiaBox = this.findChild(trak, "mdia");
    if (!mdiaBox) {
      return info;
    }
    const mdia = (info.mdia = {} as NonNullable<TrakInfo["mdia"]>);

    // trak/mdia/mdhd
    const mdhdBox = this.findChild(mdiaBox, "mdhd");
    if (mdhdBox) {
      mdia.mdhd = this.parseMdhd(mdhdBox);
    }

    // trak/mdia/hdlr
    const hdlrBox = this.findChild(mdiaBox, "hdlr");
    if (hdlrBox) {
      mdia.hdlr = this.parseHdlr(hdlrBox);
    }

    // trak/mdia/minf
    const minfBox = this.findChild(mdiaBox, "minf");
    if (!minfBox) {
      return info;
    }
    const minf = (mdia.minf = {} as MinfInfo);

    // trak/mdia/minf/stbl
    const stblBox = this.findChild(minfBox, "stbl");
    if (!stblBox) {
      return info;
    }
    const stbl: StblInfo = (minf.stbl = {});

    const stsdBox = this.findChild(stblBox, "stsd");
    if (stsdBox) {
      stbl.stsd = this.parseStsd(stsdBox, mdia.hdlr?.handlerType ?? "");
    }

    const sttsBox = this.findChild(stblBox, "stts");
    if (sttsBox) {
      stbl.stts = this.parseStts(sttsBox);
    }

    const stscBox = this.findChild(stblBox, "stsc");
    if (stscBox) {
      stbl.stsc = this.parseStsc(stscBox);
    }

    const stszBox = this.findChild(stblBox, "stsz");
    if (stszBox) {
      stbl.stsz = this.parseStsz(stszBox);
    }

    const stcoBox = this.findChild(stblBox, "stco");
    if (stcoBox) {
      stbl.stco = this.parseStco(stcoBox);
    }

    const co64Box = this.findChild(stblBox, "co64");
    if (co64Box) {
      stbl.co64 = this.parseCo64(co64Box);
    }

    const stssBox = this.findChild(stblBox, "stss");
    if (stssBox) {
      stbl.stss = this.parseStss(stssBox);
    }

    return info;
  }

  getMvex(box: BoxHeader) {
    const mvexBox = this.findChild(box, 'mvex');
    if (!mvexBox) {
      return
    }
    const mvex: MvexInfo = { trex: [] };
    for (const trexBox of this.findChildren(mvexBox, 'trex')) {
      mvex.trex.push(this.parseTrex(trexBox));
    }

    return mvex;
  }

  getFtyp() {
    const ftypBox = this.getBoxHeaders().find((b) => b.type === "ftyp");
    if (!ftypBox) {
      return;
    }
    const ftype = this.parseFtyp(ftypBox);
    return ftype;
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
  getVideoCodec(): VideoCodecInfo | undefined {
    const moovBox = this.getBoxHeaders().find((box) => box.type === "moov");
    if (!moovBox) {
      return;
    }

    for (const trakBox of this.findChildren(moovBox, "trak")) {
      const mdiaBox = this.findChild(trakBox, "mdia");
      if (!mdiaBox) {
        continue;
      }

      const hdlrBox = this.findChild(mdiaBox, "hdlr");
      if (!hdlrBox || this.parseHdlr(hdlrBox).handlerType !== "vide") {
        continue;
      }

      const minfBox = this.findChild(mdiaBox, "minf");
      const stblBox = minfBox && this.findChild(minfBox, "stbl");
      const stsdBox = stblBox && this.findChild(stblBox, "stsd");
      if (!stsdBox) {
        continue;
      }

      const entry = this.parseStsd(stsdBox, "vide")[0];
      if (!entry) {
        continue;
      }

      const mdhdBox = this.findChild(mdiaBox, "mdhd");
      const mdhd = mdhdBox && this.parseMdhd(mdhdBox);
      const sttsBox = stblBox && this.findChild(stblBox, "stts");
      const stts = sttsBox ? this.parseStts(sttsBox) : [];
      const frameCount = stts.reduce((sum, item) => sum + item.sampleCount, 0);
      const frameRate =
        mdhd && mdhd.durationSeconds > 0 ? frameCount / mdhd.durationSeconds : 0;

      const info: VideoCodecInfo = {
        format: entry.format,
        codec: VIDEO_CODEC_NAMES[entry.format] ?? entry.format,
        width: entry.width ?? 0,
        height: entry.height ?? 0,
        frameRate: Math.round(frameRate * 100) / 100,
        durationMs: mdhd ? Math.round(mdhd.durationSeconds * 1000) : 0,
      };

      // 从解码配置中补充 profile / level
      const config = entry.codecConfig;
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
    return String.fromCharCode(
      this.view.getUint8(p),
      this.view.getUint8(p + 1),
      this.view.getUint8(p + 2),
      this.view.getUint8(p + 3),
    );
  }

  private readCString(p: number, maxLength: number): string {
    const bytes: number[] = [];
    const end = Math.min(p + maxLength, this.view.byteLength);
    for (let i = p; i < end; i++) {
      const b = this.view.getUint8(i);
      if (b === 0) break;
      bytes.push(b);
    }
    return new TextDecoder().decode(new Uint8Array(bytes));
  }
}
