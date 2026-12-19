"use strict";

// Minimal synthetic MP4 fixtures used by Node/browser tests.
// The files are intentionally small but contain real ISO BMFF boxes:
// ftyp, mdat, moov(mvhd, trak(tkhd, mdia(...)), trak(audio), udta/meta/ilst).

const u16 = (value) => {
  const buffer = Buffer.alloc(2);
  buffer.writeUInt16BE(value & 0xffff);
  return buffer;
};

const u32 = (value) => {
  const buffer = Buffer.alloc(4);
  buffer.writeUInt32BE(value >>> 0);
  return buffer;
};

const ascii = (text) => Buffer.from(text, "latin1");

const box = (type, ...parts) => {
  const typeBuffer = ascii(type);
  if (typeBuffer.length !== 4) {
    throw new Error(`Invalid box type: ${type}`);
  }
  const body = Buffer.concat(parts);
  const header = Buffer.alloc(8);
  header.writeUInt32BE(8 + body.length, 0);
  typeBuffer.copy(header, 4);
  return Buffer.concat([header, body]);
};

const entryBox = (format, body) => {
  const header = Buffer.alloc(8);
  header.writeUInt32BE(8 + body.length, 0);
  ascii(format).copy(header, 4);
  return Buffer.concat([header, body]);
};

const visualSampleEntry = (format, width, height) => {
  const body = Buffer.alloc(78);
  body.writeUInt16BE(1, 6); // data_reference_index
  body.writeUInt16BE(width, 24); // entry offset 32
  body.writeUInt16BE(height, 26); // entry offset 34
  return entryBox(format, body);
};

const audioSampleEntry = (format, channels, sampleRate) => {
  const body = Buffer.alloc(28);
  body.writeUInt16BE(1, 6); // data_reference_index
  body.writeUInt16BE(channels, 16); // entry offset 24
  body.writeUInt16BE(16, 18); // sample_size
  body.writeUInt32BE(sampleRate * 65536, 24); // entry offset 32 (16.16)
  return entryBox(format, body);
};

const tkhd = (trackId, duration, width, height) => {
  const body = Buffer.alloc(84);
  body.writeUInt32BE(trackId, 12);
  body.writeUInt32BE(duration, 20);
  body.writeUInt32BE(width * 65536, 76);
  body.writeUInt32BE(height * 65536, 80);
  return box("tkhd", body);
};

const mdhd = (timescale, duration) => {
  const body = Buffer.alloc(24);
  body.writeUInt32BE(timescale, 12);
  body.writeUInt32BE(duration, 16);
  body.writeUInt16BE(0x55c4, 20); // language "und"
  return box("mdhd", body);
};

const hdlr = (handler, name) =>
  box("hdlr", u32(0), u32(0), ascii(handler), Buffer.alloc(12), ascii(`${name}\0`));

const mvhd = (timescale, duration, nextTrackId = 3) => {
  const body = Buffer.alloc(100);
  body.writeUInt32BE(timescale, 12);
  body.writeUInt32BE(duration, 16);
  body.writeUInt32BE(0x00010000, 20); // rate 1.0
  body.writeUInt16BE(0x0100, 24); // volume 1.0
  body.writeUInt32BE(nextTrackId, 96);
  return box("mvhd", body);
};

const dataBox = (type, value) => box("data", u32(type), u32(0), value);

const DEFAULT_VIDEO = {
  format: "avc1",
  width: 640,
  height: 360,
  timescale: 90000,
  frames: 120,
  delta: 3000,
  codec: "H.264",
};

const DEFAULT_AUDIO = {
  format: "mp4a",
  channels: 2,
  sampleRate: 44100,
  timescale: 44100,
  codec: "AAC",
};

/**
 * Builds a synthetic MP4 buffer.
 */
function buildMp4(options = {}) {
  const {
    faststart = false,
    brand = "isom",
    cover = null,
    coverType = 13,
    title = "Test Video",
    encoder = "video-box-test",
    trailing = Buffer.alloc(0),
    includeVideo = true,
    includeAudio = true,
    includeMdat = true,
    includeMoov = true,
    video = {},
    audio = {},
  } = options;
  const videoOptions = { ...DEFAULT_VIDEO, ...video };
  const audioOptions = { ...DEFAULT_AUDIO, ...audio };
  const movieTimescale = 1000;
  const movieDuration = 4000;

  const buildMoov = (stcoOffset) => {
    const parts = [mvhd(movieTimescale, movieDuration)];

    if (includeVideo) {
      const stbl = box(
        "stbl",
        box("stsd", u32(0), u32(1), visualSampleEntry(videoOptions.format, videoOptions.width, videoOptions.height)),
        box("stts", u32(0), u32(1), u32(videoOptions.frames), u32(videoOptions.delta)),
        box("stco", u32(0), u32(1), u32(stcoOffset)),
      );
      parts.push(
        box(
          "trak",
          tkhd(1, movieDuration, videoOptions.width, videoOptions.height),
          box(
            "mdia",
            mdhd(videoOptions.timescale, Math.round((videoOptions.timescale * movieDuration) / movieTimescale)),
            hdlr("vide", "VideoHandler"),
            box("minf", stbl),
          ),
        ),
      );
    }

    if (includeAudio) {
      const stbl = box(
        "stbl",
        box("stsd", u32(0), u32(1), audioSampleEntry(audioOptions.format, audioOptions.channels, audioOptions.sampleRate)),
        box("stts", u32(0), u32(1), u32(1), u32(1024)),
      );
      parts.push(
        box(
          "trak",
          tkhd(2, movieDuration, 0, 0),
          box(
            "mdia",
            mdhd(audioOptions.timescale, Math.round((audioOptions.timescale * movieDuration) / movieTimescale)),
            hdlr("soun", "SoundHandler"),
            box("minf", stbl),
          ),
        ),
      );
    }

    if (title || encoder || cover) {
      const items = [];
      if (title) {
        items.push(box("\u00a9nam", dataBox(1, Buffer.from(title, "utf8"))));
      }
      if (encoder) {
        items.push(box("\u00a9too", dataBox(1, Buffer.from(encoder, "utf8"))));
      }
      if (cover) {
        items.push(box("covr", dataBox(coverType, Buffer.from(cover))));
      }
      parts.push(box("udta", box("meta", u32(0), box("ilst", ...items))));
    }

    return box("moov", ...parts);
  };

  const ftyp = box("ftyp", ascii(brand), u32(512), ascii("isom"), ascii("mp42"));
  const mdatData = Buffer.from(Array.from({ length: 64 }, (_, index) => (index * 7) & 0xff));

  if (faststart) {
    const probeMoov = buildMoov(0);
    const mdatDataStart = ftyp.length + probeMoov.length + 8;
    const moov = buildMoov(mdatDataStart);
    const parts = [ftyp];
    if (includeMoov) {
      parts.push(moov);
    }
    if (includeMdat) {
      parts.push(box("mdat", mdatData));
    }
    parts.push(trailing);
    return Buffer.concat(parts);
  }

  const parts = [ftyp];
  if (includeMdat) {
    parts.push(box("mdat", mdatData));
  }
  if (includeMoov) {
    const mdatDataStart = ftyp.length + 8;
    parts.push(buildMoov(mdatDataStart));
  }
  parts.push(trailing);
  return Buffer.concat(parts);
}

/**
 * Walks top-level boxes and returns their headers.
 */
function listTopLevelBoxes(buffer) {
  const boxes = [];
  let offset = 0;
  while (offset + 8 <= buffer.length) {
    let size = buffer.readUInt32BE(offset);
    const type = buffer.toString("latin1", offset + 4, offset + 8);
    let headerSize = 8;
    if (size === 1) {
      size = Number(buffer.readBigUInt64BE(offset + 8));
      headerSize = 16;
    } else if (size === 0) {
      size = buffer.length - offset;
    }
    if (size < headerSize || offset + size > buffer.length) {
      break;
    }
    boxes.push({ type, start: offset, size, headerSize, dataStart: offset + headerSize, dataSize: size - headerSize });
    offset += size;
  }
  return boxes;
}

/**
 * Recursively finds the first box of a given type inside a buffer range.
 */
function findBox(buffer, type, start = 0, end = buffer.length) {
  let offset = start;
  while (offset + 8 <= end) {
    let size = buffer.readUInt32BE(offset);
    const boxType = buffer.toString("latin1", offset + 4, offset + 8);
    let headerSize = 8;
    if (size === 1) {
      size = Number(buffer.readBigUInt64BE(offset + 8));
      headerSize = 16;
    } else if (size === 0) {
      size = end - offset;
    }
    if (size < headerSize || offset + size > end) {
      break;
    }
    if (boxType === type) {
      return { type, start: offset, size, headerSize, dataStart: offset + headerSize, dataSize: size - headerSize };
    }
    if (["moov", "trak", "mdia", "minf", "stbl", "edts", "udta", "ilst"].includes(boxType)) {
      const found = findBox(buffer, type, offset + headerSize, offset + size);
      if (found) {
        return found;
      }
    }
    offset += size;
  }
  return undefined;
}

module.exports = {
  DEFAULT_AUDIO,
  DEFAULT_VIDEO,
  buildMp4,
  findBox,
  listTopLevelBoxes,
};
