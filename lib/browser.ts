// Browser entry: pure TypeScript implementation, no Node.js built-ins.

import { boxesFromParser, coverFromParser, isFaststartFromParser, probeFromParser } from "./browser-probe";
import { VideoBoxError } from "./errors";
import { faststart as runFaststart } from "./faststart";
import { NodeParser } from "./node-parser";
import type { BoxTree, BrowserInput, CoverInfo, MediaInfo } from "./types";
import { WebParser } from "./web-parser";

const createParser = (input: BrowserInput): WebParser => {
  if (input instanceof Uint8Array) {
    return WebParser.fromBuffer(input);
  }
  if (input instanceof ArrayBuffer) {
    return WebParser.fromBuffer(input);
  }
  if (typeof Blob !== "undefined" && input instanceof Blob) {
    return WebParser.fromBlob(input);
  }
  throw new VideoBoxError(
    "INVALID_ARGUMENT",
    "input must be a Uint8Array, ArrayBuffer or Blob",
  );
};

const toError = (err: unknown): VideoBoxError => {
  if (err instanceof VideoBoxError) {
    return err;
  }
  const message = err instanceof Error ? err.message : String(err);
  return new VideoBoxError("PARSE_ERROR", message);
};

const withParser = async <T>(input: BrowserInput, fn: (parser: NodeParser) => Promise<T>): Promise<T> => {
  const parser = createParser(input);
  try {
    return await fn(parser);
  } catch (err) {
    throw toError(err);
  } finally {
    await parser.close();
  }
};

/**
 * Reads container metadata (faststart flag, streams, tags, sizes).
 *
 * @param input Uint8Array, ArrayBuffer or Blob (e.g. from a file input)
 * @returns Container metadata
 * @throws VideoBoxError when the input is invalid or unsupported
 */
export const probe = (input: BrowserInput): Promise<MediaInfo> =>
  withParser(input, (parser) => probeFromParser(parser));

/**
 * Returns the nested MP4/MOV box tree with offsets and sizes.
 *
 * @param input Uint8Array, ArrayBuffer or Blob
 * @returns Nested box tree keyed by box type; repeated types are arrays
 * @throws VideoBoxError when the input is invalid or malformed
 */
export const boxes = (input: BrowserInput): Promise<BoxTree> =>
  withParser(input, (parser) => boxesFromParser(parser));

/**
 * Checks whether a file has the faststart layout (moov before mdat).
 *
 * @param input Uint8Array, ArrayBuffer or Blob
 * @returns True when moov precedes mdat
 * @throws VideoBoxError when the input is invalid or unsupported
 */
export const isFaststart = (input: BrowserInput): Promise<boolean> =>
  withParser(input, (parser) => isFaststartFromParser(parser));

/**
 * Extracts the embedded cover image.
 *
 * @param input Uint8Array, ArrayBuffer or Blob
 * @returns Cover image, or null when the file has no embedded cover
 * @throws VideoBoxError when the input is invalid or unsupported
 */
export const cover = (input: BrowserInput): Promise<CoverInfo | null> =>
  withParser(input, (parser) => coverFromParser(parser));

const concatChunks = (chunks: Uint8Array[]): Uint8Array => {
  let total = 0;
  for (const chunk of chunks) {
    total += chunk.byteLength;
  }
  const output = new Uint8Array(total);
  let offset = 0;
  for (const chunk of chunks) {
    output.set(chunk, offset);
    offset += chunk.byteLength;
  }
  return output;
};

/**
 * Rewrites an MP4/MOV so that moov is placed before mdat.
 *
 * @param input Uint8Array, ArrayBuffer or Blob
 * @returns Rewritten data: a Blob for Blob input, otherwise a Uint8Array
 * @throws VideoBoxError when the input is invalid or unsupported
 */
export function faststart(input: Blob): Promise<Blob>;
export function faststart(input: Uint8Array | ArrayBuffer): Promise<Uint8Array>;
export function faststart(input: BrowserInput): Promise<Uint8Array | Blob>;
export async function faststart(input: BrowserInput): Promise<Uint8Array | Blob> {
  const inputIsBlob = typeof Blob !== "undefined" && input instanceof Blob;
  const parser = createParser(input);
  const chunks: Uint8Array[] = [];
  try {
    await runFaststart(parser, {
      async write(data) {
        chunks.push(data.slice());
      },
    });
  } catch (err) {
    throw toError(err);
  } finally {
    await parser.close();
  }
  if (inputIsBlob) {
    return new Blob(chunks as BlobPart[]);
  }
  return concatChunks(chunks);
}

export { VideoBoxError } from "./errors";
export type { VideoBoxErrorCode } from "./errors";
export type {
  AudioStreamInfo,
  BoxNode,
  BoxTree,
  BrowserInput,
  CoverInfo,
  MediaInfo,
  Rational,
  VideoStreamInfo,
} from "./types";
