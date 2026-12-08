import fs from "node:fs/promises";

import { NodeParser } from "./node-parser";

/**
 * 打开本地 MP4/MOV 文件并创建解析器
 *
 * 单独放在 Node 专用模块里，避免 `node:fs/promises` 进入浏览器打包产物。
 *
 * @param file 文件路径
 * @returns NodeParser 实例，解析结束后调用 `close()`
 * @throws 文件不存在或无法打开
 * @example
 * ```ts
 * const parser = await openNodeParser("./video.mp4");
 * console.log(await parser.getVideoCodec());
 * await parser.close();
 * ```
 */
export const openNodeParser = async (file: string): Promise<NodeParser> => {
  const handle = await fs.open(file, "r");
  try {
    const stat = await handle.stat();
    return new NodeParser(handle, stat.size);
  } catch (err) {
    await handle.close();
    throw err;
  }
};
