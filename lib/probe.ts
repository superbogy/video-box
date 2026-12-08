import { BoxNode, Mp4Meta } from "./types";

import { CONTAINER_BOXES } from "./constants";
import { Parser } from "./parser";
import Stream from "node:stream";
import fs from "node:fs/promises";
import path from "path";

export const probe = (file: string | Stream.Readable) => {
  if (typeof file === "string") {
    return probeFile(file);
  }
};

export function buildBoxTree(
  view: DataView,
  start: number,
  end: number,
): BoxNode[] {
  return new Parser(view).getBoxHeaders().map((h) => {
    const node: BoxNode = { ...h };
    if (CONTAINER_BOXES.has(h.type)) {
      node.children = buildBoxTree(view, h.dataStart, h.dataStart + h.dataSize);
    }
    return node;
  });
}

export const probeFile = async (file: string) => {
  const buff = await fs.readFile(file);
  const dataView = new DataView(buff.buffer, buff.byteOffset, buff.byteLength);
  const meta: Mp4Meta = {
    size: buff.byteLength,
    tracks: [],
  };
  const parser = new Parser(dataView);
  const boxes = parser.getBoxHeaders();
  // console.log("boxesss", boxes);
  const ftypBox = boxes.find((b) => b.type === "ftyp");
  if (ftypBox) {
    const brand = parser.parseFtyp(ftypBox);
    console.log("brand", brand, ftypBox.dataStart);
    meta.brand = brand;
  }
  const moov = parser.getMoov();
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
  const mdats = parser.getMdats();
  console.log("mdats", mdats);
  const videoCodec = parser.getVideoCodec();
  console.log("videoCodec", videoCodec);

};
const testFile = path.resolve("./files/test2.mp4");
console.log("testFile", testFile);


probeFile(testFile);
