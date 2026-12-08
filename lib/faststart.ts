import { BoxHeader } from "./types";
import { CONTAINER_BOXES } from "./constants";
import { Parser } from "./parser";
import fs from "node:fs/promises";

const MAX_MOOV_SIZE = 512 * 1024 * 1024;

/**
 * 将 MP4/MOV 的 moov 前置到 mdat 之前（faststart）
 *
 * 已经是 faststart 布局时直接返回原数据；否则把 moov 整体移动到 mdat 之前，
 * 并把落在 [mdat, moov) 区间内的 stco/co64 chunk 偏移整体后移 moov 的大小。
 *
 * @param file 输入文件路径
 * @returns faststart 布局的文件数据
 * @throws 缺少 ftyp/moov/mdat、Box 结构异常或 stco 偏移超出 32 位范围
 */
export const faststart = async (file: string): Promise<Buffer> => {
  const buff = await fs.readFile(file);
  const parser = new Parser(
    new DataView(buff.buffer, buff.byteOffset, buff.byteLength),
  );

  if (!parser.getFtyp()) {
    throw new Error("ftyp box not found");
  }

  const boxes = parser.getBoxHeaders();
  const moovBox = boxes.find((box) => box.type === "moov");
  const mdatBox = boxes.find((box) => box.type === "mdat");
  if (!moovBox || !mdatBox) {
    throw new Error("not a supported MP4/MOV file: moov or mdat not found");
  }
  if (moovBox.size < 8 || moovBox.size > MAX_MOOV_SIZE) {
    throw new Error(`abnormal moov size: ${moovBox.size}`);
  }

  // 已经是 faststart 布局（moov 在 mdat 之前），原样返回
  if (moovBox.start < mdatBox.start) {
    return buff;
  }

  const moovStart = moovBox.start;
  const moovEnd = moovStart + moovBox.size;

  // moov 前移后，[mdat.start, moov.start) 内的数据整体后移 moov.size 字节，
  // 该区间内的 chunk 偏移需要同步修正。
  const output = Buffer.from(buff);
  rewriteChunkOffsets(parser, output, moovBox, mdatBox.start, moovStart, moovBox.size);

  return Buffer.concat([
    output.subarray(0, mdatBox.start),
    output.subarray(moovStart, moovEnd),
    output.subarray(mdatBox.start, moovStart),
    output.subarray(moovEnd, output.length),
  ]);
};

/** 递归重写 moov 内所有 stco/co64 中落在移位区间内的偏移 */
function rewriteChunkOffsets(
  parser: Parser,
  data: Buffer,
  box: BoxHeader,
  shiftStart: number,
  shiftEnd: number,
  shift: number,
): void {
  if (box.type === "stco") {
    rewriteStco(data, box, shiftStart, shiftEnd, shift);
    return;
  }
  if (box.type === "co64") {
    rewriteCo64(data, box, shiftStart, shiftEnd, shift);
    return;
  }
  if (!CONTAINER_BOXES.has(box.type)) {
    return;
  }
  for (const child of parser.parseBoxHeaders(box.dataStart, box.dataStart + box.dataSize)) {
    rewriteChunkOffsets(parser, data, child, shiftStart, shiftEnd, shift);
  }
}

function rewriteStco(
  data: Buffer,
  box: BoxHeader,
  shiftStart: number,
  shiftEnd: number,
  shift: number,
): void {
  const count = data.readUInt32BE(box.dataStart + 4);
  if (box.dataSize < 8 + count * 4) {
    throw new Error(`invalid stco box at ${box.start}`);
  }
  const entriesStart = box.dataStart + 8;
  for (let i = 0; i < count; i++) {
    const pos = entriesStart + i * 4;
    const offset = data.readUInt32BE(pos);
    if (offset < shiftStart || offset >= shiftEnd) {
      continue;
    }
    const shifted = offset + shift;
    if (shifted > 0xffffffff) {
      throw new Error("chunk offset exceeds 32-bit range, co64 required");
    }
    data.writeUInt32BE(shifted, pos);
  }
}

function rewriteCo64(
  data: Buffer,
  box: BoxHeader,
  shiftStart: number,
  shiftEnd: number,
  shift: number,
): void {
  const count = data.readUInt32BE(box.dataStart + 4);
  if (box.dataSize < 8 + count * 8) {
    throw new Error(`invalid co64 box at ${box.start}`);
  }
  const entriesStart = box.dataStart + 8;
  const start = BigInt(shiftStart);
  const end = BigInt(shiftEnd);
  const delta = BigInt(shift);
  for (let i = 0; i < count; i++) {
    const pos = entriesStart + i * 8;
    const offset = data.readBigUInt64BE(pos);
    if (offset < start || offset >= end) {
      continue;
    }
    data.writeBigUInt64BE(offset + delta, pos);
  }
}


faststart("./files/test5.mp4").then(async (data) => {
  console.log('?????', data.length);
  await fs.writeFile("./files/faststart5.mp4", data);
});
