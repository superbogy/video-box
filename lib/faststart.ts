import { BoxHeader } from "./types";
import { CONTAINER_BOXES } from "./constants";
import { NodeParser } from "./node-parser";
import fs from "node:fs/promises";
import { openNodeParser } from "./node-reader";
import path from "node:path";

const MAX_MOOV_SIZE = 512 * 1024 * 1024;
/** 流式复制时的单次读写块大小 */
const COPY_CHUNK_SIZE = 4 * 1024 * 1024;

/**
 * 将 MP4/MOV 的 moov 前置到 mdat 之前（faststart），结果写入 output
 *
 * 只有 moov 会被读入内存（用于修正 stco/co64 偏移），其余数据按块流式复制，
 * 因此大文件也不会 OOM。已经是 faststart 布局时原样复制到 output。
 *
 * @param input 输入文件路径
 * @param output 输出文件路径，不能与 input 相同
 * @throws 缺少 ftyp/moov/mdat、Box 结构异常或 stco 偏移超出 32 位范围
 */
export const faststart = async (input: string, output: string): Promise<void> => {
  if (path.resolve(input) === path.resolve(output)) {
    throw new Error("input and output must be different files");
  }

  const parser = await openNodeParser(input);
  try {
    if (!(await parser.getFtyp())) {
      throw new Error("ftyp box not found");
    }

    const boxes = await parser.getBoxHeaders();
    const moovBox = boxes.find((box) => box.type === "moov");
    const mdatBox = boxes.find((box) => box.type === "mdat");
    if (!moovBox || !mdatBox) {
      throw new Error("not a supported MP4/MOV file: moov or mdat not found");
    }
    if (moovBox.size < 8 || moovBox.size > MAX_MOOV_SIZE) {
      throw new Error(`abnormal moov size: ${moovBox.size}`);
    }

    const src = await fs.open(input, "r");
    const dest = await fs.open(output, "w");
    try {
      // 已经是 faststart 布局（moov 在 mdat 之前），原样复制
      if (moovBox.start < mdatBox.start) {
        await copyRange(src, dest, 0, parser.fileSize);
        return;
      }

      const moovStart = moovBox.start;
      const moovEnd = moovStart + moovBox.size;

      // moov 前移后，[mdat.start, moov.start) 内的数据整体后移 moov.size 字节，
      // 该区间内的 chunk 偏移需要同步修正。
      const moov = await readRange(src, moovStart, moovBox.size);
      await rewriteChunkOffsets(
        parser,
        moov,
        moovStart,
        moovBox,
        mdatBox.start,
        moovStart,
        moovBox.size,
      );

      // 新布局：[0, mdat.start) + moov + [mdat.start, moov.start) + [moov.end, EOF)
      await copyRange(src, dest, 0, mdatBox.start);
      await dest.write(moov);
      await copyRange(src, dest, mdatBox.start, moovStart - mdatBox.start);
      await copyRange(src, dest, moovEnd, parser.fileSize - moovEnd);
    } finally {
      await src.close();
      await dest.close();
    }
  } finally {
    await parser.close();
  }
};

/** 读取 [position, position + length) 到内存 */
async function readRange(
  src: fs.FileHandle,
  position: number,
  length: number,
): Promise<Buffer> {
  const buf = Buffer.allocUnsafe(length);
  const { bytesRead } = await src.read(buf, 0, length, position);
  if (bytesRead !== length) {
    throw new Error(
      `读取失败：偏移 ${position} 处期望 ${length} 字节，实际 ${bytesRead} 字节`,
    );
  }
  return buf;
}

/** 按块把 [position, position + length) 从 src 复制到 dest 的当前写入位置 */
async function copyRange(
  src: fs.FileHandle,
  dest: fs.FileHandle,
  position: number,
  length: number,
): Promise<void> {
  if (length <= 0) {
    return;
  }
  const buf = Buffer.allocUnsafe(Math.min(COPY_CHUNK_SIZE, length));
  let pos = position;
  let remaining = length;
  while (remaining > 0) {
    const size = Math.min(buf.length, remaining);
    const { bytesRead } = await src.read(buf, 0, size, pos);
    if (bytesRead === 0) {
      throw new Error(`读取失败：偏移 ${pos} 处已到文件末尾`);
    }
    await dest.write(buf, 0, bytesRead);
    pos += bytesRead;
    remaining -= bytesRead;
  }
}

/** 递归重写 moov 内所有 stco/co64 中落在移位区间内的偏移 */
async function rewriteChunkOffsets(
  parser: NodeParser,
  moov: Buffer,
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
  moov: Buffer,
  base: number,
  box: BoxHeader,
  shiftStart: number,
  shiftEnd: number,
  shift: number,
): void {
  const count = moov.readUInt32BE(box.dataStart + 4 - base);
  if (box.dataSize < 8 + count * 4) {
    throw new Error(`invalid stco box at ${box.start}`);
  }
  const entriesStart = box.dataStart + 8 - base;
  for (let i = 0; i < count; i++) {
    const pos = entriesStart + i * 4;
    const offset = moov.readUInt32BE(pos);
    if (offset < shiftStart || offset >= shiftEnd) {
      continue;
    }
    const shifted = offset + shift;
    if (shifted > 0xffffffff) {
      throw new Error("chunk offset exceeds 32-bit range, co64 required");
    }
    moov.writeUInt32BE(shifted, pos);
  }
}

function rewriteCo64(
  moov: Buffer,
  base: number,
  box: BoxHeader,
  shiftStart: number,
  shiftEnd: number,
  shift: number,
): void {
  const count = moov.readUInt32BE(box.dataStart + 4 - base);
  if (box.dataSize < 8 + count * 8) {
    throw new Error(`invalid co64 box at ${box.start}`);
  }
  const entriesStart = box.dataStart + 8 - base;
  const start = BigInt(shiftStart);
  const end = BigInt(shiftEnd);
  const delta = BigInt(shift);
  for (let i = 0; i < count; i++) {
    const pos = entriesStart + i * 8;
    const offset = moov.readBigUInt64BE(pos);
    if (offset < start || offset >= end) {
      continue;
    }
    moov.writeBigUInt64BE(offset + delta, pos);
  }
}


faststart("./files/test5.mp4", "./files/faststart5.1.mp4").catch((err) => {
  console.error("faststart failed:", err);
});
