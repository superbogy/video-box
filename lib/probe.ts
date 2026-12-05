import { BoxHeader, BoxNode, Mp4Meta, MvhdInfo, TkhdInfo } from './types.js';
import { CONTAINER_BOXES, DEFAULT_BOX_HEADER_SIZE } from './constants.js';

import Stream from 'node:stream';
import fs from 'node:fs/promises';
import path from 'path';

export const probe = (file: string | Stream.Readable) => {
  if (typeof file === 'string') {
    return probeFile(file);
  }
  return probeStream(file);
};

export const readUint = (
  dataView: DataView,
  offset: number,
  bytes: 1 | 2 | 4,
) => {
  if (bytes === 1) {
    return dataView.getUint8(offset);
  }
  if (bytes === 2) {
    return dataView.getUint16(offset, false);
  }
  return dataView.getUint32(offset, false);
};

/** 读取 64 位无符号整数（返回 number，超出安全整数范围时精度会丢失，Box 场景通常够用） */
const readUint64 = (view: DataView, offset: number): number => {
  // high × 2**32 + low === high << 32 | low
  // JS 的 Number 只有 53 位精度，
  // 直接 getUint64 读 64 位会丢精度。所以常见的做法是分两次读：高位（前 4 字节）+ 低位（后 4 字节），然后用数学方法还原。
  /**
   *
   * 解释：
   *   - high << 32：将 high 移到高 32 位。
   *   - | low：将 low 放到低 32 位。
   */
  const hi = view.getUint32(offset, false);
  const lo = view.getUint32(offset + 4, false);
  return hi * 2 ** 32 + lo;
};
export function readFourCharCode(view: DataView, offset: number): string {
  return String.fromCharCode(
    view.getUint8(offset),
    view.getUint8(offset + 1),
    view.getUint8(offset + 2),
    view.getUint8(offset + 3),
  );
}
export const readBoxHeader = (
  dataView: DataView,
  offset: number,
): BoxHeader => {
  if (offset + 8 > dataView.byteLength) {
    throw new Error(`偏移量 ${offset} 超出文件范围 ${dataView.byteLength}`);
  }
  const size = dataView.getUint32(offset, false);
  const type = String.fromCharCode(
    dataView.getUint8(offset + 4),
    dataView.getUint8(offset + 5),
    dataView.getUint8(offset + 6),
    dataView.getUint8(offset + 7),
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
    // 64 位扩展大小
    // const high = dataView.getUint32(offset + 8, false);
    // const low = dataView.getUint32(offset + 12, false);
    // const size = (BigInt(high) << 32n) | BigInt(low);
    const size64 = readUint64(dataView, offset + 8);
    const headerSize = 16;
    const dataStart = start + headerSize;
    const dataSize = size64 - headerSize;
    return {
      ...header,
      size: size64,
      dataStart,
      dataSize,
    };
  } else if (size === 0) {
    return {
      ...header,
      size: dataView.byteLength - offset,
    };
  }
  if (size < DEFAULT_BOX_HEADER_SIZE) {
    throw new Error(`Box "${type}" 的 size (${size}) 小于头部长度`);
  }
  if (type === 'uuid') {
    // uuid box：4 字节 type 后跟 16 字节 usertype
    if (offset + headerSize + 16 > dataView.byteLength) {
      return header;
    }
    const usertype = new Uint8Array(
      dataView.buffer,
      dataView.byteOffset + offset + headerSize,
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
};

export function findChild(
  view: DataView,
  parent: BoxHeader,
  type: string,
): BoxHeader | undefined {
  return getBoxHeaders(
    view,
    parent.dataStart,
    parent.dataStart + parent.dataSize,
  ).find((b) => b.type === type);
}

/** 查找所有指定类型的直接子 box */
export function findChildren(
  view: DataView,
  parent: BoxHeader,
  type: string,
): BoxHeader[] {
  return getBoxHeaders(
    view,
    parent.dataStart,
    parent.dataStart + parent.dataSize,
  ).filter((b) => b.type === type);
}

const getBoxHeaders = (
  dataView: DataView,
  start: number,
  end: number,
): BoxHeader[] => {
  const boxHeaders: BoxHeader[] = [];
  let pos = start;
  while (pos + 8 <= end) {
    const header = readBoxHeader(dataView, pos);
    console.log('header@', pos, header, pos);
    boxHeaders.push(header);
    pos += Number(header.size);
  }
  return boxHeaders;
};

export function buildBoxTree(
  view: DataView,
  start: number,
  end: number,
): BoxNode[] {
  return getBoxHeaders(view, start, end).map((h) => {
    const node: BoxNode = { ...h };
    if (CONTAINER_BOXES.has(h.type)) {
      node.children = buildBoxTree(view, h.dataStart, h.dataStart + h.dataSize);
    }
    return node;
  });
}

export const parseMoov = (dataView: DataView, moovBox: BoxHeader) => {
  // mvhd
  const mvhdBox = findChild(dataView, moovBox, 'mvhd');
  console.log('parseMoov@mvhdBox', mvhdBox);
  if (mvhdBox) {
    const mvhd = parseMvhd(dataView, mvhdBox);
    console.log('mvhd', mvhd);
  }
  const trackBoxes = findChildren(dataView, moovBox, 'trak');
  console.log('trackBoxes', trackBoxes);
  for (const trakBox of trackBoxes) {
    const trak = parseTrak(dataView, trakBox);
    console.log('trak====>', trak);
  }
};

export const probeFile = async (file: string) => {
  const buff = await fs.readFile(file);
  const dataView = new DataView(buff.buffer, buff.byteOffset, buff.byteLength);
  const meta: Mp4Meta = {
    size: buff.byteLength,
    tracks: [],
  };
  let offset = 0;
  const boxes = getBoxHeaders(dataView, 0, dataView.byteLength);
  console.log('boxesss', boxes);
  const ftypBox = boxes.find((b) => b.type === 'ftyp');
  if (ftypBox) {
    const brand = parseFtyp(dataView, ftypBox);
    console.log('brand', brand, ftypBox.dataStart);
    meta.brand = brand;
  }
  const moovBox = boxes.find((b) => b.type === 'moov');
  if (moovBox) {
    const moov = parseMoov(dataView, moovBox);
    console.log('moov', moov);
  }
  // while (offset + 8 <= dataView.byteLength) {
  //   const { size, type, headerSize, dataSize, dataStart } = readBoxHeader(
  //     dataView,
  //     offset,
  //   );
  //   console.log('boxHeader@@', type, Number(size), headerSize, offset);
  //   if (type === 'ftyp') {
  //     const brand = parseFtyp(dataView, dataStart);
  //     console.log('brand', brand, dataStart);
  //     meta.brand = brand;
  //   }
  //   if (type === 'moov') {
  //     parseMoov(dataView, dataStart, dataSize);
  //   }
  //   offset += Number(size);
  //   // break;
  // }
};

export const parseFtyp = (dataView: DataView, box: BoxHeader) => {
  if (box.dataStart + 4 > dataView.byteLength) return undefined;
  const start = box.dataStart;
  return String.fromCharCode(
    dataView.getUint8(start),
    dataView.getUint8(start + 1),
    dataView.getUint8(start + 2),
    dataView.getUint8(start + 3),
  );
};

const parseMvhdCommon = (dataView: DataView, offset: number) => {
  const rate = dataView.getInt32(offset) / 65536;
  offset += 4;
  const volume = dataView.getInt16(offset) / 256;
  offset += 2;
  offset += 10; // reserved
  const matrix: number[] = [];
  for (let i = 0; i < 9; i++) {
    const value = dataView.getInt32(offset);
    matrix.push(value / 65536);
    offset += 4;
  }
  offset += 24; // pre_defined
  const nextTrackId = dataView.getUint32(offset);

  return {
    rate,
    volume,
    matrix,
    nextTrackId,
    offset,
  };
};
/** mvhd：版本 0/1 的创建/修改时间、时间刻度、时长 */
export const parseMvhd = (dataView: DataView, box: BoxHeader): MvhdInfo => {
  const version = dataView.getUint8(box.dataStart);
  if (version !== 0 && version !== 1) {
    throw new Error(`Unsupported mvhd version: ${version}`);
  }
  let pos = box.dataStart;
  const flags =
    (dataView.getUint8(box.dataStart + 1) << 16) |
    (dataView.getUint8(box.dataStart + 2) << 8) |
    dataView.getUint8(box.dataStart + 3);
  pos += 4; // version(1)+flags(3)
  if (version === 1) {
    const creationTime = readUint64(dataView, pos);
    pos += 8;
    const modificationTime = readUint64(dataView, pos);
    pos += 8;
    const timescale = dataView.getUint32(pos, false);
    pos += 4;
    const duration = readUint64(dataView, pos);
    const common = parseMvhdCommon(dataView, pos);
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

  const creationTime = dataView.getUint32(pos, false);
  pos += 4;
  const modificationTime = dataView.getUint32(pos, false);
  pos += 4;
  const timescale = dataView.getUint32(pos, false);
  pos += 4;
  const duration = dataView.getUint32(pos, false);
  pos += 4;

  const common = parseMvhdCommon(dataView, pos);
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
};
export const parseTrakCommon = (dataView: DataView, offset: number) => {
  let pos = offset;
  const layer = dataView.getInt32(pos);
  pos += 2;
  const alternateGroup = dataView.getUint32(pos, false);
  pos += 2;
  const volume = dataView.getInt32(pos);
  pos += 2;
  const reserved3 = dataView.getInt16(pos);
  pos += 2;
  const matrix: number[] = [];

  for (let i = 0; i < 9; i++) {
    const value = dataView.getInt32(pos);
    // Matrix 中第 9 个元素使用 2.30 定点数
    matrix.push(i === 8 ? value / 1073741824 : value / 65536);
    pos += 4;
  }
  const width = dataView.getUint32(pos, false) / 65536;
  pos += 4;
  const height = dataView.getUint32(pos, false) / 65536;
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
};
// 用于描述当前媒体轨道（Track）的基本属性，包括 Track ID、播放时长、音量、旋转矩阵、视频宽高等
export const parseTrak = (dataView: DataView, box: BoxHeader) => {
  let pos = box.dataStart;
  const version = dataView.getUint8(pos);
  if (version !== 0 && version !== 1) {
    throw new Error(`Unsupported trak version: ${version}`);
  }
  const flags =
    (dataView.getUint8(pos + 1) << 16) |
    (dataView.getUint8(pos + 2) << 8) |
    dataView.getUint8(pos + 3);
  // version(1)+flags(3)
  pos += 4;
  if (version === 1) {
    const ctime = readUint64(dataView, pos);
    pos += 8;
    const mtime = readUint64(dataView, pos);
    pos += 8;
    const trackId = dataView.getUint32(pos, false);
    pos += 4;
    const reserved = dataView.getInt32(pos);
    pos += 4;
    const duration = readUint64(dataView, pos);
    pos += 8;
    const reserved2 = dataView.getInt32(pos);
    pos += 8;
    const common = parseTrakCommon(dataView, pos);
    return {
      trackId,
      duration,
      ctime,
      mtime,
      flags,
      ...common,
    };
  } else {
    const ctime = dataView.getUint32(pos, false);
    pos += 4;
    const mtime = dataView.getInt32(pos);
    pos += 4;
    const trackId = dataView.getUint32(pos, false);
    pos += 4;
    const duration = readUint64(dataView, pos);
    pos += 4;
    const reserved2 = dataView.getInt32(pos);
    pos += 8;
    const common = parseTrakCommon(dataView, pos);
    return {
      trackId,
      duration,
      ctime,
      mtime,
      flags,
      ...common,
    };
  }
};

export const parseTkhd = (dataView: DataView, box: BoxHeader) => {
  let pos = box.dataStart;
  const version = dataView.getUint8(pos);
  const flags =
    (dataView.getUint8(pos + 1) << 16) |
    (dataView.getUint8(pos + 2) << 8) |
    dataView.getUint8(pos + 3);
  pos += 4; // version(1)+flags(3)
  const tkhdInfo: Partial<TkhdInfo> = {
    version,
    flags,
    ctime: undefined,
    mtime: undefined,
    trackId: undefined,
  };
  if (version === 1) {
    tkhdInfo.ctime = readUint64(dataView, pos);
    pos += 8;
    tkhdInfo.mtime = readUint64(dataView, pos);
    pos += 8;
    tkhdInfo.trackId = dataView.getUint32(pos, false);
    pos += 4;
    pos += 4; // reserved
    tkhdInfo.duration = readUint64(dataView, pos);
    pos += 8;
  } else {
    tkhdInfo.ctime = dataView.getUint32(pos, false);
    pos += 4;
    tkhdInfo.mtime = dataView.getUint32(pos);
    pos += 4;
    tkhdInfo.trackId = dataView.getUint32(pos, false);
    pos += 4;
    pos += 4; // reserved
    tkhdInfo.duration = dataView.getUint32(pos, false);
    pos += 4;
  }
  pos += 4; // reserved
  const layer = dataView.getInt16(pos, false);
  pos += 2;
  const alternateGroup = dataView.getInt16(pos, false);
  pos += 2;
  const volume = dataView.getInt16(pos, false) / 256;
  pos += 2;
  pos += 2; // reserved
  const matrix: number[] = [];
  for (let i = 0; i < 9; i++) {
    const value = dataView.getInt32(pos);
    pos += 4;
    matrix.push(i === 8 ? value / 1073741824 : value / 65536);
  }

  const width = dataView.getUint32(pos, false) / 65536;
  pos += 4;
  const height = dataView.getUint32(pos, false) / 65536;

  return {
    ...tkhdInfo,
    version,
    layer,
    alternateGroup,
    volume,
    matrix,
    width,
    height,
  };
};
export const parseMdat = (
  dataView: DataView,
  start: number,
  size: number,
) => {};

export const parseMoof = (
  dataView: DataView,
  start: number,
  size: number,
) => {};

export const parseTraf = (
  dataView: DataView,
  start: number,
  size: number,
) => {};
export const parseTurn = (
  dataView: DataView,
  start: number,
  size: number,
) => {};

export const probeStream = (stream: Stream.Readable) => {};
/** 解析 buffer 中 [start, end) 范围内的所有同级 Box 头部 */
// export function parseBoxHeaders(
//   view: DataView,
//   start: number,
//   end: number,
// ): BoxHeader[] {
//   const boxes: BoxHeader[] = [];
//   let pos = start;

//   while (pos + 8 <= end) {
//     let size = view.getUint32(pos, false);
//     console.log('sssssize', size, pos, end);
//     const type = readFourCharCode(view, pos + 4);
//     let headerSize = 8;
//     let usertype: Uint8Array | undefined;

//     if (size === 1) {
//       // 64 位扩展长度
//       if (pos + 16 > end) break;
//       size = readUint64(view, pos + 8);
//       headerSize = 16;
//     } else if (size === 0) {
//       // size==0 表示延伸到文件/父容器末尾
//       size = end - pos;
//     }

//     if (type === 'uuid') {
//       // uuid box：4 字节 type 后跟 16 字节 usertype
//       if (pos + headerSize + 16 > end) break;
//       usertype = new Uint8Array(
//         view.buffer,
//         view.byteOffset + pos + headerSize,
//         16,
//       );
//       headerSize += 16;
//     }

//     if (size < headerSize || pos + size > end) break; // 防御性校验

//     boxes.push({
//       type,
//       size,
//       headerSize,
//       start: pos,
//       dataStart: pos + headerSize,
//       dataSize: size - headerSize,
//       usertype,
//     });

//     pos += size;
//   }
//   return boxes;
// }
const testFile = path.resolve('./files/test1.mp4');
console.log('testFile', testFile);

probeFile(testFile);
