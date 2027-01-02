// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// vitrine-cli: the headless runner.

#include "cli/media_command.h"
#include "automation/api.h"
#include "automation/lua/lua_host.h"
#include "automation/remote/dispatch.h"
#include "automation/remote/server.h"
#include "common/archive_reader.h"
#include "common/hash.h"
#include "common/md5.h"
#include "common/legal.h"
#include "common/version.h"
#include "cores/jupace/dti.h"
#include "cores/registry.h"
#include "cores/zxspectrum/tools/multiload.h"
#include "cores/zxspectrum/tools/snapshot_to_disk.h"
#include "cores/zxspectrum/tools/tape_to_disk.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/analysis/gcr_disk_info.h"
#include "devices/storage/floppy/formats/acorn/acorn_formats.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/nib/nib.h"
#include "devices/storage/floppy/formats/p64/p64.h"
#include "cores/zxspectrum/media/mdr_catalogue.h"
#include "cores/zx81/zx81_disk.h"
#include "devices/storage/floppy/formats/sam/sam_formats.h"
#include "host/media/file_sums.h"
#include "host/media/media_files.h"
#include "host/shelf/start_game.h"
#include "host/midi/midi_file.h"
#include "host/printer/dot_printout.h"
#ifdef VITRINE_CLI_FILM
#include "frontend/filmed_picture.h"
#include "frontend/monitors.h"
#endif
#include "common/compress.h"
#include "cores/jukebox/ay_file.h"
#include "cores/jukebox/vgm.h"
#include "host/artwork/artwork_service.h"
#include "host/avdump/av_dump.h"
#include "host/avdump/dump_settings.h"
#include "host/avdump/ffmpeg_tool.h"
#include "host/catalogue/catalogue.h"
#include "host/core_settings.h"
#include "host/firmware/firmware_manager.h"
#include "host/firmware/known_sums.h"
#include "host/screen_artwork/artwork_pack.h"
#include "host/input_generator.h"
#include "host/movie/movie.h"
#include "host/runner.h"
#include "host/session.h"
#include "host/startup_screen.h"
#include "host/state/codec.h"
#include "host/state/savestate_file.h"
#include "host/testrom/test_rom.h"
#include "host/trace/trace_logger.h"
#include "host/video/film_look.h"
#include "host/video/picture_crop.h"
#include "media/convert/convert.h"
#include "media/medium/medium.h"
#include "jukebox/player.h"
#include "jukebox/rip/rip.h"
#include "jukebox/rip/sid_ripper.h"
#include "jukebox/rip/vgm_recorder.h"
#include "jukebox/track.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <format>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <variant>
#include <vector>

#if defined(_MSC_VER) && defined(_DEBUG)
#include <crtdbg.h>
#endif

namespace {

using namespace vitrine;

// Exit codes, stable for scripts.
constexpr int kExitOk = 0;
constexpr int kExitCheckFailed = 1;
constexpr int kExitUsage = 2;
constexpr int kExitError = 3;
constexpr int kExitWatchdog = 4;

constexpr const char* kUsage = R"(usage:
  vitrine-cli --version
  vitrine-cli list-cores
  vitrine-cli catalogue <out.json>     every machine as data, for the documentation site (docs/site.md)
  vitrine-cli run --core <id> [options]
  vitrine-cli verify-determinism --core <id> [options]
  vitrine-cli serve --core <id> [options]      remote control; frames run only on request
  vitrine-cli play <movie.vtm> [options]        play a movie to its end (with --dump: render it)
  vitrine-cli chapters <movie.vtm> [add <h:mm:ss or frame> [<title>] | remove <number>]
                                                its chapters, which the videos made of it have
  vitrine-cli jukebox list <file|folder>...     the tracks in music files (.ay)
  vitrine-cli jukebox render <file> [--track N] [--seconds S] --dump out.wav
                                               play a music file's tracks (or one) into a WAV, or
                                               FLAC etc. through ffmpeg, each to its length and fade
  vitrine-cli jukebox rip <tape|disk|snapshot>... [out.ay] [--sync machine=M] [--frames N] [--tunes N]
                                               load it on a Spectrum, find the music it plays (AY or
                                               beeper), check each tune played back, and write them as
                                               an .ay; a game's several media (a tape's two sides, or a
                                               zip of them) are each scanned, and repeated tunes dropped
  vitrine-cli firmware [--core <id>] [--markdown]  list each core's firmware and where it resolves
                                               (--markdown: every declaration as docs/firmware.md's tables)
  vitrine-cli firmware --checksums [--core <id>]   every known dump with its CRC32, MD5, SHA-1 and SHA-256
  vitrine-cli firmware --find <checksum or file>   what firmware that is, by any of the four, and who uses it
  vitrine-cli screen-artwork [--core <id>] [--pack DIR]  the games with artwork of their own (the background of an LCD
                                               game, a Vectrex overlay), and the file that each has
                                               (--pack: copy what is used of them into DIR)
  vitrine-cli shelf <folder>...                  the games in folders, with the machine each is for
  vitrine-cli startup-screen --core <id> <out.png> [--sync k=v] [--frames N]
                                               the machine's start-up screen, as the start screen takes it
  vitrine-cli test-rom <folder>... [--update] [--pictures <dir>]
                                               run our own test ROMs (tests/roms), or all the folders in one;
                                               --update writes what came out into test.json, --pictures the last frame
  vitrine-cli disassemble --core <id> --from A --to B [--frames N] [--media slot=path] [--trace out.txt]
                                               a listing of the CPU's view of memory from A to B (hex),
                                               after running N frames (default 0), as the debugger shows
                                               it: address, bytes, instruction; to stdout or --trace's file
  vitrine-cli artwork <file> [--artwork-dir D]  look a tape or disk up at Spectrum Computing (ZXInfo) by its
                                               MD5 and fetch its box art and media scans (default
                                               cache: userdata/artwork beside the programs)
  vitrine-cli disk-info <file>                 a disk image's tracks and sectors, its catalogue and any
                                               copy protection recognised
  vitrine-cli media identify <file>            what a disk, hard disk, CD or tape image is, and how surely
  vitrine-cli media checksums <file>           its CRC32, MD5, SHA-1 and SHA-256; of each file in a zip, or a CD's tracks
  vitrine-cli media list <file> [folder]       the files on it (--all: in every folder; --part N: one partition)
  vitrine-cli media extract <file> [path] --to <folder>
                                               copies its files out: all of them, a folder or one file; files that
                                               exist are never replaced (--json on each: for scripts)
  vitrine-cli media convert <file> <new file>  the disk, tape, hard disk or CD in another format (--format where the
                                               name doesn't say it; a CD's .cue brings its .bin files),
                                               after saying what that format can't hold: --plan stops there,
                                               --allow-loss writes it even so; `media formats` lists them
  vitrine-cli media add <file> <files or folders>... [--folder F]
                                               puts files on it; also `media delete <file> <path>...`,
                                               `media rename <file> <path> <name>` and `media make-folder <file> <name>`.
                                               The image as it was stays beside it as .bak; --to makes a new image
  vitrine-cli media copy <file> [path]... --to <image> [--folder F] [--from-part N] [--part N]
                                               files and folders onto another image, their types and addresses in its
                                               words; says what it can't hold: --plan stops there, --allow-loss
                                               copies even so. --blocks: a tape's blocks, by number
  vitrine-cli media blocks <tape>              a tape's blocks; `media delete-blocks <tape> <n>...`, `move-blocks <tape>
                                               <n>... <before>`, `fix-blocks`, `pause-block <tape> <n> <ms>` and
                                               `name-block <tape> <n> <name>` change them (--to: a new file)
  vitrine-cli media map <image> [--to new.png] a floppy disk's tracks and sectors, with what is wrong with each, or a
                                               picture of the disk with them
  vitrine-cli media bytes <image> [path] [--at N] [--count N]
                                               the bytes of a disk or of a file on it (--blocks: a tape's block, by its
                                               number); `media write-bytes <image> [path] <bytes> --at N` changes them
  vitrine-cli media find <image> <what>        text, or bytes such as "A9 00 ?? 8D", in its files and on the disk
  vitrine-cli media compare <image> <image> [path [path]]
                                               two images and their files, or a file on each; 1 if they aren't the same
  vitrine-cli media view <image> <file> [way] [--to F]
                                               a file as a listing, text, a picture (PNG) or a sound (WAV)
  vitrine-cli media sound <tape> [n] [--to F.wav]
                                               what a tape's pulses say, or one block's; --to saves its sound
  vitrine-cli media check <image or folder>    whether its files are kept as they should be: every list, chain and map
                                               followed; 1 if not. `media repair <image> <new image>` makes a copy
                                               with what can be put right put right
  vitrine-cli media extract|convert <folder> <new folder>
                                               every image in a folder, and in those within it; Report.txt says how
                                               each went (convert: --format F, --allow-loss)
  vitrine-cli media create <kind> <new file>   a blank disk or tape, formatted for its machine (--label NAME; --size MB
                                               for a hard disk, and --partition MB|rest[:NAME[:fat16|fat32|ofs|ffs]]
                                               for each part of a PC's or an Amiga's); without the rest,
                                               `media create` lists the kinds
  vitrine-cli media format <image> --part N    a hard disk's partition formatted anew (--label NAME; --to: a new image)
  vitrine-cli media add-partition <image> --partition MB|rest[:NAME[:fat16|fat32]]
                                               adds a FAT partition to a PC hard disk (--to: a new image)
  vitrine-cli media delete-partition <image> --part N
                                               takes a partition off a PC hard disk (--to: a new image)
  vitrine-cli tape-to-disk <tape> [out.dsk]    plan a bootable +3 disk from a Spectrum tape (its files, the
                                               rewritten loader), and write it if the tape loads through the
                                               ROM
  vitrine-cli tape-screen <tape> [out.scr]     the loading screen in a Spectrum tape's blocks, as a
                                               6912-byte screen dump
  vitrine-cli snapshot-to-disk <snap> [out.dsk]
                                               a bootable +3 disk that restores a Spectrum snapshot (.z80,
                                               .sna or .szx): for tapes with their own loaders.
                                               --tape T: a multi-load game captured after its first
                                               load, whose levels load through the ROM: its tape goes on
                                               the disk too, and the game loads from there (--tape again
                                               for side B...; --tape-side S, --tape-block N: where the
                                               tape was; --drive 3.5: one disk for the +3's 3.5" drive
                                               option, else 3" sides out-1.dsk, out-2.dsk...).
                                               --screen S.scr: the loading screen to show (6912 bytes)

  vitrine-cli dump-settings                    every video dump setting, writer and ffmpeg format
  vitrine-cli syncless-export <name.syncless.txt> <video> [--dump-set key=value]...
                                               a syncless recording made into one video
  vitrine-cli get-ffmpeg                       download ffmpeg (Windows) for dumping video, checked against
                                               its published digest, into userdata/ffmpeg

options:
  --sync key=value        set a sync setting (repeatable)
  --setting key=value     set a cosmetic setting (repeatable; run only)
  --frames N              frames to run (default 600)
  --input-seed S          drive the core with seeded pseudo-random input
                          (run: default none; verify-determinism: default 1)
  --record PATH           run: write a JSON run record
  --state-text PATH       run: write the final state as text
  --save-state PATH       run: write the final state as a savestate file
  --save-ram PATH         run: the machine's battery-backed memory (the Master's CMOS): read from PATH
                          if it exists, written back to it at the end
  --printer PATH          run: what the machine prints (a printer fitted by a sync setting), written to PATH;
                          the ZX Printer's dots as a PNG picture, to PATH with .png for its extension
  --midi PATH             run: what the machine sends out of its MIDI port (the SAM's and the ST's), as a Standard MIDI
                          File written to PATH at the end
  --vgm PATH              run: record the sound chips as a VGM log (.vgz: gzipped); the SAM's SAA
  --vgm-mode whole|rip    whole: everything run (default); rip: from the first sound, one time
                          round the music's loop, with the loop point set
  --image-changes MODE    run: writes to disk images of 256 MB and up: keep (in IMAGE.vtd, put back next time) or
                          write (into the image too, at the end); without it they are dropped
  --save-snapshot PATH    run: then one more frame, and the machine as the system's snapshot file
                          (a ZX Spectrum's .z80), as at the start of that frame's first instruction
  --save-card SLOT=PATH   run/play: then the memory card in a slot (a PlayStation's card1), as the kind of file PATH's
                          extension names (mcr, gme, vgs)
  --trace PATH            run/play: write a CPU trace (BizHawk's format; large: keep runs short)
  --script FILE.lua       run: drive the core with a Lua script (stops when it ends;
                          --frames then defaults to unlimited); client.exit(n) sets the exit code
  --userdata key=value    values for the script's userdata.get (repeatable)
  --look-ahead N          look N frames ahead after every frame, as instant response does (a check: the digest must
                          stay the same)
  --speed-from N          run: say how fast the machine's own frames ran from frame N on, against its real speed
  --rewind                run: keep the states for rewinding, as the window does (to see what they cost)
  --game FILE             a game's file: run it on the machine it is for (give several for its disks or sides),
                          and type what loads it
  --type SCRIPT           type this instead (or with no --game): \n is Return, ~50 waits 50 frames, {F1} presses a
                          key by name, {Shift+Break} two together; '' types nothing
  --media slot=PATH       insert a medium before the first frame, the slot by its name or number; again for a slot (or
                          a zip of several) queues the rest behind the first
  --address A             serve: address to listen on (default 127.0.0.1)
  --port N                serve: TCP port (default 47800; 0 picks a free one)
  --watchdog SECONDS      abort with exit code 4 if no frame completes for this long
  --firmware-dir PATH     the user firmware directory (default: $VITRINE_FIRMWARE, else none);
                          the bundled firmware/ is always searched after it
  --screen-artwork-dir PATH  the screen artwork folder (default: screen-artwork beside the user firmware directory)
  --dump PATH             run/play: write the video and audio (.mkv/.mp4/... via ffmpeg,
                          .png for a numbered PNG sequence plus .wav, .wav for audio only)
  --dump-type WRITER      write it with one of BizHawk's writers or Vitrine's (see dump-settings)
  --dump-set key=value    set a video dump setting (repeatable), e.g. --dump-set ffmpeg_format=WebM
  --dump-length N         dump only the first N frames
  --dump-frames N,N,...   dump only these frames
  --dump-crop WxH+X+Y     dump only that part of the picture (in its own pixels); a dump of a machine
                          whose borders are cropped (--setting borders=crop) ends by printing the area
  --film LOOK             dump the picture filmed again: clean, monitor, monitor4k, case, sharp4k or vertical
                          (docs/re-shoot.md; needs a graphics card, no window)
  --film-set key=value    change something of the look (repeatable): width, height, monitor=machine|none,
                          fit=picture|chin|case, style=sharp|rounded|crt, tube_mask, integer_scaling
  --film-load name=FILE   load a saved look from a JSON file (repeatable; --film-set wins)
  --film-save name=FILE   save the chosen look in a JSON file (repeatable)
  --dump-format F         auto|ffmpeg|png|wav (default auto: from the extension), without the settings above
  --ffmpeg PATH           the ffmpeg executable (default: get-ffmpeg's, or found on the PATH)
  --video-args "ARGS"     ffmpeg video codec options (default libx264 crf 16)
  --audio-args "ARGS"     ffmpeg audio codec options (default flac)

exit codes: 0 ok, 1 check failed, 2 usage error, 3 runtime error, 4 watchdog
)";

struct UsageError {
  std::string message;
};

struct Args {
  std::string command;
  std::string core;
  bool checksums = false; // firmware: every known dump with all of its checksums
  std::string find;       // firmware: a checksum, or a file, to look for
  bool markdown = false;  // firmware: print every core's declarations as a Markdown page (docs/firmware.md)
  std::vector<std::string> sync;
  std::vector<std::string> settings;
  std::uint64_t frames = 600;
  std::optional<std::uint64_t> input_seed;
  std::string record_path;
  std::string state_text_path;
  std::string save_state_path;
  std::string save_ram_path;
  std::string printer_path;
  std::string midi_path;
  std::string save_snapshot_path;
  std::string save_card; // <slot>=<file>
  host::ImageChangesPolicy image_changes;
  std::string vgm_path;
  std::string vgm_mode = "whole";
  std::string trace_path;
  std::string script;
  std::vector<std::string> userdata;
  std::vector<std::string> media;
  std::vector<std::string> game;
  std::optional<std::string> type;
  int look_ahead = 0;
  std::optional<std::uint64_t> speed_from;
  bool rewind = false;
  std::string address = "127.0.0.1";
  std::uint16_t port = 47800;
  std::uint64_t watchdog_seconds = 0;
  bool frames_given = false;
  std::string movie;
  std::string dump;
  std::string dump_format = "auto";
  std::vector<std::string> dump_set;
  std::string film;
  std::vector<std::string> film_set;
  std::vector<std::string> film_load;
  std::vector<std::string> film_save;
  std::optional<std::uint64_t> dump_length;
  std::set<std::uint64_t> dump_frames;
  std::optional<emu::VideoView::Area> dump_crop;
  std::string ffmpeg;
  std::string video_args;
  std::string audio_args;
  std::string firmware_dir;
  std::string screen_artwork_dir;
  std::string pack_dir;
  std::string artwork_dir;
  std::string output;  // tape-to-disk: the disk to write
  std::vector<std::string> ml_tapes;  // snapshot-to-disk --tape (each side, in order): a multi-load game's tape
  int ml_tape_side = 0;               // snapshot-to-disk --tape-side
  std::string loading_screen;         // snapshot-to-disk --screen
  int ml_tape_block = 0;        // snapshot-to-disk --tape-block
  bool ml_35 = false;           // snapshot-to-disk --drive 3.5
  std::vector<std::string> positional;  // jukebox: the action and its files
  bool update = false;                  // test-rom: write the digests
  std::string pictures;                 // test-rom: where the last frames go
  int track = 0;                        // jukebox render --track (1-based; 0: every track)
  std::uint64_t seconds = 0;            // jukebox render --seconds (0: the track's own length)
  std::uint64_t tunes = 1;              // jukebox rip --tunes (0: as many as play in --frames)
  std::optional<std::uint64_t> from;    // disassemble --from (hex)
  std::optional<std::uint64_t> to;      // disassemble --to (hex, inclusive)
};

std::uint64_t parse_u64(std::string_view option, std::string_view text) {
  std::uint64_t v = 0;
  const auto* end = text.data() + text.size();
  const auto [ptr, ec] = std::from_chars(text.data(), end, v);
  if (ec != std::errc{} || ptr != end) {
    throw UsageError{std::string(option) + " expects a non-negative integer"};
  }
  return v;
}

Args parse_args(int argc, char** argv) {
  Args args;
  if (argc < 2) {
    throw UsageError{"no command given"};
  }
  args.command = argv[1];
  for (int i = 2; i < argc; ++i) {
    const std::string_view opt = argv[i];
    auto value = [&]() -> std::string_view {
      if (i + 1 >= argc) {
        throw UsageError{std::string(opt) + " needs a value"};
      }
      return argv[++i];
    };
    if (opt == "--checksums") {
      args.checksums = true;
      continue;
    }
    if (opt == "--find") {
      args.find = value();
      continue;
    }
    if (opt == "--markdown") {
      args.markdown = true;
    } else if (opt == "--core") {
      args.core = value();
    } else if (opt == "--sync") {
      args.sync.emplace_back(value());
    } else if (opt == "--setting") {
      args.settings.emplace_back(value());
    } else if (opt == "--frames") {
      args.frames = parse_u64(opt, value());
      args.frames_given = true;
    } else if (opt == "--script") {
      args.script = value();
    } else if (opt == "--userdata") {
      args.userdata.emplace_back(value());
    } else if (opt == "--speed-from") {
      args.speed_from = parse_u64(opt, value());
    } else if (opt == "--rewind") {
      args.rewind = true;
    } else if (opt == "--look-ahead") {
      args.look_ahead = static_cast<int>(parse_u64(opt, value()));
    } else if (opt == "--game") {
      args.game.emplace_back(value());
    } else if (opt == "--type") {
      args.type = value();
      for (auto at = args.type->find("\\n"); at != std::string::npos; at = args.type->find("\\n", at)) {
        args.type->replace(at, 2, "\n");
      }
    } else if (opt == "--media") {
      args.media.emplace_back(value());
    } else if (opt == "--image-changes") {
      const auto what = value();
      if (what != "keep" && what != "write") {
        throw UsageError{"--image-changes is keep or write"};
      }
      args.image_changes = {true, what == "write"};
    } else if (opt == "--address") {
      args.address = value();
    } else if (opt == "--port") {
      args.port = static_cast<std::uint16_t>(parse_u64(opt, value()));
    } else if (opt == "--watchdog") {
      args.watchdog_seconds = parse_u64(opt, value());
    } else if (opt == "--input-seed") {
      args.input_seed = parse_u64(opt, value());
    } else if (opt == "--record") {
      args.record_path = value();
    } else if (opt == "--state-text") {
      args.state_text_path = value();
    } else if (opt == "--save-state") {
      args.save_state_path = value();
    } else if (opt == "--save-ram") {
      args.save_ram_path = value();
    } else if (opt == "--printer") {
      args.printer_path = value();
    } else if (opt == "--midi") {
      args.midi_path = value();
    } else if (opt == "--vgm") {
      args.vgm_path = value();
    } else if (opt == "--vgm-mode") {
      args.vgm_mode = value();
      if (args.vgm_mode != "whole" && args.vgm_mode != "rip") {
        throw UsageError{"--vgm-mode expects whole or rip"};
      }
    } else if (opt == "--tape") {
      args.ml_tapes.emplace_back(value());
    } else if (opt == "--screen") {
      args.loading_screen = value();
    } else if (opt == "--tape-side") {
      args.ml_tape_side = std::stoi(std::string(value()));
    } else if (opt == "--tape-block") {
      args.ml_tape_block = std::stoi(std::string(value()));
    } else if (opt == "--drive") {
      const std::string d(value());
      if (d != "3" && d != "3.5") {
        throw UsageError{"--drive is 3 or 3.5"};
      }
      args.ml_35 = d == "3.5";
    } else if (opt == "--save-snapshot") {
      args.save_snapshot_path = value();
    } else if (opt == "--save-card") {
      args.save_card = value();
    } else if (opt == "--trace") {
      args.trace_path = value();
    } else if (opt == "--update" && args.command == "test-rom") {
      args.update = true;
    } else if (opt == "--pictures" && args.command == "test-rom") {
      args.pictures = value();
    } else if (opt == "--firmware-dir") {
      args.firmware_dir = value();
    } else if (opt == "--screen-artwork-dir") {
      args.screen_artwork_dir = value();
    } else if (opt == "--pack" && args.command == "screen-artwork") {
      args.pack_dir = value();
    } else if (opt == "--dump-type") {
      args.dump_set.push_back("writer=" + std::string(value()));
    } else if (opt == "--dump-set") {
      args.dump_set.emplace_back(value());
    } else if (opt == "--film") {
      args.film = value();
    } else if (opt == "--film-set") {
      args.film_set.emplace_back(value());
    } else if (opt == "--film-load") {
      args.film_load.emplace_back(value());
    } else if (opt == "--film-save") {
      args.film_save.emplace_back(value());
    } else if (opt == "--dump-length") {
      args.dump_length = parse_u64(opt, value());
    } else if (opt == "--dump-frames") {
      std::istringstream list{std::string(value())};
      for (std::string number; std::getline(list, number, ',');) {
        args.dump_frames.insert(parse_u64(opt, number));
      }
    } else if (opt == "--dump" || opt == "--dump-name") {
      args.dump = value();
    } else if (opt == "--dump-crop") {
      // WxH+X+Y, in the picture's pixels
      const std::string text(value());
      emu::VideoView::Area a;
      int used = 0;
      if (std::sscanf(text.c_str(), "%dx%d+%d+%d%n", &a.w, &a.h, &a.x, &a.y, &used) != 4 ||
          used != static_cast<int>(text.size()) || a.w <= 0 || a.h <= 0 || a.x < 0 || a.y < 0) {
        throw UsageError{"--dump-crop expects WxH+X+Y"};
      }
      args.dump_crop = a;
    } else if (opt == "--dump-format") {
      args.dump_format = value();
    } else if (opt == "--ffmpeg") {
      args.ffmpeg = value();
    } else if (opt == "--video-args") {
      args.video_args = value();
    } else if (opt == "--audio-args") {
      args.audio_args = value();
    } else if (opt == "--artwork-dir") {
      args.artwork_dir = value();
    } else if (opt == "--track") {
      args.track = static_cast<int>(parse_u64(opt, value()));
    } else if (opt == "--seconds") {
      args.seconds = parse_u64(opt, value());
    } else if (opt == "--tunes") {
      args.tunes = parse_u64(opt, value());
    } else if (opt == "--from" || opt == "--to") {
      const auto text = value();
      std::string_view s = text;
      if (s.starts_with("0x") || s.starts_with("0X")) {
        s.remove_prefix(2);
      } else if (s.starts_with("$") || s.starts_with("&")) {
        s.remove_prefix(1);
      }
      std::uint64_t v = 0;
      const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), v, 16);
      if (s.empty() || ec != std::errc{} || ptr != s.data() + s.size()) {
        throw UsageError{std::string(opt) + " expects a hexadecimal address"};
      }
      (opt == "--from" ? args.from : args.to) = v;
    } else if ((args.command == "jukebox" || args.command == "shelf" || args.command == "test-rom" ||
                args.command == "catalogue" || args.command == "chapters") &&
               !opt.starts_with("--")) {
      args.positional.emplace_back(opt);
    } else if ((args.command == "tape-to-disk" || args.command == "snapshot-to-disk" || args.command == "tape-screen" ||
                args.command == "syncless-export") &&
               !args.movie.empty() && args.output.empty() && !opt.starts_with("--")) {
      args.output = opt;
    } else if ((args.command == "play" || args.command == "artwork" || args.command == "disk-info" ||
                args.command == "tape-to-disk" || args.command == "snapshot-to-disk" || args.command == "tape-screen" ||
                args.command == "syncless-export" || args.command == "startup-screen") &&
               args.movie.empty() && !opt.starts_with("--")) {
      args.movie = opt;
    } else {
      throw UsageError{"unknown option " + std::string(opt)};
    }
  }
  return args;
}

std::filesystem::path g_exe_dir;

host::FirmwareManager make_firmware(const Args& args) {
  std::filesystem::path user = args.firmware_dir;
  if (user.empty()) {
    if (const char* env = std::getenv("VITRINE_FIRMWARE")) {
      user = env;
    }
  }
  return host::FirmwareManager(user, host::default_bundled_firmware_dir(g_exe_dir), args.screen_artwork_dir);
}

// Session options for a core: its firmware resolved through `fw` (which must outlive the session).
host::SessionOptions session_options(const emu::CoreFactory& factory, host::FirmwareManager& fw) {
  host::SessionOptions o;
  o.firmware = fw.provider(factory);
  o.message = [](std::string_view m) { std::fprintf(stderr, "%.*s\n", static_cast<int>(m.size()), m.data()); };
  return o;
}

// The CPU trace, while the returned logger lives (none without --trace).
std::unique_ptr<host::TraceLogger> make_trace(const Args& args, host::Session& session) {
  if (args.trace_path.empty()) {
    return nullptr;
  }
  return std::make_unique<host::TraceLogger>(session.core(), args.trace_path);
}

int cmd_artwork(const Args& args) {
  if (args.movie.empty()) {
    throw UsageError{"artwork needs a tape or disk file"};
  }
  const auto data = host::read_file(args.movie);
  const auto md5 = md5_hex(data);
  const std::filesystem::path dir =
      args.artwork_dir.empty() ? g_exe_dir / "userdata" / "artwork" : std::filesystem::path(args.artwork_dir);  // as the GUI
  host::ArtworkService service(dir, std::string("Vitrine/") + version::kString + " (vitrine-cli)");
  service.request(md5);
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
  while (service.status(md5) == host::ArtworkService::Status::Pending && std::chrono::steady_clock::now() < deadline) {
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  std::printf("md5         %s\n", md5.c_str());
  const auto status = service.status(md5);
  if (status == host::ArtworkService::Status::NotFound) {
    std::printf("not in the database\n");
    return kExitCheckFailed;
  }
  const auto art = service.artwork(md5);
  if (!art) {
    std::printf("lookup failed (offline?)\n");
    return kExitError;
  }
  std::printf("title       %s (%s, %d)\n", art->title.c_str(), art->publisher.c_str(), art->year);
  std::printf("inlay       %s\n", art->inlay.empty() ? "-" : art->inlay.string().c_str());
  for (const auto& scan : art->media_scans) {
    const auto shape = host::scan_shape(scan);
    std::printf("media scan  %s (%dx%d, %s)\n", scan.file.string().c_str(), scan.width, scan.height,
                !shape ? "?" : *shape == host::MediaShape::Disk ? "disk" : "cassette");
  }
  return kExitOk;
}

// A disk image read as a drive would: geometry, the tracks that are not plain nine-sector tracks,
// the catalogue and the protection (devices/storage/floppy/analysis).
int cmd_disk_info(const Args& args) {
  if (args.movie.empty()) {
    throw UsageError{"disk-info needs a disk image"};
  }
  auto bytes = host::read_file(args.movie);
  std::string name = args.movie;
  // a zip: its first entry (a TOSEC zip holds the one image)
  if (host::is_archive(args.movie)) {
    const ArchiveReader zip(std::as_bytes(std::span(bytes)), args.movie);
    const auto names = zip.names();
    if (names.empty()) {
      throw std::runtime_error(args.movie + ": an empty archive");
    }
    name = names.front();
    bytes = zip.read_at(0);
  }
  const std::span<const std::uint8_t> data(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size());
  const auto lower_name = [&] {
    std::string n = name;
    std::transform(n.begin(), n.end(), n.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return n;
  }();
  if (cores::jupace::is_dti(data) || lower_name.ends_with(".dti")) {
    // a Deep Thought .dti disk: its tracks and the Deep Thought DOS catalogue
    const auto image = cores::jupace::read_dti(data);
    std::printf("format      Deep Thought disk image (.dti)\n");
    std::printf("geometry    %d tracks, %d side%s, %d-byte track blocks\n", image.tracks_per_side, image.sides,
                image.sides == 1 ? "" : "s", image.track_block_size);
    if (const auto catalogue = cores::jupace::dti_catalogue(image)) {
      std::printf("filesystem  Deep Thought DOS\n");
      std::printf("layout      %d tracks of %d bytes per track\n", catalogue->tracks, catalogue->block_length);
      std::printf("free        %lld bytes\n", static_cast<long long>(catalogue->free_bytes));
      if (!catalogue->files.empty()) {
        std::printf("\nfiles\n");
        for (const auto& file : catalogue->files) {
          std::string detail = "DICT";
          if (file.address != 0) {
            char buffer[16];
            std::snprintf(buffer, sizeof(buffer), "start &%04X", file.address);
            detail = buffer;
          }
          std::printf("  %-16s %6u  %s\n", file.name.c_str(), static_cast<unsigned>(file.length), detail.c_str());
        }
      }
    } else {
      std::printf("filesystem  (not formatted by Deep Thought DOS)\n");
    }
    return kExitOk;
  }
  if (lower_name.ends_with(".lark")) {
    // a Larken LDOS raw track image: 80 tracks of 1,984 bytes, with the directory on track 0
    if (!cores::zx81::is_larken_image(data)) {
      throw std::runtime_error(name + ": not a Larken image (expected 158,720 bytes: 80 tracks of 1,984)");
    }
    const auto directory = cores::zx81::read_larken_directory(data);
    std::printf("geometry    40 cylinders, 2 sides\n");
    std::printf("filesystem  Larken LDOS\n");
    std::printf("layout      80 tracks of 1984 bytes (24-byte header and 1960 data bytes)\n");
    std::printf("free        %d tracks (%d bytes)\n", directory.free_tracks, directory.free_tracks * 1960);
    if (!directory.files.empty()) {
      std::printf("\nfiles\n");
      for (const auto& f : directory.files) {
        std::printf("  %-16s %6d  %d block%s\n", f.name.c_str(), f.size, f.blocks, f.blocks == 1 ? "" : "s");
      }
    }
    return kExitOk;
  }
  if (lower_name.ends_with(".mdr")) {
    // a Microdrive cartridge: its catalogue, as CAT 1 lists it
    const auto cartridge = cores::zx::MicrodriveCartridge::from_mdr(data);
    const auto r = cores::zx::mdr_report(cartridge, name);
    std::printf("cartridge   %s\n", r.label.empty() ? "(unformatted)" : r.label.c_str());
    std::printf("layout      %s%s\n", r.layout.c_str(), cartridge.write_protected() ? ", write protected" : "");
    std::printf("free        %lld bytes\n", static_cast<long long>(r.free_bytes));
    if (!r.files.empty()) {
      std::printf("\nfiles\n");
      for (const auto& f : r.files) {
        std::printf("  %-16s %6lld  %s\n", f.name.c_str(), static_cast<long long>(f.size), f.detail.c_str());
      }
    }
    return kExitOk;
  }
  const bool d64_name = lower_name.size() > 4 && lower_name.compare(lower_name.size() - 4, 4, ".d64") == 0;
  const bool nib = devices::is_nib(data) || (lower_name.ends_with(".nbz") && devices::is_nbz(data));
  const bool p64 = devices::is_p64(data);
  if (nib || p64 || devices::is_g64(data) || (d64_name && devices::is_d64(data)) || devices::is_d71(data)) {
    // a Commodore GCR disk (the 1541's D64, G64, NIB or P64; the 1571's D71 or G71: its first side)
    const auto disk = nib ? devices::load_nib(data) : p64 ? devices::load_p64(data) : devices::load_gcr_disk(data);
    const auto r = devices::gcr_disk_report(disk, name);
    std::printf("geometry    %d tracks, %d side%s\n", r.cylinders, disk.double_sided ? 2 : 1,
                disk.double_sided ? "s (the first shown)" : "");
    std::printf("protection  %s\n", r.protection.empty() ? "none recognised" : r.protection.c_str());
    std::printf("filesystem  %s\n", r.filesystem.empty() ? "(not recognised)" : r.filesystem.c_str());
    std::printf("layout      %s\n", r.layout.c_str());
    if (!r.label.empty()) {
      std::printf("label       %s\n", r.label.c_str());
    }
    if (r.free_bytes >= 0) {
      std::printf("free        %lld blocks\n", static_cast<long long>(r.free_bytes / 254));
    }
    if (!r.files.empty()) {
      std::printf("\nfiles\n");
      for (const auto& f : r.files) {
        std::printf("  %-16s %6lld  %s\n", f.name.c_str(), static_cast<long long>(f.size), f.detail.c_str());
      }
    }
    std::printf("\ntracks with something unusual (I header checksum, C data checksum, N no data)\n");
    for (const auto& t : r.tracks) {
      if (!t.unusual) {
        continue;
      }
      std::printf("  %2d  %zu sectors:", t.cylinder + 1, t.sectors.size());
      for (const auto& sec : t.sectors) {
        std::string flags;
        if (sec.id_crc_error) flags += "I";
        if (sec.data_crc_error) flags += "C";
        if (sec.no_data) flags += "N";
        std::printf(" %d/%d%s%s", sec.c, sec.r, flags.empty() ? "" : ":", flags.c_str());
      }
      std::printf("\n");
    }
    return kExitOk;
  }
  // (by name: the SAM's .sbt, and the BBC's headerless .ssd/.dsd/.adf)
  const auto report = devices::analyse_disk(devices::is_sam_disk(data, name)         ? devices::load_sam_disk(data, name)
                                            : devices::is_acorn_disc_name(name)     ? devices::load_acorn_disc(name, data)
                                                                                    : devices::load_disk_image(data));
  std::printf("geometry    %d cylinders, %d side%s\n", report.cylinders, report.sides, report.sides == 1 ? "" : "s");
  std::printf("protection  %s\n", std::string(devices::disk_protection_name(report.protection)).c_str());
  std::printf("filesystem  %s\n", report.filesystem.empty() ? "(not recognised)" : report.filesystem.c_str());
  if (report.boot_sector) {
    std::printf("boots       from its boot sector (track 0, sector 1)\n");
  }
  std::printf("layout      %d sectors of %d bytes per track, mostly\n", report.usual_sectors, 128 << (report.usual_n & 7));
  if (!report.label.empty()) {
    std::printf("label       %s\n", report.label.c_str());
  }
  if (report.free_bytes >= 0) {
    std::printf("free        %dK\n", report.free_bytes / 1024);
  }
  if (!report.files.empty()) {
    std::printf("\nfiles\n");
    for (const auto& f : report.files) {
      std::string detail = f.kind;
      if (f.autostart) {
        detail += " LINE " + std::to_string(*f.autostart);
      }
      if (f.address) {
        detail += " " + std::to_string(*f.address) + "," + std::to_string(f.length);
      }
      std::printf("  %-14s %6d  %s%s%s\n", f.name.c_str(), f.size, detail.c_str(), f.system ? " (hidden)" : "",
                  f.read_only ? " (read-only)" : "");
    }
  }
  int standard = 0;
  std::printf("\ntracks that differ from that, or have deleted, damaged or weak sectors\n");
  for (const auto& t : report.tracks) {
    if (!devices::unusual(report, t)) {
      ++standard;
      continue;
    }
    std::printf("  %2d.%d  ", t.cylinder, t.side);
    if (!t.present) {
      std::printf("(not in the image)\n");
      continue;
    }
    if (t.sectors.empty()) {
      std::printf("unformatted\n");
      continue;
    }
    std::printf("%zu sectors:", t.sectors.size());
    for (const auto& sec : t.sectors) {
      std::string flags;
      if (sec.deleted) flags += "D";
      if (!sec.id_crc_ok) flags += "I";
      if (!sec.data_crc_ok) flags += "C";
      if (!sec.has_data) flags += "N";
      if (sec.weak) flags += "W";
      std::printf(" %02X/%d%s%s", sec.r, sec.n, flags.empty() ? "" : ":", flags.c_str());
    }
    std::printf("\n");
  }
  std::printf("  (%d usual tracks not listed; flags: D deleted, I ID CRC error, C data CRC error, N no data,"
              " W weak)\n",
              standard);
  return kExitOk;
}

// A +3 disk from a tape (cores/zxspectrum/tools/tape_to_disk): the plan, and the disk if it can be made.
int cmd_tape_to_disk(const Args& args) {
  if (args.movie.empty()) {
    throw UsageError{"tape-to-disk needs a tape"};
  }
  const auto bytes = host::read_file(args.movie);
  const std::span<const std::uint8_t> data(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size());
  const auto plan = cores::zx::plan_tape_to_disk(data);
  static constexpr const char* kTypes[] = {"BASIC", "Number array", "Character array", "CODE"};
  std::printf("files\n");
  for (const auto& f : plan.files) {
    std::printf("  %-10s -> %-12s %-8s %6zu  %u,%u%s\n", f.tape_name.c_str(), f.disk_name.c_str(),
                kTypes[static_cast<int>(f.type)], f.data.size(), f.param1, f.param2, f.checksum_ok ? "" : "  (bad checksum)");
  }
  if (plan.screen) {
    std::printf("loading screen: %s\n", plan.files[static_cast<std::size_t>(*plan.screen)].tape_name.c_str());
  }
  std::printf("\n");
  for (const auto& n : plan.notes) {
    std::printf("%s\n", n.c_str());
  }
  if (!plan.listing.empty()) {
    std::printf("\nDISK\n");
    for (const auto& l : plan.listing) {
      std::printf("  %s\n", l.c_str());
    }
  }
  if (!plan.standard) {
    return kExitCheckFailed;
  }
  if (!args.output.empty()) {
    const auto disk = cores::zx::make_tape_disk(plan);
    std::ofstream out(std::filesystem::path(std::u8string(args.output.begin(), args.output.end())), std::ios::binary);
    out.write(reinterpret_cast<const char*>(disk.data()), static_cast<std::streamsize>(disk.size()));
    if (!out) {
      throw std::runtime_error("could not write " + args.output);
    }
    std::printf("\nwrote %s\n", args.output.c_str());
  }
  return kExitOk;
}

// The loading screen in a tape's blocks (cores/zxspectrum/tools/tape_to_disk).
int cmd_tape_screen(const Args& args) {
  if (args.movie.empty()) {
    throw UsageError{"tape-screen needs a tape"};
  }
  const auto bytes = host::read_file(args.movie);
  const std::span<const std::uint8_t> data(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size());
  const auto found = cores::zx::find_loading_screen(data);
  if (!found) {
    std::printf("no loading screen in the tape's blocks\n");
    return kExitCheckFailed;
  }
  std::printf("loading screen in block %d\n", found->block);
  if (!args.output.empty()) {
    std::ofstream out(std::filesystem::path(std::u8string(args.output.begin(), args.output.end())), std::ios::binary);
    out.write(reinterpret_cast<const char*>(found->screen.data()), static_cast<std::streamsize>(found->screen.size()));
    if (!out) {
      throw std::runtime_error("could not write " + args.output);
    }
    std::printf("wrote %s\n", args.output.c_str());
  }
  return kExitOk;
}

// A +3 disk that restores a snapshot (cores/zxspectrum/tools/snapshot_to_disk).
int cmd_snapshot_to_disk(const Args& args) {
  if (args.movie.empty()) {
    throw UsageError{"snapshot-to-disk needs a snapshot"};
  }
  const auto bytes = host::read_file(args.movie);
  const std::vector<std::uint8_t> data(reinterpret_cast<const std::uint8_t*>(bytes.data()),
                                       reinterpret_cast<const std::uint8_t*>(bytes.data()) + bytes.size());
  const auto snapshot = cores::zx::read_any_snapshot(data, args.movie);
  std::vector<std::uint8_t> loading_screen;
  if (!args.loading_screen.empty()) {
    const auto raw = host::read_file(args.loading_screen);
    loading_screen.assign(reinterpret_cast<const std::uint8_t*>(raw.data()),
                          reinterpret_cast<const std::uint8_t*>(raw.data()) + raw.size());
    if (loading_screen.size() != 6912) {
      throw UsageError{"--screen needs a 6912-byte screen"};
    }
  }
  if (!args.ml_tapes.empty()) {
    const auto read = [](const std::string& path) {
      const auto raw = host::read_file(path);
      return std::vector<std::uint8_t>(reinterpret_cast<const std::uint8_t*>(raw.data()),
                                       reinterpret_cast<const std::uint8_t*>(raw.data()) + raw.size());
    };
    const auto first = read(args.ml_tapes[0]);
    const std::span<const std::uint8_t> tape(first);
    cores::zx::MultiloadOptions options;
    options.three_and_a_half = args.ml_35;
    options.tape_block = args.ml_tape_block;
    for (std::size_t i = 1; i < args.ml_tapes.size(); ++i) {
      options.more_sides.push_back(read(args.ml_tapes[i]));
    }
    options.tape_side = args.ml_tape_side;
    options.loading_screen = loading_screen;
    const auto ml = cores::zx::plan_multiload(snapshot, tape, options);
    std::printf("%d ROM blocks on the tape\n", ml.blocks);
    for (const auto& n : ml.notes) {
      std::printf("%s\n", n.c_str());
    }
    if (!ml.possible) {
      return kExitCheckFailed;
    }
    std::printf("the disk routine at %d\n", ml.routine_address);
    if (!args.output.empty()) {
      const auto disks = cores::zx::make_multiload_disks(snapshot, tape, options);
      const std::filesystem::path out_path(std::u8string(args.output.begin(), args.output.end()));
      for (std::size_t i = 0; i < disks.size(); ++i) {
        auto path = out_path;
        if (disks.size() > 1) {
          path = out_path.parent_path() / (out_path.stem().u8string() + u8"-" +
                                           std::u8string(reinterpret_cast<const char8_t*>(std::to_string(i + 1).c_str())) +
                                           out_path.extension().u8string());
        }
        std::ofstream out(path, std::ios::binary);
        out.write(reinterpret_cast<const char*>(disks[i].data()), static_cast<std::streamsize>(disks[i].size()));
        if (!out) {
          throw std::runtime_error("could not write the disk");
        }
        const auto shown = path.u8string();
        std::printf("wrote %s\n", std::string(shown.begin(), shown.end()).c_str());
      }
    }
    return kExitOk;
  }
  const auto plan = cores::zx::plan_snapshot_disk(snapshot);
  for (const auto& n : plan.notes) {
    std::printf("%s\n", n.c_str());
  }
  if (!plan.possible) {
    return kExitCheckFailed;
  }
  if (!args.output.empty()) {
    cores::zx::SnapshotDiskExtras extras;
    extras.loading_screen = loading_screen;
    const auto disk = cores::zx::make_snapshot_disk(snapshot, extras);
    std::ofstream out(std::filesystem::path(std::u8string(args.output.begin(), args.output.end())), std::ios::binary);
    out.write(reinterpret_cast<const char*>(disk.data()), static_cast<std::streamsize>(disk.size()));
    if (!out) {
      throw std::runtime_error("could not write " + args.output);
    }
    std::printf("\nwrote %s\n", args.output.c_str());
  }
  return kExitOk;
}

// The firmware page (docs/firmware.md): every core's declared firmware, whether it is required, its known dumps,
// and whether Vitrine ships it (resolved from the bundled directory alone).
int cmd_firmware_markdown(const Args& args) {
  host::FirmwareManager bundled({}, host::default_bundled_firmware_dir(g_exe_dir));
  const auto status_name = [](emu::KnownDump::Status status) {
    switch (status) {
    case emu::KnownDump::Status::Ideal:
      return "ideal";
    case emu::KnownDump::Status::Acceptable:
      return "acceptable";
    case emu::KnownDump::Status::Bad:
      return "bad";
    }
    return "";
  };
  for (const auto* f : cores::all_cores()) {
    if (!args.core.empty() && f->info().id != args.core) {
      continue;
    }
    const auto requirements = f->firmware();
    if (requirements.empty()) {
      continue;
    }
    std::printf("\n## %s (`%s`)\n\n", f->info().name.c_str(), f->info().id.c_str());
    std::printf("| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |\n");
    std::printf("|---|---|---|---|---|\n");
    for (const auto& req : requirements) {
      const auto r = bundled.resolve(req);
      std::string dumps;
      for (const auto& d : req.known_dumps) {
        if (!dumps.empty()) {
          dumps += "<br>";
        }
        const auto crc = host::known_sums(d.sha1).crc32;
        dumps += "`" + d.label + "`, " + std::to_string(d.size) + ", `" + d.sha1 + "`, " +
                 (crc.empty() ? "" : "`" + crc + "`, ") + status_name(d.status);
      }
      std::printf("| `%s` | %s | %s | %s | %s |\n", req.id.c_str(), req.description.c_str(),
                  req.required ? "**required**" : "optional", r.found() ? "yes" : "no", dumps.c_str());
    }
  }
  return kExitOk;
}

// Every known dump with its checksums, or the ones that `--find` names.
int cmd_firmware_checksums(const Args& args) {
  std::string wanted = args.find;
  std::error_code error;
  if (const std::filesystem::path file(std::u8string(wanted.begin(), wanted.end()));
      !wanted.empty() && std::filesystem::is_regular_file(file, error)) {
    const auto files = host::file_sums(wanted);
    if (files.size() > 1) {
      throw std::invalid_argument("that archive has several files: name one, as \"" + wanted + "|" + files[0].name +
                                  "\"");
    }
    wanted = files.front().sums.sha1;
  } else if (wanted.find('|') != std::string::npos) {
    wanted = host::file_sums(wanted).front().sums.sha1;
  }
  bool any = false;
  for (const auto* f : cores::all_cores()) {
    if (!args.core.empty() && f->info().id != args.core) {
      continue;
    }
    for (const auto& req : f->firmware()) {
      for (const auto& dump : req.known_dumps) {
        const auto sums = host::known_sums(dump.sha1);
        if (!wanted.empty() && !sums.has(wanted)) {
          continue;
        }
        any = true;
        std::printf("%s: %s, %s, %llu bytes\n", f->info().id.c_str(), req.description.c_str(), dump.label.c_str(),
                    static_cast<unsigned long long>(dump.size));
        for (const auto& [name, sum] : host::named_sums(sums)) {
          std::printf("  %-8s %s\n", name.c_str(), sum.empty() ? "not known" : sum.c_str());
        }
      }
    }
  }
  if (!any) {
    std::printf("No firmware that Vitrine knows has the checksum %s.\n", wanted.c_str());
  }
  return any ? kExitOk : kExitCheckFailed;
}

int cmd_firmware(const Args& args) {
  if (args.markdown) {
    return cmd_firmware_markdown(args);
  }
  if (args.checksums || !args.find.empty()) {
    return cmd_firmware_checksums(args);
  }
  auto fw = make_firmware(args);
  bool missing = false;
  for (const auto* f : cores::all_cores()) {
    if (!args.core.empty() && f->info().id != args.core) {
      continue;
    }
    const auto requirements = f->firmware();
    const auto results = fw.resolve_all(requirements);
    for (std::size_t i = 0; i < requirements.size(); ++i) {
      const auto& req = requirements[i];
      const auto& r = results[i];
      missing = missing || (req.required && !r.found());
      std::printf("%-12s %s\n", f->info().id.c_str(), host::describe(req, r).c_str());
    }
  }
  return missing ? kExitCheckFailed : kExitOk;
}

int cmd_screen_artwork(const Args& args) {
  auto fw = make_firmware(args);
  const host::ArtworkFiles& files = fw.artwork();
  for (const auto* core : cores::all_cores()) {
    const auto games = core->artwork();
    if (games.empty() || (!args.core.empty() && core->info().id != args.core)) {
      continue;
    }
    if (!args.pack_dir.empty()) {
      const auto count = host::pack_artwork(files, games, std::filesystem::path(args.pack_dir) / core->info().id);
      std::printf("%s: %zu of %zu games\n", core->info().id.c_str(), count, games.size());
      continue;
    }
    const auto matches = files.find(games);
    for (std::size_t at = 0; at < games.size(); ++at) {
      const std::string file = games[at].set.empty() ? games[at].id : games[at].set;
      std::printf("%-12s %-14s %s: %s\n", core->info().id.c_str(), games[at].id.c_str(), games[at].title.c_str(),
                  host::describe(matches[at], file + ".zip").c_str());
    }
  }
  return kExitOk;
}

const emu::CoreFactory& require_core(const Args& args) {
  if (args.core.empty()) {
    throw UsageError{"--core is required (see list-cores)"};
  }
  const auto* factory = cores::find_core(args.core);
  if (factory == nullptr) {
    throw UsageError{"unknown core '" + args.core + "' (see list-cores)"};
  }
  return *factory;
}

emu::SettingsValues make_values(const emu::SettingsSchema& schema, const std::vector<std::string>& assignments) {
  emu::SettingsValues values(schema);
  for (const auto& a : assignments) {
    values.set_assignment(a);
  }
  return values;
}

// The sync settings: the defaults, the model's own defaults (e.g. its joysticks), then --sync's.
emu::SettingsValues make_sync(const emu::CoreFactory& factory, const std::vector<std::string>& assignments) {
  auto values = make_values(factory.sync_schema(), assignments);
  std::vector<std::string> given;
  for (const auto& a : assignments) {
    given.push_back(a.substr(0, a.find('=')));
  }
  host::apply_model_defaults(factory, values, given);
  return values;
}

void write_file(const std::string& path, const std::string& content) {
  std::ofstream out(path, std::ios::binary);
  out << content;
  if (!out) {
    throw std::runtime_error("could not write " + path);
  }
}

std::string describe_field(const emu::SettingField& field) {
  std::string allowed;
  switch (field.type) {
  case emu::SettingType::Bool: allowed = "true|false"; break;
  case emu::SettingType::Int: allowed = std::to_string(field.min) + ".." + std::to_string(field.max); break;
  case emu::SettingType::Enum:
    for (const auto& o : field.options) {
      allowed += allowed.empty() ? o.value : "|" + o.value;
    }
    break;
  case emu::SettingType::String: allowed = "text"; break;
  }
  const std::string def = std::visit(
      [](const auto& v) -> std::string {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, bool>) {
          return v ? "true" : "false";
        } else if constexpr (std::is_same_v<T, std::int64_t>) {
          return std::to_string(v);
        } else {
          return v;
        }
      },
      field.default_value);
  return field.key + "=" + allowed + " (default " + def + ")";
}

void list_schema(const char* option, const emu::SettingsSchema& schema) {
  for (const auto& field : schema.fields()) {
    std::printf("    %s %-40s %s\n", option, describe_field(field).c_str(), field.label.c_str());
  }
}

int cmd_list_cores() {
  for (const auto* f : cores::all_cores()) {
    const auto& info = f->info();
    std::printf("%s  -  %s\n  %s\n", info.id.c_str(), info.system.c_str(), info.description.c_str());
    if (!f->parts().empty()) {
      const auto* field = host::model_field(*f);
      for (const auto& model : field != nullptr ? field->options : std::vector<emu::SettingOption>{{"", ""}}) {
        std::printf("    parts     %s: %s\n", model.value.c_str(), host::parts_text(host::model_parts(*f, model.value)).c_str());
      }
    }
    list_schema("--sync   ", f->sync_schema());
    list_schema("--setting", f->settings_schema());
  }
  return kExitOk;
}

// Kills the process if no frame completes for the given time: a hung core must not hang a test run
// (BizHawk needs an external script for this).
class Watchdog {
public:
  explicit Watchdog(std::uint64_t seconds) : seconds_(seconds) {
    if (seconds_ == 0) {
      return;
    }
    thread_ = std::thread([this] {
      auto last = progress_.load();
      auto since = std::chrono::steady_clock::now();
      while (!stop_) {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        const auto now = progress_.load();
        if (now != last) {
          last = now;
          since = std::chrono::steady_clock::now();
        } else if (idle_allowed_) {
          since = std::chrono::steady_clock::now();
        } else if (std::chrono::steady_clock::now() - since > std::chrono::seconds(seconds_)) {
          std::fprintf(stderr, "vitrine-cli: watchdog: no frame completed in %llu s\n",
                       static_cast<unsigned long long>(seconds_));
          std::fflush(stderr);
          std::_Exit(kExitWatchdog);
        }
      }
    });
  }
  ~Watchdog() {
    stop_ = true;
    if (thread_.joinable()) {
      thread_.join();
    }
  }
  void tick() { ++progress_; }
  // While waiting for a remote client, idleness is not a hang.
  void set_idle_allowed(bool allowed) { idle_allowed_ = allowed; }

private:
  std::uint64_t seconds_;
  std::atomic<std::uint64_t> progress_{0};
  std::atomic<bool> idle_allowed_{false};
  std::atomic<bool> stop_{false};
  std::thread thread_;
};

// --image-changes: what the machine wrote to its large images, saved however the run ends.
struct ImageChangesAtEnd {
  host::Session& session;
  ~ImageChangesAtEnd() {
    session.save_image_changes(true);
    session.write_images();
  }
};

// A slot by its number, from 0, or by its id ("cdrom").
std::size_t media_slot(const emu::MediaBay& bay, std::string_view name) {
  const auto slots = bay.slots();
  const auto at = std::ranges::find(slots, name, [](const emu::MediaSlot& slot) { return std::string_view(slot.id); });
  if (at != slots.end()) {
    return static_cast<std::size_t>(at - slots.begin());
  }
  if (name.empty() || name.find_first_not_of("0123456789") != std::string_view::npos) {
    std::string known;
    for (const auto& slot : slots) {
      known += (known.empty() ? "" : ", ") + std::string(slot.id);
    }
    throw UsageError{"no slot \"" + std::string(name) + "\"; this machine has " + known};
  }
  return static_cast<std::size_t>(parse_u64("--media", name));
}

void insert_media(host::Session& session, const std::vector<std::string>& media) {
  for (const auto& m : media) {
    const auto eq = m.find('=');
    if (eq == std::string::npos) {
      throw UsageError{"--media expects slot=path"};
    }
    const std::filesystem::path path = m.substr(eq + 1);
    auto* bay = session.core().service<emu::MediaBay>();
    if (bay == nullptr) {
      throw std::runtime_error("this machine has no media slots");
    }
    const std::size_t slot = media_slot(*bay, std::string_view(m).substr(0, eq));
    // the first medium for a slot goes in; the rest (more --media, or a zip's others) queue behind it
    for (auto& f : host::read_media_files(path, *bay, slot)) {
      if (bay->queue(slot).empty()) {
        session.insert_media(slot, std::move(f));
      } else {
        session.add_media(slot, std::move(f));
      }
    }
  }
}

std::filesystem::path ffmpeg_folder() { return g_exe_dir / "userdata" / "ffmpeg"; }

std::string ffmpeg_path(const Args& args) {
  return args.ffmpeg.empty() ? host::find_ffmpeg(ffmpeg_folder()) : args.ffmpeg;
}

host::DumpSettings make_dump_settings(const Args& args) {
  emu::SettingsValues values(host::dump_schema());
  for (const auto& assignment : args.dump_set) {
    values.set_assignment(assignment);
  }
  auto settings = host::dump_settings(values);
  if (settings.capture_osd || settings.crop) {
    throw UsageError{
        "capture_osd and crop follow the window, which vitrine-cli hasn't got (--dump-crop names an area)"};
  }
  return settings;
}

// `movie`: the one being played, for the writers that keep its details.
std::unique_ptr<host::AvDumper> make_dumper(const Args& args, const std::optional<host::DumpMovie>& movie = {}) {
  if (args.dump.empty()) {
    return nullptr;
  }
  const std::filesystem::path path = args.dump;
  if (!args.dump_set.empty()) {
    const auto settings = make_dump_settings(args);
    return std::make_unique<host::AvDumper>(host::make_dump_writer(settings, path, ffmpeg_path(args), movie),
                                            settings.dumper_options());
  }
  std::string format = args.dump_format;
  if (format == "auto") {
    const auto ext = path.extension().string();
    format = ext == ".wav" ? "wav" : ext == ".png" ? "png" : "ffmpeg";
  }
  if (format == "wav") {
    return std::make_unique<host::AvDumper>(host::make_wav_writer(path));
  }
  if (format == "png") {
    return std::make_unique<host::AvDumper>(host::make_png_sequence_writer(path));
  }
  if (format != "ffmpeg") {
    throw UsageError{"--dump-format expects auto, ffmpeg, png or wav"};
  }
  const std::string ffmpeg = ffmpeg_path(args);
  if (ffmpeg.empty()) {
    throw std::runtime_error("ffmpeg was not found (use get-ffmpeg or --ffmpeg, or dump .png or .wav)");
  }
  return std::make_unique<host::AvDumper>(host::make_ffmpeg_writer(
      path, ffmpeg,
      (args.video_args.empty() ? std::string(host::kHighQualityVideo) : args.video_args) + " " +
          (args.audio_args.empty() ? std::string(host::kLosslessSound) : args.audio_args),
      movie ? movie->chapters : std::vector<host::VideoChapter>{}));
}

// The machine's picture filmed again, if --film asks for it.
std::function<emu::VideoView(const emu::VideoView&)> make_film(const Args& args, const host::Session& session) {
  if (args.film.empty() && args.film_set.empty() && args.film_load.empty() && args.film_save.empty()) {
    return {};
  }
  const auto* preset = host::find_film_preset(args.film.empty() ? "monitor" : args.film);
  if (preset == nullptr) {
    throw UsageError{"--film expects clean, monitor, monitor4k, case, sharp4k or vertical"};
  }
  auto values = host::film_values(preset->look);
  std::optional<emu::SettingsValues> saved;
  for (const auto& load : args.film_load) {
    const auto eq = load.find('=');
    if (eq == std::string::npos || eq == 0 || eq + 1 == load.size()) {
      throw UsageError{"--film-load expects name=FILE"};
    }
    saved = host::load_film_look(load.substr(eq + 1), load.substr(0, eq));
  }
  values = host::merge_film_values(values, saved.has_value() ? &*saved : nullptr, args.film_set);
  const auto look = host::film_look(values);
  for (const auto& save : args.film_save) {
    const auto eq = save.find('=');
    if (eq == std::string::npos || eq == 0 || eq + 1 == save.size()) {
      throw UsageError{"--film-save expects name=FILE"};
    }
    host::save_film_look(save.substr(eq + 1), save.substr(0, eq), values);
  }
  if (!look.filmed || args.dump.empty()) {
    return {};
  }
#ifdef VITRINE_CLI_FILM
  struct Film {
    frontend::FilmDevice device;
    frontend::FilmedPicture picture{device.get(), frontend::find_ui_dir(), false};
  };
  const auto film = std::make_shared<Film>();
  film->picture.set_look(
      look, frontend::machine_monitor(session.factory().info().id, session.sync_settings(), session.settings()),
      frontend::machine_screen(session.factory(), session.sync_settings()));
  return [film](const emu::VideoView& video) { return film->picture.film(video); };
#else
  (void)session;
  throw std::runtime_error("this vitrine-cli was built without the window's drawing: --film isn't in it");
#endif
}

// `crop` follows the picture as the window's would (each frame, dumped or not), for finish_dump to report.
void dump_frame(host::AvDumper* dumper, host::Session& session, const Args& args, host::PictureCrop& crop,
                const std::function<emu::VideoView(const emu::VideoView&)>& film = {}) {
  if (dumper == nullptr) {
    return;
  }
  (void)crop.frame(session.core().video());
  const auto number = session.core().counters().frame;
  if ((args.dump_length && dumper->frames_added() >= *args.dump_length) ||
      (!args.dump_frames.empty() && !args.dump_frames.contains(number))) {
    return;
  }
  const auto whole = session.core().video();
  const auto video = args.dump_crop ? host::crop_view(whole, *args.dump_crop) : whole;
  dumper->add(film ? film(video) : video, session.audio(),
              session.core().refresh_rate(), number);
}

int cmd_dump_settings() {
  std::printf("writers (writer=ID):\n");
  for (const auto& w : host::video_writers()) {
    std::printf("  %-14s %s. %s\n", std::string(w.id).c_str(), std::string(w.name).c_str(),
                std::string(w.description).c_str());
  }
  std::printf("\nffmpeg formats (ffmpeg_format=NAME):\n");
  for (const auto& p : host::ffmpeg_presets()) {
    std::printf("  %s%s: %s\n      %s\n", std::string(p.name).c_str(), p.vitrine ? " (Vitrine's)" : "",
                std::string(p.description).c_str(), std::string(p.command).c_str());
  }
  std::printf("\nsettings:\n");
  const emu::SettingsValues defaults(host::dump_schema());
  for (const auto& field : host::dump_schema().fields()) {
    std::string value;
    if (field.type == emu::SettingType::Bool) {
      value = defaults.get_bool(field.key) ? "true" : "false";
    } else if (field.type == emu::SettingType::Int) {
      value = std::to_string(defaults.get_int(field.key));
    } else {
      value = defaults.get_string(field.key);
    }
    std::printf("  %s=%s\n      %s\n", field.key.c_str(), value.c_str(), field.description.c_str());
  }
  return kExitOk;
}

int cmd_syncless_export(const Args& args) {
  if (args.movie.empty() || args.output.empty()) {
    throw UsageError{"syncless-export <name.syncless.txt> <video>"};
  }
  const auto frames = host::export_syncless(args.movie, make_dump_settings(args), args.output, ffmpeg_path(args));
  std::printf("exported    %s: %llu video frames\n", args.output.c_str(), static_cast<unsigned long long>(frames));
  return kExitOk;
}

int cmd_get_ffmpeg() {
  const auto folder = ffmpeg_folder();
  std::printf("downloading ffmpeg (%d MB) from %s\n", host::kFfmpegDownloadMegabytes, host::kFfmpegDownloadSite);
  host::download_ffmpeg(folder);
  std::printf("installed   %s\n", folder.string().c_str());
  return kExitOk;
}

void finish_dump(host::AvDumper* dumper, const Args& args, const host::PictureCrop& crop) {
  if (dumper == nullptr) {
    return;
  }
  dumper->finish();
  std::printf("dumped      %s: %llu video frames (%llu duplicated, %llu dropped)\n", args.dump.c_str(),
              static_cast<unsigned long long>(dumper->frames_written()),
              static_cast<unsigned long long>(dumper->frames_duplicated()),
              static_cast<unsigned long long>(dumper->frames_dropped()));
  if (const auto& area = crop.current()) {
    // What the window would crop to now, to give to a second run.
    std::printf("picture     --dump-crop %dx%d+%d+%d leaves out the borders\n", area->w, area->h, area->x, area->y);
  }
}

int cmd_run_script(const Args& args, host::Session& session, Watchdog& watchdog, host::AvDumper* dumper,
                   host::PictureCrop& crop, host::Typist& typist) {
  host::InputChain input(session.controller());
  automation::Api api(session, input);
  automation::LuaHost lua(api, [](std::string_view line) { std::printf("%.*s\n", static_cast<int>(line.size()), line.data()); });
  for (const auto& kv : args.userdata) {
    const auto eq = kv.find('=');
    lua.set_userdata(kv.substr(0, eq), eq == std::string::npos ? "" : kv.substr(eq + 1));
  }
  lua.start(args.script);
  const std::uint64_t limit = args.frames_given ? args.frames : ~std::uint64_t{0};
  std::uint64_t frames = 0;
  while (lua.running() && frames < limit) {
    lua.tick();
    if (!lua.running()) {
      break;
    }
    lua.before_frame();
    for (const auto key : typist.next_frame()) {
      input.override_button(key, true);
    }
    for (const auto& axis : typist.moved()) {
      input.override_axis(axis.index, axis.value);
    }
    session.run_frame(input.latch_overrides_only());
    dump_frame(dumper, session, args, crop);
    watchdog.tick();
    ++frames;
    lua.after_frame();
  }
  std::fflush(stdout);
  return lua.exit_code().value_or(kExitOk);
}

int cmd_serve(const Args& args) {
  const auto& factory = require_core(args);
  auto fw = make_firmware(args);
  host::Session session(factory, make_sync(factory, args.sync),
                        make_values(factory.settings_schema(), args.settings), session_options(factory, fw));
  insert_media(session, args.media);
  if (!args.game.empty()) {
    const std::vector<std::filesystem::path> files(args.game.begin(), args.game.end());
    (void)host::insert_game(session, files);
  }
  host::InputChain input(session.controller());
  automation::Api api(session, input);
  automation::RemoteServer server(args.address, args.port);
  Watchdog watchdog(args.watchdog_seconds);
  std::printf("listening %s:%u\n", args.address.c_str(), static_cast<unsigned>(server.port()));
  std::fflush(stdout);

  std::optional<int> exit_code;
  const automation::RemoteHost remote{
      [&](std::uint64_t count) {
        watchdog.set_idle_allowed(false);
        for (std::uint64_t i = 0; i < count; ++i) {
          session.run_frame(input.latch_overrides_only());
          watchdog.tick();
        }
        watchdog.set_idle_allowed(true);
        return session.digest();
      },
      [&](int code) { exit_code = code; },
  };
  watchdog.set_idle_allowed(true);
  while (!exit_code) {
    if (auto request = server.next(250)) {
      server.respond(automation::dispatch(*request, api, remote));
    }
  }
  return *exit_code;
}

// --save-snapshot: one more frame, to reach an instruction boundary, then the core's snapshot file.
void save_snapshot(host::Session& session, const std::string& path) {
  if (path.empty()) {
    return;
  }
  auto* exporter = session.core().service<emu::SnapshotExport>();
  if (exporter == nullptr) {
    throw std::runtime_error("this core does not write snapshots");
  }
  exporter->request_snapshot();
  session.run_frame(session.make_input());
  const auto bytes = exporter->take_snapshot();
  if (!bytes) {
    throw std::runtime_error("no snapshot: the CPU is halted with interrupts off");
  }
  write_file(path, std::string(bytes->begin(), bytes->end()));
}

// --save-card: the memory card in a slot, whether it came from a file or is the machine's own.
void save_card(host::Session& session, const std::string& option) {
  if (option.empty()) {
    return;
  }
  const auto equals = option.find('=');
  const auto* bay = session.core().service<emu::MediaBay>();
  if (equals == std::string::npos || bay == nullptr) {
    throw std::runtime_error("--save-card needs the slot of a memory card and a file: card1=saves.mcr");
  }
  const auto slots = bay->slots();
  const auto slot = std::ranges::find(slots, option.substr(0, equals), &emu::MediaSlot::id);
  const auto card = slot != slots.end() ? bay->card(static_cast<std::size_t>(slot - slots.begin())) : std::nullopt;
  if (!card) {
    throw std::runtime_error("this machine has no memory card in \"" + option.substr(0, equals) + "\"");
  }
  const auto path =
      std::filesystem::path(std::u8string(option.begin() + static_cast<std::ptrdiff_t>(equals) + 1, option.end()));
  auto extension = path.extension().string();
  std::ranges::transform(extension, extension.begin(),
                         [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  auto image = card->image;
  if (const auto* target = extension.empty() ? nullptr : media::find_target(extension.substr(1)); target != nullptr) {
    const auto medium = media::open_medium(image, "card." + card->extension);
    const auto fits = media::targets_for(medium);
    if (std::ranges::find(fits, target) != fits.end()) {
      image = media::convert(medium, *target).image;
    }
  }
  host::replace_file(path, std::as_bytes(std::span(image)));
}

// A VGM log written to `path`, gzipped for a .vgz.
void save_vgm(const std::filesystem::path& path, std::vector<std::uint8_t> bytes) {
  auto ext = path.extension().string();
  std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  if (ext == ".vgz") {
    auto z = gzip(bytes);
    if (!z) {
      throw std::runtime_error("could not compress the VGM log");
    }
    bytes = std::move(*z);
  }
  std::ofstream out(path, std::ios::binary);
  out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  if (!out) {
    throw std::runtime_error("could not write " + path.string());
  }
}

[[nodiscard]] bool is_vgm_path(const std::filesystem::path& path) {
  auto ext = path.extension().string();
  std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return ext == ".vgm" || ext == ".vgz";
}

// The VGM log of a run: the whole of it, or the music ripped from it (from its first sound, once
// round its loop); gzipped for a .vgz.
void write_vgm(const jukebox::VgmRecorder& vgm, const emu::CoreFactory& factory, const Args& args) {
  cores::vgm::Tag tag;
  tag.system = factory.info().name;
  tag.notes = "Recorded by Vitrine";
  std::vector<std::uint8_t> file;
  if (args.vgm_mode == "rip") {
    const auto rip = vgm.rip(tag);
    if (!rip) {
      throw std::runtime_error("no music was played: nothing to rip");
    }
    const auto loop = rip->looped ? ", loops at " + std::to_string(rip->loop_frame) : std::string(", no loop found");
    std::printf("vgm rip     from frame %zu, %zu frames%s\n", rip->start_frame, rip->length_frames, loop.c_str());
    file = rip->file;
  } else {
    file = vgm.whole(tag);
  }
  save_vgm(std::filesystem::path(std::u8string(args.vgm_path.begin(), args.vgm_path.end())), std::move(file));
  std::printf("vgm         %s (%zu frames recorded)\n", args.vgm_path.c_str(), vgm.frames());
}

// --save-ram: the battery's memory read in as the run starts and written back as it ends (whichever way).
class SaveRamKeeper {
public:
  SaveRamKeeper(host::Session& session, const std::string& path) : session_(session) {
    if (path.empty()) {
      return;
    }
    if (!session_.save_ram()) {
      throw std::runtime_error(session_.factory().info().name + " has no battery-backed memory to keep");
    }
    session_.keep_save_ram_in(std::filesystem::path(std::u8string(path.begin(), path.end())));
  }
  ~SaveRamKeeper() {
    try {
      session_.update_save_ram(true);
    } catch (const std::exception& e) {
      std::fprintf(stderr, "%s\n", e.what());
    }
  }
  SaveRamKeeper(const SaveRamKeeper&) = delete;
  SaveRamKeeper& operator=(const SaveRamKeeper&) = delete;

private:
  host::Session& session_;
};

// --printer: a printer of dots' rows (the ZX Printer), collected as they come and written as a PNG as the run ends
// (whichever way).
class DotPrintoutOut {
public:
  DotPrintoutOut(host::Session& session, const std::string& printer_path) {
    if (printer_path.empty() || session.printer_dot_width() == 0) {
      return;
    }
    path_ = std::filesystem::path(std::u8string(printer_path.begin(), printer_path.end())).replace_extension(".png");
    text_path_ = path_;
    text_path_.replace_extension(".txt");
    session.set_printer_dots_sink([this](int width, std::span<const std::uint8_t> rows) { out_.add(width, rows); });
    session.set_printer_text_sink([this](std::span<const char> text) { out_.add_text(text); });
  }
  ~DotPrintoutOut() {
    if (!path_.empty() && !out_.empty()) {
      const auto png = out_.png();
      std::ofstream out(path_, std::ios::binary);
      out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
      std::printf("printout    %s (%zu rows)\n", reinterpret_cast<const char*>(path_.u8string().c_str()), out_.rows());
    }
    if (!text_path_.empty() && !out_.text().empty()) {
      std::ofstream text(text_path_);
      text.write(out_.text().data(), static_cast<std::streamsize>(out_.text().size()));
    }
  }
  DotPrintoutOut(const DotPrintoutOut&) = delete;
  DotPrintoutOut& operator=(const DotPrintoutOut&) = delete;

private:
  std::filesystem::path path_;
  std::filesystem::path text_path_;
  host::DotPrintout out_;
};

// --midi: what the machine sends out of its MIDI port, collected as it goes and written as a MIDI file as the run
// ends (whichever way).
class MidiFileOut {
public:
  MidiFileOut(host::Session& session, std::string path) : path_(std::move(path)) {
    if (path_.empty()) {
      return;
    }
    if (!session.has_midi_out()) {
      throw std::runtime_error(session.factory().info().name + " has no MIDI port");
    }
    session.set_midi_sink([this](std::span<const emu::MidiOut::Byte> bytes) { writer_.add(bytes); });
  }
  ~MidiFileOut() {
    if (path_.empty()) {
      return;
    }
    const auto smf = writer_.smf();
    std::ofstream out(std::filesystem::path(std::u8string(path_.begin(), path_.end())), std::ios::binary);
    out.write(reinterpret_cast<const char*>(smf.data()), static_cast<std::streamsize>(smf.size()));
    std::printf("midi        %s (%zu messages)\n", path_.c_str(), writer_.messages());
  }
  MidiFileOut(const MidiFileOut&) = delete;
  MidiFileOut& operator=(const MidiFileOut&) = delete;

private:
  std::string path_;
  host::MidiFileWriter writer_;
};

int cmd_run(const Args& args) {
  const auto& factory = require_core(args);
  auto fw = make_firmware(args);
  host::Session session(factory, make_sync(factory, args.sync),
                        make_values(factory.settings_schema(), args.settings), session_options(factory, fw));
  const SaveRamKeeper save_ram(session, args.save_ram_path);
  MidiFileOut midi(session, args.midi_path);  // (not const: its sink adds to it)
  // --printer: what the machine prints, appended to the file as it goes (with a printer of dots, the file is only
  // made if something else prints too: the dots go to a PNG)
  std::shared_ptr<std::ofstream> printer;
  if (!args.printer_path.empty()) {
    if (!session.has_printer()) {
      throw std::runtime_error(session.factory().info().name + " has no printer fitted (see its sync settings)");
    }
    const bool dots = session.printer_dot_width() != 0 || session.prints_pictures();
    auto open = [path = args.printer_path] {
      auto f = std::make_shared<std::ofstream>(path, std::ios::binary);
      if (!*f) {
        throw std::runtime_error("can't write " + path);
      }
      return f;
    };
    if (!dots) {
      printer = open();
    }
    session.set_printer_sink([printer, open](std::span<const std::uint8_t> bytes) mutable {
      if (!printer) {
        printer = open();
      }
      printer->write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
      printer->flush();
    });
  }
  DotPrintoutOut printout(session, args.printer_path); // (not const: its sink adds to it)
  if (!args.printer_path.empty() && session.prints_pictures()) { // each its own PNG: seal-1.png, seal-2.png
    session.set_printer_picture_sink([path = args.printer_path,
                                      count = 0](const emu::Printer::PrintedPicture& picture) mutable {
      const std::filesystem::path file(std::u8string(path.begin(), path.end()));
      auto name = file.parent_path() / file.stem();
      name += "-" + std::to_string(++count) + ".png";
      const auto png = host::printed_png(picture);
      std::ofstream out(name, std::ios::binary);
      out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
      std::printf("printed     %s (%d by %d)\n", reinterpret_cast<const char*>(name.u8string().c_str()), picture.width,
                  picture.height);
    });
  }
  session.set_image_changes(args.image_changes);
  const ImageChangesAtEnd image_changes{session};
  insert_media(session, args.media);
  host::Typist typist(session.core(), session.factory().info().id);
  if (!args.game.empty()) {
    const std::vector<std::filesystem::path> files(args.game.begin(), args.game.end());
    (void)host::insert_game(session, files);
    if (!args.type) {
      typist.type(host::game_loading(session, files));
    }
  }
  typist.type(args.type.value_or(""));
  if (const auto* bay = session.core().service<emu::MediaBay>()) {
    if (const auto needed = host::missing_media(*bay); !needed.empty()) {
      std::fprintf(stderr, "%s\n", needed.c_str());
    }
  }
  const auto trace = make_trace(args, session);
  Watchdog watchdog(args.watchdog_seconds);
  const auto dumper = make_dumper(args);
  const auto film = make_film(args, session);
  host::PictureCrop crop;
  if (!args.script.empty()) {
    const int code = cmd_run_script(args, session, watchdog, dumper.get(), crop, typist);
    finish_dump(dumper.get(), args, crop);
    if (!args.save_state_path.empty()) {
      host::save_state_file(session, args.save_state_path);
    }
    save_snapshot(session, args.save_snapshot_path);
    save_card(session, args.save_card);
    return code;
  }
  if (dumper || !args.vgm_path.empty()) {
    // Dumping and VGM logs run frame by frame here rather than through host::run.
    std::unique_ptr<jukebox::VgmRecorder> vgm;
    if (!args.vgm_path.empty()) {
      vgm = std::make_unique<jukebox::VgmRecorder>(session);
    }
    std::optional<host::RandomInput> random;
    if (args.input_seed) {
      random.emplace(session.controller(), *args.input_seed);
    }
    auto input = session.make_input();
    for (std::uint64_t i = 0; i < args.frames; ++i) {
      if (random) {
        random->fill(input, session.core().counters().frame);
      }
      typist.fill(input);
      session.run_frame(input);
      if (dumper) {
        dump_frame(dumper.get(), session, args, crop, film);
      }
      if (vgm) {
        vgm->frame_done();
      }
      watchdog.tick();
    }
    if (dumper) {
      finish_dump(dumper.get(), args, crop);
    }
    if (vgm) {
      write_vgm(*vgm, factory, args);
    }
    if (!args.save_state_path.empty()) {
      host::save_state_file(session, args.save_state_path);
    }
    save_snapshot(session, args.save_snapshot_path);
    save_card(session, args.save_card);
    return kExitOk;
  }
  host::RunOptions options;
  options.frames = args.frames;
  options.input_seed = args.input_seed;
  options.typist = &typist;
  options.record_frames = !args.record_path.empty();
  options.look_ahead = args.look_ahead;
  options.speed_from = args.speed_from.value_or(0);
  if (args.rewind) {
    session.enable_rewind({});
  }
  const auto record = host::run(session, options);

  std::printf("core        %s\n", record.core.c_str());
  std::printf("frames      %llu (%llu lag)\n", static_cast<unsigned long long>(record.frames),
              static_cast<unsigned long long>(record.lag_frames));
  std::printf("run digest  %s\n", to_hex(record.run_digest).c_str());
  std::printf("final       video %s  audio %s\n", to_hex(record.final_digest.video).c_str(),
              to_hex(record.final_digest.audio).c_str());
  std::printf("speed       %.0f fps\n",
              record.elapsed_seconds > 0 ? static_cast<double>(record.frames) / record.elapsed_seconds : 0.0);
  if (args.speed_from && record.speed.seconds > 0) {
    const double rate = static_cast<double>(record.speed.frames) / record.speed.seconds;
    const double own = session.core().refresh_rate().to_double();
    std::printf("frames only %.1f fps, %.0f%% of its own %.2f; the slowest took %.1f ms\n", rate, 100.0 * rate / own, own,
                1000.0 * record.speed.slowest);
  }

  if (!args.record_path.empty()) {
    write_file(args.record_path, host::to_json(record));
  }
  if (!args.state_text_path.empty()) {
    write_file(args.state_text_path, session.dump_state_text());
  }
  if (!args.save_state_path.empty()) {
    host::save_state_file(session, args.save_state_path);
  }
  save_snapshot(session, args.save_snapshot_path);
  save_card(session, args.save_card);
  return kExitOk;
}

// A movie's chapters: `chapters <movie.vtm> [add <time> <title> | remove <number>]`, then the list.
int cmd_chapters(const Args& args) {
  const auto& words = args.positional;
  if (words.empty()) {
    throw UsageError{"chapters <movie.vtm> [add <h:mm:ss or frame> [<title>] | remove <number>]"};
  }
  const std::filesystem::path path(std::u8string(words[0].begin(), words[0].end()));
  auto movie = host::Movie::load(path);
  const std::string core = movie.header("Core");
  const auto* factory = cores::find_core(core.starts_with("Vitrine.") ? core.substr(8) : core);
  if (factory == nullptr) {
    throw std::runtime_error("this movie is for a machine Vitrine doesn't have (" + core + ")");
  }
  auto fw = make_firmware(args);
  const host::Session session(*factory, emu::SettingsValues::from_json(factory->sync_schema(), movie.sync_settings),
                              make_values(factory->settings_schema(), args.settings), session_options(*factory, fw));
  const auto rate = session.core().refresh_rate();
  if (words.size() > 1) {
    const bool add = words[1] == "add" && (words.size() == 3 || words.size() == 4);
    if (!add && !(words[1] == "remove" && words.size() == 3)) {
      throw UsageError{"chapters expects add <h:mm:ss or frame> [<title>], or remove <number>"};
    }
    if (add) {
      const auto frame = host::chapter_frame(words[2], rate);
      if (!frame || *frame >= movie.frames.size()) {
        throw UsageError{"'" + words[2] + "' isn't a time in this movie"};
      }
      host::add_chapter(movie.chapters, *frame, words.size() == 4 ? words[3] : std::string{});
    } else {
      const auto number = host::chapter_frame(words[2], rate);
      if (!number || *number == 0 || *number > movie.chapters.size()) {
        throw UsageError{"this movie has no chapter " + words[2]};
      }
      movie.chapters.erase(movie.chapters.begin() + static_cast<std::ptrdiff_t>(*number - 1));
    }
    movie.save(path);
  }
  for (std::size_t i = 0; i < movie.chapters.size(); ++i) {
    const auto& chapter = movie.chapters[i];
    std::printf("%3zu  %8s  frame %llu  %s\n", i + 1,
                host::chapter_time(rate.num > 0 ? chapter.frame * 1000 * rate.den / rate.num : 0).c_str(),
                static_cast<unsigned long long>(chapter.frame), chapter.title.c_str());
  }
  return kExitOk;
}

int cmd_play(const Args& args) {
  if (args.movie.empty()) {
    throw UsageError{"play needs a movie file"};
  }
  const std::filesystem::path path = args.movie;
  host::Movie movie = host::Movie::load(path);
  const std::string core = movie.header("Core");
  const std::string id = core.starts_with("Vitrine.") ? core.substr(8) : core;
  const auto* factory = cores::find_core(id);
  if (factory == nullptr) {
    throw std::runtime_error("this movie is for a machine Vitrine doesn't have (" + core + ")");
  }
  auto fw = make_firmware(args);
  host::Session session(*factory, emu::SettingsValues::from_json(factory->sync_schema(), movie.sync_settings),
                        make_values(factory->settings_schema(), args.settings), session_options(*factory, fw));
  const auto length = movie.frames.size();
  host::DumpMovie details{movie.header("GameName"), movie.header("Author"), 0, movie.rerecords()};
  if (const auto rate = session.core().refresh_rate(); rate.num > 0) {
    details.length_ms = static_cast<std::uint64_t>(length) * 1000 * rate.den / rate.num;
    const auto shown = args.frames_given ? std::min<std::uint64_t>(args.frames, length) : length;
    details.chapters = host::video_chapters(movie.chapters, 0, shown, rate);
  }
  session.start_playback(std::move(movie), host::file_media_resolver(path.parent_path()));
  const auto trace = make_trace(args, session);
  Watchdog watchdog(args.watchdog_seconds);
  const auto dumper = make_dumper(args, details);
  const auto film = make_film(args, session);
  host::PictureCrop crop;
  const std::uint64_t limit = args.frames_given ? args.frames : ~std::uint64_t{0};
  std::uint64_t frames = 0;
  // Playback supplies the input; the frame given here is ignored while the movie plays.
  const auto input = session.make_input();
  while (frames < limit) {
    session.run_frame(input);
    dump_frame(dumper.get(), session, args, crop, film);
    watchdog.tick();
    ++frames;
    if (session.take_movie_ended()) {
      break;
    }
  }
  finish_dump(dumper.get(), args, crop);
  if (dumper) {
    host::save_chapter_list(args.dump, details.chapters);
  }
  std::printf("played      %llu of %llu frames\n", static_cast<unsigned long long>(frames),
              static_cast<unsigned long long>(length));
  std::printf("final       %s\n", to_hex(session.digest().video).c_str());
  if (!args.save_state_path.empty()) {
    host::save_state_file(session, args.save_state_path);
  }
  return kExitOk;
}

// The jukebox (docs/jukebox.md): `list` prints the tracks in music files (or folders of them);
// `render` plays a file's tracks into --dump (WAV, or FLAC etc. through ffmpeg), each to its length
// and fade or until it falls silent.
int cmd_jukebox(const Args& args) {
  if (args.positional.size() < 2 ||
      (args.positional[0] != "list" && args.positional[0] != "render" && args.positional[0] != "rip")) {
    throw UsageError{"jukebox list <file|folder>..., jukebox render <file> [--track N] [--seconds S] --dump out.wav, "
                     "or jukebox rip <tape|disk|snapshot>... [out.ay | out.vgm | out.vgz] [--core C] [--sync machine=M] [--frames N] [--tunes N]"};
  }
  const auto& action = args.positional[0];
  auto path_of = [](const std::string& s) { return std::filesystem::path(std::u8string(s.begin(), s.end())); };
  if (action == "rip") {
    auto fw = make_firmware(args);
    jukebox::RipOptions options;
    options.session = session_options(*cores::find_core("zxspectrum"), fw);
    for (const auto& a : args.sync) {
      if (a.starts_with("machine=")) {
        options.machine = a.substr(8);
      }
    }
    if (args.frames_given) {
      options.max_frames = static_cast<std::uint32_t>(args.frames);
    }
    options.stop_after = static_cast<std::size_t>(args.tunes);
    options.progress = [](const std::string& m) { std::fprintf(stderr, "%s\n", m.c_str()); };
    // every file but an .ay is a medium of the game (a tape's sides, disks); an .ay is where to write
    std::vector<std::filesystem::path> files;
    std::optional<std::filesystem::path> out_ay;
    for (std::size_t i = 1; i < args.positional.size(); ++i) {
      const auto p = path_of(args.positional[i]);
      if (jukebox::is_music_file(p)) {
        out_ay = p;
      } else {
        files.push_back(p);
      }
    }
    if (files.empty()) {
      throw UsageError{"jukebox rip needs a tape, disk or snapshot"};
    }
    const auto media = files.front();
    // a C64's disk, tape, program or cartridge (a zip of them): its SID music ripped as PSIDs
    {
      if (args.core == "c64" || jukebox::is_c64_path(media)) {
        jukebox::SidRipOptions so;
        so.session = session_options(*cores::find_core("c64"), fw);
        so.jukebox_session = session_options(*cores::find_core("jukebox"), fw);
        so.max_frames = args.frames_given ? static_cast<std::uint32_t>(args.frames) : 50 * 60 * 3;
        so.stop_after = static_cast<std::size_t>(args.tunes);
        so.progress = options.progress;
        for (const auto& a : args.sync) {
          if (a.starts_with("model=")) {
            so.model = a.substr(6);
          }
        }
        so.counts = [](std::uint64_t irq, std::uint64_t other, std::uint64_t interrupts) {
          std::fprintf(stderr, "SID writes: %llu from interrupts, %llu from the main program; %llu interrupts\n",
                       static_cast<unsigned long long>(irq), static_cast<unsigned long long>(other),
                       static_cast<unsigned long long>(interrupts));
        };
        const auto tunes = jukebox::rip_c64_media(media, so);
        std::printf("%s on the C64: %zu tune(s)\n", media.filename().string().c_str(), tunes.size());
        for (std::size_t i = 0; i < tunes.size(); ++i) {
          const auto& t = tunes[i];
          std::printf("  %zu. from frame %llu: PLAY $%04X (path", i + 1, static_cast<unsigned long long>(t.first_frame), t.play);
          for (const auto p : t.path) {
            std::printf(" $%04X", p);
          }
          std::printf("), %s, $01=$%02X, %.0f%% of %zu frames reproduced\n", t.raster ? "raster interrupt" : "CIA timer",
                      t.port, t.match * 100, t.registers.size());
          if (out_ay && !t.psid.empty() && !jukebox::can_export(t)) {
            std::printf("     not saved: its PSID doesn't play it back\n");
          } else if (out_ay && !t.psid.empty()) {
            auto out = *out_ay;
            out.replace_extension(".sid");
            if (tunes.size() > 1) {
              out.replace_filename(out.stem().string() + " " + std::to_string(i + 1) + ".sid");
            }
            std::ofstream o(out, std::ios::binary);
            o.write(reinterpret_cast<const char*>(t.psid.data()), static_cast<std::streamsize>(t.psid.size()));
            if (!o) {
              throw std::runtime_error("could not write " + out.string());
            }
            std::printf("     wrote %s\n", out.string().c_str());
          }
        }
        return tunes.empty() ? kExitCheckFailed : kExitOk;
      }
    }
    const bool bbc = jukebox::is_bbc_path(media);
    const bool mtx = !bbc && jukebox::is_mtx_path(media);
    if ((bbc || mtx || jukebox::is_cpc_path(media)) && (!out_ay || !is_vgm_path(*out_ay))) {
      // a CPC's, a BBC's or an MTX's disc or tape: ripped on its own machine as a VGM log (an .ay holds Spectrum
      // music)
      options.session = session_options(*cores::find_core(bbc ? "bbcmicro" : mtx ? "mtx" : "amstradcpc"), fw);
      options.vgm_tag.game = media.stem().string();
      options.vgm_tag.system = bbc ? "BBC Micro" : mtx ? "Memotech MTX" : "Amstrad CPC";
      options.vgm_tag.notes = "Ripped by Vitrine";
      if (!args.frames_given) {
        options.max_frames = 50 * 60 * 4;
      }
      const auto result = jukebox::rip_media_set(files, options);
      if (!result.vgm) {
        std::printf("%s on the %s: %llu frames, no music heard\n", media.filename().string().c_str(),
                    result.machine.c_str(), static_cast<unsigned long long>(result.frames));
        return kExitCheckFailed;
      }
      std::printf("%s on the %s: music from frame %zu, %zu frames%s\n", media.filename().string().c_str(),
                  result.machine.c_str(), result.vgm->start_frame, result.vgm->length_frames,
                  result.vgm->looped ? ", looped" : ", no loop found");
      if (out_ay) {
        auto vgm_out = *out_ay;
        vgm_out.replace_extension(".vgz");
        save_vgm(vgm_out, result.vgm->file);
        std::printf("a %s's music is saved as a VGM log: wrote %s\n", bbc ? "BBC" : mtx ? "MTX" : "CPC",
                    vgm_out.string().c_str());
      }
      return kExitOk;
    }
    // a .vgm or .vgz to write: the sound chips recorded and the music ripped from the log, on any
    // machine that logs its chips (--core: zxspectrum by default; samcoupe, amstradcpc)
    if (out_ay) {
      auto ext = out_ay->extension().string();
      std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      if (ext == ".vgm" || ext == ".vgz") {
        const std::string core = !args.core.empty()           ? args.core
                                 : jukebox::is_bbc_path(media) ? "bbcmicro"
                                 : jukebox::is_mtx_path(media) ? "mtx"
                                 : jukebox::is_cpc_path(media) ? "amstradcpc"
                                                               : "zxspectrum";
        const auto* factory = cores::find_core(core);
        if (factory == nullptr) {
          throw UsageError{"unknown core '" + core + "'"};
        }
        options.session = session_options(*factory, fw);
        if (!args.frames_given) {
          options.max_frames = 50 * 60 * 4;  // four minutes: long enough for most loops to show twice
        }
        options.vgm_tag.game = media.stem().string();
        options.vgm_tag.system = factory->info().name;
        options.vgm_tag.notes = "Ripped by Vitrine";
        const auto result = jukebox::rip_vgm(core, media, options);
        if (!result.vgm) {
          std::printf("%s on the %s: %llu frames, no music heard\n", media.filename().string().c_str(),
                      result.machine.c_str(), static_cast<unsigned long long>(result.frames));
          return kExitCheckFailed;
        }
        const auto& r = *result.vgm;
        const auto loop = r.looped ? ", loops after " + std::to_string(r.loop_frame) + " frames" : std::string(", no loop found");
        std::printf("%s on the %s: music from frame %zu, %zu frames%s\n", media.filename().string().c_str(),
                    result.machine.c_str(), r.start_frame, r.length_frames, loop.c_str());
        save_vgm(*out_ay, r.file);
        std::printf("wrote %s\n", out_ay->string().c_str());
        return kExitOk;
      }
    }
    const auto result = jukebox::rip_media_set(files, options, [](std::size_t i, std::size_t n, const std::string& name) {
      if (n > 1) {
        std::fprintf(stderr, "medium %zu of %zu: %s\n", i + 1, n, name.c_str());
      }
    });
    std::printf("%s on the %s: %llu frames, %zu tune(s)\n", media.filename().string().c_str(), result.machine.c_str(),
                static_cast<unsigned long long>(result.frames), result.tunes.size());
    std::vector<jukebox::RippedTune> exportable;
    for (std::size_t i = 0; i < result.tunes.size(); ++i) {
      const auto& t = result.tunes[i];
      std::printf("  %zu. %s%sfrom frame %llu: %s &%04X (path", i + 1, t.source.c_str(), t.source.empty() ? "" : ", ",
                  static_cast<unsigned long long>(t.first_frame), t.beeper ? "BEEPER at" : "PLAY", t.play);
      for (const auto p : t.path) {
        std::printf(" &%04X", p);
      }
      if (t.bank >= 0) {
        std::printf("), bank %d at &C000", t.bank);
      } else {
        std::printf(")");
      }
      std::printf(", stack &%04X, %.0f%% of %zu frames reproduced%s%s\n", t.stack, t.match * 100, t.beeper ? t.beeps.size() : t.registers.size(),
                  t.pages_memory ? ", its music is in more than one 128K bank (not an .ay)" : "",
                  t.calls_rom && t.match < 0.9 ? ", calls the ROM" : t.all_ram ? ", plays with the +3's all-RAM paging" : "");
      if (t.part_of >= 0) {
        std::printf("     part of tune %d's music: left out\n", t.part_of + 1);
        continue;
      }
      if (jukebox::can_export(t)) {
        exportable.push_back(t);
      }
    }
    if (out_ay && !exportable.empty()) {
      const auto out = *out_ay;
      std::string error;
      const auto bytes = cores::ay::write(jukebox::to_file(exportable, media.stem().string()), &error);
      if (!bytes) {
        throw std::runtime_error(error);
      }
      std::ofstream o(out, std::ios::binary);
      o.write(reinterpret_cast<const char*>(bytes->data()), static_cast<std::streamsize>(bytes->size()));
      if (!o) {
        throw std::runtime_error("could not write " + out.string());
      }
      std::printf("wrote %s (%zu bytes)\n", out.string().c_str(), bytes->size());
    }
    return exportable.empty() ? kExitCheckFailed : kExitOk;
  }
  if (action == "list") {
    int failures = 0;
    for (std::size_t i = 1; i < args.positional.size(); ++i) {
      std::vector<std::filesystem::path> files;
      const auto root = path_of(args.positional[i]);
      if (std::filesystem::is_directory(root)) {
        for (const auto& e : std::filesystem::recursive_directory_iterator(root)) {
          if (e.is_regular_file() && jukebox::is_music_file(e.path())) {
            files.push_back(e.path());
          }
        }
        std::sort(files.begin(), files.end());
      } else {
        files.push_back(root);
      }
      for (const auto& f : files) {
        std::string error;
        const auto tracks = jukebox::tracks_in(f, &error);
        if (!tracks) {
          std::printf("%s\n", error.c_str());
          ++failures;
          continue;
        }
        const auto& first = tracks->front();
        const auto about = first.author + (!first.author.empty() && !first.misc.empty() ? "; " : "") + first.misc;
        std::printf("%s%s%s%s\n", f.filename().string().c_str(), about.empty() ? "" : "  (", about.c_str(),
                    about.empty() ? "" : ")");
        for (const auto& t : *tracks) {
          std::printf("  %2d. %-40s %s\n", t.song + 1, t.title.c_str(),
                      t.length_frames ? (std::to_string(t.length_frames / 50 / 60) + ":" +
                                         (t.length_frames / 50 % 60 < 10 ? "0" : "") + std::to_string(t.length_frames / 50 % 60))
                                            .c_str()
                                      : "-");
        }
      }
    }
    return failures == 0 ? kExitOk : kExitCheckFailed;
  }
  if (args.dump.empty()) {
    throw UsageError{"jukebox render needs --dump <out.wav|out.flac|...>"};
  }
  const auto file = path_of(args.positional[1]);
  const auto bytes = host::read_file(file);
  std::vector<std::uint8_t> data(reinterpret_cast<const std::uint8_t*>(bytes.data()),
                                 reinterpret_cast<const std::uint8_t*>(bytes.data()) + bytes.size());
  std::string error;
  const auto tracks = jukebox::tracks_in(file, data, &error);
  if (!tracks) {
    throw std::runtime_error(error);
  }
  if (args.track < 0 || args.track > static_cast<int>(tracks->size())) {
    throw UsageError{"--track: " + file.filename().string() + " has " + std::to_string(tracks->size()) + " tracks"};
  }
  if (is_vgm_path(path_of(args.dump))) {
    // a track as a VGM log: from its first sound, once round its loop
    const auto& t = (*tracks)[static_cast<std::size_t>(std::max(args.track, 1) - 1)];
    std::string why;
    auto log = jukebox::export_vgm(t, data, &why);
    if (!log) {
      throw std::runtime_error(t.title + ": " + why);
    }
    const auto parsed = cores::vgm::parse(*log);
    save_vgm(path_of(args.dump), *log);
    std::printf("%2d. %-40s %s, %u samples%s\n", t.song + 1, t.title.c_str(), args.dump.c_str(),
                parsed ? parsed->total_samples : 0, parsed && parsed->loop_at != 0 ? ", looped" : "");
    return kExitOk;
  }
  auto dumper = make_dumper(args);
  jukebox::PlayerOptions options;
  auto fw = make_firmware(args);
  if (const auto* jukebox_core = cores::find_core("jukebox")) {
    options.firmware = fw.provider(*jukebox_core);
  }
  std::uint64_t total = 0;
  for (const auto& t : *tracks) {
    if (args.track != 0 && t.song + 1 != args.track) {
      continue;
    }
    auto track = t;
    if (args.seconds != 0) {
      track.length_frames = static_cast<std::uint32_t>(args.seconds * 50);
      track.fade_frames = track.fade_frames != 0 ? track.fade_frames : 50 * 5;
    }
    jukebox::Player player(track, data, options);
    while (player.step()) {
      dumper->add(player.video(), emu::AudioView{player.audio()}, player.fps());
    }
    total += player.frame();
    std::printf("%2d. %-40s %u frames%s\n", t.song + 1, t.title.c_str(), player.frame(),
                player.ended_on_silence() ? " (ended on silence)" : "");
  }
  finish_dump(dumper.get(), args, {});
  return total > 0 ? kExitOk : kExitCheckFailed;
}

// A listing of the CPU's view of memory, as the debugger's disassembly shows it.
int cmd_startup_screen(const Args& args) {
  if (args.movie.empty()) {
    throw UsageError{"startup-screen needs a PNG to write"};
  }
  const auto& factory = require_core(args);
  auto fw = make_firmware(args);
  host::StartupScreenLimits limits;
  if (args.frames_given) {
    limits.frames = args.frames;
  }
  const auto screen =
      host::capture_startup_screen(factory, make_sync(factory, args.sync), fw.provider(factory), limits);
  if (screen.result != host::StartupScreen::Result::Shown) {
    std::printf("nothing     %s showed nothing\n", factory.info().system.c_str());
    return kExitCheckFailed;
  }
  write_file(args.movie, std::string(reinterpret_cast<const char*>(screen.png.data()), screen.png.size()));
  std::printf("screen      %s, from frame %llu, seen as %d x %d\n", args.movie.c_str(),
              static_cast<unsigned long long>(screen.frame), screen.shown_width, screen.shown_height);
  return kExitOk;
}

// The documentation site's data. The sockets of machines whose firmware isn't here stay as the file has them.
int cmd_catalogue(const Args& args) {
  if (args.positional.size() != 1) {
    throw UsageError{"catalogue needs a file to write"};
  }
  const auto& out = args.positional.front();
  auto fw = make_firmware(args);
  auto fresh =
      host::catalogue(cores::all_cores(), [&](const emu::CoreFactory& core) { return fw.provider(core); });
  if (std::ifstream before(std::filesystem::path(std::u8string(out.begin(), out.end()))); before) {
    host::keep_known_slots(fresh, nlohmann::ordered_json::parse(before));
  }
  std::size_t without = 0;
  for (const auto& system : fresh.at("systems")) {
    without += system.contains("slots") ? 0 : 1;
  }
  write_file(out, fresh.dump(1) + "\n");
  std::printf("catalogue   %zu systems, %zu without their sockets\n", fresh.at("systems").size(), without);
  return kExitOk;
}

// Our own test ROMs, in the machines' firmware's place (docs/ci.md).
int cmd_test_rom(const Args& args) {
  const auto path_of = [](const std::string& s) { return std::filesystem::path(std::u8string(s.begin(), s.end())); };
  std::vector<std::filesystem::path> folders;
  for (const auto& given : args.positional) {
    const auto path = path_of(given);
    if (std::filesystem::is_regular_file(path / "test.json")) {
      folders.push_back(path);
    } else {
      std::ranges::copy(host::find_test_roms(path), std::back_inserter(folders));
    }
  }
  if (folders.empty()) {
    throw UsageError{"test-rom needs a folder with a test.json, or a folder of them"};
  }
  if (!args.pictures.empty()) {
    std::filesystem::create_directories(path_of(args.pictures));
  }
  bool all_passed = true;
  for (const auto& folder : folders) {
    const auto rom = host::load_test_rom(folder);
    const auto* factory = cores::find_core(rom.core);
    if (factory == nullptr) {
      throw std::runtime_error("no core called " + rom.core);
    }
    std::vector<host::TestRomCase::Digests> digests;
    for (std::size_t i = 0; i < rom.cases.size(); ++i) {
      const auto& c = rom.cases[i];
      const auto result = host::run_test_rom(*factory, rom, c, [&](const emu::VideoView& picture) {
        if (!args.pictures.empty()) {
          const auto name = folder.filename().string() + "-" + std::to_string(i + 1) + ".png";
          const auto png = host::encode_png(picture);
          write_file(args.pictures + "/" + name, std::string(reinterpret_cast<const char*>(png.data()), png.size()));
        }
      });
      digests.push_back(result.digests);
      std::printf("%-6s %s: %s\n", result.faults.empty() ? "passed" : "FAILED", rom.core.c_str(), c.name.c_str());
      for (const auto& fault : result.faults) {
        std::printf("       %s\n", fault.c_str());
      }
      all_passed = all_passed && result.faults.empty();
    }
    if (args.update) {
      host::update_test_rom(folder, digests);
    }
  }
  return all_passed || args.update ? kExitOk : kExitCheckFailed;
}

int cmd_disassemble(const Args& args) {
  const auto& factory = require_core(args);
  if (!args.from || !args.to || *args.to < *args.from) {
    throw UsageError{"disassemble needs --from and --to (hex), --to not below --from"};
  }
  auto fw = make_firmware(args);
  host::Session session(factory, make_sync(factory, args.sync),
                        make_values(factory.settings_schema(), args.settings), session_options(factory, fw));
  insert_media(session, args.media);
  if (!args.game.empty()) {
    const std::vector<std::filesystem::path> files(args.game.begin(), args.game.end());
    (void)host::insert_game(session, files);
  }
  const auto idle = session.make_input();
  for (std::uint64_t i = 0; i < (args.frames_given ? args.frames : 0); ++i) {
    session.run_frame(idle);
  }
  const auto* dis = session.core().service<emu::Disassembler>();
  if (dis == nullptr) {
    throw std::runtime_error(factory.info().name + " has no disassembler");
  }
  auto* domains = session.core().service<emu::MemoryDomains>();
  emu::MemoryDomain* bus = nullptr;
  if (domains != nullptr) {
    for (auto* d : domains->domains()) {
      if (d->name() == "System Bus") {
        bus = d;
      }
    }
  }
  std::FILE* out = stdout;
  std::unique_ptr<std::FILE, int (*)(std::FILE*)> file(nullptr, std::fclose);
  if (!args.trace_path.empty()) {
    file.reset(std::fopen(args.trace_path.c_str(), "w"));
    if (!file) {
      throw std::runtime_error("could not write " + args.trace_path);
    }
    out = file.get();
  }
  std::fprintf(out, "; %s (%s), after %llu frames\n", factory.info().name.c_str(), dis->cpu_name().c_str(),
               static_cast<unsigned long long>(session.core().counters().frame));
  const int digits = *args.to > 0xFFFF ? 6 : 4;
  std::uint64_t a = *args.from;
  while (a <= *args.to) {
    const auto d = dis->disassemble(a);
    const auto length = static_cast<std::uint64_t>(std::max(d.length, 1));
    std::string bytes;
    for (std::uint64_t i = 0; i < length && bus != nullptr && a + i < bus->size(); ++i) {
      bytes += std::format("{:02X} ", bus->peek(a + i));
    }
    std::fprintf(out, "%0*llX  %-12s %s\n", digits, static_cast<unsigned long long>(a), bytes.c_str(), d.text.c_str());
    if (a + length < a) {
      break;  // (the top of the address space)
    }
    a += length;
  }
  return kExitOk;
}

std::string sync_text(const emu::SettingValue& value) {
  if (const auto* b = std::get_if<bool>(&value)) {
    return *b ? "true" : "false";
  }
  const auto* n = std::get_if<std::int64_t>(&value);
  return n != nullptr ? std::to_string(*n) : std::get<std::string>(value);
}

// --game: the machine and preset the file is for, unless --core says; any --sync goes over the preset's.
void choose_game_machine(Args& args) {
  if (args.game.empty()) {
    return;
  }
  const auto found = host::recognise_file(args.game.front(), true);
  if (!found && args.core.empty()) {
    throw UsageError{"--game: not a game Vitrine knows (name its machine with --core): " + args.game.front()};
  }
  const bool as_given = !args.sync.empty(); // the machine as the user says
  host::Recognised::Machine machine{args.core, {}};
  if (args.core.empty()) {
    machine = found->machines.front();
    args.core = machine.core;
  } else {
    // (a file nobody recognises is for the core the user names)
    const auto machines = found ? found->machines : std::vector<host::Recognised::Machine>{};
    const auto it = std::ranges::find(machines, args.core, &host::Recognised::Machine::core);
    machine.preset = it != machines.end() ? it->preset : host::preset_of_file(args.game.front(), args.core);
  }
  for (const auto& preset : require_core(args).presets()) {
    if (preset.id != machine.preset) {
      continue;
    }
    std::vector<std::string> sync;
    for (const auto& [key, value] : preset.values) {
      sync.push_back(key + "=" + sync_text(value));
    }
    args.sync.insert(args.sync.begin(), sync.begin(), sync.end());
  }
  if (as_given) {
    return;
  }
  const auto& factory = require_core(args);
  auto fw = make_firmware(args);
  const std::vector<std::filesystem::path> files(args.game.begin(), args.game.end());
  const auto sync = make_sync(factory, args.sync);
  if (const auto fit = host::fit_game(factory, sync, session_options(factory, fw), files)) {
    std::printf("fitted      %s\n", fit->what.c_str());
    for (const auto& field : factory.sync_schema().fields()) {
      if (fit->sync.get(field.key) != sync.get(field.key)) {
        args.sync.push_back(field.key + "=" + sync_text(fit->sync.get(field.key)));
      }
    }
  }
}

int cmd_shelf(const Args& args) {
  if (args.positional.empty()) {
    throw UsageError{"shelf needs a folder"};
  }
  std::vector<std::filesystem::path> folders(args.positional.begin(), args.positional.end());
  std::size_t unsure = 0;
  const auto games = host::GameShelf::scan(folders);
  for (const auto& g : games) {
    std::string machines;
    for (const auto& m : g.machines) {
      machines += (machines.empty() ? "" : ",") + m.core + (m.preset.empty() ? "" : ":" + m.preset);
    }
    unsure += g.sure ? 0 : 1;
    std::printf("%s%s\t%s\t%s\t%zu\t%s\n", machines.c_str(), g.sure ? "" : "?", g.title.c_str(), g.year.c_str(), g.files.size(),
                g.key().c_str());
  }
  std::printf("%zu games, %zu whose machine is a guess\n", games.size(), unsure);
  return kExitOk;
}

int cmd_verify_determinism(const Args& args) {
  const auto& factory = require_core(args);
  if (!args.settings.empty()) {
    throw UsageError{"--setting has no effect on determinism; omit it"};
  }
  const auto sync = make_sync(factory, args.sync);
  const auto seed = args.input_seed.value_or(1);
  auto fw = make_firmware(args);
  const auto report = host::verify_determinism(factory, sync, args.frames, seed, session_options(factory, fw));
  if (report.passed) {
    std::printf("PASS  %s: %llu frames, input seed %llu\n", factory.info().id.c_str(),
                static_cast<unsigned long long>(args.frames), static_cast<unsigned long long>(seed));
    return kExitOk;
  }
  std::printf("FAIL  %s: %s diverged at frame %llu\n      %s\n", factory.info().id.c_str(), report.check.c_str(),
              static_cast<unsigned long long>(report.frame), report.detail.c_str());
  return kExitCheckFailed;
}

} // namespace

int main(int argc, char** argv) {
#if defined(_MSC_VER) && defined(_DEBUG)
  // A debug build's failed assertion goes to stderr and ends the run, never a dialog on the desktop:
  // the runner is unattended.
  for (const int type : {_CRT_WARN, _CRT_ERROR, _CRT_ASSERT}) {
    _CrtSetReportMode(type, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG);
    _CrtSetReportFile(type, _CRTDBG_FILE_STDERR);
  }
#endif
  if (argc >= 2 && (std::string_view(argv[1]) == "--version" || std::string_view(argv[1]) == "-v")) {
    std::printf("vitrine-cli %s\n", vitrine::version::full());
    for (const auto& line : vitrine::legal::notice()) {
      std::printf("\n%s\n", line.c_str());
    }
    return kExitOk;
  }
  g_exe_dir = std::filesystem::absolute(std::filesystem::path(argv[0])).parent_path();
  try {
    if (argc >= 2 && std::string_view(argv[1]) == "media") {
      try {
        return vitrine::cli::media_command(vitrine::cli::media_args(argc, argv));
      } catch (const std::invalid_argument& e) {
        throw UsageError{e.what()};
      }
    }
    Args args = parse_args(argc, argv);
    choose_game_machine(args);
    if (args.command == "catalogue") {
      return cmd_catalogue(args);
    }
    if (args.command == "list-cores") {
      return cmd_list_cores();
    }
    if (args.command == "shelf") {
      return cmd_shelf(args);
    }
    if (args.command == "run") {
      return cmd_run(args);
    }
    if (args.command == "startup-screen") {
      return cmd_startup_screen(args);
    }
    if (args.command == "test-rom") {
      return cmd_test_rom(args);
    }
    if (args.command == "disassemble") {
      return cmd_disassemble(args);
    }
    if (args.command == "verify-determinism") {
      return cmd_verify_determinism(args);
    }
    if (args.command == "serve") {
      return cmd_serve(args);
    }
    if (args.command == "chapters") {
      return cmd_chapters(args);
    }
    if (args.command == "play") {
      return cmd_play(args);
    }
    if (args.command == "screen-artwork") {
      return cmd_screen_artwork(args);
    }
    if (args.command == "firmware") {
      return cmd_firmware(args);
    }
    if (args.command == "artwork") {
      return cmd_artwork(args);
    }
    if (args.command == "disk-info") {
      return cmd_disk_info(args);
    }
    if (args.command == "tape-to-disk") {
      return cmd_tape_to_disk(args);
    }
    if (args.command == "jukebox") {
      return cmd_jukebox(args);
    }
    if (args.command == "tape-screen") {
      return cmd_tape_screen(args);
    }
    if (args.command == "dump-settings") {
      return cmd_dump_settings();
    }
    if (args.command == "syncless-export") {
      return cmd_syncless_export(args);
    }
    if (args.command == "get-ffmpeg") {
      return cmd_get_ffmpeg();
    }
    if (args.command == "snapshot-to-disk") {
      return cmd_snapshot_to_disk(args);
    }
    throw UsageError{"unknown command '" + args.command + "'"};
  } catch (const UsageError& e) {
    std::fprintf(stderr, "vitrine-cli: %s\n\n%s", e.message.c_str(), kUsage);
    return kExitUsage;
  } catch (const std::exception& e) {
    std::fprintf(stderr, "vitrine-cli: error: %s\n", e.what());
    return kExitError;
  }
}
