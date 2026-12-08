import { BoxNode, Mp4Meta } from "./types";

import { CONTAINER_BOXES } from "./constants";
import { NodeParser } from "./node-parser";
import Stream from "node:stream";
import { openNodeParser } from "./node-reader";
import path from "path";

export const probe = (file: string | Stream.Readable) => {
  if (typeof file === "string") {
    return probeFile(file);
  }
};

export const buildBoxTree = async (
  parser: NodeParser,
  start: number,
  end: number,
): Promise<BoxNode[]> => {
  const headers = await parser.parseBoxHeaders(start, end);
  const nodes: BoxNode[] = [];
  for (const h of headers) {
    const node: BoxNode = { ...h };
    if (CONTAINER_BOXES.has(h.type)) {
      node.children = await buildBoxTree(parser, h.dataStart, h.dataStart + h.dataSize);
    }
    nodes.push(node);
  }
  return nodes;
};

export const probeFile = async (file: string) => {
  const start = Date.now();
  console.log('probeFile', start);
  const parser = await openNodeParser(file);
  const meta: Mp4Meta = {
    size: parser.fileSize,
    tracks: [],
  };
  const boxes = await parser.getBoxHeaders();
  // console.log("boxesss", boxes);
  const ftypBox = boxes.find((b) => b.type === "ftyp");
  if (ftypBox) {
    const brand = await parser.parseFtyp(ftypBox);
    console.log("brand", brand, ftypBox.dataStart);
    meta.brand = brand;
  }
  const moov = await parser.getMoov();
  // console.log("moov %j", moov);
  for (const trak of moov?.tracks || []) {
    const hdlr = trak.mdia?.hdlr;
    const mdhd = trak.mdia?.mdhd;
    const entry = trak.mdia?.minf?.stbl?.stsd?.[0];
    console.log(
      `轨道 ${JSON.stringify(trak.tkhd?.trackId)} [${hdlr?.handlerType}]`,
      entry?.format,
      mdhd?.language,
      entry?.width ? `${entry.width}x${entry.height}` : "",
    );
  }
  const mdats = await parser.getMdats();
  console.log("mdats", mdats);
  const videoCodec = await parser.getVideoCodec();
  console.log("videoCodec", videoCodec);
  await parser.close();
  const end = Date.now();
  console.log('probeFile', end, end - start);
};


const testFile = path.resolve("./files/test2.mp4");
console.log("testFile", testFile);


probeFile(testFile);