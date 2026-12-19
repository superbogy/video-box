import { BoxHeader } from "./types";
import { CONTAINER_BOXES } from "./constants";
import { VideoBoxError } from "./errors";
import { NodeParser } from "./node-parser";

const MAX_MOOV_SIZE = 512 * 1024 * 1024;
/** 流式复制时的单次读写块大小 */
const COPY_CHUNK_SIZE = 4 * 1024 * 1024;

/**
 * 顺序写入器：按调用顺序追加数据
 *
 * 只要求按顺序写入，因此文件句柄、Blob 分片收集、HTTP 上传流等任意目标
 * 都可以实现后传入，浏览器与 Node 通用；底层资源由调用方负责关闭。
 */
export interface RandomWriter {
  /** 追加写入一段数据 */
  write(data: Uint8Array): Promise<void>;
}

/**
 * 将 MP4/MOV 的 moov 前置到 mdat 之前（faststart），结果按顺序写入 writer
 *
 * 只有 moov 会被读入内存（用于修正 stco/co64 偏移），其余数据按块流式复制，
 * 因此大文件也不会 OOM。已经是 faststart 布局时原样复制。
 * 不依赖任何 Node 内置模块，浏览器与 Node 通用。
 *
 * @param parser 解析器，同时提供随机读取能力，由调用方负责关闭
 * @param writer 顺序写入器，由调用方负责关闭
 * @throws VideoBoxError 缺少 moov/mdat、Box 结构异常或 stco 偏移超出 32 位范围
 */
export const faststart = async (
  parser: NodeParser,
  writer: RandomWriter,
): Promise<void> => {
  const boxes = await parser.getBoxHeaders();
  const moovBox = boxes.find((box) => box.type === "moov");
  const mdatBox = boxes.find((box) => box.type === "mdat");
  if (!moovBox || !mdatBox) {
    throw new VideoBoxError(
      "UNSUPPORTED_FORMAT",
      "unsupported MP4/MOV file (missing moov or mdat)",
    );
  }
  if (moovBox.size < 8 || moovBox.size > MAX_MOOV_SIZE) {
    throw new VideoBoxError("PARSE_ERROR", `invalid moov box size: ${moovBox.size}`);
  }

  // 已经是 faststart 布局（moov 在 mdat 之前），原样复制
  if (moovBox.start < mdatBox.start) {
    await copyRange(parser, writer, 0, parser.fileSize);
    return;
  }

  const moovStart = moovBox.start;
  const moovEnd = moovStart + moovBox.size;

  // moov 前移后，[mdat.start, moov.start) 内的数据整体后移 moov.size 字节，
  // 该区间内的 chunk 偏移需要同步修正。
  const moov = await parser.readAt(moovStart, moovBox.size);
  const moovView = new DataView(moov.buffer, moov.byteOffset, moov.byteLength);
  await rewriteChunkOffsets(
    parser,
    moovView,
    moovStart,
    moovBox,
    mdatBox.start,
    moovStart,
    moovBox.size,
  );

  // 新布局：[0, mdat.start) + moov + [mdat.start, moov.start) + [moov.end, EOF)
  await copyRange(parser, writer, 0, mdatBox.start);
  await writer.write(moov);
  await copyRange(parser, writer, mdatBox.start, moovStart - mdatBox.start);
  await copyRange(parser, writer, moovEnd, parser.fileSize - moovEnd);
};

/** 按块把 [position, position + length) 从 parser 复制到 writer */
async function copyRange(
  parser: NodeParser,
  writer: RandomWriter,
  position: number,
  length: number,
): Promise<void> {
  let pos = position;
  let remaining = length;
  while (remaining > 0) {
    const size = Math.min(COPY_CHUNK_SIZE, remaining);
    await writer.write(await parser.readAt(pos, size));
    pos += size;
    remaining -= size;
  }
}

/** 递归重写 moov 内所有 stco/co64 中落在移位区间内的偏移 */
async function rewriteChunkOffsets(
  parser: NodeParser,
  moov: DataView,
  base: number,
  box: BoxHeader,
  shiftStart: number,
  shiftEnd: number,
  shift: number,
): Promise<void> {
  if (box.type === "stco") {
    rewriteStco(moov, base, box, shiftStart, shiftEnd, shift);
    return;
  }
  if (box.type === "co64") {
    rewriteCo64(moov, base, box, shiftStart, shiftEnd, shift);
    return;
  }
  if (!CONTAINER_BOXES.has(box.type)) {
    return;
  }
  for (const child of await parser.parseBoxHeaders(
    box.dataStart,
    box.dataStart + box.dataSize,
  )) {
    await rewriteChunkOffsets(
      parser,
      moov,
      base,
      child,
      shiftStart,
      shiftEnd,
      shift,
    );
  }
}

function rewriteStco(
  moov: DataView,
  base: number,
  box: BoxHeader,
  shiftStart: number,
  shiftEnd: number,
  shift: number,
): void {
  const count = moov.getUint32(box.dataStart + 4 - base);
  if (box.dataSize < 8 + count * 4) {
    throw new VideoBoxError("UNSUPPORTED_FORMAT", `invalid stco box at ${box.start}`);
  }
  const entriesStart = box.dataStart + 8 - base;
  for (let i = 0; i < count; i++) {
    const pos = entriesStart + i * 4;
    const offset = moov.getUint32(pos);
    if (offset < shiftStart || offset >= shiftEnd) {
      continue;
    }
    const shifted = offset + shift;
    if (shifted > 0xffffffff) {
      throw new VideoBoxError(
        "UNSUPPORTED_FORMAT",
        "chunk offset exceeds 32-bit range, co64 required",
      );
    }
    moov.setUint32(pos, shifted);
  }
}

function rewriteCo64(
  moov: DataView,
  base: number,
  box: BoxHeader,
  shiftStart: number,
  shiftEnd: number,
  shift: number,
): void {
  const count = moov.getUint32(box.dataStart + 4 - base);
  if (box.dataSize < 8 + count * 8) {
    throw new VideoBoxError("UNSUPPORTED_FORMAT", `invalid co64 box at ${box.start}`);
  }
  const entriesStart = box.dataStart + 8 - base;
  const start = BigInt(shiftStart);
  const end = BigInt(shiftEnd);
  const delta = BigInt(shift);
  for (let i = 0; i < count; i++) {
    const pos = entriesStart + i * 8;
    const offset = moov.getBigUint64(pos);
    if (offset < start || offset >= end) {
      continue;
    }
    moov.setBigUint64(pos, offset + delta);
  }
}
