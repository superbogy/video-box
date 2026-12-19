// Node.js entry: delegates to the N-API native addon built from the C++ core.

import { Buffer } from "node:buffer";

import { normalizeErrorCode, VideoBoxError } from "./errors";
import type {
  BoxTree,
  CoverInfo,
  DataInput,
  FaststartFileOptions,
  MediaInfo,
  NodeInput,
} from "./types";

interface NativeAddon {
  probe(input: string | Buffer): MediaInfo;
  boxes(input: string | Buffer): BoxTree;
  cover(input: string | Buffer): CoverInfo | null;
  isFaststart(input: string | Buffer): boolean;
  faststartBuffer(input: Buffer): Buffer;
  faststartFile(inputPath: string, outputPath: string, overwrite: boolean): void;
}

// Copied next to the compiled JS by the CMake build (dist/videobox.node).
// eslint-disable-next-line @typescript-eslint/no-var-requires
const native = require("./videobox.node") as NativeAddon;

const isBlob = (value: unknown): value is Blob =>
  typeof Blob !== "undefined" && value instanceof Blob;

const toBuffer = async (input: unknown): Promise<Buffer> => {
  if (input instanceof Uint8Array) {
    return Buffer.from(input.buffer, input.byteOffset, input.byteLength);
  }
  if (input instanceof ArrayBuffer) {
    return Buffer.from(input);
  }
  if (isBlob(input)) {
    return Buffer.from(await input.arrayBuffer());
  }
  throw new VideoBoxError(
    "INVALID_ARGUMENT",
    "input must be a file path, Uint8Array, ArrayBuffer or Blob",
  );
};

const toNativeInput = async (input: NodeInput): Promise<string | Buffer> => {
  if (typeof input === "string") {
    if (input.length === 0) {
      throw new VideoBoxError("INVALID_ARGUMENT", "input path must not be empty");
    }
    return input;
  }
  return toBuffer(input);
};

const invoke = <T>(fn: () => T): T => {
  try {
    return fn();
  } catch (error) {
    if (error instanceof VideoBoxError) {
      throw error;
    }
    const err = error as { code?: string; message?: string };
    throw new VideoBoxError(
      normalizeErrorCode(err?.code),
      err?.message ?? "native addon error",
    );
  }
};

/**
 * Reads container metadata (faststart flag, streams, tags, sizes).
 *
 * @param input File path, Uint8Array/Buffer, ArrayBuffer or Blob
 * @returns Container metadata
 * @throws VideoBoxError when the input is invalid or unsupported
 */
export async function probe(input: NodeInput): Promise<MediaInfo> {
  const target = await toNativeInput(input);
  return invoke(() => native.probe(target));
}

/**
 * Returns the nested MP4/MOV box tree with offsets and sizes.
 *
 * @param input File path, Uint8Array/Buffer, ArrayBuffer or Blob
 * @returns Nested box tree keyed by box type; repeated types are arrays
 * @throws VideoBoxError when the input is invalid or malformed
 */
export async function boxes(input: NodeInput): Promise<BoxTree> {
  const target = await toNativeInput(input);
  return invoke(() => native.boxes(target));
}

/**
 * Checks whether a file has the faststart layout (moov before mdat).
 *
 * @param input File path, Uint8Array/Buffer, ArrayBuffer or Blob
 * @returns True when moov precedes mdat
 * @throws VideoBoxError when the input is invalid or unsupported
 */
export async function isFaststart(input: NodeInput): Promise<boolean> {
  const target = await toNativeInput(input);
  return invoke(() => native.isFaststart(target));
}

/**
 * Extracts the embedded cover image.
 *
 * @param input File path, Uint8Array/Buffer, ArrayBuffer or Blob
 * @returns Cover image, or null when the file has no embedded cover
 * @throws VideoBoxError when the input is invalid or unsupported
 */
export async function cover(input: NodeInput): Promise<CoverInfo | null> {
  const target = await toNativeInput(input);
  return invoke(() => native.cover(target));
}

/**
 * Rewrites an MP4/MOV so that moov is placed before mdat.
 *
 * @param input Uint8Array/Buffer, ArrayBuffer or Blob
 * @returns Rewritten bytes as a Buffer
 * @throws VideoBoxError when the input is invalid or unsupported
 */
export async function faststart(input: DataInput): Promise<Buffer> {
  const buffer = await toBuffer(input);
  return invoke(() => native.faststartBuffer(buffer));
}

/**
 * Rewrites a file on disk so that moov is placed before mdat.
 *
 * @param inputPath  Source file path
 * @param outputPath Destination file path; must differ from inputPath
 * @param options    Conversion options
 * @returns Resolves when the output file has been written
 * @throws VideoBoxError when the input is invalid or unsupported
 */
export async function faststartFile(
  inputPath: string,
  outputPath: string,
  options: FaststartFileOptions = {},
): Promise<void> {
  if (typeof inputPath !== "string" || typeof outputPath !== "string") {
    throw new VideoBoxError("INVALID_ARGUMENT", "inputPath and outputPath must be strings");
  }
  invoke(() => native.faststartFile(inputPath, outputPath, Boolean(options.overwrite)));
}

export { VideoBoxError } from "./errors";
export type { VideoBoxErrorCode } from "./errors";
export type {
  AudioStreamInfo,
  BoxNode,
  BoxTree,
  CoverInfo,
  DataInput,
  FaststartFileOptions,
  MediaInfo,
  NodeInput,
  Rational,
  VideoStreamInfo,
} from "./types";
