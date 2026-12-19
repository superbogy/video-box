"use strict";

const assert = require("node:assert/strict");
const fs = require("node:fs");
const os = require("node:os");
const path = require("node:path");
const test = require("node:test");

const api = require("../../dist/index.js");
const { buildMp4, findBox, listTopLevelBoxes } = require("./fixtures.cjs");

const JPEG_COVER = Buffer.from([0xff, 0xd8, 0xff, 0xe0, 0x00, 0x10, 0x4a, 0x46, 0x49, 0x46, 0xff, 0xd9]);
const PNG_COVER = Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00]);

const makeTempDir = () => fs.mkdtempSync(path.join(os.tmpdir(), "videobox-test-"));

const expectedInfo = (buffer, overrides = {}) => ({
  container: "mp4",
  fileSize: buffer.length,
  durationMs: 4000,
  bitrate: Math.floor((buffer.length * 8 * 1000) / 4000),
  moovBeforeMdat: false,
  videoStreams: [
    {
      codec: "H.264",
      width: 640,
      height: 360,
      frameRate: { numerator: 30, denominator: 1 },
      bitrate: 0,
      durationMs: 4000,
    },
  ],
  audioStreams: [
    {
      codec: "AAC",
      sampleRate: 44100,
      channels: 2,
      bitrate: 0,
      durationMs: 4000,
    },
  ],
  tags: { title: "Test Video", encoder: "video-box-test" },
  ...overrides,
});

test("probe reads container metadata from Buffer, Uint8Array, ArrayBuffer, Blob and path", async () => {
  const buffer = buildMp4();
  const expected = expectedInfo(buffer);

  assert.deepStrictEqual(await api.probe(buffer), expected);
  assert.deepStrictEqual(await api.probe(new Uint8Array(buffer)), expected);
  assert.deepStrictEqual(await api.probe(buffer.buffer.slice(buffer.byteOffset, buffer.byteOffset + buffer.byteLength)), expected);
  assert.deepStrictEqual(await api.probe(new Blob([buffer])), expected);

  const dir = makeTempDir();
  try {
    const filePath = path.join(dir, "sample.mp4");
    fs.writeFileSync(filePath, buffer);
    assert.deepStrictEqual(await api.probe(filePath), expected);
  } finally {
    fs.rmSync(dir, { recursive: true, force: true });
  }
});

test.only("boxes returns a nested box tree with offsets and repeated boxes as arrays", async () => {
  const buffer = buildMp4({ faststart: true });
  // const bf = './files/test1.mp4'
  const tree = await api.boxes(buffer);
  console.log('tree', tree);

  assert.deepStrictEqual(tree.ftyp, {
    type: "ftyp",
    start: 0,
    dataStart: 8,
    size: 24,
    dataSize: 16,
    headerSize: 8,
  });
  assert.ok(Array.isArray(tree.moov.trak));
  assert.equal(tree.moov.trak.length, 2);
  assert.equal(tree.moov.mvhd.type, "mvhd");
  assert.equal(tree.moov.trak[0].tkhd.type, "tkhd");
  assert.equal(tree.moov.trak[0].mdia.minf.stbl.stsd.avc1.type, "avc1");
  assert.equal(tree.moov.udta.meta.ilst["\u00a9nam"].type, "\u00a9nam");

  const dir = makeTempDir();
  try {
    const filePath = path.join(dir, "boxes.mp4");
    fs.writeFileSync(filePath, buffer);
    assert.deepStrictEqual(await api.boxes(filePath), tree);
  } finally {
    fs.rmSync(dir, { recursive: true, force: true });
  }
});

test("probe detects faststart, MOV brand, and tolerates trailing junk", async () => {
  const faststart = buildMp4({ faststart: true });
  const faststartInfo = await api.probe(faststart);
  assert.equal(faststartInfo.moovBeforeMdat, true);
  assert.deepStrictEqual(faststartInfo, expectedInfo(faststart, { moovBeforeMdat: true }));
  assert.equal(await api.isFaststart(faststart), true);

  const normal = buildMp4();
  assert.equal(await api.isFaststart(normal), false);

  const mov = buildMp4({ brand: "qt  " });
  const movInfo = await api.probe(mov);
  assert.equal(movInfo.container, "mov");

  const trailing = buildMp4({ trailing: Buffer.from("modelANATN00buildVersion2.0.0.16") });
  assert.equal((await api.probe(trailing)).durationMs, 4000);
  assert.equal(await api.isFaststart(trailing), false);
});

test("probe supports custom stream metadata", async () => {
  const buffer = buildMp4({
    video: { format: "hvc1", width: 1920, height: 1080, frames: 60, delta: 3000, timescale: 90000 },
    audio: { format: "alac", channels: 1, sampleRate: 48000, timescale: 48000 },
    title: "Another Title",
    encoder: null,
    cover: PNG_COVER,
    coverType: 14,
  });
  const info = await api.probe(buffer);
  assert.equal(info.videoStreams[0].codec, "HEVC");
  assert.equal(info.videoStreams[0].width, 1920);
  assert.equal(info.videoStreams[0].height, 1080);
  assert.deepStrictEqual(info.videoStreams[0].frameRate, { numerator: 30, denominator: 1 });
  assert.equal(info.audioStreams[0].codec, "ALAC");
  assert.equal(info.audioStreams[0].sampleRate, 48000);
  assert.equal(info.audioStreams[0].channels, 1);
  assert.deepStrictEqual(info.tags, { title: "Another Title" });
});

test("cover returns embedded JPEG/PNG bytes and null when absent", async () => {
  const jpegBuffer = buildMp4({ cover: JPEG_COVER, coverType: 13 });
  const jpeg = await api.cover(jpegBuffer);
  assert.ok(jpeg);
  assert.equal(jpeg.mimeType, "image/jpeg");
  assert.equal(jpeg.width, 0);
  assert.equal(jpeg.height, 0);
  assert.deepStrictEqual(Buffer.from(jpeg.data), JPEG_COVER);

  const png = await api.cover(buildMp4({ cover: PNG_COVER, coverType: 14 }));
  assert.ok(png);
  assert.equal(png.mimeType, "image/png");
  assert.deepStrictEqual(Buffer.from(png.data), PNG_COVER);

  const unsupportedType = await api.cover(buildMp4({ cover: JPEG_COVER, coverType: 99 }));
  assert.equal(unsupportedType, null);

  const withoutCover = buildMp4({ title: "No Cover" });
  assert.equal(await api.cover(withoutCover), null);

  const dir = makeTempDir();
  try {
    const filePath = path.join(dir, "no-cover.mp4");
    fs.writeFileSync(filePath, withoutCover);
    assert.equal(await api.cover(filePath), null);
  } finally {
    fs.rmSync(dir, { recursive: true, force: true });
  }
});

test("faststart rewrites moov before mdat and fixes stco offsets", async () => {
  const source = buildMp4();
  assert.equal(await api.isFaststart(source), false);

  const output = await api.faststart(source);
  assert.equal(Buffer.isBuffer(output), true);
  assert.equal(await api.isFaststart(output), true);

  const types = listTopLevelBoxes(output).map((box) => box.type);
  assert.deepStrictEqual(types, ["ftyp", "moov", "mdat"]);

  const mdat = listTopLevelBoxes(output).find((box) => box.type === "mdat");
  const stco = findBox(output, "stco");
  assert.ok(mdat && stco);
  // stco payload: version/flags (4), entry_count (4), first chunk offset (4)
  const rewrittenOffset = output.readUInt32BE(stco.dataStart + 8);
  assert.equal(rewrittenOffset, mdat.dataStart);

  const info = await api.probe(output);
  assert.equal(info.fileSize, source.length);
  assert.equal(info.moovBeforeMdat, true);
  assert.equal(info.durationMs, 4000);
  assert.deepStrictEqual(info.videoStreams, expectedInfo(source).videoStreams);
  assert.deepStrictEqual(info.audioStreams, expectedInfo(source).audioStreams);
  assert.deepStrictEqual(info.tags, expectedInfo(source).tags);

  const alreadyFaststart = buildMp4({ faststart: true });
  const unchanged = await api.faststart(alreadyFaststart);
  assert.deepStrictEqual(unchanged, alreadyFaststart);
});

test("faststartFile converts files, respects overwrite and reports missing files", async () => {
  const dir = makeTempDir();
  try {
    const inputPath = path.join(dir, "input.mp4");
    const outputPath = path.join(dir, "output.mp4");
    const source = buildMp4();
    fs.writeFileSync(inputPath, source);

    await api.faststartFile(inputPath, outputPath);
    assert.equal(await api.isFaststart(outputPath), true);
    assert.deepStrictEqual(fs.readFileSync(outputPath), await api.faststart(source));

    await assert.rejects(
      () => api.faststartFile(inputPath, outputPath),
      (error) => {
        assert.ok(error instanceof api.VideoBoxError);
        assert.equal(error.code, "INVALID_ARGUMENT");
        return true;
      },
    );

    await api.faststartFile(inputPath, outputPath, { overwrite: true });
    assert.equal(await api.isFaststart(outputPath), true);

    await assert.rejects(
      () => api.faststartFile(path.join(dir, "missing.mp4"), path.join(dir, "out2.mp4")),
      (error) => {
        assert.ok(error instanceof api.VideoBoxError);
        assert.equal(error.code, "IO_ERROR");
        return true;
      },
    );
  } finally {
    fs.rmSync(dir, { recursive: true, force: true });
  }
});

test("errors use VideoBoxError with stable codes", async () => {
  await assert.rejects(
    () => api.probe(123),
    (error) => error instanceof api.VideoBoxError && error.code === "INVALID_ARGUMENT",
  );
  await assert.rejects(
    () => api.probe(""),
    (error) => error instanceof api.VideoBoxError && error.code === "INVALID_ARGUMENT",
  );
  await assert.rejects(
    () => api.probe(Buffer.alloc(32, 0x11)),
    (error) => error instanceof api.VideoBoxError && error.code === "PARSE_ERROR",
  );
  await assert.rejects(
    () => api.probe(buildMp4({ includeMoov: false })),
    (error) => error instanceof api.VideoBoxError && error.code === "UNSUPPORTED_FORMAT",
  );
  await assert.rejects(
    () => api.isFaststart(buildMp4({ includeMdat: false })),
    (error) => error instanceof api.VideoBoxError && error.code === "UNSUPPORTED_FORMAT",
  );
  await assert.rejects(
    () => api.faststart(buildMp4({ includeMdat: false })),
    (error) => error instanceof api.VideoBoxError && error.code === "UNSUPPORTED_FORMAT",
  );
  await assert.rejects(
    () => api.cover(buildMp4({ includeMoov: false })),
    (error) => error instanceof api.VideoBoxError && error.code === "UNSUPPORTED_FORMAT",
  );
  await assert.rejects(
    () => api.faststart("not binary"),
    (error) => error instanceof api.VideoBoxError && error.code === "INVALID_ARGUMENT",
  );
});
