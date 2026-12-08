import { NodeParser, RandomReader, SizedReader } from "./node-parser";

/**
 * 基于 Blob / File 的随机读取数据源
 *
 * `blob.slice()` 是惰性的，只有真正读取的区间才会载入内存，
 * 因此大文件同样不会整体读入。
 */
export const blobReader = (blob: Blob): SizedReader => ({
  size: blob.size,
  async read(buffer, offset, length, position) {
    const chunk = new Uint8Array(
      await blob.slice(position, position + length).arrayBuffer(),
    );
    buffer.set(chunk, offset);
    return { bytesRead: chunk.length };
  },
  async close() {
    // Blob 由浏览器管理，无需释放
  },
});

/** 基于内存数据的随机读取数据源，不做任何拷贝 */
const memoryReader = (data: Uint8Array): RandomReader => ({
  async read(buffer, offset, length, position) {
    const chunk = data.subarray(position, position + length);
    buffer.set(chunk, offset);
    return { bytesRead: chunk.length };
  },
  async close() {
    // 内存数据无需释放
  },
});

/**
 * 浏览器端 MP4/MOV 解析器
 *
 * 复用 [NodeParser](./node-parser.ts) 的全部解析逻辑，只是把数据源换成
 * 浏览器原生对象，因此不依赖任何 Node 内置模块，可直接打包到前端。
 */
export class WebParser extends NodeParser {
  /**
   * 从 File / Blob 解析
   * @param blob 文件选择框得到的 File，或任意 Blob
   * @returns WebParser 实例
   */
  static fromBlob(blob: Blob): WebParser {
    return new WebParser(blobReader(blob), blob.size);
  }

  /**
   * 从内存数据解析
   * @param data ArrayBuffer 或任意 TypedArray
   * @returns WebParser 实例
   */
  static fromBuffer(data: ArrayBuffer | ArrayBufferView): WebParser {
    const bytes =
      data instanceof ArrayBuffer
        ? new Uint8Array(data)
        : new Uint8Array(data.buffer, data.byteOffset, data.byteLength);
    return new WebParser(memoryReader(bytes), bytes.byteLength);
  }
}
