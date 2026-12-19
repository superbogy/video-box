import { CONTAINER_BOXES } from "./constants";
import { VideoBoxError } from "./errors";
import { NodeParser } from "./node-parser";
import {
  AudioStreamInfo,
  BoxHeader,
  BoxNode,
  BoxTree,
  CoverInfo,
  IlstItemInfo,
  MediaInfo,
  MetaInfo,
  Rational,
  SampleEntryInfo,
  TrakInfo,
  VideoStreamInfo,
} from "./types";

const MAX_MOOV_SIZE = 512 * 1024 * 1024;

const VIDEO_CODEC_NAMES: Record<string, string> = {
  avc1: "H.264",
  avc3: "H.264",
  hvc1: "HEVC",
  hev1: "HEVC",
  mp4v: "MPEG-4 Visual",
  vp09: "VP9",
  av01: "AV1",
};

const AUDIO_CODEC_NAMES: Record<string, string> = {
  mp4a: "AAC",
  alac: "ALAC",
  Opus: "Opus",
  "ac-3": "AC-3",
  "ec-3": "E-AC-3",
  ".mp3": "MP3",
  "mp3 ": "MP3",
  twos: "PCM (big-endian)",
  sowt: "PCM (little-endian)",
};

const TAG_KEYS: Record<string, string> = {
  "\u00a9nam": "title",
  "\u00a9ART": "artist",
  aART: "album_artist",
  "\u00a9alb": "album",
  "\u00a9day": "creation_time",
  "\u00a9cmt": "comment",
  "\u00a9gen": "genre",
  "\u00a9too": "encoder",
  "\u00a9wrt": "composer",
};

const COVER_MIME_TYPES: Record<number, string> = {
  13: "image/jpeg",
  14: "image/png",
  27: "image/bmp",
  12: "image/gif",
  0: "",
};

const toMilliseconds = (value: number, timescale: number): number => {
  if (!timescale) {
    return 0;
  }
  // Integer math matches the C++ core (truncating division).
  const whole = Math.floor(value / timescale);
  const remainder = value - whole * timescale;
  return whole * 1000 + Math.floor((remainder * 1000) / timescale);
};

const greatestCommonDivisor = (a: number, b: number): number => {
  let x = a;
  let y = b;
  while (y !== 0) {
    const next = x % y;
    x = y;
    y = next;
  }
  return x;
};

const computeFrameRate = (
  frames: number,
  ticks: number,
  timescale: number,
): Rational => {
  if (!frames || !ticks || !timescale) {
    return { numerator: 0, denominator: 0 };
  }
  let numerator = frames * timescale;
  let denominator = ticks;
  const divisor = greatestCommonDivisor(numerator, denominator);
  numerator = Math.floor(numerator / divisor);
  denominator = Math.floor(denominator / divisor);
  // Match the C++ core: out-of-range rationals are reported as unknown (0/0).
  if (numerator > 0xffffffff || denominator > 0xffffffff) {
    return { numerator: 0, denominator: 0 };
  }
  return { numerator, denominator };
};

const codecName = (format: string): string =>
  VIDEO_CODEC_NAMES[format] ?? AUDIO_CODEC_NAMES[format] ?? format;

const addTags = (ilst: IlstItemInfo[] | undefined, tags: Record<string, string>): void => {
  if (!ilst) {
    return;
  }
  for (const item of ilst) {
    const key = TAG_KEYS[item.key];
    if (!key) {
      continue;
    }
    const data = item.data[0];
    if (!data || data.value.length === 0) {
      continue;
    }
    let text: string | undefined;
    if (data.type === 1) {
      text = new TextDecoder().decode(data.value);
    } else if (data.type === 2) {
      text = new TextDecoder("utf-16be").decode(data.value);
    }
    if (text) {
      tags[key] = text;
    }
  }
};

const metaTags = async (
  parser: NodeParser,
  box: BoxHeader,
): Promise<Record<string, string>> => {
  const tags: Record<string, string> = {};
  const meta = await parser.parseMeta(box);
  addTags(meta.ilst, tags);
  return tags;
};

const selectTopLevel = async (parser: NodeParser) => {
  const boxes = await parser.getBoxHeaders();
  const moov = boxes.find((box) => box.type === "moov");
  const mdat = boxes.find((box) => box.type === "mdat");
  const ftyp = boxes.find((box) => box.type === "ftyp");
  return { moov, mdat, ftyp };
};

const validateMoovSize = (moov: BoxHeader): void => {
  if (moov.size < 8 || moov.size > MAX_MOOV_SIZE) {
    throw new VideoBoxError("PARSE_ERROR", "invalid moov box size");
  }
};

const videoStreamFromTrack = (track: TrakInfo): VideoStreamInfo => {
  const entry: SampleEntryInfo | undefined = track.mdia?.minf?.stbl?.stsd?.[0];
  const stts = track.mdia?.minf?.stbl?.stts ?? [];
  let frames = 0;
  let ticks = 0;
  for (const sample of stts) {
    frames += sample.sampleCount;
    ticks += sample.sampleCount * sample.sampleDelta;
  }
  const mdhd = track.mdia?.mdhd;
  const timescale = mdhd?.timescale ?? 0;
  return {
    codec: codecName(entry?.format ?? ""),
    width: entry?.width ?? Math.floor(track.tkhd?.width ?? 0),
    height: entry?.height ?? Math.floor(track.tkhd?.height ?? 0),
    frameRate: computeFrameRate(frames, ticks, timescale),
    bitrate: 0,
    durationMs: toMilliseconds(mdhd?.duration ?? 0, timescale),
  };
};

const audioStreamFromTrack = (track: TrakInfo): AudioStreamInfo => {
  const entry: SampleEntryInfo | undefined = track.mdia?.minf?.stbl?.stsd?.[0];
  const mdhd = track.mdia?.mdhd;
  return {
    codec: codecName(entry?.format ?? ""),
    sampleRate: entry?.sampleRate ? Math.floor(entry.sampleRate) : 0,
    channels: entry?.channelCount ?? 0,
    bitrate: 0,
    durationMs: toMilliseconds(mdhd?.duration ?? 0, mdhd?.timescale ?? 0),
  };
};

/**
 * Builds container metadata from a browser/TS parser instance.
 * Mirrors `videobox::ProbeMedia` from the C++ core.
 */
export const probeFromParser = async (parser: NodeParser): Promise<MediaInfo> => {
  const { moov, mdat, ftyp } = await selectTopLevel(parser);
  if (!moov || !mdat) {
    throw new VideoBoxError(
      "UNSUPPORTED_FORMAT",
      "unsupported MP4/MOV file (missing moov or mdat)",
    );
  }
  validateMoovSize(moov);

  let brand: string | undefined;
  if (ftyp && ftyp.size >= 12 && ftyp.size <= 1024 * 1024) {
    try {
      brand = await parser.parseFtyp(ftyp);
    } catch {
      brand = undefined;
    }
  }

  const moovInfo = await parser.parseMoov(moov);
  const tags: Record<string, string> = {};
  addTags(moovInfo.udta?.meta?.ilst, tags);
  const metaBox = await parser.findChild(moov, "meta");
  if (metaBox) {
    const meta: MetaInfo = await parser.parseMeta(metaBox);
    addTags(meta.ilst, tags);
  }

  const durationMs = toMilliseconds(
    moovInfo.mvhd?.duration ?? 0,
    moovInfo.mvhd?.timescale ?? 0,
  );
  const fileSize = parser.fileSize;
  const bitrate = durationMs === 0 ? 0 : Math.floor((fileSize * 8 * 1000) / durationMs);

  const videoStreams: VideoStreamInfo[] = [];
  const audioStreams: AudioStreamInfo[] = [];
  for (const track of moovInfo.tracks) {
    const handler = track.mdia?.hdlr?.handlerType;
    if (handler === "vide") {
      videoStreams.push(videoStreamFromTrack(track));
    } else if (handler === "soun") {
      audioStreams.push(audioStreamFromTrack(track));
    }
  }

  return {
    container: brand === "qt  " ? "mov" : "mp4",
    fileSize,
    durationMs,
    bitrate,
    moovBeforeMdat: moov.start < mdat.start,
    videoStreams,
    audioStreams,
    tags,
  };
};

const parseBoxChildren = async (
  parser: NodeParser,
  box: BoxHeader,
): Promise<BoxHeader[]> => {
  const end = box.dataStart + box.dataSize;
  if (box.type === "meta") {
    if (box.dataSize >= 8) {
      try {
        const children = await parser.parseBoxHeaders(box.dataStart + 4, end);
        if (children.length > 0) {
          return children;
        }
      } catch {
        // Fall through to QuickTime-style meta without version/flags.
      }
      try {
        return await parser.parseBoxHeaders(box.dataStart, end);
      } catch {
        return [];
      }
    }
    return [];
  }
  if (box.type === "stsd") {
    if (box.dataSize < 8) {
      return [];
    }
    try {
      return await parser.parseBoxHeaders(box.dataStart + 8, end);
    } catch {
      return [];
    }
  }
  if (!CONTAINER_BOXES.has(box.type) || box.dataSize < 8) {
    return [];
  }
  try {
    return await parser.parseBoxHeaders(box.dataStart, end);
  } catch {
    return [];
  }
};

const addBoxNode = (target: Record<string, unknown>, type: string, node: BoxNode): void => {
  const existing = target[type];
  if (existing === undefined) {
    target[type] = node;
  } else if (Array.isArray(existing)) {
    existing.push(node);
  } else {
    target[type] = [existing, node];
  }
};

const buildBoxNode = async (
  parser: NodeParser,
  header: BoxHeader,
): Promise<BoxNode> => {
  const node: BoxNode = {
    type: header.type,
    start: header.start,
    dataStart: header.dataStart,
    size: header.headerSize + header.dataSize,
    dataSize: header.dataSize,
    headerSize: header.headerSize,
  };
  const children = await parseBoxChildren(parser, header);
  for (const child of children) {
    addBoxNode(
      node as unknown as Record<string, unknown>,
      child.type,
      await buildBoxNode(parser, child),
    );
  }
  return node;
};

/**
 * Builds the nested MP4/MOV box tree from a parser instance.
 * Mirrors the native `boxes` implementation in the C++ addon.
 */
export const boxesFromParser = async (parser: NodeParser): Promise<BoxTree> => {
  const topLevel = await parser.getBoxHeaders();
  const tree: BoxTree = {};
  for (const header of topLevel) {
    addBoxNode(
      tree as Record<string, unknown>,
      header.type,
      await buildBoxNode(parser, header),
    );
  }
  return tree;
};

/** Reads only the top-level box order to answer the faststart check. */
export const isFaststartFromParser = async (parser: NodeParser): Promise<boolean> => {
  const { moov, mdat } = await selectTopLevel(parser);
  if (!moov || !mdat) {
    throw new VideoBoxError(
      "UNSUPPORTED_FORMAT",
      "unsupported MP4/MOV file (missing moov or mdat)",
    );
  }
  return moov.start < mdat.start;
};

const coverFromMeta = async (
  parser: NodeParser,
  meta: BoxHeader,
): Promise<CoverInfo | null> => {
  if (meta.dataSize < 8) {
    return null;
  }
  const end = meta.dataStart + meta.dataSize;
  let ilstBox: BoxHeader | undefined;
  try {
    const children = await parser.parseBoxHeaders(meta.dataStart + 4, end);
    ilstBox = children.find((child) => child.type === "ilst");
  } catch {
    ilstBox = undefined;
  }
  if (!ilstBox) {
    try {
      const children = await parser.parseBoxHeaders(meta.dataStart, end);
      ilstBox = children.find((child) => child.type === "ilst");
    } catch {
      ilstBox = undefined;
    }
  }
  if (!ilstBox) {
    return null;
  }
  const items = await parser.parseIlst(ilstBox);
  const covr = items.find((item) => item.key === "covr");
  if (!covr) {
    return null;
  }
  for (const data of covr.data) {
    const mimeType = COVER_MIME_TYPES[data.type];
    if (mimeType && data.value.length > 0) {
      return { mimeType, width: 0, height: 0, data: data.value };
    }
  }
  return null;
};

const findCover = async (
  parser: NodeParser,
  moov: BoxHeader,
): Promise<CoverInfo | null> => {
  let children: BoxHeader[] = [];
  try {
    children = await parser.parseBoxHeaders(
      moov.dataStart,
      moov.dataStart + moov.dataSize,
    );
  } catch {
    return null;
  }
  for (const child of children) {
    if (child.type === "meta") {
      const cover = await coverFromMeta(parser, child);
      if (cover) {
        return cover;
      }
    } else if (child.type === "udta") {
      let udtaChildren: BoxHeader[] = [];
      try {
        udtaChildren = await parser.parseBoxHeaders(
          child.dataStart,
          child.dataStart + child.dataSize,
        );
      } catch {
        continue;
      }
      for (const metaBox of udtaChildren) {
        if (metaBox.type !== "meta") {
          continue;
        }
        const cover = await coverFromMeta(parser, metaBox);
        if (cover) {
          return cover;
        }
      }
    }
  }
  return null;
};

/**
 * Extracts the embedded cover from `udta/meta/ilst/covr` (or moov-level meta).
 * Returns null when the file has no embedded cover.
 */
export const coverFromParser = async (parser: NodeParser): Promise<CoverInfo | null> => {
  const boxes = await parser.getBoxHeaders();
  const moov = boxes.find((box) => box.type === "moov");
  if (!moov) {
    throw new VideoBoxError("UNSUPPORTED_FORMAT", "unsupported MP4/MOV file (missing moov)");
  }
  validateMoovSize(moov);
  return findCover(parser, moov);
};
