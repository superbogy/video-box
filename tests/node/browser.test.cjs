"use strict";

const assert = require("node:assert/strict");
const test = require("node:test");

const browserApi = require("../../dist/browser.js");
const nodeApi = require("../../dist/index.js");
const { buildMp4, findBox, listTopLevelBoxes } = require("./fixtures.cjs");

const JPEG_COVER = Buffer.from([0xff, 0xd8, 0xff, 0xe0, 0x00, 0x10, 0x4a, 0x46, 0x49, 0x46, 0xff, 0xd9]);
const PNG_COVER = Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00]);

test("browser probe matches the Node native result", async () => {
  const buffer = buildMp4();
  const expected = await nodeApi.probe(buffer);

  assert.deepStrictEqual(await browserApi.probe(buffer), expected);
  assert.deepStrictEqual(await browserApi.probe(new Uint8Array(buffer)), expected);
  const arrayBuffer = buffer.buffer.slice(buffer.byteOffset, buffer.byteOffset + buffer.byteLength);
  assert.deepStrictEqual(await browserApi.probe(arrayBuffer), expected);
  assert.deepStrictEqual(await browserApi.probe(new Blob([buffer])), expected);
});

test("browser boxes matches the Node native box tree", async () => {
  const buffer = buildMp4({ faststart: true });
  const expected = await nodeApi.boxes(buffer);

  assert.deepStrictEqual(await browserApi.boxes(buffer), expected);
  assert.deepStrictEqual(await browserApi.boxes(new Uint8Array(buffer)), expected);
  const arrayBuffer = buffer.buffer.slice(buffer.byteOffset, buffer.byteOffset + buffer.byteLength);
  assert.deepStrictEqual(await browserApi.boxes(arrayBuffer), expected);
  assert.deepStrictEqual(await browserApi.boxes(new Blob([buffer])), expected);
});

test("browser probe detects faststart, MOV brand, and trailing junk", async () => {
  const faststart = buildMp4({ faststart: true });
  const faststartInfo = await browserApi.probe(faststart);
  assert.equal(faststartInfo.moovBeforeMdat, true);
  assert.deepStrictEqual(faststartInfo, await nodeApi.probe(faststart));
  assert.equal(await browserApi.isFaststart(faststart), true);

  const normal = buildMp4();
  assert.equal(await browserApi.isFaststart(normal), false);

  const mov = buildMp4({ brand: "qt  " });
  assert.equal((await browserApi.probe(mov)).container, "mov");

  const trailing = buildMp4({ trailing: Buffer.from("modelANATN00buildVersion2.0.0.16") });
  assert.deepStrictEqual(await browserApi.probe(trailing), await nodeApi.probe(trailing));
  assert.equal(await browserApi.isFaststart(trailing), false);
});

test("browser probe supports custom stream metadata", async () => {
  const buffer = buildMp4({
    video: { format: "vp09", width: 1280, height: 720, frames: 60, delta: 3000, timescale: 90000 },
    audio: { format: "Opus", channels: 1, sampleRate: 48000, timescale: 48000 },
    title: "Another Title",
    encoder: null,
    cover: PNG_COVER,
    coverType: 14,
  });
  const info = await browserApi.probe(buffer);
  assert.deepStrictEqual(info, await nodeApi.probe(buffer));
  assert.equal(info.videoStreams[0].codec, "VP9");
  assert.equal(info.videoStreams[0].width, 1280);
  assert.equal(info.videoStreams[0].height, 720);
  assert.equal(info.audioStreams[0].codec, "Opus");
  assert.equal(info.audioStreams[0].sampleRate, 48000);
  assert.equal(info.audioStreams[0].channels, 1);
  assert.deepStrictEqual(info.tags, { title: "Another Title" });
});

test("browser cover returns embedded bytes, null when absent, and supports Blob", async () => {
  const jpegBuffer = buildMp4({ cover: JPEG_COVER, coverType: 13 });
  const jpeg = await browserApi.cover(jpegBuffer);
  assert.ok(jpeg);
  assert.equal(jpeg.mimeType, "image/jpeg");
  assert.deepStrictEqual(Buffer.from(jpeg.data), JPEG_COVER);
  assert.deepStrictEqual(jpeg, {
    ...(await nodeApi.cover(jpegBuffer)),
    data: jpeg.data,
  });

  const png = await browserApi.cover(new Blob([buildMp4({ cover: PNG_COVER, coverType: 14 })]));
  assert.ok(png);
  assert.equal(png.mimeType, "image/png");
  assert.deepStrictEqual(Buffer.from(png.data), PNG_COVER);

  assert.equal(
    await browserApi.cover(buildMp4({ cover: JPEG_COVER, coverType: 99 })),
    null,
  );
  assert.equal(await browserApi.cover(buildMp4({ title: "No Cover" })), null);
});

test("browser faststart matches Node native output for bytes and Blob", async () => {
  const source = buildMp4();
  const expected = await nodeApi.faststart(source);

  const output = await browserApi.faststart(source);
  assert.deepStrictEqual(Buffer.from(output), expected);
  assert.equal(await browserApi.isFaststart(output), true);

  const arrayBuffer = source.buffer.slice(source.byteOffset, source.byteOffset + source.byteLength);
  assert.deepStrictEqual(Buffer.from(await browserApi.faststart(arrayBuffer)), expected);

  const blobOutput = await browserApi.faststart(new Blob([source]));
  assert.ok(blobOutput instanceof Blob);
  assert.deepStrictEqual(Buffer.from(await blobOutput.arrayBuffer()), expected);

  const mdats = listTopLevelBoxes(Buffer.from(output));
  assert.deepStrictEqual(mdats.map((box) => box.type), ["ftyp", "moov", "mdat"]);
  const mdat = mdats.find((box) => box.type === "mdat");
  const stco = findBox(Buffer.from(output), "stco");
  assert.ok(mdat && stco);
  assert.equal(Buffer.from(output).readUInt32BE(stco.dataStart + 8), mdat.dataStart);

  const alreadyFaststart = buildMp4({ faststart: true });
  const unchanged = await browserApi.faststart(new Blob([alreadyFaststart]));
  assert.deepStrictEqual(Buffer.from(await unchanged.arrayBuffer()), alreadyFaststart);
});

test("browser errors use VideoBoxError with stable codes", async () => {
  await assert.rejects(
    () => browserApi.probe("file.mp4"),
    (error) => error instanceof browserApi.VideoBoxError && error.code === "INVALID_ARGUMENT",
  );
  await assert.rejects(
    () => browserApi.probe(new Uint8Array(32).fill(0x11)),
    (error) => error instanceof browserApi.VideoBoxError && error.code === "PARSE_ERROR",
  );
  await assert.rejects(
    () => browserApi.probe(buildMp4({ includeMoov: false })),
    (error) => error instanceof browserApi.VideoBoxError && error.code === "UNSUPPORTED_FORMAT",
  );
  await assert.rejects(
    () => browserApi.isFaststart(buildMp4({ includeMdat: false })),
    (error) => error instanceof browserApi.VideoBoxError && error.code === "UNSUPPORTED_FORMAT",
  );
  await assert.rejects(
    () => browserApi.faststart(buildMp4({ includeMdat: false })),
    (error) => error instanceof browserApi.VideoBoxError && error.code === "UNSUPPORTED_FORMAT",
  );
  await assert.rejects(
    () => browserApi.cover(buildMp4({ includeMoov: false })),
    (error) => error instanceof browserApi.VideoBoxError && error.code === "UNSUPPORTED_FORMAT",
  );
});
