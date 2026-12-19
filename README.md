# VideoBox

An MP4/MOV (ISO BMFF) container toolkit available as both a Node.js/TypeScript npm package and a C++20 CLI. It only parses the container layer: it reads metadata (`probe`), detects and applies faststart (`isFaststart` / `faststart`), and extracts the file's embedded cover (`udta/meta/ilst/covr`). It does no video decoding or frame extraction, provides no first-frame cover fallback, and contains no H.264/HEVC/AV1 decoders.

## npm package

The npm package exposes the same API in two environments through conditional exports:

- **Node.js**: delegates to a native N-API addon built from the C++ core (`dist/videobox.node`, no npm runtime dependencies).
- **Browser**: pure TypeScript implementation (`dist/browser.js`), no Node.js built-ins. Bundlers pick it automatically via the `browser` export condition.

### Build

Requirements: Node.js >= 18, CMake >= 3.20, a C++20 compiler, and vcpkg (`VCPKG_ROOT` or `~/.local/share/vcpkg`) for the core build.

```bash
npm run build        # tsc + CMake (core, CLI, tests, and dist/videobox.node)
npm test             # build, C++ CTest suite, and Node/browser JS tests
```

The Node addon is built with the existing CMake setup (no node-gyp): Node headers are auto-detected from the `node` executable, or pass `-DVIDEOBOX_NODE_INCLUDE_DIR=<dir>` to override. Skip it with `-DVIDEOBOX_BUILD_NODE_ADDON=OFF`.

### Usage

```ts
import { probe, isFaststart, cover, faststart, faststartFile } from "video-box";

// Node accepts a file path, Buffer/Uint8Array, ArrayBuffer or Blob
const info = await probe("input.mp4");
// Browser accepts Uint8Array, ArrayBuffer or Blob
// const info = await probe(fileInput.files[0]);

console.log(info.container);        // "mp4" | "mov"
console.log(info.durationMs);       // 2000
console.log(info.bitrate);          // bps
console.log(info.fileSize);
console.log(info.moovBeforeMdat);   // faststart layout flag
console.log(info.videoStreams);     // [{ codec, width, height, frameRate: { numerator, denominator }, ... }]
console.log(info.audioStreams);     // [{ codec, sampleRate, channels, ... }]
console.log(info.tags);             // { title, artist, encoder, ... }

// Faststart detection
if (!(await isFaststart("input.mp4"))) {
  // Node: rewrite into a new file (set overwrite: true to replace an existing output)
  await faststartFile("input.mp4", "output.mp4");

  // Data in / data out (Node returns Buffer, browser returns Uint8Array or Blob for Blob input)
  // const outputBytes = await faststart(inputBytes);
}

// Embedded cover (JPEG/PNG/BMP/GIF); returns null when absent
const image = await cover("input.mp4");
if (image) {
  console.log(image.mimeType, image.data);
}
```

### API

| Function | Inputs | Returns | Notes |
| --- | --- | --- | --- |
| `probe(input)` | Node: path / `Uint8Array` / `ArrayBuffer` / `Blob`; browser: `Uint8Array` / `ArrayBuffer` / `Blob` | `Promise<MediaInfo>` | Container, size, duration, bitrate, `moovBeforeMdat`, streams, tags |
| `boxes(input)` | same as `probe` | `Promise<BoxTree>` | Nested box tree keyed by box type; repeated boxes become arrays |
| `isFaststart(input)` | same as `probe` | `Promise<boolean>` | True when `moov` precedes `mdat` |
| `cover(input)` | same as `probe` | `Promise<CoverInfo \| null>` | Returns `null` when no embedded cover exists |
| `faststart(input)` | binary data only | `Promise<Buffer>` (Node) / `Promise<Uint8Array \| Blob>` (browser) | Returns rewritten bytes; copies unchanged if already faststart |
| `faststartFile(inputPath, outputPath, options?)` | Node only | `Promise<void>` | Writes a faststart copy; `options.overwrite` defaults to `false` |

All functions reject with `VideoBoxError` whose `code` is one of `INVALID_ARGUMENT`, `IO_ERROR`, `UNSUPPORTED_FORMAT`, `PARSE_ERROR`, `NOT_IMPLEMENTED`.

`boxes()` returns each box as `{ type, start, dataStart, size, dataSize, headerSize, ...children }`. Child boxes are keyed by their FourCC type; when the same type appears multiple times (e.g. multiple `trak` boxes), the value is an array. Container boxes (`moov`, `trak`, `mdia`, `minf`, `stbl`, `edts`, `udta`, `meta`, `stsd`, etc.) are expanded recursively:

```js
const tree = await boxes("input.mp4");
// {
//   ftyp: { type: "ftyp", start: 0, dataStart: 8, size: 24, dataSize: 16, headerSize: 8 },
//   moov: {
//     type: "moov", start: 24, dataStart: 32, size: 840, dataSize: 832, headerSize: 8,
//     mvhd: { ... },
//     trak: [{ type: "trak", ..., tkhd: { ... }, mdia: { ... } }, { ... }]
//   },
//   mdat: { ... }
// }
```

## C++ CLI

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j

./build/videobox probe input.mp4
./build/videobox cover input.mp4 --out cover.jpg
./build/videobox faststart input.mp4 output.mp4
./build/videobox --help
./build/videobox --version
```

- `probe`: container, duration, bitrate, audio/video streams, frame rate, tags, and `moov`-before-`mdat` status
- `cover`: extracts the embedded cover; reports an error and produces no output file when none exists
- `faststart`: moves `moov` before `mdat` and rewrites chunk offsets in `stco/co64`

Sample `probe` output (illustrative):

```
Container: mp4
File size: 32703 bytes
Duration: 2000 ms
Bitrate: 130812 bps
moov before mdat: no
Video stream: H.264 320x240 @30/1
Audio stream: AAC 44100Hz 1ch
Tag encoder: Lavf61.7.100
```

## Tests

```bash
ctest --test-dir build --output-on-failure   # C++ smoke + image encode tests
npm run test:js                              # Node native + browser TS tests
```

For `faststart`, end-to-end verification with a real sample is recommended (development only, not a runtime/build dependency):

```bash
ffmpeg -v error -i output.mp4 -f null -
ffmpeg -v error -i input.mp4  -map 0:v -f md5 -
ffmpeg -v error -i output.mp4 -map 0:v -f md5 -
```

## Project Structure

```
.
├── CMakeLists.txt
├── cmake/version.h.in          # Version header template
├── vcpkg.json                  # vcpkg dependency manifest (stb only)
├── package.json                # npm package with node/browser conditional exports
├── tsconfig.json
├── lib/                        # TypeScript sources
│   ├── index.ts                # Node entry (N-API addon wrapper)
│   ├── browser.ts              # Browser entry (pure TS)
│   ├── browser-probe.ts        # Browser probe/cover/faststart detection
│   ├── errors.ts               # VideoBoxError
│   ├── types.ts                # Public + internal types
│   ├── node-parser.ts          # Internal ISO BMFF parser (TS)
│   ├── web-parser.ts           # Blob/Uint8Array random-access readers
│   ├── faststart.ts            # TS faststart rewriter
│   └── constants.ts
├── include/videobox/           # C++ headers (installed)
│   ├── image_encode.h          # Internal YUV image encoder API
│   ├── mp4.h                   # Internal ISO BMFF helpers
│   └── video/frame.h           # Internal YuvFrame struct
├── src/
│   ├── node/addon.cpp          # N-API C++ binding
│   ├── cli/main.cpp            # CLI entry point
│   └── core/                   # C++ container core (probe/cover/faststart/parser)
│       ├── cover.cpp
│       ├── faststart.cpp
│       ├── image_encode.cpp
│       ├── parser.cpp
│       └── probe.cpp
└── tests/
    ├── smoke_test.cpp
    ├── image_encode_test.cpp
    └── node/                   # Node native + browser tests and fixtures
```

## C++ Error Handling

The C++ core does not throw; results are returned via `videobox::Status`:

| Error code | Meaning |
| --- | --- |
| `kOk` | Success |
| `kInvalidArgument` | Invalid argument (e.g. output already exists and overwrite is off, or same input/output path) |
| `kIoError` | File open/read/write failure |
| `kUnsupportedFormat` | Unsupported container, or no embedded cover |
| `kParseError` | Box structure parsing failure |
| `kNotImplemented` | Feature not yet implemented |

## Known Limitations

- Only ISO BMFF containers (MP4/MOV) are supported; MKV/WebM and AVI are not implemented
- Cover support only reads `udta/meta/ilst/covr`; no first-frame decoding fallback
- `faststart` `co64` rewriting is implemented but untested with >4GB samples
- Truncated files whose `mdat` extends past EOF are rejected (`UNSUPPORTED_FORMAT`/`PARSE_ERROR`)

## License

MIT, see [LICENSE](LICENSE).
