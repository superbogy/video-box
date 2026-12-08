import { SizedReader } from "./node-parser";
import { WebParser, blobReader } from "./web-parser";
import { RandomWriter, faststart as faststartCore } from "./faststart";

/**
 * 浏览器端 faststart：把 moov 前置到 mdat 之前，结果按顺序写入 writer
 *
 * 解析使用 [WebParser](./web-parser.ts)，只依赖浏览器原生对象（Blob / File），
 * 不含任何 Node 内置模块，可直接打包到前端。
 *
 * @param reader 随机读取的数据源，需提供数据总长度 `size`
 * @param writer 顺序写入器，由调用方负责关闭
 * @throws 缺少 ftyp/moov/mdat、Box 结构异常或 stco 偏移超出 32 位范围
 * @example
 * 处理 `<input type="file">` 选中的文件：
 * ```ts
 * import { faststart } from "./web-faststart";
 * import { blobReader } from "./web-parser";
 *
 * const input = document.querySelector<HTMLInputElement>("input[type=file]")!;
 * const file = input.files![0];
 *
 * const chunks: BlobPart[] = [];
 * await faststart(blobReader(file), {
 *   async write(data) {
 *     chunks.push(data.slice());
 *   },
 * });
 * const out = new Blob(chunks);
 * ```
 * @example
 * 自定义 reader 与 writer：从远程地址按 Range 读取，结果分片上传：
 * ```ts
 * const head = await fetch(url, { method: "HEAD" });
 * const size = Number(head.headers.get("content-length"));
 *
 * await faststart(
 *   {
 *     size,
 *     async read(buffer, offset, length, position) {
 *       const res = await fetch(url, {
 *         headers: { Range: `bytes=${position}-${position + length - 1}` },
 *       });
 *       const chunk = new Uint8Array(await res.arrayBuffer());
 *       buffer.set(chunk, offset);
 *       return { bytesRead: chunk.length };
 *     },
 *     async close() {},
 *   },
 *   {
 *     async write(data) {
 *       await uploadPart(data); // 按顺序写出，例如分片上传
 *     },
 *   },
 * );
 * ```
 */
export const faststart = async (
  reader: SizedReader,
  writer: RandomWriter,
): Promise<void> => {
  await faststartCore(new WebParser(reader, reader.size), writer);
};

/**
 * 对 Blob / File 执行 faststart
 *
 * 输出按块收集为 Blob 分片，不会把整个文件拼成一个连续缓冲区。
 *
 * @param blob 输入数据，例如 `<input type="file">` 得到的 File
 * @returns faststart 布局的 Blob
 * @throws 缺少 ftyp/moov/mdat、Box 结构异常或 stco 偏移超出 32 位范围
 * @example
 * ```ts
 * import { faststartBlob } from "./web-faststart";
 *
 * const input = document.querySelector<HTMLInputElement>("input[type=file]")!;
 * const out = await faststartBlob(input.files![0]);
 *
 * // 下载处理后的文件
 * const url = URL.createObjectURL(out);
 * const a = document.createElement("a");
 * a.href = url;
 * a.download = "faststart.mp4";
 * a.click();
 * URL.revokeObjectURL(url);
 * ```
 */
export const faststartBlob = async (blob: Blob): Promise<Blob> => {
  const chunks: BlobPart[] = [];
  await faststart(blobReader(blob), {
    async write(data) {
      // slice() 返回基于 ArrayBuffer 的新数组，可直接作为 BlobPart
      chunks.push(data.slice());
    },
  });
  return new Blob(chunks);
};
