import {
  BoxHeader,
  ElstEntry,
  HdlrInfo,
  MdhdInfo,
  StscEntry,
  StszInfo,
  SttsEntry,
  TrexInfo,
} from './types';

export function parseElst(view: DataView, box: BoxHeader): ElstEntry[] {
  const version = view.getUint8(box.dataStart);
  let p = box.dataStart + 4;
  const count = view.getUint32(p, false);
  p += 4;
  const entries: ElstEntry[] = [];
  for (let i = 0; i < count; i++) {
    let segmentDuration: number, mediaTime: number;
    if (version === 1) {
      segmentDuration = readUint64(view, p);
      p += 8;
      mediaTime = readUint64(view, p);
      p += 8;
    } else {
      segmentDuration = view.getUint32(p, false);
      p += 4;
      mediaTime = view.getInt32(p, false);
      p += 4;
    }
    const mediaRateInteger = view.getInt16(p, false);
    p += 2;
    const mediaRateFraction = view.getInt16(p, false);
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

export function parseMdhd(view: DataView, box: BoxHeader): MdhdInfo {
  const version = view.getUint8(box.dataStart);
  let p = box.dataStart + 4;
  let creationTime: number,
    modificationTime: number,
    timescale: number,
    duration: number;
  if (version === 1) {
    creationTime = readUint64(view, p);
    p += 8;
    modificationTime = readUint64(view, p);
    p += 8;
    timescale = view.getUint32(p, false);
    p += 4;
    duration = readUint64(view, p);
    p += 8;
  } else {
    creationTime = view.getUint32(p, false);
    p += 4;
    modificationTime = view.getUint32(p, false);
    p += 4;
    timescale = view.getUint32(p, false);
    p += 4;
    duration = view.getUint32(p, false);
    p += 4;
  }
  const lang = view.getUint16(p, false);
  return {
    version,
    creationTime,
    modificationTime,
    timescale,
    duration,
    durationSeconds: timescale ? duration / timescale : 0,
    language: decodeLanguage(lang),
  };
}

export function parseHdlr(view: DataView, box: BoxHeader): HdlrInfo {
  let p = box.dataStart + 4; // version+flags
  p += 4; // pre_defined
  const handlerType = readFourCC(view, p);
  p += 4;
  p += 12; // reserved[3]
  const name = readCString(view, p, box.dataStart + box.dataSize - p);
  return { handlerType, name };
}

export function parseStts(view: DataView, box: BoxHeader): SttsEntry[] {
  let p = box.dataStart + 4;
  const count = view.getUint32(p, false);
  p += 4;
  const entries: SttsEntry[] = [];
  for (let i = 0; i < count; i++) {
    entries.push({
      sampleCount: view.getUint32(p, false),
      sampleDelta: view.getUint32(p + 4, false),
    });
    p += 8;
  }
  return entries;
}

export function parseStsc(view: DataView, box: BoxHeader): StscEntry[] {
  let p = box.dataStart + 4;
  const count = view.getUint32(p, false);
  p += 4;
  const entries: StscEntry[] = [];
  for (let i = 0; i < count; i++) {
    entries.push({
      firstChunk: view.getUint32(p, false),
      samplesPerChunk: view.getUint32(p + 4, false),
      sampleDescriptionIndex: view.getUint32(p + 8, false),
    });
    p += 12;
  }
  return entries;
}

export function parseStsz(view: DataView, box: BoxHeader): StszInfo {
  let p = box.dataStart + 4;
  const sampleSize = view.getUint32(p, false);
  p += 4;
  const sampleCount = view.getUint32(p, false);
  p += 4;
  if (sampleSize !== 0) return { sampleSize, sampleCount };
  const entrySizes: number[] = [];
  for (let i = 0; i < sampleCount; i++) {
    entrySizes.push(view.getUint32(p, false));
    p += 4;
  }
  return { sampleSize, sampleCount, entrySizes };
}

export function parseStco(view: DataView, box: BoxHeader): number[] {
  let p = box.dataStart + 4;
  const count = view.getUint32(p, false);
  p += 4;
  const offsets: number[] = [];
  for (let i = 0; i < count; i++) {
    offsets.push(view.getUint32(p, false));
    p += 4;
  }
  return offsets;
}

export function parseCo64(view: DataView, box: BoxHeader): number[] {
  let p = box.dataStart + 4;
  const count = view.getUint32(p, false);
  p += 4;
  const offsets: number[] = [];
  for (let i = 0; i < count; i++) {
    offsets.push(readUint64(view, p));
    p += 8;
  }
  return offsets;
}

export function parseStss(view: DataView, box: BoxHeader): number[] {
  let p = box.dataStart + 4;
  const count = view.getUint32(p, false);
  p += 4;
  const samples: number[] = [];
  for (let i = 0; i < count; i++) {
    samples.push(view.getUint32(p, false));
    p += 4;
  }
  return samples;
}

export function parseTrex(view: DataView, box: BoxHeader): TrexInfo {
  const p = box.dataStart + 4;
  return {
    trackId: view.getUint32(p, false),
    defaultSampleDescriptionIndex: view.getUint32(p + 4, false),
    defaultSampleDuration: view.getUint32(p + 8, false),
    defaultSampleSize: view.getUint32(p + 12, false),
    defaultSampleFlags: view.getUint32(p + 16, false),
  };
}
function readUint64(view: DataView<ArrayBufferLike>, p: any): number {
  throw new Error('Function not implemented.');
}

function decodeLanguage(lang: number) {
  throw new Error('Function not implemented.');
}

function readFourCC(view: DataView<ArrayBufferLike>, p: any) {
  throw new Error('Function not implemented.');
}

function readCString(view: DataView<ArrayBufferLike>, p: any, arg2: number) {
  throw new Error('Function not implemented.');
}
