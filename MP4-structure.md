An MP4 file is essentially a binary container format composed of multiple Boxes, also known as ISO BMFF (ISO Base Media File Format).

Unlike a plain text file, it is not organized line by line; instead, a series of Boxes describes the video, audio, timestamps, codec parameters, and the actual media data.

The keys to understanding MP4 are:

- Box: the most basic data structure in MP4.
- moov: stores the index and metadata for video and audio.
- mdat: stores the actual audio/video data.
- trak: describes a single audio/video track.
- stbl: describes the location, size, and timing information of Samples (media frames).
- moof: metadata describing one media fragment in Fragmented MP4.

### Top-Level Structure: The Three Core Boxes

- ftyp — File Type Box: file format and compatible brands

- moov — Movie Box

  - mvhd — Movie Header
  - trak — Video Track
  - trak — — Audio Track
  - Other metadata

- mdat — Media Data Box: binary data such as H.264 / H.265 video frames and AAC audio frames

**MP4 files that support fast web playback usually place moov before mdat.**

1. ftyp (File Type Box)
   The file's "ID card". It declares the file's brand, version, and compatibility information, telling the player "this is an MP4 file and follows such-and-such specification".

2. moov (Movie Box)
   The hub of metadata, and the container you most need to watch when reading meta. It does not contain audio/video data itself; instead it stores all the "manuals" needed to manage that data, for example:

   Overall duration and timescale.

   Track information (trak): the codec, resolution, and sample rate of each track (video/audio/subtitle).

   Data index: tells the player where in the file the data for a frame at a given point in time is located (implemented via sub-boxes such as stco and stsz).

3. mdat (Media Data Box)
   The warehouse of media data. This is where the encoded, compressed video frames and audio frames actually live. mdat is usually large, and the ordering of data inside it is located via the index information in moov.

#### Inside moov: Tracks and Indexes

The most important sub-container inside moov is trak (Track Box); one trak represents one media track (such as a video track or an audio track). Each trak in turn nests a complex index structure:

tkhd: track header, containing basic information such as the track's width/height (video) and volume (audio).

mdia: media information container; its child mdhd records the track's duration and timescale, while hdlr indicates whether this is video (vide) or audio (soun).

stbl: the core index table. It contains multiple sub-boxes that work together to locate and parse the data in mdat:

stco: records the offset (position) of each data chunk (Chunk) in the file.

stsz: records the size of each sample (Sample, usually one frame).

stts: records the duration of each sample (used to compute timestamps).

🧩 Special Case: Fragmented MP4 (fMP4)
If your file is a fragmented MP4 intended for streaming, the structure is different. It is no longer one huge moov + mdat, but consists of moov (initialization info) plus multiple moof + mdat pairs (fragments). moof contains the metadata for the samples in that fragment, making it easy to load quickly during streaming playback.

### Binary Structure of a Box

Every Box in MP4 shares the same basic format:

```
+---------------------------+
| Size       (4 bytes)      |
+---------------------------+
| Type       (4 bytes)      |
+---------------------------+
| Data       (Size - 8)     |
|                           |
|                           |
+---------------------------+
```

Size = 1: the following 8 bytes are the real 64-bit Box Size.

Size = 0: the Box extends to the end of the file.

uuid: special Box; after Type there is an additional 16-byte UUID.

Endianness: MP4 integers usually use Big Endian.

### Most Common Box Categories in MP4

To help you write an MP4 Parser, you can categorize them as follows:

| Box type | Category         | Purpose                         |
| -------- | ---------------- | ------------------------------- |
| ftyp     | Root Box         | File type                       |
| moov     | Container Box    | Video metadata                  |
| mdat     | Data Box         | Media data                      |
| mvhd     | Header           | Overall video information       |
| trak     | Container Box    | Audio/video track               |
| mdia     | Container Box    | Media information               |
| minf     | Container Box    | Media description               |
| stbl     | Container Box    | Sample index                    |
| stsd     | Description Box  | Codec configuration             |
| avcC     | Configuration Box| H.264 SPS/PPS                   |
| hvcC     | Configuration Box| H.265 VPS/SPS/PPS               |
| esds     | Configuration Box| AAC and other MPEG-4 audio config |
| moof     | Container Box    | Fragment metadata               |
| traf     | Container Box    | Fragment Track information      |
| tfdt     | Time Box         | Fragment decode start time      |
| trun     | Index Box        | Fragment Sample information     |
