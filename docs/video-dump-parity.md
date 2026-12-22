# Video dumps: parity with BizHawk

**Status: everything but Capture Lua is built (2026-12-22, backlog 38).** The user asked for absolute parity with BizHawk's video dump
settings, and agreed to Vitrine's own additions beside them, as long as everything of BizHawk's is there. Read from BizHawk
`src/BizHawk.Client.EmuHawk/AVOut/` and `MainForm.cs` (MIT, `Copyright (c) BizHawk team`).

## Using it

- **The window:** Video > Recording settings, then Video > Record video. The settings are in `config.json` under
  `recording`. Where ffmpeg is missing (Windows), Video > Get ffmpeg downloads a known build, checked against its
  published SHA-256, into `userdata/ffmpeg`; `paths/ffmpeg` names another.
- **`vitrine-cli`:** `run` and `play` take `--dump FILE` with `--dump-type WRITER`, `--dump-set key=value` (every
  setting), `--dump-length N` and `--dump-frames N,N,...`. `dump-settings` lists the writers, formats and settings,
  `syncless-export` makes a syncless recording into one video, and `get-ffmpeg` is the download. A `--dump` with none
  of those options picks by extension, as it always has (H.264 CRF 16 with FLAC, PNG with a WAV, or WAV).
- **Cropped borders** from `vitrine-cli`: a dump with `--setting borders=crop` ends by printing the area the window would
  crop to, to give to a second run as `--dump-crop WxH+X+Y`.

The code is `src/host/avdump/`: `dump_settings.*` (the schema, presets and choice of writer), one file for each writer,
`av_dump.*` (`AvDumper`: size, padding and pacing; the ffmpeg and WAV writers), `ffmpeg_tool.*` (finding and fetching
ffmpeg). The tests are `tests/unit/host/{av_dump,dump_writers}_tests.cpp`.

## The checklist

### The writer's settings (BizHawk's chooser)

- [x] The choice of writer, remembered (`VideoWriter`), the FFmpeg writer listed first and the rest by name.
- [x] Resize to W x H (`AVWriterResizeWidth`, `AVWriterResizeHeight`; "Auto" fills in the present size), nearest
      neighbour.
- [x] Pad instead of resize (`AVWriterPad`): the picture unscaled in the middle of W x H, on the core's background
      colour.
- [x] Sync to audio (`VideoWriterAudioSync`, on by default). On: `VideoStretcher`, already ported. Off:
      `AudioStretcher`, one video frame for each emulated one and the sound resampled to fit.
- [x] The present size shown, with a warning when it isn't a multiple of 4.
- [x] Capture OSD (`AviCaptureOsd`): the picture as displayed, with the on-screen display and the display filters.
- [ ] Capture Lua (`AviCaptureLua`): the picture with Lua's drawings. Vitrine's Lua has no drawing functions, so there
      is nothing to capture until it does.
- [x] A new file at each change of picture size (`name_1.ext`, `name_2.ext`...), where the writer splits.

### The FFmpeg writer (`FFmpegWriterForm.FormatPreset`)

One ffmpeg process fed video and sound together as NUT (`-y -f nut -i - <options> "<file>"`), so any command works.
The extension comes from the command's `-f` (matroska: mkv). The choice (`FFmpegFormat`) and the custom command
(`FFmpegCustomCommand`, at first `-c:a foo -c:v bar -f baz`) are remembered.

| Preset | Options |
|---|---|
| [x] AVI Lossless UT Video | `-c:a pcm_s16le -c:v utvideo -pred median -pix_fmt gbrp -f avi` |
| [x] AVI Lossless FFV1 | `-c:a pcm_s16le -c:v ffv1 -pix_fmt bgr0 -level 1 -g 1 -coder 1 -context 1 -f avi` |
| [x] AVI Lossless AVC | `-c:a pcm_s16le -c:v libx264rgb -qp 0 -preset ultrafast -g 10 -pix_fmt rgb24 -f avi` |
| [x] AVI Uncompressed | `-c:a pcm_s16le -c:v rawvideo -f avi` |
| [x] Matroska Lossless | `-c:a pcm_s16le -c:v libx264rgb -qp 0 -pix_fmt rgb24 -f matroska` |
| [x] Matroska | `-c:a libvorbis -c:v libx264 -f matroska` |
| [x] MP4 | `-c:a aac -c:v libx264 -f mp4` |
| [x] WebM | `-c:a libvorbis -c:v libvpx -auto-alt-ref 0 -f webm` |
| [x] Ogg | `-c:a libvorbis -c:v libtheora -f ogg` |
| [x] Xvid | `-c:a libmp3lame -c:v libxvid -f avi` |
| [x] QuickTime | `-c:a aac -c:v libx264 -f mov` |
| [x] FLV | `-c:a aac -c:v libx264 -f flv` |
| [x] [Custom] | the user's own |

- [x] The last lines of ffmpeg's error output shown when it fails.
- [x] An offer to download ffmpeg when there is none (`FFmpegDownloaderForm`).

Vitrine's own presets, listed after BizHawk's and marked as Vitrine's:

| Preset | Options |
|---|---|
| [x] Matroska Lossless, FLAC (recommended for longplays) | `-c:a flac -c:v libx264rgb -qp 0 -pix_fmt rgb24 -f matroska` |
| [x] Matroska, high quality (what Vitrine recorded before) | `-c:a flac -c:v libx264 -preset veryfast -crf 16 -pix_fmt yuv420p -f matroska` |

### The other writers

- [x] AVI writer (`vfwavi`): Windows' own AVI files and Video for Windows codecs, with the codec's dialog
      (`AviCodecToken`). Windows only.
- [x] GIF writer (`gif`): frame skip 0 to 999 (3), delay -1 (automatic) to 100 hundredths of a second (-1).
- [x] Image sequence writer (`imagesequence`): PNG or JPG by the extension.
- [x] JMD writer (`jmd`): JPC-rr multidump, with its compression level and thread count.
- [x] NUT writer (`nut`): uncompressed, split at each size change.
- [x] Syncless recording (`syncless`): a PNG and a WAV a frame, and the tool that exports them as one video.
- [x] WAV writer (`wave`): split every 2 GB.

### Automated dumps

- [x] `--dump-type`, `--dump-name`, `--dump-length`, `--dump-frames` (only the frames listed) have `vitrine-cli`
      equivalents, and every setting above has an option.

## Kept different from BizHawk

- Sound is 48,000 Hz, Vitrine's system rate. BizHawk's is 44,100, its own output rate; resampling to it would only lose
  quality.
- The file says the shape of the machine's pixels, so players show the picture at the right width. BizHawk writes 1:1.
  A resized picture has square pixels; a padded one keeps the machine's.
- An unattended dump uses the ffmpeg format chosen. BizHawk's uses it only when it is [Custom], otherwise AVI Lossless
  FFV1 (`GetDefaultPreset`), which looks like a slip.
- A JMD packet's length is written so that it can be read (see the backport log, 2026-12-22 10:30).
- GIF colours are Vitrine's own median cut where a picture has more than 256: the origin and licence of BizHawk's
  quantizer (`PcxFileTypePlugin`) weren't checked, so it was not used. Up to 256 are kept exactly (BizHawk: 255).
- A syncless recording notes its frame rate, and exports at it. BizHawk's tool takes 60 for every machine, 44,100 Hz,
  and starts at frame 1.
- Sync to audio off: a shortage or surplus of sound of up to half a frame is carried over, and more is stretched to
  fit. BizHawk runs the sound through its output resampler.
- Padding is black, not the core's background colour: Vitrine's cores don't have one.
- Capture the display takes the window at its own size, menus included if they are open.
