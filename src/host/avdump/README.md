<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Video dumps

Picture and sound written to a file as the machine runs, frame for frame. The writers and their settings are
BizHawk's, and each ported file says what it came from.

| File | What it is |
|---|---|
| `av_dump.*` | what a dump receives, and how picture and sound are kept together |
| `dump_settings.*` | what a dump is written as, and how |
| `writers.h` | the writers, one file each |
| `avi_writer.cpp`, `avi_codec.h` | AVI through Windows' own codecs, and the dialog that chooses one |
| `gif_writer.cpp` | GIF, in 256 colours at most |
| `image_writers.cpp` | a row of pictures, and syncless recordings |
| `jmd_writer.cpp` | JMD |
| `nut_writer.cpp`, `nut_muxer.*` | NUT: files of its own, and what is fed to ffmpeg |
| `wav_file.*` | WAV, and the numbered names of a dump that splits |
| `ffmpeg_tool.*` | finds ffmpeg, or downloads it |
| `movie_video.*` | a movie made into a video on a machine of its own |

What is the same as in BizHawk is listed in [`docs/video-dump-parity.md`](../../../docs/video-dump-parity.md). Tests:
`av_dump_tests.cpp` and `dump_writers_tests.cpp` in `tests/unit/host`.
