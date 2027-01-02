// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/app.h"

#include "common/archive_reader.h"
#include "common/compress.h"
#include "common/hash.h"
#include "common/md5.h"
#include "common/version.h"
#include "cores/jukebox/vgm.h"
#include "cores/registry.h"
#include "cores/zxspectrum/media/rzx.h"
#include "cores/zxspectrum/tools/tape_to_disk.h"
#include "frontend/filmed_picture.h"
#include "frontend/monitors.h"
#include "host/avdump/avi_codec.h"
#include "host/core_settings.h"
#include "host/firmware/known_sums.h"
#include "host/input/analogue.h"
#include "host/media/media_files.h"
#include "host/media/media_set.h"
#include "host/media/recent_media.h"
#include "host/movie/movie.h"
#include "host/startup_screen.h"
#include "host/state/codec.h"
#include "host/state/savestate_file.h"
#include "jukebox/rip/rip.h"
#include "jukebox/rip/vgm_recorder.h"
#include "jukebox/track.h"
#include "window/program_files.h"
#include "window/window_chrome.h"

#include <SDL3_image/SDL_image.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace vitrine::frontend {

namespace {

constexpr int kMaxCatchUpFrames = 3;
constexpr int kMaxFastForwardFramesPerPass = 16;
// Holding frame advance this long switches to continuous play until it is released (BizHawk).
constexpr Uint64 kFrameAdvanceHoldNs = 500'000'000;
// "Show disk: while the drive runs" keeps the disk up this long after the motor stops, so a game
// loading in bursts doesn't flicker it.
constexpr Uint64 kDiskArtHoldNs = 3'000'000'000;
constexpr int kDefaultWindowWidth = 1280;
constexpr int kDefaultWindowHeight = 800;

// The drive sound recordings: beside the program, an installed tree's share/vitrine, or the sources.
std::filesystem::path find_sounds_dir() {
  if (const char* base = SDL_GetBasePath()) {
    for (const auto& dir : {std::filesystem::path(base) / "sounds", std::filesystem::path(base) / "../share/vitrine/sounds"}) {
      if (std::filesystem::is_directory(dir)) {
        return dir.lexically_normal();
      }
    }
  }
  return VITRINE_SOURCE_SOUNDS_DIR;
}

std::string core_path(const std::string& core_id, std::string_view leaf) {
  return "cores/" + core_id + "/" + std::string(leaf);
}

constexpr int kSlotCount = 10;
constexpr Uint64 kMovieAutosaveNs = 180'000'000'000;  // every three minutes while recording

// Vitrine's own options, shown as the "Vitrine" settings tab and stored under "host".
const emu::SettingsSchema& host_schema() {
  static const emu::SettingsSchema schema = [] {
    emu::SettingsSchema s;
    s.add_int("volume", "Volume", "Output volume, 0 to 100.", 100, 0, 100);
    s.add_bool("vibration", "Vibration", "Let games run the motors in your gamepad.", true);
    s.add_int("audio_buffer_ms", "Audio buffer (ms)",
              "Lower is more responsive, higher is safer on busy machines. Takes effect when Vitrine restarts.", 80,
              20, 500);
    s.add_bool("rewind", "Rewind", "Keep recent states in memory so play can be rewound (hold the rewind key).",
               true);
    s.add_enum("rewind_racing", "Rewind while racing",
               "How rewind captures while running faster than normal (fast-forward, turbo, unthrottled). "
               "Scale: capture less often in proportion to the speed, so the buffer covers the same time and "
               "racing stays fast. Every frame: as at normal speed (BizHawk). Pause: no captures while racing.",
               "scale", {{"scale", "Scale with speed"}, {"every", "Every frame"}, {"pause", "Pause"}});
    s.add_int("rewind_buffer_mb", "Rewind memory (MB)",
              "Memory set aside for rewind. Takes effect when the machine next starts.", 256, 16, 4096);
    s.add_bool("timeline", "Session timeline",
               "Remember everything played since the machine started, so that any moment can be gone back to and played on "
               "from (States > Timeline), or saved as a movie or a video. Takes effect when the machine next starts.",
               true);
    s.add_int("timeline_mb", "Timeline memory (MB)",
              "The most the timeline's states take. With less, going back to an old moment takes longer.", 256, 32, 4096);
    s.add_bool("timeline_strip", "Timeline while paused", "Show the timeline along the foot of the window while paused.",
               true);
    s.add_bool("keep_sessions", "Keep sessions as movies",
               "Save each session as a movie in the sessions folder when the machine stops. The last 20 are kept.", true);
    s.add_enum("insert_media", "Media you insert",
               "What happens when a tape, disk or cartridge is put into a machine that has none in. Changing a disk, and "
               "anything put in while a movie records or plays, never restarts it.",
               "insert", {{"insert", "Insert only"}, {"run", "Restart and run it"}});
    s.add_bool("type_loading", "Start a shelf game by itself",
               "Type what loads the game when one is picked on the start screen (LOAD \"\", RUN and the like, on the machine's own "
               "keyboard), and press Play on its tape deck. Pressing any key of the machine's stops it.",
               true);
    s.add_bool(
        "write_back", "Write changed disks back to their files",
        "When the machine writes to a disk or a memory card (a game saving, a disk formatted), save the change to its "
        "own file: over it when it can be written in the same format (the original kept once as a .bak "
        "beside it), or as a new file beside it (\"name (written).g64\") when not, or when it came from an "
        "archive. Saved a few seconds after a change and as the machine stops. Never while a movie records "
        "or plays. Off: changes stay in the machine and its savestates only (BizHawk's way).",
        false);
    s.add_bool("large_image_changes", "Keep changes to large hard disk images",
               "What the machine writes to a hard disk image of 256 MB or more is kept in a file beside the image "
               "(\"name.hdf.vtd\") and put back when the image next goes in. The image itself is left as it was. Never "
               "while a movie records or plays. Off: changes last until the machine stops, and in its savestates. "
               "Takes effect when an image next goes in.",
               true);
    s.add_bool("large_image_write", "Write those changes into the image too",
               "As the machine stops, write the changes kept beside a large hard disk image into the image itself. "
               "There is no backup of the image, and savestates and movies made with it before may no longer load. "
               "Needs the option above.",
               false);
    return s;
  }();
  return schema;
}

// The View options (BizHawk's View menu), stored under "view": what is drawn over the picture.
const emu::SettingsSchema& view_schema() {
  static const emu::SettingsSchema schema = [] {
    emu::SettingsSchema s;
    s.add_bool("integer_scaling", "Integer scaling",
               "Scale the picture by whole numbers only, for perfectly even pixels. Off: fill the window.", true);
    s.add_enum("picture_style", "Picture style",
               "Sharp: square pixels, as the machine made them. Rounded corners: the same, with a screen's rounded "
               "corners. CRT: a gently curved screen with scanlines and darker edges. A machine with a liquid crystal "
               "screen shows its dots instead.",
               "crt", {{"sharp", "Sharp"}, {"rounded", "Rounded corners"}, {"crt", "CRT"}});
    s.add_bool("tube_mask", "Phosphor mask",
               "In the CRT style, the tube's own phosphor pattern, faintly, where its bezel's monitor is known (its "
               "slot or aperture-grille mask, at the tube's pitch). Off: the CRT style's scanlines and curve alone, on "
               "any monitor.",
               true);
    s.add_enum("crt_motion", "CRT-like motion",
               "On a display of 100 Hz or more: each refresh shows only what a tube's beam lights in that time, so moving "
               "things are sharp instead of smeared. Bright: as bright as without. Sharp and Sharpest: clearer still, and "
               "dimmer; turn the display up. It flickers as a CRT did: leave it off if flicker is a danger or a trouble "
               "to you.",
               "off", {{"off", "Off"}, {"bright", "Bright"}, {"sharp", "Sharp"}, {"sharpest", "Sharpest"}});
    s.add_enum("bezel", "Bezel",
               "The TV or monitor drawn around the picture, as the machine was usually seen (the Spectrum on a "
               "portable colour TV). Drawn in the window only, never in recorded video.",
               "auto", {{"auto", "The machine's own"}, {"off", "Off"}});
    s.add_enum("bezel_fit", "Bezel fit",
               "Picture first: the picture as large as the window allows, with a band of the case round it; the "
               "rest of the case runs off the edges. Picture and chin: as large as still leaves the controls and "
               "the name below the picture in view (scaled smoothly, whatever Integer scaling says). Whole "
               "case: all of the TV or monitor in the window, the picture smallest.",
               "picture", {{"picture", "Picture first"}, {"chin", "Picture and chin"}, {"case", "Whole case"}});
    s.add_bool("show_fps", "Show FPS", "The emulation speed, in the bottom-left corner.", false);
    s.add_bool("show_frame_counter", "Show frame counter", "The number of frames since the machine started.", false);
    s.add_bool("show_lag_counter", "Show lag counter", "Frames in which the machine did not read its input.", false);
    s.add_bool("show_input", "Show input display", "The controls being pressed, in the bottom-right corner.", false);
    s.add_bool("show_messages", "Show messages", "Short notices such as \"Saved to slot 3\".", true);
    return s;
  }();
  return schema;
}

// The options for a machine's tape, disks, keyboard and artwork, stored under "devices" and shared by
// every machine that has them. They are in the machine's own menu (its Devices tab), each shown only
// where the machine has the device.
const emu::SettingsSchema& devices_schema() {
  static const emu::SettingsSchema schema = [] {
    emu::SettingsSchema s;
    s.add_enum("tape_speed", "Tape loading",
               "Normal: the tape loads in real time, as on the machine. Fast: while the tape plays, the machine "
               "runs as fast as this computer can take it, then back to normal speed. Every loader works (the "
               "machine still reads each pulse), and movies and recordings are the same either way.",
               "fast", {{"normal", "Normal speed"}, {"fast", "Fast"}});
    s.add_enum("disk_speed", "Disk loading",
               "Normal: the disk loads in real time, as on the machine. Fast: while a drive's motor turns, the "
               "machine runs as fast as this computer can take it, then back to normal speed. Every loader works (the "
               "drive is still emulated in full), and movies and recordings are the same either way. Some games keep "
               "the motor running while they play, and race with it.",
               "normal", {{"normal", "Normal speed"}, {"fast", "Fast"}});
    s.add_enum("datacorder", "Show datacorder",
               "A cassette in the corner whose reels turn as the tape plays, with the deck's counter.", "playing",
               {{"playing", "While the tape plays"}, {"loaded", "While a tape is in"}, {"off", "Off"}});
    s.add_enum("disk_art", "Show disk",
               "A scan of the actual disk in the drive (from Spectrum Computing, where it has one), its light lit "
               "while the drive works.",
               "running",
               {{"running", "While the drive runs"}, {"loaded", "While a disk is in"}, {"off", "Off"}});
    s.add_bool("drive_light", "Show drive light", "A light while the tape plays or a disk drive is busy.", true);
    s.add_enum("tape_panel", "Tape panel",
               "The tape's programs and blocks, open while the machine runs: click one to wind the tape there. "
               "Docked, the picture makes room for it; floating, it sits over the picture. Shift+F7 shows or hides "
               "it.",
               "off", {{"off", "Off"}, {"right", "Docked right"}, {"left", "Docked left"}, {"floating", "Floating"}});
    s.add_enum("disk_panel", "Disk panel",
               "What the disk in the drive holds: its tracks (click one for its sectors), catalogue and copy "
               "protection, with the head's track marked. Read-only. Shift+F5 shows or hides it.",
               "off", {{"off", "Off"}, {"right", "Docked right"}, {"left", "Docked left"}, {"floating", "Floating"}});
    s.add_enum("cart_panel", "Cartridge panel",
               "The cartridge in the port: its type, ROM and RAM, the bank and memory map it has now and the port's "
               "lines, and a freezer's Freeze button. Read-only but for that button.",
               "off", {{"off", "Off"}, {"right", "Docked right"}, {"left", "Docked left"}, {"floating", "Floating"}});
    s.add_bool("keyboard", "On-screen keyboard",
               "The machine's keyboard over the picture: click keys to press them (shifts stay down for the next "
               "key). Shift+F10 shows or hides it.",
               false);
    s.add_enum("keyboard_position", "On-screen keyboard position",
               "Right or left: beside the picture, scaled to fit the space there (widescreen windows). Bottom: "
               "under the picture, over its lower part. Floating: a window of its own, which stacks with the other "
               "floating windows and can be dragged by its bar.",
               "floating", {{"right", "Right"}, {"left", "Left"}, {"bottom", "Bottom"}, {"floating", "Floating"}});
    s.add_int("keyboard_zoom", "On-screen keyboard zoom (%)",
              "The keyboard larger or smaller than its automatic size, in 10% steps (its - and + buttons do the "
              "same). Beside the picture, a larger keyboard moves the picture over to make room.",
              100, 50, 200);
    s.add_enum("box_art", "Box art",
               "The game's box art (from Spectrum Computing or libretro's thumbnails, where they have it): over the on-screen keyboard, or in "
               "a floating window of its own. Click it to see it big.",
               "floating", {{"keyboard", "With the keyboard"}, {"floating", "Floating"}, {"off", "Off"}});
    s.add_bool("drive_sounds", "Drive sounds",
               "The disk drive's motor and head, from recordings of real mechanisms (a 3-inch drive, a 3.5-inch "
               "one). Mixed into what you hear only: never into the machine, its movies or recorded videos.",
               true);
    s.add_int("drive_sounds_level", "Drive sound volume",
              "0 to 100. At 100 a drive seeking is about as loud as the machine's own sound, at 50 half of that.", 50,
              0, 100);
    s.add_bool("drive_motor_sound", "Drive motor sound",
               "The motor's hum with the head's steps. Off: the head alone, for games that leave the motor "
               "running throughout (some +3 games do).",
               true);
    s.add_bool("artwork", "Box art and media scans",
               "Look each tape and disk up and show its box art over the on-screen keyboard and its cassette on the "
               "datacorder. The Spectrum's at Spectrum Computing (ZXDB, through ZXInfo): only the file's MD5 is sent. "
               "The CPC's and the C64's in libretro's thumbnails: the game's name is sent. What comes back is kept in the artwork "
               "folder.",
               true);
    return s;
  }();
  return schema;
}

// "2026-10-12T20:29:03Z" (UTC, as stored in Info.json) -> "2026-10-12 21:29" in local time.
// (Calendar types plus C localtime, as GCC 13's library has no chrono::parse or time zones.)
std::filesystem::path bundled_firmware_dir() {
  const char* base = SDL_GetBasePath();
  return host::default_bundled_firmware_dir(base != nullptr ? base : "");
}

// When a machine was last used: "today at 21:40", "yesterday at 21:40", else "3 Dec 2026".
std::string played_text(std::time_t when) {
  const auto local = [](std::time_t t) {
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    return tm;
  };
  const auto date = [](const std::tm& tm) {
    return std::chrono::sys_days{std::chrono::year{tm.tm_year + 1900} / (tm.tm_mon + 1) / tm.tm_mday};
  };
  const auto then = local(when);
  const auto days = (date(local(std::time(nullptr))) - date(then)).count();
  if (days == 0 || days == 1) {
    return std::format("{} at {:02}:{:02}", days == 0 ? "today" : "yesterday", then.tm_hour, then.tm_min);
  }
  static constexpr std::array kMonths{"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  return std::format("{} {} {}", then.tm_mday, kMonths[static_cast<std::size_t>(then.tm_mon)], then.tm_year + 1900);
}

std::string local_time_text(const std::string& iso_utc) {
  int y = 0, mo = 0, d = 0, h = 0, mi = 0, s = 0;
  if (std::sscanf(iso_utc.c_str(), "%d-%d-%dT%d:%d:%dZ", &y, &mo, &d, &h, &mi, &s) != 6) {
    return {};
  }
  const std::chrono::sys_days day = std::chrono::year_month_day{
      std::chrono::year{y}, std::chrono::month{static_cast<unsigned>(mo)}, std::chrono::day{static_cast<unsigned>(d)}};
  const auto when = day + std::chrono::hours{h} + std::chrono::minutes{mi} + std::chrono::seconds{s};
  const std::time_t t = std::chrono::system_clock::to_time_t(when);
  std::tm local{};
#ifdef _WIN32
  localtime_s(&local, &t);
#else
  localtime_r(&t, &local);
#endif
  char text[32];
  std::strftime(text, sizeof text, "%Y-%m-%d %H:%M", &local);
  return text;
}

// Speed and frame skip: BizHawk's Speed/Skip menu, stored under "speed".
const emu::SettingsSchema& speed_schema() {
  static const emu::SettingsSchema schema = [] {
    emu::SettingsSchema s;
    s.add_enum("throttle", "Throttle",
               "What paces emulation. Clock: the computer's clock (smooth, any display). Audio: the sound card "
               "(perfect sound, may stutter the picture). VSync: one frame per display refresh (smooth only when "
               "the display rate matches the machine's).",
               "clock", {{"clock", "Clock"}, {"audio", "Audio"}, {"vsync", "VSync"}});
    s.add_bool("unthrottled", "Unthrottled",
               "Run as fast as possible. For this session only: Vitrine always starts throttled.", false);
    s.add_bool("vsync", "VSync", "Wait for the display's refresh when presenting: no tearing.", true);
    s.add_bool("emulation_thread", "Emulation thread",
               "Run the machine on a thread of its own, so a slow display or a busy screen never holds it (or its "
               "sound) back. Off: one thread does everything, as before. (The VSync throttle always uses one.)",
               true);
    s.add_enum("speed", "Speed", "Emulation speed with the clock throttle.", "100",
               {{"50", "50%"}, {"75", "75%"}, {"100", "100%"}, {"150", "150%"}, {"200", "200%"}, {"400", "400%"}});
    s.add_enum("run_ahead", "Instant response",
               "Show the picture one or two frames early, as the machine will draw it if you keep the same keys down: what "
               "you press shows sooner. Most games of the time answer a frame or two late by themselves, and 1 is safe with "
               "nearly all; if things jump about as you change direction, choose less. Movies aren't affected. Takes two "
               "or three times the computer's work, and turns itself off for a machine that is too much for it.",
               "0", {{"0", "Off"}, {"1", "1 frame"}, {"2", "2 frames"}});
    s.add_enum("fast_forward_speed", "Fast-forward speed", "Speed while the fast-forward key is held.", "400",
               {{"150", "150%"}, {"200", "200%"}, {"400", "400%"}, {"800", "800%"}});
    s.add_enum("frame_skip", "Frame skip", "Draw only one frame in every N+1. 0 draws every frame.", "0",
               {{"0", "0"}, {"1", "1"}, {"2", "2"}, {"3", "3"}, {"4", "4"}, {"5", "5"}, {"6", "6"}, {"7", "7"},
                {"8", "8"}, {"9", "9"}});
    s.add_bool("sound_off_speed", "Sound away from normal speed",
               "Play sound while unthrottled, in turbo, fast-forwarding or at another speed: whole frames at their "
               "own pitch, as many as the sound card has room for, so it is choppy. Off mutes it.",
               true);
    s.add_bool("auto_minimize_skipping", "Auto-minimise skipping",
               "Skip frames only when the computer can't keep up, up to the frame-skip setting.", true);
    return s;
  }();
  return schema;
}

constexpr std::array<int, 6> kSpeedSteps = {50, 75, 100, 150, 200, 400};

// A slot-file-safe version of a medium's name.
std::string file_label(std::string name) {
  for (char& c : name) {
    if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') {
      c = '_';
    }
  }
  return name.empty() ? "NoMedia" : name;
}

bool is_keyboard_key(const std::string& name) { return !name.starts_with("Pad") && !name.starts_with("Mouse "); }


} // namespace

App::App(Options options)
    : host_settings_(host_schema()), view_settings_(view_schema()), devices_settings_(devices_schema()),
      speed_settings_(speed_schema()), dump_settings_(host::dump_schema()), options_(std::move(options)) {
  if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
    throw std::runtime_error(std::string("SDL_Init failed: ") + SDL_GetError());
  }
  SDL_SetHint(SDL_HINT_IME_IMPLEMENTED_UI, "composition");

  config_path_ = find_config_path();
  std::string startup_notice;
  if (const auto problem = config_.load(config_path_); !problem.empty()) {
    SDL_Log("Vitrine: %s", problem.c_str());
    startup_notice = "Your settings file could not be read, so defaults are in use. The old file was kept.";
  }
  SDL_Log("Vitrine: config %s", config_path_.string().c_str());
  read_config();

  const float scale = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
  auto width = static_cast<int>(config_.get_int("window/width", static_cast<std::int64_t>(kDefaultWindowWidth * scale)));
  auto height = static_cast<int>(config_.get_int("window/height", static_cast<std::int64_t>(kDefaultWindowHeight * scale)));
  // A size saved on a bigger screen doesn't fit this one: open maximised on it instead, with a
  // restore size that fits.
  bool maximised = config_.get_bool("window/maximized", false);
  if (SDL_Rect usable{}; SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &usable) && usable.w > 0 && usable.h > 0) {
    if (width > usable.w || height > usable.h) {
      maximised = true;
      const float shrink = std::min(0.85f * static_cast<float>(usable.w) / static_cast<float>(width),
                                    0.85f * static_cast<float>(usable.h) / static_cast<float>(height));
      width = std::max(static_cast<int>(static_cast<float>(width) * shrink), 640);
      height = std::max(static_cast<int>(static_cast<float>(height) * shrink), 400);
    }
  }
  window_ = SDL_CreateWindow("Vitrine", width, height,
                             SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN |
                                 (maximised ? SDL_WINDOW_MAXIMIZED : 0));
  if (window_ == nullptr) {
    throw std::runtime_error(std::string("could not create the window: ") + SDL_GetError());
  }
  SDL_SetWindowMinimumSize(window_, 640, 400);
  style_window_chrome(window_);
  set_window_icon(window_, find_ui_dir() / "vitrine-icon.png");
  if (config_.get_bool("window/fullscreen", false)) {
    SDL_SetWindowFullscreen(window_, true);
  }

  device_ = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_DXIL | SDL_GPU_SHADERFORMAT_MSL,
#ifdef NDEBUG
                                false,
#else
                                true,
#endif
                                nullptr);
  if (device_ == nullptr) {
    throw std::runtime_error(std::string("no supported GPU API (Vulkan, Direct3D 12 or Metal) is available: ") +
                             SDL_GetError());
  }
  if (!SDL_ClaimWindowForGPUDevice(device_, window_)) {
    throw std::runtime_error(std::string("could not attach the GPU to the window: ") + SDL_GetError());
  }
  SDL_Log("Vitrine: GPU driver %s", SDL_GetGPUDeviceDriver(device_));
  if (const SDL_DisplayMode* dm = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window_))) {
    SDL_Log("Vitrine: display %dx%d at %.2f Hz", dm->w, dm->h, static_cast<double>(dm->refresh_rate));
  }

  presenter_ = std::make_unique<Presenter>(device_, SDL_GetGPUSwapchainTextureFormat(device_, window_));
  apply_speed_settings();
  audio_ = std::make_unique<AudioOutput>(static_cast<int>(host_settings_.get_int("audio_buffer_ms")));
  apply_host_settings();
  host_input_ = std::make_unique<SdlHostInput>();
  dialogs_ = std::make_unique<FileDialogs>(window_);
  media_desk_ = std::make_unique<host::MediaDesk>(
      config_, desk_dialogs(*dialogs_, [this] { save_config(); }, [this] { running_ = false; }), media_tool_around());
  drive_sounds_ = std::make_unique<DriveSounds>(find_sounds_dir());
  debug_ = std::make_unique<DebugTools>(window_, device_,
                                        DebugTools::Callbacks{
                                            [this](bool paused) {
                                              if (state_ == State::Running || state_ == State::Halted) {
                                                set_state(paused ? State::Halted : State::Running);
                                              }
                                            },
                                            [this] {
                                              if (state_ == State::Running) {
                                                set_state(State::Halted);
                                              }
                                              if (state_ == State::Halted) {
                                                frame_advance_pending_ = true;
                                              }
                                            },
                                        });
  ui_ = std::make_unique<Ui>(
      window_, device_, find_ui_dir(),
      Ui::Callbacks{
          [this](const std::string& id, const std::string& model) {
            if (model.empty()) {
              start_core(id);
            } else {
              start_model(id, model);
            }
          },
          [this](bool all) { show_firmware(all ? std::string() : selected_core()); },
          [this](const std::string& id, bool clear) { choose_firmware(id, clear); },
          [this] {
            std::filesystem::create_directories(firmware().user_dir());
            const auto url = "file:///" + firmware().user_dir().generic_string();
            SDL_OpenURL(url.c_str());
          },
          [this] { set_state(State::Running); },
          [this] { reset_machine(false); },
          [this] { reset_machine(true); },
          [this] { stop_core(); },
          [this] { running_ = !media_tool_may_close(); },
          [this] { open_settings(); },
          [this] {
            if (state_ == State::Running || state_ == State::Halted) {
              set_state(State::Menu);
            }
          },
          [this] { open_view(); },
          [this] { open_speed(); },
          [this](StatesScreen::Mode mode) { open_states(mode); },
          [this] { open_media(); },
          [this](bool from_power_on) { record_movie(from_power_on); },
          [this] {
            dialogs_->open({{"Vitrine movie", "vtm"}}, data_dir("paths/movies", "movies"),
                           [this](const std::filesystem::path& p) { play_movie(p); });
          },
          [this] { stop_movie(); },
          [this] { record_video(); },
          [this] { stop_video(); },
          [this] { record_vgm(); },
          [this] { open_recording_settings(); },
          [this] { get_ffmpeg(); },
          [this] { debug_->set_visible(!debug_->visible()); },
          [this] { open_box_art(); },
          [this] {
            if (resume_after_viewer_ && state_ == State::Halted) {
              set_state(State::Running);
            }
            resume_after_viewer_ = false;
          },
          [this](const std::string& id, std::optional<std::pair<float, float>> place) { set_window_place(id, place); },
          [this](const std::string& id) { close_window(id); },
          [this] { toggle_tape_panel(); },
          [this] { toggle_disk_panel(); },
          SettingsScreen::Callbacks{
              [this](const std::string& page, const emu::SettingsValues& values) {
                if (page == "core" && session_) {
                  session_->put_settings(values);
                  config_.set_settings(core_path(session_->factory().info().id, "settings"), values);
                } else if (page == "host") {
                  host_settings_ = values;
                  apply_host_settings();
                } else if (page == "recording") {
                  dump_settings_ = values;
                } else if (page == "view") {
                  view_settings_ = values;
                  apply_host_settings();
                } else if (page == "devices") {
                  devices_settings_ = values;
                  update_artwork();
                } else if (page == "speed") {
                  speed_settings_ = values;
                  apply_speed_settings();
                } else if (page == "sync" && session_) {
                  // saved now; any restart of the machine applies it
                  keep_machine_sync(session_->factory(), values);
                }
                save_config();
              },
              [this](const std::string& page, const emu::SettingsValues& values) {
                if (page == "sync" && session_) {
                  keep_machine_sync(session_->factory(), values);
                  save_config();
                  restart_machine(true);
                }
              },
              [this](const std::string& page, const std::string& name, host::Binding::Device column) {
                capture_ = Capture{page, name, column, host_input_->poll(), SDL_GetTicksNS()};
              },
              [this](const std::string& what) { reset_to_defaults(what); },
              [this] {
                capture_.reset();
                ui_->show(Ui::Screen::Paused);
              },
          },
          StatesScreen::Callbacks{
              [this](StatesScreen::Mode mode, int slot) {
                current_slot_ = slot;
                if (mode == StatesScreen::Mode::Save) {
                  save_slot(slot);
                  ui_->show(Ui::Screen::Paused);
                } else if (load_slot(slot)) {
                  set_state(State::Running);
                }
              },
              [this] { ui_->show(Ui::Screen::Paused); },
          },
          MediaScreen::Callbacks{
              [this](const std::string& action) { tape_action(action); },
              [this](int slot) { choose_media_file(slot, false); },
              [this](int slot) { choose_media_file(slot, true); },
              [this](int slot) {
                if (session_) {
                  session_->eject_media(static_cast<std::size_t>(slot));
                  notify("Ejected");
                  open_media();
                }
              },
              [this](int slot, int entry) {
                if (session_) {
                  session_->select_media(static_cast<std::size_t>(slot), static_cast<std::size_t>(entry));
                  open_media();
                }
              },
              [this](int slot, int entry) {
                if (session_) {
                  session_->remove_media(static_cast<std::size_t>(slot), static_cast<std::size_t>(entry));
                  open_media();
                }
              },
              [this](int slot, int entry) {
                if (const auto* files = recent_entry(slot, entry)) {
                  auto set = *files; // open_media() relists
                  if (!put_in(static_cast<std::size_t>(slot), std::move(set))) {
                    open_media();
                  }
                }
              },
              [this](int slot, int entry) {
                if (const auto* files = recent_entry(slot, entry)) {
                  const auto& info = session_->core().service<emu::MediaBay>()->slots()[static_cast<std::size_t>(slot)];
                  host::RecentMedia(config_).remove(session_->factory().info().id, info.id, *files);
                  open_media();
                }
              },
              [this](int slot) { run_slot(static_cast<std::size_t>(slot)); },
              [this](int slot) {
                if (!session_) {
                  return;
                }
                const auto now =
                    session_->core().service<emu::MediaBay>()->write_protected(static_cast<std::size_t>(slot));
                if (now) {
                  session_->set_write_protected(static_cast<std::size_t>(slot), !*now);
                  notify(*now ? "Disk writable" : "Disk write-protected");
                  open_media();
                }
              },
              [this](int slot) { new_card(static_cast<std::size_t>(slot)); },
              [this](int slot) { copy_card(static_cast<std::size_t>(slot)); },
              [this] { ui_->show(Ui::Screen::Paused); },
              [this](int slot) { work_out_sums(static_cast<std::size_t>(slot)); },
          },
          TapePanel::Callbacks{
              [this](int block) {
                const auto* deck = session_ ? session_->core().service<emu::TapeDeckStatus>() : nullptr;
                if (deck != nullptr && block >= 0) {
                  session_->seek_media(deck->media_slot(), static_cast<std::size_t>(block));
                }
              },
              [this](const std::string& action) { tape_action(action, false); },
              [this] { open_tape_disk_tool(); },
              [this] { close_window("tape"); },
              [this] { set_window_place("tape", std::nullopt); },
              [this](int index) {
                const auto* deck = session_ ? session_->core().service<emu::TapeDeckStatus>() : nullptr;
                auto* bay = session_ ? session_->core().service<emu::MediaBay>() : nullptr;
                if (deck != nullptr && bay != nullptr && index >= 0 &&
                    static_cast<std::size_t>(index) < bay->queue(deck->media_slot()).size()) {
                  session_->select_media(deck->media_slot(), static_cast<std::size_t>(index));
                }
              },
          },
          DiskPanel::Callbacks{
              [this] { close_window("disk"); },
              [this] { set_window_place("disk", std::nullopt); },
              [this](int index) { insert_queued_disk(index); },
              [this](int drive) { disk_panel_drive_ = drive; },
          },
          CartridgePanel::Callbacks{
              [this] { close_window("cartridge"); },
              [this] { set_window_place("cartridge", std::nullopt); },
              [this] {
                if (session_ && press_control("Freeze")) {
                  notify("Freeze");
                }
              },
          },
          TapeDiskTool::Callbacks{
              [this](bool insert) { save_tape_disk(insert); },
              [this] {
                tape_disk_plan_.reset();
                tape_disk_snapshot_.reset();
                tape_disk_multiload_.reset();
                if (tape_disk_armed_) {
                  if (auto* x = session_ ? session_->core().service<emu::SnapshotExport>() : nullptr) {
                    x->arm_load_capture(false);
                  }
                  tape_disk_armed_ = false;
                }
              },
              [this] { capture_tape_disk(); },
              [this] {
                if (tape_disk_multiload_) {
                  auto& o = tape_disk_multiload_->options;
                  o.three_and_a_half = !o.three_and_a_half;
                  show_tape_disk_capture();
                }
              },
              [this] { capture_tape_disk_loading(); },
          },
          TimelineStrip::Callbacks{
              [this](host::Timeline::Position p) { go_to(p); },
              [this] { set_state(State::Running); },
              [this](std::optional<host::Timeline::Position> from, host::Timeline::Position to) {
                save_timeline_movie(from, to);
              },
              [this](std::optional<host::Timeline::Position> from, host::Timeline::Position to) {
                save_timeline_video(from, to);
              },
              [this] { toggle_timeline(); },
          },
          reshoot_callbacks(),
          [this] { open_reshoot(); },
          media_desk_.get(),
          [this] { open_media_tool(); },
          [this] { toggle_timeline(); },
          [this](const std::string& id) { set_key_priority(key_priority(id)); },
          MusicBrowser::Callbacks{
              [this] { stop_music_scan(false); },
              [this](int i) { play_found_tune(i); },
              [this](int i) {
                if (music_scan_ && i >= 0 && static_cast<std::size_t>(i) < music_scan_->selected.size()) {
                  music_scan_->selected[static_cast<std::size_t>(i)] =
                      !music_scan_->selected[static_cast<std::size_t>(i)];
                  show_music_browser();
                }
              },
              [this] { (void)save_found_tunes_ay(); },
              [this] { open_found_tunes(); },
              [this](const std::string& format) { render_found_tunes(format); },
              [this] {
                std::filesystem::create_directories(jukebox_dir());
                const auto url = "file:///" + jukebox_dir().generic_string();
                SDL_OpenURL(url.c_str());
              },
              [this] { stop_music_scan(false); },
          },
          NowPlaying::Callbacks{
              [this](int song) {
                if (session_ && song >= 0) {
                  session_->seek_media(0, static_cast<std::size_t>(song));
                  set_state(State::Running);
                }
              },
              [this] { step_song(-1); },
              [this] { step_song(1); },
              [this] { step_song(0); },
              [this] { set_state(state_ == State::Running ? State::Halted : State::Running); },
              [this] { save_music_file_as(); },
              [this] { export_current_song(); },
              [this](int song) { add_to_playlist(song); },
              [this] { play_playlist(); },
              [this](int i) {
                if (i >= 0 && static_cast<std::size_t>(i) < playlist_.size()) {
                  playlist_.erase(playlist_.begin() + i);
                  now_playing_shown_.clear();
                }
              },
              [this](int i) {
                if (i > 0 && static_cast<std::size_t>(i) < playlist_.size()) {
                  std::swap(playlist_[static_cast<std::size_t>(i)], playlist_[static_cast<std::size_t>(i) - 1]);
                  now_playing_shown_.clear();
                }
              },
              [this] { save_playlist(); },
              [this] { export_playlist(); },
              [this] {
                playlist_.clear();
                now_playing_shown_.clear();
              },
              [this] { choose_music_scan_file(); },
              [this](int ch) { change_channel(ch, 0, true, false); },
              [this](int ch, int step) { change_channel(ch, step, false, false); },
              [this](int ch) { change_channel(ch, 0, false, true); },
          },
      });
  SDL_ShowWindow(window_);
  ui_->set_menu_key(hotkeys_.primary(Hotkey::Menu));
  if (!startup_notice.empty()) {
    notify(startup_notice);
  }
  if (!options_.core.empty()) {
    if (cores::find_core(options_.core) == nullptr) {
      throw std::runtime_error("unknown core '" + options_.core + "'");
    }
    start_core(options_.core);
  }
  if (!options_.games.empty()) {
    play_files(options_.games);
  }
  ui_->on_select_machine([this](const std::string& core, const std::string& model) {
    if (selected_game() != nullptr) {
      pick_game_model(core, model);  // (the machines' own list is hidden: a model of the game's)
    } else {
      select_machine(core, model);
    }
  });
  wire_shelf();
  show_continue();
  ui_->list_machines_by(frontend::machine_order(config_.get_string("launcher/order", "name")),
                        [this](frontend::MachineOrder order) {
                          config_.set_string("launcher/order", std::string(frontend::to_string(order)));
                          save_config();
                        });
  if (state_ == State::Launcher) {
    select_machine(options_.choose_core.empty() ? config_.get_string("launcher/last_core", "zxspectrum")
                                                : options_.choose_core);
    if (!options_.shelf_folders.empty()) {
      std::vector<std::string> folders;
      for (const auto& p : options_.shelf_folders) {
        const auto u = p.u8string();
        folders.emplace_back(u.begin(), u.end());
      }
      config_.set_string_list("shelf/folders", folders);
      scan_shelf();
    }
    if (options_.show_shelf || (options_.choose_core.empty() && config_.get_string("launcher/list", "machines") == "games")) {
      ui_->open_shelf(true);
    }
  }
  if (!options_.find_music.empty()) {
    start_music_scan(std::vector<std::filesystem::path>{path_from_utf8(options_.find_music.c_str())});
  }
  if (!options_.about.empty()) {
    ui_->about().open(options_.about);
  }
  if (options_.media_tool) {
    open_media_tool(options_.media_tool_files);
    media_desk_->act_all(options_.media_tool_do);
  }
  debug_->set_visible(options_.show_debug_tools);
  ui_->on_keyboard_click([this](const std::string& control) { keyboard_click(control); });
  ui_->on_core_menu([this](const std::string& id) { core_menu(id); });
  ui_->on_keyboard_zoom([this](int step) {
    const auto zoom = std::clamp<std::int64_t>(devices_settings_.get_int("keyboard_zoom") + 10 * step, 50, 200);
    devices_settings_.set("keyboard_zoom", zoom);
    save_config();
  });
  if (options_.show_firmware) {
    show_firmware(options_.firmware_one ? selected_core() : std::string());
  }
  if (!options_.search.empty()) {
    ui_->search_launcher(options_.search);
  }
  if (!options_.drop.empty()) {
    handle_dropped_files(options_.drop);  // --drop given several times: one drop of them all
  }
}

App::~App() {
  stop_shelf_scan();
  ffmpeg_progress_.cancel = true; // its thread is waited for as ffmpeg_download_ goes
  stop_music_scan(true);
  save_movie();
  if (dumper_) {
    try {
      dumper_->finish();
    } catch (const std::exception& e) {
      SDL_Log("Vitrine: %s", e.what());
    }
  }
  finish_vgm();
  finish_midi();
  save_printout(true);
  save_config();
  keep_session();
  keep_screen();
  keep_written_media(true); // first: what is in its file then needn't be among the saved games
  keep_save_ram();
  keep_image_changes(true);
  debug_->attach(nullptr); // before the machine it may be tracing goes
  typist_.reset();
  session_.reset();
  host_input_.reset();
  audio_.reset();
  debug_.reset();
  reshoot_.reset();
  ui_.reset();
  media_desk_.reset(); // stops what it is saving
  media_sound_.reset();
  filmed_picture_.reset();
  presenter_.reset();
  if (device_ != nullptr) {
    SDL_WaitForGPUIdle(device_);
    SDL_ReleaseWindowFromGPUDevice(device_, window_);
    SDL_DestroyGPUDevice(device_);
  }
  if (window_ != nullptr) {
    SDL_DestroyWindow(window_);
  }
  SDL_Quit();
}

// What the configuration says, into the settings in use.
void App::read_config() {
  hotkeys_.load(config_);
  // Until version 0.2.0 one choice was for every machine.
  if (const auto old = config_.get_string("host/input_priority", "hotkeys"); old != "hotkeys") {
    config_.set_string("key_priority", old);
  }
  std::vector<std::string> problems;
  host_settings_ = config_.get_settings("host", host_schema(), nullptr);
  dump_settings_ = config_.get_settings("recording", host::dump_schema(), nullptr);
  view_settings_ = config_.get_settings("view", view_schema(), nullptr); // older builds kept device options here
  if (config_.contains("devices")) {
    devices_settings_ = config_.get_settings("devices", devices_schema(), &problems);
  } else {
    // first run after the split: the options from where older builds kept them
    const auto from_view = config_.get_settings("view", devices_schema(), nullptr);
    const auto from_host = config_.get_settings("host", devices_schema(), nullptr);
    for (const auto& field : devices_schema().fields()) {
      const bool host_key =
          field.key == "drive_sounds" || field.key == "drive_sounds_level" || field.key == "artwork";
      devices_settings_.set(field.key, (host_key ? from_host : from_view).get(field.key));
    }
  }
  speed_settings_ = config_.get_settings("speed", speed_schema(), &problems);
  // Unthrottled (F3) mutes the sound, so it is for this session only, like fast-forward: a
  // forgotten toggle must not leave the next start silent.
  speed_settings_.set("unthrottled", false);
  for (const auto& p : problems) {
    SDL_Log("Vitrine: config: %s", p.c_str());
  }
  current_slot_ = static_cast<int>(std::clamp<std::int64_t>(config_.get_int("states/slot", 1), 1, kSlotCount));
}

void App::save_config() {
  if (window_ != nullptr) {
    const bool fullscreen = (SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN) != 0;
    const bool maximised = (SDL_GetWindowFlags(window_) & SDL_WINDOW_MAXIMIZED) != 0;
    config_.set_bool("window/fullscreen", fullscreen);
    config_.set_bool("window/maximized", maximised);
    if (!fullscreen && !maximised) {  // the size it goes back to, not the screen's
      int w = 0;
      int h = 0;
      SDL_GetWindowSize(window_, &w, &h);
      config_.set_int("window/width", w);
      config_.set_int("window/height", h);
    }
  }
  hotkeys_.save(config_);
  config_.set_settings("host", host_settings_);
  config_.set_settings("view", view_settings_);
  config_.set_settings("recording", dump_settings_);
  config_.set_settings("devices", devices_settings_);
  config_.set_settings("speed", speed_settings_);
  config_.set_int("states/slot", current_slot_);
  if (session_) {
    const auto& id = session_->factory().info().id;
    config_.set_settings(core_path(id, "settings"), session_->settings());
    config_.set_string_map(core_path(id, "changed_bindings"),
                           host::changed_bindings(input_chain_.bindings(), default_bindings_));
  }
  try {
    config_.save(config_path_);
  } catch (const std::exception& e) {
    SDL_Log("Vitrine: %s", e.what());
  }
}

int App::run() {
  last_ticks_ns_ = SDL_GetTicksNS();
  start_ns_ = last_ticks_ns_;
  ui_->set_ffmpeg_missing(ffmpeg_path().empty());
  // The machine's own thread (docs/emulation-thread.md). The main loop holds its lock through each pass, all but the
  // wait for the display (render()); the thread runs the frames while it can (emulation_step()).
  emu_thread_ = std::make_unique<frontend::EmulationThread>(
      [this] { return emulation_step(); }, [](std::int64_t ns) { SDL_DelayPrecise(static_cast<Uint64>(ns)); });
  emu_thread_->start();
  while (running_) {
    std::unique_lock<std::mutex> frame_lock(emu_thread_->mutex());
    frame_lock_ = &frame_lock;
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
      handle_event(event);
    }
    host_state_ = host_input_->poll();
    if (capture_) {
      process_capture(host_state_);
      hotkeys_.resync(host_state_);  // keys used while capturing must not fire hotkeys
      host_state_.pressed.clear();   // ...or reach the machine
    } else {
      const bool running = session_ && state_ == State::Running;
      hotkeys_.update(host_state_, session_ ? input_chain_.bound_names() : std::unordered_set<std::string>{},
                      running ? key_priority_ : KeyPriority::Vitrine); // (a menu has no use for the machine's keys)
      if (running && !hotkeys_.clash().empty()) {
        tell_of_clash(hotkeys_.clash());
      }
      if (key_priority_ == KeyPriority::Vitrine) {
        hotkeys_.strip_held(host_state_);
      }
      if (mouse_on_ui_) { // a click on the menu bar or on a panel is no click of the machine's mouse
        std::erase_if(host_state_.pressed, [](const std::string& name) { return name.starts_with("Mouse "); });
      }
      handle_hotkeys();
    }
    // The mouse cursor hides over a running game once the mouse is idle.
    if (state_ == State::Running && SDL_GetTicksNS() - last_mouse_move_ns_ > 2'500'000'000) {
      SDL_HideCursor();
    }
    // a captured mouse comes back once the machine stops (the menu, a pause) or no longer has a mouse
    if (mouse_captured_ && (state_ != State::Running || !machine_has_mouse())) {
      set_mouse_captured(false);
    }
    dialogs_->pump();
    update_ffmpeg_download();
    if (lua_) {
      lua_->tick();
      if (const auto code = lua_->exit_code(); code && !lua_->running()) {
        exit_code_ = *code;
        if (*code != 1) {  // client.exit() closes Vitrine; a script error (1) only stops the script
          running_ = false;
        }
        lua_.reset();
      }
    }
    debug_->attach(session_.get());
    const bool threaded = threaded_emulation();
    if (threaded != threaded_logged_) {
      SDL_Log("Vitrine: the machine runs on %s", threaded ? "its own thread" : "the main thread");
      threaded_logged_ = threaded;
    }
    if (!threaded) {
      step_emulation();
    }
    if (const auto hit = debug_->take_break(); hit && !rewinding_ && state_ == State::Running) {
      set_state(State::Halted);
      notify(*hit);
    }
    update_vibration();
    update_movie();
    update_artwork();
    update_needed_media();
    update_drive_status();
    update_tape_panel();
    update_disk_panel();
    update_cart_panel();
    update_port_swap();
    update_tape_disk_capture();
    update_timeline();
    update_movie_video();
    update_reshoot();
    update_media_tool();
    update_music_scan();
    update_now_playing();
    update_tape_racing();
    update_written_media();
    update_core_menu();
    update_keyboard();
    update_info();
    if (options_.show_bar && (state_ == State::Running || state_ == State::Halted)) {
      ui_->reveal_menu_button();
    }
    update_startup_screen();
    update_shelf();
    update_firmware();
    update_sums();
    ui_->update();
    debug_->build(state_ != State::Running, data_dir("paths/traces", "traces"));
    render();
    frame_lock_ = nullptr;
  }
  emu_thread_->stop();
  return exit_code_;
}

// Whether the emulation thread runs the frames now: in plain play. The VSync throttle runs a frame per display refresh
// (the main loop's own pace); a recording of the display draws it each frame; a Lua script and the dev options that act
// on the GUI from inside a frame keep everything on one thread; a stopped debugger stops the frames.
bool App::threaded_emulation() const {
  return emu_thread_ && session_ && state_ == State::Running && speed_settings_.get_bool("emulation_thread") &&
         speed_settings_.get_string("throttle") != "vsync" && !lua_ && !(dumper_ && dump_display_) &&
         !options_.pause_at && options_.click_keys.empty() && options_.drag_window.empty() &&
         !(debug_ && debug_->stopped());
}

// The emulation thread's step, with the lock held: the frames due now. It asks again in a millisecond.
std::int64_t App::emulation_step() {
  if (!threaded_emulation()) {
    return 0;
  }
  step_emulation();
  return 1'000'000;
}

void App::handle_event(SDL_Event& event) {
  if (event.type == SDL_EVENT_QUIT) {
    running_ = !media_tool_may_close();
    return;
  }
  if (debug_->process_event(event)) {
    return;  // a click or typing in a tool window
  }
  if (ui_->viewer().handle_event(event)) {
    return;  // the picture viewer's: zooming, dragging, its keys
  }
  host_input_->handle_event(event);
  if (event.type == SDL_EVENT_MOUSE_MOTION) {
    mouse_rel_x_ += event.motion.xrel;
    mouse_rel_y_ += event.motion.yrel;
    if (!mouse_captured_) {
      last_mouse_move_ns_ = SDL_GetTicksNS();
      SDL_ShowCursor();
      if (state_ == State::Running || state_ == State::Halted) {
        ui_->reveal_menu_button();
      }
    }
  }
  // Escape closes the About window, unless the machine runs
  if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE && ui_->about().is_open() &&
      state_ != State::Running && state_ != State::Halted) {
    ui_->about().close();
    return;
  }
  // the media tool's keys, while it is open over everything; Escape closes it once it has no use for it
  if (event.type == SDL_EVENT_KEY_DOWN && ui_->media_tool().is_open() && !capture_ && state_ != State::Running &&
      state_ != State::Halted) {
    if (ui_->media_tool().key(event.key)) {
      return;
    }
    if (event.key.key == SDLK_ESCAPE) {
      ui_->media_tool().close();
      return;
    }
  }
  // Escape is the machine's while it runs (CPC ESC, Spectrum BREAK mappings). In menus it backs out.
  if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE && !event.key.repeat && !capture_) {
    if (state_ == State::Launcher && ui_->firmware_open()) {
      ui_->hide_firmware();
      return;
    }
    if (ui_->tape_disk_tool().is_open()) {
      ui_->tape_disk_tool().close();
      return;
    }
    if (ui_->reshoot_tool().is_open()) {
      ui_->reshoot_tool().close();
      return;
    }
    if (ui_->sub_screen_open()) {
      ui_->show(Ui::Screen::Paused);
      return;
    }
    if (state_ == State::Menu) {
      set_state(State::Running);
      return;
    }
  }
  if (event.type == SDL_EVENT_WINDOW_DISPLAY_CHANGED) {
    check_vsync_rate();  // moved to a display with another refresh rate
  }
  // A drop of several files arrives as one DROP_FILE each between DROP_BEGIN and DROP_COMPLETE:
  // they are handled together, so a game's disks dropped at once make one set.
  if (event.type == SDL_EVENT_DROP_BEGIN) {
    pending_drops_.clear();
    return;
  }
  if (event.type == SDL_EVENT_DROP_FILE && event.drop.data != nullptr) {
    pending_drops_.push_back(path_from_utf8(event.drop.data));
    return;
  }
  if (event.type == SDL_EVENT_DROP_COMPLETE) {
    auto dropped = std::move(pending_drops_);
    pending_drops_.clear();
    if (!dropped.empty() && ui_->media_tool().is_open()) {
      media_desk_->take(dropped);
    } else if (!dropped.empty()) {
      handle_dropped_files(dropped);
    }
    return;
  }
  // While the machine runs, the keyboard belongs to it; the UI only gets window and mouse events.
  const bool keyboard_event = event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP ||
                              event.type == SDL_EVENT_TEXT_INPUT;
  if ((state_ == State::Running || state_ == State::Halted) && keyboard_event) {
    return;
  }
  if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && capture_ && capture_->page == "controls") {
    if (ui_->settings().over_capturing_row()) {
      return; // process_capture() sees the button
    }
    capture_.reset();
    ui_->settings().cancel_capture();
  }
  const bool free = ui_->process_event(event);
  if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
    mouse_on_ui_ = !free;
  }
  if (free && event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT &&
      state_ == State::Running) {
    press_picture_key(event.button);
  }
  // A click on the running picture gives a machine with a mouse the host's: but not one that landed on the menu bar
  // or a window of ours, which lie over the picture (it took the mouse away from the very menu it was aimed at).
  if (free && event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && !mouse_captured_ && state_ == State::Running &&
      machine_has_mouse()) {
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(window_, &w, &h);
    const auto& layout = presenter_->bezel_layout();
    const Rect pic = layout ? layout->screen : presenter_->content_rect(w, h);
    const float density = SDL_GetWindowPixelDensity(window_);
    const float x = event.button.x * density, y = event.button.y * density;
    if (x >= static_cast<float>(pic.x) && x < static_cast<float>(pic.x + pic.w) && y >= static_cast<float>(pic.y) &&
        y < static_cast<float>(pic.y + pic.h)) {
      set_mouse_captured(true);
    }
  }
}

// Shift+F7, or a click on the datacorder: the tape panel off, or back where it was.
void App::toggle_tape_panel() {
  const auto& now = devices_settings_.get_string("tape_panel");
  if (now != "off") {
    tape_panel_last_ = now;
  }
  devices_settings_.set("tape_panel", now == "off" ? tape_panel_last_ : std::string("off"));
}

// Shift+F5, or a click on the disk: likewise the disk panel.
void App::toggle_disk_panel() {
  const auto& now = devices_settings_.get_string("disk_panel");
  if (now != "off") {
    disk_panel_last_ = now;
  }
  devices_settings_.set("disk_panel", now == "off" ? disk_panel_last_ : std::string("off"));
}

// A floating window's close button.
void App::close_window(const std::string& id) {
  if (id == "tape" || id == "disk") {
    const auto key = id + "_panel";
    const auto& now = devices_settings_.get_string(key);
    if (now != "off") {
      (id == "tape" ? tape_panel_last_ : disk_panel_last_) = now;
    }
    devices_settings_.set(key, std::string("off"));
  } else if (id == "cartridge") {
    if (const auto& now = devices_settings_.get_string("cart_panel"); now != "off") {
      cart_panel_last_ = now;
    }
    devices_settings_.set("cart_panel", std::string("off"));
  } else if (id == "keyboard") {
    devices_settings_.set("keyboard", false);
  } else if (id == "art") {
    devices_settings_.set("box_art", std::string("off"));
  }
}

// Where the user left a floating window (fractions of the free area; nullopt: back in the stack),
// kept in the config as "windows/<id>".
void App::set_window_place(const std::string& id, std::optional<std::pair<float, float>> place) {
  if (place) {
    window_places_[id] = *place;
    config_.set_string("windows/" + id, std::to_string(place->first) + "," + std::to_string(place->second));
  } else {
    window_places_.erase(id);
    config_.set_string("windows/" + id, "");
  }
  save_config();  // at once: the place survives even if Vitrine doesn't close cleanly
}

std::optional<std::pair<float, float>> App::window_place(const std::string& id) {
  if (!window_places_loaded_) {
    window_places_loaded_ = true;
    for (const auto* w : {"tape", "disk", "cartridge", "keyboard", "art"}) {
      const auto text = config_.get_string(std::string("windows/") + w, "");
      float x = 0;
      float y = 0;
      if (std::sscanf(text.c_str(), "%f,%f", &x, &y) == 2) {
        window_places_[w] = {x, y};
      }
    }
  }
  const auto it = window_places_.find(id);
  return it == window_places_.end() ? std::nullopt : std::optional(it->second);
}

void App::handle_hotkeys() {
  if (hotkeys_.pressed(Hotkey::ToggleKeyboard)) {
    devices_settings_.set("keyboard", !devices_settings_.get_bool("keyboard"));
  }
  if (hotkeys_.pressed(Hotkey::ToggleDiskPanel)) {
    toggle_disk_panel();
  }
  if (hotkeys_.pressed(Hotkey::ToggleTapePanel)) {
    toggle_tape_panel();
  }
  if (hotkeys_.pressed(Hotkey::SwapPorts)) {
    toggle_port_swap();
  }
  if (hotkeys_.pressed(Hotkey::KeyboardJoystick)) {
    toggle_keyboard_joystick();
  }
  if (hotkeys_.pressed(Hotkey::DebugTools)) {
    debug_->set_visible(!debug_->visible());
  }
  if (hotkeys_.pressed(Hotkey::Fullscreen)) {
    const bool fullscreen = (SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN) != 0;
    SDL_SetWindowFullscreen(window_, !fullscreen);
  }

  const bool machine = state_ == State::Running || state_ == State::Halted;
  if (hotkeys_.pressed(Hotkey::Menu)) {
    if (ui_->sub_screen_open()) {
      ui_->show(Ui::Screen::Paused);  // back out of settings or states to the pause menu
      return;
    }
    if (machine) {
      set_state(State::Menu);
      return;
    }
    if (state_ == State::Menu) {
      set_state(State::Running);
      return;
    }
  }
  if (!machine) {
    return;
  }
  if (hotkeys_.pressed(Hotkey::Pause)) {
    set_state(state_ == State::Running ? State::Halted : State::Running);
  }
  if (hotkeys_.pressed(Hotkey::FrameAdvance)) {
    if (state_ == State::Running) {
      set_state(State::Halted);
    }
    frame_advance_pending_ = true;
    frame_advance_held_since_ = SDL_GetTicksNS();
  } else if (hotkeys_.released(Hotkey::FrameAdvance)) {
    frame_advance_held_since_.reset();
    update_status();
  }
  if (hotkeys_.pressed(Hotkey::NextSlot) || hotkeys_.pressed(Hotkey::PreviousSlot)) {
    const int step = hotkeys_.pressed(Hotkey::NextSlot) ? 1 : kSlotCount - 1;
    current_slot_ = (current_slot_ - 1 + step) % kSlotCount + 1;
    std::error_code ec;
    notify("Slot " + std::to_string(current_slot_) + (std::filesystem::exists(slot_path(current_slot_), ec) ? "" : "  (empty)"));
  }
  if (hotkeys_.pressed(Hotkey::SaveState)) {
    save_slot(current_slot_);
  }
  if (hotkeys_.pressed(Hotkey::LoadState)) {
    load_slot(current_slot_);
  }
  if (hotkeys_.pressed(Hotkey::ToggleThrottle)) {
    const bool unthrottled = !speed_settings_.get_bool("unthrottled");
    speed_settings_.set("unthrottled", unthrottled);
    apply_speed_settings();
    notify(unthrottled ? "Unthrottled" : "Throttled");
    save_config();
  }
  if (hotkeys_.pressed(Hotkey::ToggleInputPriority) && session_ != nullptr) {
    set_key_priority(next(key_priority_));
  }
  if (hotkeys_.pressed(Hotkey::ToggleReadOnly) && session_ != nullptr && session_->movie() != nullptr) {
    auto* movie = session_->movie();
    movie->set_read_only(!movie->read_only());
    notify(movie->read_only() ? "Movie read-only" : "Movie read-write");
  }
  if (hotkeys_.pressed(Hotkey::ToggleRewind) && session_ != nullptr) {
    if (session_->rewinder() == nullptr) {
      notify("Rewind is turned off (Settings, Vitrine)");
    } else {
      session_->set_rewind_suspended(!session_->rewind_suspended());
      notify(session_->rewind_suspended() ? "Rewind suspended" : "Rewind enabled");
    }
  }
  if (hotkeys_.pressed(Hotkey::IncreaseSpeed)) {
    change_speed(+1);
  }
  if (hotkeys_.pressed(Hotkey::DecreaseSpeed)) {
    change_speed(-1);
  }
  if (state_ == State::Running) {
    update_present_mode();
    set_rewinding(hotkeys_.held(Hotkey::Rewind));
    set_fast_forward(!rewinding_ && hotkeys_.held(Hotkey::FastForward));
    if (const bool turbo = !rewinding_ && hotkeys_.held(Hotkey::Turbo); turbo != turbo_) {
      turbo_ = turbo;
      audio_->silence();
      update_present_mode();
      update_status();
    }
  }
}

void App::notify(const std::string& text) {
  SDL_Log("Vitrine: notice: %s", text.c_str());  // in the log too, for automated runs
  if (view_settings_.get_bool("show_messages")) {
    ui_->notify(text);
  }
}

void App::set_rewinding(bool on) {
  if (on == rewinding_) {
    return;
  }
  rewinding_ = on;
  rewind_exhausted_noted_ = false;
  if (on && session_ != nullptr && session_->movie() != nullptr &&
      session_->movie()->mode() == host::MovieMode::Record) {
    session_->movie()->count_rerecord();  // BizHawk: once per rewind burst while recording
  }
  audio_->silence();  // rewind is muted; the stream restarts cleanly afterwards
  if (on && (session_ == nullptr || session_->rewinder() == nullptr)) {
    notify("Rewind is turned off (Settings, Vitrine)");
  }
  update_status();
}

std::filesystem::path App::slot_path(int slot) const {
  std::string media;
  if (auto* bay = session_->core().service<emu::MediaBay>()) {
    for (std::size_t i = 0; i < bay->slots().size() && media.empty(); ++i) {
      media = bay->inserted(i).value_or("");
    }
  }
  const auto dir = std::filesystem::path(config_.get_string("paths/states", (config_path_.parent_path() / "states").string()));
  return dir / session_->factory().info().id / (file_label(media) + ".Slot" + std::to_string(slot) + ".State");
}

std::filesystem::path App::thumbnail_path(int slot) const {
  auto p = slot_path(slot);
  return p.parent_path() / ".thumbnails" / (p.filename().string() + ".png");
}

void App::save_slot(int slot) {
  if (!session_) {
    return;
  }
  try {
    host::save_state_file(*session_, slot_path(slot));
    notify("Saved to slot " + std::to_string(slot));
  } catch (const std::exception& e) {
    notify(std::string("Could not save: ") + e.what());
  }
}

bool App::load_slot(int slot) {
  if (!session_) {
    return false;
  }
  const auto path = slot_path(slot);
  std::error_code ec;
  if (!std::filesystem::exists(path, ec)) {
    notify("Slot " + std::to_string(slot) + " is empty");
    return false;
  }
  try {
    const auto loaded = host::load_state_file(*session_, path);
    for (const auto& w : loaded.warnings) {
      SDL_Log("Vitrine: state %s: %s", path.string().c_str(), w.c_str());
    }
    show_framebuffer_png(loaded.framebuffer_png);
    audio_->silence();
    time_debt_ = 0;
    notify("Loaded slot " + std::to_string(slot));
    return true;
  } catch (const std::exception& e) {
    notify(std::string("Could not load: ") + e.what());
    return false;
  }
}

// Shows a loaded state's picture straight away (the core redraws only when its next frame runs).
void App::show_framebuffer_png(const std::vector<std::byte>& png) {
  if (png.empty()) {
    return;
  }
  SDL_Surface* decoded = IMG_Load_IO(SDL_IOFromConstMem(png.data(), png.size()), true);
  if (decoded == nullptr) {
    return;
  }
  SDL_Surface* argb = SDL_ConvertSurface(decoded, SDL_PIXELFORMAT_ARGB8888);
  SDL_DestroySurface(decoded);
  if (argb == nullptr) {
    return;
  }
  std::vector<std::uint32_t> pixels(static_cast<std::size_t>(argb->w) * argb->h);
  for (int y = 0; y < argb->h; ++y) {
    std::memcpy(pixels.data() + static_cast<std::size_t>(y) * argb->w,
                static_cast<const std::uint8_t*>(argb->pixels) + static_cast<std::ptrdiff_t>(y) * argb->pitch,
                static_cast<std::size_t>(argb->w) * 4);
  }
  const auto video = session_->core().video();
  const int vw = video.virtual_width > 0 ? video.virtual_width : argb->w;
  const int vh = video.virtual_height > 0 ? video.virtual_height : argb->h;
  presenter_->show_image(std::move(pixels), argb->w, argb->h, vw, vh);
  SDL_DestroySurface(argb);
}

void App::open_states(StatesScreen::Mode mode) {
  if (!session_) {
    return;
  }
  std::vector<StatesScreen::Slot> slots;
  for (int n = 1; n <= kSlotCount; ++n) {
    StatesScreen::Slot slot{n, false, "", ""};
    std::error_code ec;
    if (std::filesystem::exists(slot_path(n), ec)) {
      try {
        std::vector<std::byte> png;
        if (const auto info = host::peek_savestate(host::read_file(slot_path(n)), &png)) {
          slot.filled = true;
          const std::string when = local_time_text(info->saved_at);
          slot.detail = "frame " + std::to_string(info->frame) + (when.empty() ? "" : "  ·  " + when);
          if (!png.empty()) {
            const auto thumb = thumbnail_path(n);
            std::filesystem::create_directories(thumb.parent_path(), ec);
            std::ofstream(thumb, std::ios::binary).write(reinterpret_cast<const char*>(png.data()),
                                                         static_cast<std::streamsize>(png.size()));
            slot.thumbnail = thumb.generic_string();
          }
        }
      } catch (const std::exception&) {
        slot.detail = "unreadable";
      }
    }
    slots.push_back(std::move(slot));
  }
  ui_->states().open(mode, std::move(slots), current_slot_);
}

host::FirmwareManager& App::firmware() {
  if (!firmware_) {
    firmware_ = std::make_unique<host::FirmwareManager>(data_dir("paths/firmware", "firmware"), bundled_firmware_dir());
    for (const auto& [id, path] : config_.get_string_map("firmware/overrides")) {
      firmware_->set_override(id, path_from_utf8(path.c_str()));
    }
    for (const auto& [id, path] : config_.get_string_map("artwork/overrides")) {
      firmware_->artwork().choose(id, path_from_utf8(path.c_str()));
    }
  }
  return *firmware_;
}

// The cores the firmware page is about: the one it was opened for, or them all.
std::vector<const emu::CoreFactory*> App::firmware_cores() const {
  std::vector<const emu::CoreFactory*> cores;
  for (const auto* factory : cores::all_cores()) {
    if (firmware_core_.empty() || factory->info().id == firmware_core_) {
      cores.push_back(factory);
    }
  }
  return cores;
}

// Opens the page for one core, or for all (or, open already, reads it anew). The files are read on a thread of their own, since the first time
// every ROM is read whole: update_firmware() shows how far that is, then the list.
void App::show_firmware(const std::string& core) {
  firmware_core_ = core;
  firmware_check_.reset(); // (gives up one under way)
  firmware_check_ = std::make_unique<FirmwareCheck>();
  auto& check = *firmware_check_;
  for (const auto* factory : firmware_cores()) {
    const auto requirements = factory->firmware();
    check.requirements.insert(check.requirements.end(), requirements.begin(), requirements.end());
  }
  check.results = std::async(std::launch::async, [&check, &manager = firmware()] {
    return manager.resolve_all(check.requirements, &check.progress);
  });
  if (!ui_->firmware_open()) {
    ui_->show_firmware({}, firmware_core_.empty());
  }
  ui_->show_firmware_check(0, 0);
}

// Once a loop, while the firmware page's files are being read.
void App::update_firmware() {
  if (!firmware_check_) {
    return;
  }
  if (!ui_->firmware_open()) {
    firmware_check_.reset(); // closed before the end
    return;
  }
  auto& check = *firmware_check_;
  if (check.results.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
    ui_->show_firmware_check(check.progress.files, check.progress.total);
    return;
  }
  const auto results = check.results.get();
  firmware_check_.reset();
  list_firmware(results);
  if (options_.firmware_missing) {
    ui_->show_missing_firmware();
  }
  if (options_.firmware_end) {
    ui_->scroll_firmware_to_end();
  }
}

// `results` are in the order of the cores and of their requirements.
void App::list_firmware(const std::vector<host::FirmwareResolution>& results) {
  std::vector<Ui::FirmwareSystem> systems;
  std::size_t next = 0;
  for (const auto* factory : firmware_cores()) {
    Ui::FirmwareSystem system{factory->info().maker, factory->info().system, {}};
    for (const auto& req : factory->firmware()) {
      const auto& result = results.at(next++);
      Ui::FirmwareRow row;
      row.id = req.id;
      row.description = req.description;
      row.overridden = firmware().overrides().contains(req.id);
      row.detail = req.required ? "Required" : "Optional";
      for (const auto& known : req.known_dumps) {
        Ui::FirmwareDump dump;
        dump.sha1 = known.sha1;
        const auto sums = host::known_sums(known.sha1);
        dump.crc32 = sums.crc32;
        dump.md5 = sums.md5;
        dump.sha256 = sums.sha256;
        dump.size = known.size % 1024 == 0 ? std::to_string(known.size / 1024) + "K" : std::to_string(known.size) + " bytes";
        dump.label = known.label;
        dump.status = known.status == emu::KnownDump::Status::Ideal        ? "Ideal"
                      : known.status == emu::KnownDump::Status::Acceptable ? "Acceptable"
                                                                           : "Bad";
        dump.matched = result.dump && result.dump->sha1 == known.sha1;
        row.dumps.push_back(std::move(dump));
      }
      if (!result.found()) {
        row.status = req.required ? "Missing" : "Not installed";
        row.state = req.required ? "missing" : "optional";
      } else {
        using Source = host::FirmwareResolution::Source;
        row.status = result.source == Source::Bundled ? "Bundled"
                     : result.source == Source::User  ? "Installed"
                                                      : "Chosen";
        const auto filename = result.path.filename().u8string();
        row.detail += "  /  ";
        row.detail += reinterpret_cast<const char*>(filename.c_str());
        row.state = "ok";
        if (result.dump) {
          if (!result.dump->label.empty()) {
            row.detail += "  /  " + result.dump->label;
          }
          if (result.dump->status == emu::KnownDump::Status::Bad) {
            row.detail += "  /  Bad dump";
            row.state = "warn";
          }
        } else {
          row.detail += "  /  Unknown dump";
          row.state = "warn";
          try { // its checksums, to look it up with
            const auto path = result.path.u8string();
            for (const auto& file : host::file_sums({reinterpret_cast<const char*>(path.data()), path.size()})) {
              if (file.sums.sha1 == result.sha1) {
                row.dumps.insert(row.dumps.begin(),
                                 {file.sums.sha1, file.sums.crc32, file.sums.md5, file.sums.sha256,
                                  std::to_string(file.size) + " bytes", "your file", "Unknown", true});
              }
            }
          } catch (const std::exception&) { // it is gone by now
          }
        }
      }
      if (row.overridden && result.source != host::FirmwareResolution::Source::Override) {
        row.detail += "  /  Chosen file missing";
      }
      system.rows.push_back(std::move(row));
    }
    list_artwork(*factory, system.rows);
    if (!system.rows.empty() || !firmware_core_.empty()) {
      systems.push_back(std::move(system));
    }
  }
  ui_->show_firmware(std::move(systems), firmware_core_.empty());
}

// The artwork of a core's games, below its firmware: what was found for each, and by what.
void App::list_artwork(const emu::CoreFactory& factory, std::vector<Ui::FirmwareRow>& rows) {
  const auto games = factory.artwork();
  const auto matches = firmware().artwork().find(games);
  for (std::size_t at = 0; at < games.size(); ++at) {
    using How = host::ArtworkMatch::How;
    const auto& match = matches[at];
    Ui::FirmwareRow row;
    row.heading = at == 0 ? "Artwork" : "";
    row.id = std::string(emu::kArtworkFile) + games[at].id;
    row.description = games[at].title;
    row.detail = games[at].adds + "  /  " +
                 host::describe(match, (games[at].set.empty() ? games[at].id : games[at].set) + ".zip");
    row.overridden = firmware().artwork().choices().contains(games[at].id);
    row.status = match.found()                     ? "Found"
                 : match.how == How::Ambiguous     ? "Which game?"
                 : match.how == How::ChosenMissing ? "File missing"
                                                   : "Not installed";
    row.state = match.found() ? "ok" : match.how == How::None ? "optional" : "warn";
    rows.push_back(std::move(row));
  }
}

void App::choose_artwork(const std::string& id, bool clear) {
  const auto apply = [this, id](const std::filesystem::path& path) {
    if (!ui_->firmware_open() || state_ != State::Launcher) {
      return;
    }
    if (const auto fault = path.empty() ? std::string{} : host::artwork_fault(path); !fault.empty()) {
      notify("This file can't be used as artwork: " + fault);
      return;
    }
    auto choices = config_.get_string_map("artwork/overrides");
    if (path.empty()) {
      choices.erase(id);
    } else {
      choices[id] = reinterpret_cast<const char*>(path.u8string().c_str());
    }
    firmware().artwork().choose(id, path);
    config_.set_string_map("artwork/overrides", choices);
    save_config();
    show_firmware(firmware_core_);
  };
  if (clear) {
    apply({});
  } else {
    dialogs_->open({{"Artwork", "zip;png"}, {"All files", "*"}}, firmware().artwork().folder(), apply);
  }
}

void App::choose_firmware(const std::string& id, bool clear) {
  if (id.starts_with(emu::kArtworkFile)) {
    choose_artwork(id.substr(emu::kArtworkFile.size()), clear);
    return;
  }
  auto apply = [this, id](const std::filesystem::path& path) {
    if (!ui_->firmware_open() || state_ != State::Launcher) {
      return;
    }
    auto overrides = config_.get_string_map("firmware/overrides");
    if (path.empty()) {
      overrides.erase(id);
    } else {
      overrides[id] = reinterpret_cast<const char*>(path.u8string().c_str());
    }
    firmware().set_override(id, path);
    config_.set_string_map("firmware/overrides", overrides);
    save_config();
    show_firmware(firmware_core_);
  };
  if (clear) {
    apply({});
    return;
  }
  for (const auto* factory : cores::all_cores()) {
    for (const auto& req : factory->firmware()) {
      if (req.id != id) {
        continue;
      }
      dialogs_->open({{"All files", "*"}}, firmware().user_dir(), [this, req, apply](const auto& path) {
        if (firmware().identify(path, std::span(&req, 1))) {
          apply(path);
        } else {
          notify("This file does not match any known dump for " + req.description + ".");
        }
      });
      return;
    }
  }
}

bool App::install_firmware(const std::filesystem::path& path) {
  std::vector<emu::FirmwareRequirement> all;
  for (const auto* f : cores::all_cores()) {
    for (const auto& req : f->firmware()) {
      all.push_back(req);
    }
  }
  const auto found = firmware().identify(path, all);
  if (!found) {
    return false;
  }
  try {
    firmware().import(path);
    firmware().rescan();
    notify("Installed " + found->requirement->description + " (" + found->dump.label + ")");
  } catch (const std::exception& e) {
    notify(std::string("Could not install the ROM: ") + e.what());
  }
  if (ui_->firmware_open()) {
    show_firmware(firmware_core_);
  }
  return true;
}

// The start screen's right-hand side: `core_id`'s model `model`, or the one last used.
void App::select_machine(const std::string& core_id, const std::string& model, const emu::SettingsValues* sync) {
  const auto* factory = cores::find_core(core_id);
  if (factory == nullptr || !factory->info().on_launcher) {
    factory = cores::find_core("zxspectrum");  // (a core this build doesn't have, or a test one)
  }
  const auto& info = factory->info();
  Ui::Machine machine{info.id, info.system, info.maker, info.description, {}, {}, {}};
  if (info.year != 0) {
    machine.made += ", " + std::to_string(info.year);
  }
  std::vector<std::string> problems;
  selected_sync_ = sync != nullptr ? *sync
                                   : host::load_sync_settings(config_, *factory, &problems,
                                                              model.empty() ? std::nullopt : std::optional<std::string_view>(model));
  if (const auto* field = host::model_field(*factory)) {
    for (const auto& o : field->options) {
      // the machine's name is above them: "ZX Spectrum 128" is "128" here
      const auto prefix = info.system + " ";
      machine.models.push_back({o.value, o.label.starts_with(prefix) ? o.label.substr(prefix.size()) : o.label});
    }
    machine.model = selected_sync_->get_string(field->key);
  }
  machine.parts = host::parts_text(host::model_parts(*factory, machine.model));
  selected_factory_ = factory;
  selected_model_ = machine.model;

  // where it was left, else its start-up screen
  const auto last = screen_path(info.id, machine.model, false);
  const auto start = screen_path(info.id, machine.model, true);
  std::error_code ec;
  startup_due_ns_ = 0;
  if (std::filesystem::exists(last, ec)) {
    const auto played = std::filesystem::last_write_time(last, ec);
    const auto when = std::chrono::system_clock::now() +
                      std::chrono::duration_cast<std::chrono::seconds>(played - std::filesystem::file_time_type::clock::now());
    machine.made += "  ·  last played " + played_text(std::chrono::system_clock::to_time_t(when));
    ui_->show_machine_screen(last, "");
  } else if (std::filesystem::exists(start, ec)) {
    ui_->show_machine_screen(start, "");
  } else {
    // not at once: the arrow keys may be running through the list
    ui_->show_machine_screen({}, "");
    startup_due_ns_ = SDL_GetTicksNS() + 350'000'000;
  }
  ui_->show_machine(machine);
}

// The picture of a machine's screen, kept for the start screen: as it was left, or as it starts.
std::filesystem::path App::screen_path(const std::string& core_id, const std::string& model, bool startup) const {
  return data_dir("paths/screens", "screens") / core_id / ((model.empty() ? "machine" : model) + (startup ? ".start.png" : ".png"));
}

// The machine's screen as the user leaves it.
void App::keep_screen() {
  if (!session_ || !host::has_detail(session_->core().video())) {
    return;
  }
  const auto& factory = session_->factory();
  const auto* field = host::model_field(factory);
  const auto path = screen_path(factory.info().id, field != nullptr ? session_->sync_settings().get_string(field->key) : "", false);
  std::error_code ec;
  std::filesystem::create_directories(path.parent_path(), ec);
  const auto png = host::encode_png(session_->core().video());
  std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
}

// Has the selected machine's start-up screen taken when there is no picture of it yet.
void App::update_startup_screen() {
  if (state_ != State::Launcher || selected_factory_ == nullptr) {
    return;
  }
  if (startup_due_ns_ != 0 && SDL_GetTicksNS() >= startup_due_ns_) {
    startup_due_ns_ = 0;
    if (!startup_screens_) {
      startup_screens_ = std::make_unique<StartupScreens>(data_dir("paths/firmware", "firmware"), bundled_firmware_dir());
    }
    std::map<std::string, std::filesystem::path> chosen;
    for (const auto& [id, path] : firmware().overrides()) {
      chosen[id] = path;
    }
    ui_->show_machine_screen({}, "Starting it to see its screen…");
    startup_screens_->request({selected_factory_, *selected_sync_, std::move(chosen), selected_model_,
                               screen_path(selected_factory_->info().id, selected_model_, true)});
  }
  if (!startup_screens_) {
    return;
  }
  if (const auto done = startup_screens_->take();
      done && done->core == selected_factory_->info().id && done->model == selected_model_) {
    if (!done->error.empty()) {
      SDL_Log("Vitrine: no start-up screen for %s: %s", done->core.c_str(), done->error.c_str());
      ui_->show_machine_screen({}, "This model can't start yet. Check its firmware.");
    } else if (done->path.empty()) {
      ui_->show_machine_screen({}, "It shows nothing until something is loaded.");
    } else {
      ui_->show_machine_screen(done->path, "");
    }
  }
}

void App::start_model(const std::string& core_id, const std::string& model) {
  const auto* factory = cores::find_core(core_id);
  const auto* field = factory != nullptr ? host::model_field(*factory) : nullptr;
  if (field == nullptr) {
    return;
  }
  std::vector<std::string> problems;
  // the model's own per-model settings (its joysticks) come with it
  const auto sync = host::load_sync_settings(config_, *factory, &problems, model);
  // Remember the choice: it is highlighted next time, and the next quick start uses it.
  host::save_sync_settings(config_, *factory, sync);
  start_core(core_id);
}

void App::start_core(const std::string& core_id, std::optional<emu::SettingsValues> sync_override) {
  const emu::CoreFactory* factory = cores::find_core(core_id);
  if (factory == nullptr) {
    return;
  }
  if (startup_screens_) {
    startup_screens_->stop();  // its machine goes before the user's is made
  }
  startup_due_ns_ = 0;
  if (session_ && session_->movie() != nullptr) {
    stop_movie();
  }
  std::vector<std::string> problems;
  if (playing_ && playing_->core != core_id) {
    playing_.reset();
  }
  auto sync = sync_override ? *sync_override
              : playing_    ? playing_->sync
                            : host::load_sync_settings(config_, *factory, &problems);
  auto settings = config_.get_settings(core_path(core_id, "settings"), factory->settings_schema(), &problems);
  for (const auto& p : problems) {
    SDL_Log("Vitrine: config: %s/%s", core_id.c_str(), p.c_str());
  }

  // Drop the old chain before the session that owns its controller definition goes away.
  input_chain_ = {};
  (void)firmware();
  host::SessionOptions session_options;
  session_options.firmware = firmware_->provider(*factory);
  session_options.message = [this](std::string_view m) { notify(std::string(m)); };
  session_options.image_changes = image_changes_policy();
  debug_->attach(nullptr); // before the machine it may be tracing goes
  finish_vgm();            // (it reads the old machine)
  finish_midi();
  save_printout(true);
  keep_session();
  keep_screen();
  keep_written_media(true); // first: what is in its file then needn't be among the saved games
  keep_save_ram();
  keep_image_changes(false);
  try {
    typist_.reset();
    session_ = std::make_unique<host::Session>(*factory, sync, settings, std::move(session_options));
    crop_.reset();
    cards_gone_back_.clear();
    drive_sounds_->reset();
    ahead_ = nullptr;
    ahead_seconds_ = 0;
    ahead_too_slow_ = false;
    restore_save_ram();
    attach_printer();
    attach_midi();
  } catch (const std::exception& e) {
    // Most likely missing firmware: say exactly what, and stay where we are.
    std::string message = factory->info().system + " could not start: " + e.what();
    for (const auto& req : factory->firmware()) {
      const auto r = firmware_->resolve(req);
      if (req.required && !r.found()) {
        message += "  ·  missing " + req.description + " (put it in " + firmware_->user_dir().string() + ")";
      }
    }
    SDL_Log("Vitrine: %s", message.c_str());
    notify(message);
    if (session_) {
      stop_core();  // its input chain is already gone
    } else {
      set_state(State::Launcher);
    }
    return;
  }
  if (host_settings_.get_bool("rewind")) {
    host::RewindConfig rewind;
    rewind.buffer_bytes = static_cast<std::size_t>(host_settings_.get_int("rewind_buffer_mb")) * 1024 * 1024;
    session_->enable_rewind(rewind);
  }
  start_timeline();
  input_chain_ = host::InputChain(session_->controller());
  port_swap_media_key_ = "-";  // (the swap looked up again for this session's media)
  const auto cores_own = factory->default_bindings();
  default_bindings_ = host::default_bindings(cores_own, session_->controller());
  // Until December 2026 the configuration held every control's binding, blank ones too.
  if (const auto old = core_path(core_id, "bindings"); config_.contains(old)) {
    config_.set_string_map(core_path(core_id, "changed_bindings"),
                           host::changed_bindings(config_.get_string_map(old), cores_own));
    config_.erase(old);
  }
  auto bindings = default_bindings_;
  for (auto& [control, binding] : config_.get_string_map(core_path(core_id, "changed_bindings"))) {
    bindings[control] = binding;
  }
  input_chain_.set_bindings(bindings);
  key_priority_ = key_priority(config_.get_string(core_path(core_id, "key_priority"), config_.get_string("key_priority", "")));
  ui_->set_key_priority(to_string(key_priority_), label(key_priority_));

  // A movie's own settings are used for its playback only, not saved as the user's.
  if (!sync_override && !playing_) {
    host::save_sync_settings(config_, *factory, sync);
  }
  config_.set_string("launcher/last_core", core_id);
  save_config();

  if (api_) {
    api_->rebind(*session_, input_chain_);
  } else {
    api_ = std::make_unique<automation::Api>(*session_, input_chain_);
  }
  if (!options_.lua_script.empty() && !lua_started_) {
    lua_started_ = true;
    lua_ = std::make_unique<automation::LuaHost>(*api_, [](std::string_view line) {
      SDL_Log("lua: %.*s", static_cast<int>(line.size()), line.data());
    });
    try {
      lua_->start(options_.lua_script);
    } catch (const std::exception& e) {
      SDL_Log("Vitrine: %s", e.what());
      lua_.reset();
    }
  }

  update_window_title(factory, &sync);
  frame_ready_ = false;
  fast_forward_ = false;
  rewind_paused_for_racing_ = false;
  rewind_suspended_before_racing_ = false;
  time_debt_ = 0;
  audio_->begin(session_->core().refresh_rate());
  check_vsync_rate();
  ui_->set_running_core(factory->info().system, factory->info().name);
  set_state(State::Running);
  ui_->show_toast();
  constexpr std::uint64_t kMediaTime = 2'000'000'000; // a game's own media go in meanwhile
  needed_due_ns_ = SDL_GetTicksNS() + kMediaTime;
}

// A little after the start: a machine whose system is on a medium, and none is in, says so.
void App::update_needed_media() {
  if (needed_due_ns_ == 0 || state_ != State::Running || SDL_GetTicksNS() < needed_due_ns_) {
    return;
  }
  needed_due_ns_ = 0;
  if (const auto* bay = session_ ? session_->core().service<emu::MediaBay>() : nullptr) {
    if (const auto needed = host::missing_media(*bay); !needed.empty()) {
      notify(needed);
    }
  }
}

// The View readouts: emulation speed (frames emulated per wall-clock second, averaged over half a
// second), the frame and lag counters, and the input display - each optional.
void App::update_info() {
  const bool fps = view_settings_.get_bool("show_fps");
  const bool counter = view_settings_.get_bool("show_frame_counter");
  const bool lag = view_settings_.get_bool("show_lag_counter");
  const bool input = view_settings_.get_bool("show_input");
  if (!session_ || state_ == State::Launcher) {
    ui_->set_info("");
    ui_->set_input_display("");
    return;
  }
  if (input) {
    std::string pressed;
    const auto& frame = input_chain_.current();
    const auto buttons = session_->controller().buttons();
    for (std::size_t i = 0; i < buttons.size() && i < frame.button_count(); ++i) {
      if (frame.pressed(i)) {
        pressed += (pressed.empty() ? "" : "   ") + buttons[i].name;
      }
    }
    const auto axes = session_->controller().axes();
    for (std::size_t i = 0; i < axes.size() && i < frame.axis_count(); ++i) {
      if (frame.axis(i) != axes[i].spec.neutral) {
        pressed += (pressed.empty() ? "" : "   ") + axes[i].name + " " + std::to_string(frame.axis(i));
      }
    }
    ui_->set_input_display(pressed);
  } else {
    ui_->set_input_display("");
  }
  fps_ = speed_meter_.rate(SDL_GetTicksNS());
  update_rewind_racing();
  if (!fps && !counter && !lag) {
    ui_->set_info("");
    return;
  }
  std::string text;
  if (fps) {
    char buf[32];
    SDL_snprintf(buf, sizeof buf, "%.1f fps", fps_);
    text = buf;
  }
  const auto c = session_->core().counters();
  if (counter) {
    text += (text.empty() ? "" : "   ·   ") + std::string("frame ") + std::to_string(c.frame);
  }
  if (lag) {
    text += (text.empty() ? "" : "   ·   ") + std::string("lag ") + std::to_string(c.lag_count);
  }
  ui_->set_info(text);
}

// Rewind capture while racing (see the "rewind_racing" setting): scaled by the measured speed.
void App::update_rewind_racing() {
  const bool racing = this->racing();
  const auto& mode = host_settings_.get_string("rewind_racing");
  const double nominal = session_->core().refresh_rate().to_double();
  std::uint32_t scale = 1;
  if (racing && mode == "scale" && nominal > 0) {
    scale = static_cast<std::uint32_t>(std::clamp(fps_ / nominal, 1.0, 64.0) + 0.5);
  }
  session_->set_rewind_interval_scale(scale);
  if (const bool pause = racing && mode == "pause"; pause != rewind_paused_for_racing_) {
    rewind_paused_for_racing_ = pause;
    if (pause) {
      rewind_suspended_before_racing_ = session_->rewind_suspended();  // Toggle Rewind's choice
    }
    session_->set_rewind_suspended(pause || rewind_suspended_before_racing_);
  }
}

// The bezel to draw (View > Bezel), or null for none.
const BezelModel* App::bezel_model() const {
  if (view_settings_.get_string("bezel") == "off") {
    return nullptr;
  }
  return machine_monitor();
}

// The monitor or TV the machine is plugged into, drawn or not (its tube's mask draws in the CRT style
// either way).
BezelTube App::machine_tube() const {
  const auto screen =
      session_ && options_.bezel.empty() ? machine_screen(session_->factory(), session_->sync_settings()) : Screen{};
  return screen_tube(machine_monitor(), screen, view_settings_.get_bool("tube_mask"));
}

const BezelModel* App::machine_monitor() const {
  if (!session_) {
    return nullptr;
  }
  return options_.bezel.empty() ? frontend::machine_monitor(session_->factory().info().id, session_->sync_settings(), session_->settings())
                                : find_bezel(options_.bezel);
}

BezelFit App::bezel_fit() const { return frontend::bezel_fit(view_settings_.get_string("bezel_fit")); }

// The case's lettering, laid over where the presenter drew it.
void App::update_bezel_text() {
  const auto& layout = presenter_->bezel_layout();
  const auto* model = bezel_model();
  if (!layout || model == nullptr || state_ == State::Launcher) {
    ui_->set_bezel_text({});
    return;
  }
  ui_->set_bezel_text(bezel_lettering(*model, *layout));
}

void App::apply_host_settings() {
  presenter_->set_integer_scaling(view_settings_.get_bool("integer_scaling"));
  {
    presenter_->set_style(picture_style(view_settings_.get_string("picture_style")));
  }
  audio_->set_volume(static_cast<float>(host_settings_.get_int("volume")) / 100.0f);
  if (session_) {
    session_->set_image_changes(image_changes_policy());
  }
}

host::ImageChangesPolicy App::image_changes_policy() const {
  return {host_settings_.get_bool("large_image_changes"), host_settings_.get_bool("large_image_write")};
}

void App::open_settings() {
  if (!session_) {
    return;
  }
  std::vector<SettingsScreen::SettingsPage> pages;
  pages.push_back({"view", "View", "What is shown over the picture. Shared by every machine.", view_settings_, false});
  pages.push_back({"speed", "Speed", "How fast emulation runs and what paces it. Shared by every machine.",
                   speed_settings_, false});
  pages.push_back({"host", "Vitrine", "Options for Vitrine itself, shared by every machine.", host_settings_, false});
  pages.back().resets = {{"everything", "Reset everything…",
                          "Every setting, control and folder goes back to how Vitrine came, and the machine stops. The "
                          "old configuration is kept as a copy. Saved games, states, movies, firmware and games stay."}};
  pages.push_back({"recording", "Recording", recording_note(), dump_settings_, false});

  std::vector<SettingsScreen::BindingPage> binding_pages;
  SettingsScreen::BindingPage hotkeys{"hotkeys", "Hotkeys",
                                      "Vitrine's own keys. Where the machine uses the same one, Keys in the menu bar "
                                      "says who gets it. The keys for a machine's own panels are in its menu.",
                                      {},
                                      {{"hotkeys", "Reset the hotkeys", ""}}};
  for (std::size_t i = 0; i < static_cast<std::size_t>(Hotkey::Count); ++i) {
    const auto h = static_cast<Hotkey>(i);
    if (h != Hotkey::ToggleKeyboard && h != Hotkey::ToggleTapePanel && h != Hotkey::ToggleDiskPanel) {
      hotkeys.rows.push_back({hotkey_info(h).id, hotkey_info(h).label, hotkeys_.binding_text(h)});
    }
  }
  binding_pages.push_back(std::move(hotkeys));
  ui_->settings().open(std::move(pages), std::move(binding_pages));
}

// The machine's own settings, from its menu: how it is built, its picture and sound, its devices'
// options and its controls. Only what this machine has is shown. tab: a page id to open on.
void App::open_core_settings(const std::string& tab) {
  if (!session_) {
    return;
  }
  if (state_ == State::Running || state_ == State::Halted) {
    set_state(State::Menu);
  }
  const auto& factory = session_->factory();
  auto& core = session_->core();
  const auto& system = factory.info().system;
  std::vector<SettingsScreen::SettingsPage> pages;
  auto saved_sync = machine_sync(factory);
  const bool sync_pending = saved_sync.to_json() != session_->sync_settings().to_json();
  pages.push_back({"sync", "Machine", "How the " + system +
                                          " is built. Changes take effect when the machine restarts (here, or "
                                          "Machine > Reset or Power off and on), and are stored with savestates "
                                          "and movies.",
                   std::move(saved_sync), true, sync_pending});
  pages.back().factory = &factory;  // groups, the model's own settings, presets
  if (!factory.settings_schema().fields().empty()) {
    pages.push_back({"core", "Picture & sound", "Cosmetic options for the " + system + ". They apply immediately.",
                     session_->settings(), false});
  }

  // the device options this machine has a use for
  const bool tape = core.service<emu::TapeDeckStatus>() != nullptr;
  const auto* disk_info = core.service<emu::DiskInfo>();
  const bool disk = disk_info != nullptr && disk_info->disk_drives() > 0;
  const bool keyboard = core.service<emu::OnScreenKeyboard>() != nullptr;
  const bool bay = core.service<emu::MediaBay>() != nullptr;
  std::vector<std::string> fields;
  const auto add = [&fields](bool has, std::initializer_list<const char*> keys) {
    if (has) {
      fields.insert(fields.end(), keys.begin(), keys.end());
    }
  };
  add(tape, {"tape_speed", "datacorder", "tape_panel"});
  add(disk, {"disk_speed", "disk_art"});
  add(!host::machine_drives(core).empty(), {"disk_panel"});
  add(host::has_cartridge_slot(core), {"cart_panel"});
  add(core.service<emu::DriveLight>() != nullptr, {"drive_light"});
  add(keyboard, {"keyboard", "keyboard_position", "keyboard_zoom"});
  add(bay, {"box_art", "artwork"});
  add(core.service<emu::DriveActivity>() != nullptr, {"drive_sounds", "drive_sounds_level", "drive_motor_sound"});
  if (!fields.empty()) {
    pages.push_back({"devices", "Devices",
                     "The " + system + "'s tape, disks, cartridge, keyboard and artwork, as Vitrine shows them. "
                     "Shared by every machine that has them; they apply immediately.",
                     devices_settings_, false, false, std::move(fields)});
  }

  std::vector<SettingsScreen::BindingPage> binding_pages;
  SettingsScreen::BindingPage controls{"controls",
                                       "Controls",
                                       "The " + system +
                                           "'s controls. Each can have a key or mouse button and a gamepad button at "
                                           "the same time. Click one, then press "
                                           "what you want there. Where Vitrine uses the same key, Keys in the menu "
                                           "bar says who gets it.",
                                       {},
                                       {{"machine", "Reset this machine's controls", ""},
                                        {"machines", "Reset every machine's controls…",
                                         "The controls of every machine go back to their defaults, on the keyboard and "
                                         "on gamepads."}}};
  const auto bindings = input_chain_.bindings();
  for (const auto& button : session_->controller().buttons()) {
    const auto it = bindings.find(button.name);
    controls.rows.push_back({button.name, button.name, it != bindings.end() ? it->second : ""});
  }
  for (const auto& axis : session_->controller().axes()) {
    if (axis.category != "Mouse" && !host::points_at_picture(axis.name)) {
      const auto it = bindings.find(axis.name);
      controls.rows.push_back(
          {axis.name, axis.name + " (push a stick, or press two keys)", it != bindings.end() ? it->second : ""});
    }
  }
  binding_pages.push_back(std::move(controls));
  SettingsScreen::BindingPage keys{"hotkeys", "Panel keys", "Vitrine's keys for the " + system + "'s panels.", {}};
  const auto add_key = [&](bool has, Hotkey h) {
    if (has) {
      keys.rows.push_back({hotkey_info(h).id, hotkey_info(h).label, hotkeys_.binding_text(h)});
    }
  };
  add_key(keyboard, Hotkey::ToggleKeyboard);
  add_key(tape, Hotkey::ToggleTapePanel);
  add_key(disk, Hotkey::ToggleDiskPanel);
  if (!keys.rows.empty()) {
    binding_pages.push_back(std::move(keys));
  }

  int index = 0;
  for (std::size_t i = 0; i < pages.size(); ++i) {
    if (pages[i].id == tab) {
      index = static_cast<int>(i);
    }
  }
  for (std::size_t i = 0; i < binding_pages.size(); ++i) {
    if (binding_pages[i].id == tab) {
      index = static_cast<int>(pages.size() + i);
    }
  }
  ui_->settings().open(std::move(pages), std::move(binding_pages), system);
  ui_->settings().select_tab(index);
}

// Tells once for each machine that a key is wanted by both, and where to choose.
void App::tell_of_clash(const std::string& key) {
  const auto told = core_path(session_->factory().info().id, "key_priority_told");
  if (config_.get_bool(told, false)) {
    return;
  }
  config_.set_bool(told, true);
  notify(key + " is a key of Vitrine and of the machine. " +
         (key_priority_ == KeyPriority::Vitrine   ? "Vitrine took it"
          : key_priority_ == KeyPriority::Machine ? "The machine took it"
                                                  : "Both took it") +
         ": change that with Keys in the menu bar");
  save_config();
}

void App::set_key_priority(KeyPriority priority) {
  if (!session_) {
    return;
  }
  key_priority_ = priority;
  const auto& id = session_->factory().info().id;
  config_.set_string(core_path(id, "key_priority"), to_string(priority));
  config_.set_bool(core_path(id, "key_priority_told"), true); // (they know)
  ui_->set_key_priority(to_string(priority), label(priority));
  notify(priority == KeyPriority::Vitrine   ? "Keys: Vitrine first"
         : priority == KeyPriority::Machine ? "Keys: machine first (hotkeys on its keys do nothing)"
                                            : "Keys: both get them");
  save_config();
}

void App::reset_to_defaults(const std::string& what) {
  if (!session_) {
    return;
  }
  capture_.reset();
  if (what == "hotkeys") {
    for (std::size_t i = 0; i < static_cast<std::size_t>(Hotkey::Count); ++i) {
      const auto h = static_cast<Hotkey>(i);
      hotkeys_.restore_default(h);
      ui_->settings().set_binding("hotkeys", hotkey_info(h).id, hotkeys_.binding_text(h));
    }
    ui_->set_menu_key(hotkeys_.primary(Hotkey::Menu));
    save_config();
    notify("The hotkeys are back to their defaults");
  } else if (what == "machine" || what == "machines") {
    if (what == "machines") {
      for (const auto* factory : cores::all_cores()) {
        config_.erase(core_path(factory->info().id, "changed_bindings"));
        config_.erase(core_path(factory->info().id, "bindings"));
      }
    }
    restore_default_bindings();
    notify(what == "machine" ? "The controls are back to their defaults"
                             : "The controls of every machine are back to their defaults");
  } else if (what == "everything") {
    reset_everything();
  }
}

void App::reset_everything() {
  stop_core();
  std::filesystem::path copy;
  try {
    copy = config_.reset(config_path_);
  } catch (const std::exception& e) {
    SDL_Log("Vitrine: %s", e.what());
    notify("Nothing was reset: the old configuration could not be kept");
    return;
  }
  read_config();
  firmware_.reset();
  shelf_.reset();
  apply_speed_settings();
  apply_host_settings();
  ui_->set_menu_key(hotkeys_.primary(Hotkey::Menu));
  save_config();
  select_machine(config_.get_string("launcher/last_core", "zxspectrum"));
  notify("Everything is back to its defaults. The old configuration is " + copy.filename().string());
}

void App::restore_default_bindings() {
  for (const auto& [control, binding] : input_chain_.bindings()) {
    const auto at = default_bindings_.find(control);
    const auto text = at != default_bindings_.end() ? at->second : std::string();
    input_chain_.set_binding(control, text);
    if (text != binding) {
      ui_->settings().set_binding("controls", control, text);
    }
  }
  save_config();
}

// Rebinding: the first key or pad button pressed after capture began (with any modifiers held as
// a chord) becomes the binding, in place of what its device (keyboard and mouse, or gamepad) had. Escape cancels,
// Delete clears the column that was clicked. A machine's control takes a mouse button too, clicked on its own column: a
// click anywhere else ends the capture (handle_event).
void App::process_capture(const host::HostInput& raw) {
  auto& cap = *capture_;
  // Keys released since capture began may count again when re-pressed.
  std::erase_if(cap.baseline.pressed, [&](const std::string& n) { return !raw.is_pressed(n); });

  if (SDL_GetTicksNS() - cap.started_ns < 400'000'000) { // a double click on the row binds no mouse button
    for (const auto& name : raw.pressed) {
      if (name.starts_with("Mouse ")) {
        cap.baseline.pressed.insert(name);
      }
    }
  }

  std::string key;
  const bool analogue = cap.page == "controls" && session_ && session_->controller().find_axis(cap.name).has_value();
  if (analogue) { // the first stick pushed most of the way: reversed if that was left or up
    constexpr float kPushed = 0.7f;
    for (const auto& [name, value] : raw.axes) {
      if (std::abs(value) < kPushed) {
        cap.baseline.axes.erase(name);
      } else if (!cap.baseline.axes.contains(name)) {
        key = (value < 0.0f ? "-" : "") + name;
        break;
      }
    }
  }
  for (const auto& name : raw.pressed) {
    if (analogue && (!is_keyboard_key(name) || name == cap.first_key)) {
      continue; // (a pad's sticks and cross are axes there)
    }
    if (!cap.baseline.is_pressed(name) && !host::is_modifier(name) &&
        (cap.page == "controls" || !name.starts_with("Mouse "))) {
      key = name;
      break;
    }
  }
  if (key.empty()) {
    return;
  }

  const bool key_pair = analogue && is_keyboard_key(key) && key != "Escape" && key != "Delete";
  if (key_pair && cap.first_key.empty()) {
    cap.first_key = key;
    cap.baseline.pressed.insert(key);
    const bool vertical = cap.name.ends_with("Y");
    notify(key + (vertical ? " is up: now press the key for down" : " is left: now press the key for right"));
    return;
  }
  if (key_pair) {
    key = cap.first_key + " to " + key;
  }
  const std::string page = cap.page;
  const std::string target = cap.name;
  const auto clicked = cap.column;
  capture_.reset();
  if (key == "Escape") {
    ui_->settings().cancel_capture();
    return;
  }
  std::string text;
  if (analogue && key != "Delete") {
    text = key;
  } else if (key != "Delete") {
    for (const char* mod : {"Ctrl", "Shift", "Alt", "Gui"}) {
      if (raw.is_pressed(mod)) {
        text += std::string(mod) + "+";
      }
    }
    text += key;
  }
  const auto change = [&](const std::string& now) {
    using Device = host::Binding::Device;
    const auto bound = host::Binding::parse(text);
    const auto device = bound.empty() ? clicked : bound.on(Device::Gamepad).empty() ? Device::Keys : Device::Gamepad;
    return host::Binding::parse(now).replaced(device, bound).to_string();
  };
  std::string whole;
  if (page == "controls" && session_) {
    const auto bindings = input_chain_.bindings();
    const auto now = bindings.find(target);
    whole = change(now != bindings.end() ? now->second : std::string());
    input_chain_.set_binding(target, whole);
  } else if (page == "hotkeys") {
    if (const auto h = find_hotkey(target)) {
      whole = change(hotkeys_.binding_text(*h));
      hotkeys_.set_binding(*h, whole);
    }
  }
  ui_->settings().set_binding(page, target, whole);
  std::string message = whole.empty() ? target + " is now unbound" : target + " bound to " + whole;
  // Warn about a key that is now both a hotkey and a machine control.
  if (!text.empty() && page == "controls") {
    for (const auto h : hotkeys_.using_name(key)) {
      message += "  ·  also the \"" + std::string(hotkey_info(h).label) + "\" hotkey";
    }
  } else if (!text.empty() && page == "hotkeys" && session_ && input_chain_.bound_names().contains(key)) {
    message += "  ·  also a control of the machine (see Keys in the menu bar)";
  }
  notify(message);
  ui_->set_menu_key(hotkeys_.primary(Hotkey::Menu));
  save_config();
}

std::filesystem::path App::data_dir(std::string_view key, std::string_view fallback) const {
  return config_.get_string(key, (config_path_.parent_path() / std::string(fallback)).string());
}

void App::open_media() {
  if (!session_) {
    return;
  }
  auto* bay = session_->core().service<emu::MediaBay>();
  if (bay == nullptr) {
    notify("This machine has no media slots");
    return;
  }
  std::vector<MediaScreen::Slot> slots;
  const host::RecentMedia recent(config_);
  recent_shown_.assign(bay->slots().size(), {});
  for (std::size_t i = 0; i < bay->slots().size(); ++i) {
    const auto& info = bay->slots()[i];
    // the entries whose files are all still there (one on an unplugged drive stays listed for when
    // it is back)
    for (auto& entry : recent.list(session_->factory().info().id, info.id)) {
      if (std::ranges::all_of(entry, [](const std::filesystem::path& p) {
            std::error_code ec;
            return std::filesystem::is_regular_file(p, ec);
          })) {
        recent_shown_[i].push_back(std::move(entry));
      }
    }
    std::string formats;
    for (const auto& ext : info.extensions) {
      std::string upper = ext;
      std::transform(upper.begin(), upper.end(), upper.begin(),
                     [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
      formats += (formats.empty() ? "" : ", ") + upper;
    }
    const auto in = bay->current(i);
    slots.push_back({info.label, bay->inserted(i).value_or(""), formats, bay->queue(i), in ? static_cast<int>(*in) : -1,
                     info.queues, recent_shown_[i], bay->write_protected(i), bay->new_card(i).has_value(),
                     !slot_files(i).empty()});
  }
  MediaScreen::Tape tape;
  if (const auto* deck = session_->core().service<emu::TapeDeckStatus>(); deck != nullptr && deck->loaded()) {
    tape.present = true;
    tape.loaded = true;
    tape.playing = deck->playing();
    tape.recording = deck->tape_recording();
    tape.can_record = !deck->controls().record.empty();
    tape.blocks = deck->blocks();
    tape.current = deck->current_block();
    tape.status = std::string(tape.recording ? "Recording" : tape.playing ? "Playing" : "Stopped") + "  ·  block " +
                  std::to_string(tape.current + 1) + " of " + std::to_string(tape.blocks.size());
  } else if (deck != nullptr && !deck->controls().record.empty() && deck->blank_tape()) {
    // an empty deck: Record puts in a blank tape to record on
    tape.present = true;
    tape.recording = deck->tape_recording();
    tape.can_record = true;
    tape.status = tape.recording ? "Recording onto a blank tape" : "No tape on it: Record puts in a blank tape";
  }
  ui_->media().open(std::move(slots), std::move(tape));
}

// A transport button presses the core's own control for one frame (so a movie records it) and runs
// that frame, so the panel shows the result straight away.
// The on-screen keyboard (View > On-screen keyboard), shown while the machine runs.
// The tape panel (View > Tape panel): the tape's blocks when they change, the head every frame.
namespace {
// Short names for a queue's media ("Side A", "Disk 2"): defined with the disk panel's below.
std::vector<std::string> disk_labels(const std::vector<std::string>& names);
} // namespace

void App::update_tape_panel() {
  const auto& where = devices_settings_.get_string("tape_panel");
  const auto* deck = session_ ? session_->core().service<emu::TapeDeckStatus>() : nullptr;
  const bool show = deck != nullptr && where != "off" && state_ != State::Launcher;
  tape_panel_docked_ = show && where == "left" ? -1 : show && where == "right" ? 1 : 0;
  auto& panel = ui_->tape_panel();
  if (!show) {
    if (panel.visible()) {
      panel.hide();
    }
    return;
  }
  std::string name;
  if (auto* bay = session_->core().service<emu::MediaBay>()) {
    name = bay->inserted(deck->media_slot()).value_or("");
  }
  // the blocks only when the tape (or its length) changed: cheap to compare, dear to rebuild
  if (name != tape_panel_name_ || deck->blocks().size() != tape_panel_blocks_) {
    tape_panel_name_ = name;
    tape_panel_blocks_ = deck->blocks().size();
    panel.set_tape(name, deck->loaded() ? deck->block_details() : std::vector<emu::TapeDeckStatus::Block>{},
                   deck->loaded() ? deck->loader() : std::string());
  }
  panel.set_position(deck->current_block(), deck->playing(), deck->position_seconds(), deck->length_seconds(),
                     deck->tape_recording(), !deck->controls().record.empty());
  // the deck's tapes, to switch between (a game's sides), as the disk panel lists its disks
  std::vector<TapePanel::QueueEntry> queue;
  if (const auto* bay = session_->core().service<emu::MediaBay>()) {
    const auto names = bay->queue(deck->media_slot());
    const auto labels = disk_labels(names);
    const auto in = bay->current(deck->media_slot());
    for (std::size_t i = 0; i < names.size(); ++i) {
      queue.push_back({labels[i].starts_with("Disk ") ? "Tape " + labels[i].substr(5) : labels[i], names[i], in && *in == i});
    }
  }
  panel.set_queue(queue);
  panel.set_can_make_disk(session_->factory().info().id == "zxspectrum");
  ui_->set_floating("tape", where == "floating", window_place("tape"));
  panel.show(where == "left" ? TapePanel::Placement::Left : where == "right" ? TapePanel::Placement::Right
                                                                             : TapePanel::Placement::Floating);
}

// The tape-to-+3-disk tool, for the tape that is in (the tape panel's "Make +3 disk...").
// ---- the core's own menu ----

void App::update_core_menu() {
  std::vector<Ui::CoreMenuItem> items;
  if (session_) {
    if (auto* rec = session_->core().service<emu::InputRecording>()) {
      const auto format = rec->recording_format();
      const auto p = rec->playback();
      items.push_back({"rzx_play", "Play " + format + " recording…"});
      if (p.playing) {
        items.push_back({"rzx_stop_play", "Stop " + format + " playback: play on from here"});
        items.push_back({"rzx_take_over", "Take over: play on and record, keeping the " + format + " so far"});
      } else if (rec->recording()) {
        items.push_back({"rzx_finish", "Stop " + format + " recording and save…"});
      } else {
        items.push_back({"rzx_record", "Record " + format + " from here"});
      }
    }
    auto& core = session_->core();
    if (core.service<emu::SnapshotExport>() != nullptr && core.service<emu::TapeDeckStatus>() != nullptr) {
      if (!items.empty()) {
        items.push_back({"", ""});
      }
      items.push_back({"tape_disk", "Tape to +3 disk…"});
    }
    // the jukebox's music finder: in the player, from any tape or disk; in a Spectrum or a C64, from its own
    const auto& id = session_->factory().info().id;
    if (id == "jukebox" || id == "zxspectrum" || id == "c64") {
      if (!items.empty() && id != "jukebox") {
        items.push_back({"", ""});
      }
      if (id != "jukebox") {
        items.push_back({"find_music", "Find the music in this game…"});
      } else {
        items.push_back({"find_music_file", "Find music in a tape, disk or snapshot…"});
      }
      if (music_scan_ && !ui_->music_browser().is_open()) {
        items.push_back({"show_music", "Show the music found"});
      }
    }
    // a C64 freezer cartridge's button (the Action Replay's, the Final Cartridge III's)
    if (id == "c64") {
      if (!items.empty()) {
        items.push_back({"", ""});
      }
      items.push_back({"freeze", "Press the cartridge's Freeze button"});
    }
    // the joystick ports swapped, for a machine whose games disagree on the port (the C64's)
    if (input_chain_.can_swap_ports() && id == "c64") {
      if (!items.empty()) {
        items.push_back({"", ""});
      }
      items.push_back({"swap_ports", input_chain_.ports_swapped() ? "Joystick ports: swapped" : "Swap the joystick ports"});
    }
    // the cursor keys as the joystick, for a machine whose own keys they are otherwise
    if (!host::keyboard_joystick(default_bindings_, session_->controller()).empty()) {
      if (!items.empty() && items.back().id != "swap_ports") {
        items.push_back({"", ""});
      }
      items.push_back({"keyboard_joystick", input_chain_.keyboard_joystick() ? "Joystick on the cursor keys: on"
                                                                             : "Joystick on the cursor keys"});
    }
    // the machine's panels, shown or hidden
    std::vector<Ui::CoreMenuItem> panels;
    if (core.service<emu::OnScreenKeyboard>() != nullptr) {
      panels.push_back({"toggle_keyboard", devices_settings_.get_bool("keyboard") ? "Hide the on-screen keyboard"
                                                                                  : "Show the on-screen keyboard"});
    }
    if (core.service<emu::TapeDeckStatus>() != nullptr) {
      panels.push_back({"toggle_tape_panel", devices_settings_.get_string("tape_panel") != "off" ? "Hide the tape panel"
                                                                                                : "Show the tape panel"});
    }
    if (host::has_cartridge_slot(core)) {
      panels.push_back({"toggle_cart_panel", devices_settings_.get_string("cart_panel") != "off"
                                                 ? "Hide the cartridge panel"
                                                 : "Show the cartridge panel"});
    }
    if (!host::machine_drives(core).empty()) {
      panels.push_back({"toggle_disk_panel", devices_settings_.get_string("disk_panel") != "off" ? "Hide the disk panel"
                                                                                                : "Show the disk panel"});
    }
    if (!panels.empty()) {
      if (!items.empty()) {
        items.push_back({"", ""});
      }
      items.insert(items.end(), panels.begin(), panels.end());
    }
    // its settings
    if (!items.empty()) {
      items.push_back({"", ""});
    }
    items.push_back({"settings:sync", "Machine settings…"});
    if (!session_->factory().settings_schema().fields().empty()) {
      items.push_back({"settings:core", "Picture & sound…"});
    }
    items.push_back({"settings:devices", "Devices…"});
    items.push_back({"settings:controls", "Controls…"});
  }
  ui_->set_core_menu(session_ ? session_->factory().info().system : "", items);
}

void App::core_menu(const std::string& id) {
  if (!session_) {
    return;
  }
  auto* rec = session_->core().service<emu::InputRecording>();
  if (id.starts_with("settings:")) {
    open_core_settings(id.substr(9));
  } else if (id == "freeze") {
    if (press_control("Freeze")) {
      notify("Freeze");
    }
  } else if (id == "toggle_keyboard") {
    devices_settings_.set("keyboard", !devices_settings_.get_bool("keyboard"));
    save_config();
  } else if (id == "toggle_tape_panel") {
    toggle_tape_panel();
    save_config();
  } else if (id == "toggle_cart_panel") {
    toggle_cart_panel();
    save_config();
  } else if (id == "toggle_disk_panel") {
    toggle_disk_panel();
    save_config();
  } else if (id == "tape_disk") {
    open_tape_disk_tool();
  } else if (id == "swap_ports") {
    toggle_port_swap();
  } else if (id == "keyboard_joystick") {
    toggle_keyboard_joystick();
  } else if (id == "find_music_file") {
    choose_music_scan_file();
  } else if (id == "show_music") {
    show_music_browser();
  } else if (id == "find_music") {
    // the media put in the drive of the latest (a tape's sides, the disks), each once, on this model
    const auto& media = session_->media();
    if (media.empty()) {
      notify("Insert the game's tape or disk first");
    } else {
      std::vector<jukebox::NamedMedium> set;
      std::vector<std::string> seen;
      for (const auto& m : media) {
        if (m.slot == media.back().slot && std::find(seen.begin(), seen.end(), m.sha1) == seen.end()) {
          seen.push_back(m.sha1);
          set.push_back({m.name, m.image});
        }
      }
      // on this model (a C64's names its own: "C64Pal")
      const bool c64 = session_->factory().info().id == "c64";
      start_music_scan(std::move(set), session_->sync_settings().get_string(c64 ? "model" : "machine"));
    }
  } else if (rec == nullptr) {
    return;
  } else if (id == "rzx_play") {
    const auto ext = rec->recording_extension();
    dialogs_->open({{rec->recording_format() + " recording", ext}}, data_dir("paths/recordings", "recordings"),
                   [this](const std::filesystem::path& p) { play_input_recording(p); });
  } else if (id == "rzx_stop_play") {
    rec->stop_playback();
    notify(rec->recording_format() + " playback stopped: the machine is yours from here");
  } else if (id == "rzx_take_over") {
    if (rec->take_over_recording()) {
      notify("Recording on from here: the " + rec->recording_format() + " so far is kept");
      set_state(State::Running);
    }
  } else if (id == "rzx_record") {
    if (rec->start_recording()) {
      notify("Recording " + rec->recording_format() + " from here");
      set_state(State::Running);
    } else {
      notify("A recording is playing: stop it first");
    }
  } else if (id == "rzx_finish") {
    finish_input_recording();
  }
}

void App::play_input_recording(const std::filesystem::path& path) {
  if (!session_) {
    return;
  }
  try {
    std::ifstream in(path, std::ios::binary);
    std::vector<std::uint8_t> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (!in && !in.eof()) {
      throw std::runtime_error("could not read " + path.string());
    }
    // The model it was recorded on: a recording plays in step on another only by luck.
    const auto rzx = cores::zx::read_rzx(data);
    const auto machine = cores::zx::read_rzx_snapshot(rzx.segments.front()).machine;
    using M = cores::zx::Snapshot::Machine;
    const char* model = machine == M::K48      ? "ZXSpectrum48"
                        : machine == M::K128   ? "ZXSpectrum128"
                        : machine == M::Plus2  ? "ZXSpectrum128Plus2"
                        : machine == M::Plus2a ? "ZXSpectrum128Plus2a"
                                               : "ZXSpectrum128Plus3";
    auto sync = session_->sync_settings();
    std::string switched;
    if (sync.get_string("machine") != model) {
      sync.set("machine", std::string(model));
      start_core(session_->factory().info().id, sync);
      switched = " (on the " + std::string(model).substr(11) + ", the model it was made on)";
    }
    auto* rec = session_->core().service<emu::InputRecording>();
    if (rec == nullptr) {
      return;
    }
    session_->insert_media(rec->recording_slot(), std::move(data), path.filename().string(), path.string());
    frame_ready_ = true;  // the recording's first picture, before it runs
    const auto p = rec->playback();
    // Paused first: a video, or a movie of it, can be started before it runs.
    set_state(State::Menu);
    ui_->notify(rec->recording_format() + " playback" + switched + ": " + path.filename().string() + ", " +
                std::to_string(p.frames) + " frames" + (p.creator.empty() ? "" : ", recorded with " + p.creator) +
                ". Paused: start a video or a movie now if you want one, then resume.");
  } catch (const std::exception& e) {
    notify(std::string("Could not play the recording: ") + e.what());
  }
}

void App::finish_input_recording() {
  auto* rec = session_ ? session_->core().service<emu::InputRecording>() : nullptr;
  if (rec == nullptr || !rec->recording()) {
    return;
  }
  const auto frames = rec->recorded_frames();
  auto done = std::make_shared<emu::InputRecording::Finished>(rec->finish_recording());
  if (!done->error.empty()) {
    notify("The recording failed: " + done->error);
    return;
  }
  const auto ext = rec->recording_extension();
  const auto stamp = std::format("{:%Y%m%d-%H%M}", std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()));
  const auto start = data_dir("paths/recordings", "recordings") / (session_->factory().info().id + "-" + stamp + "." + ext);
  dialogs_->save({{rec->recording_format() + " recording", ext}}, start, [this, done, ext, frames](std::filesystem::path path) {
    if (path.extension() != "." + ext) {
      path += "." + ext;
    }
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(done->file.data()), static_cast<std::streamsize>(done->file.size()));
    notify(out ? "Saved " + path.filename().string() + " (" + std::to_string(frames) + " frames)"
               : "Could not write " + path.string());
  });
}

void App::open_tape_disk_tool() {
  const auto* deck = session_ ? session_->core().service<emu::TapeDeckStatus>() : nullptr;
  const auto* tape = deck != nullptr ? session_->current_media(deck->media_slot()) : nullptr;
  if (tape == nullptr) {
    notify("Insert a tape first");
    return;
  }
  tape_disk_plan_ = cores::zx::plan_tape_to_disk(tape->image);
  tape_disk_snapshot_.reset();
  tape_disk_multiload_.reset();
  tape_disk_name_ = tape->name;
  tape_disk_source_ = tape->path;
  const auto& plan = *tape_disk_plan_;
  TapeDiskTool::View view;
  view.tape = tape->name;
  view.can_make = plan.standard;
  view.route = plan.standard ? "A file copy: every file loads through the ROM"
                             : "The snapshot route: this tape's loader is its own";
  view.notes = plan.notes;
  view.can_capture = !plan.standard && session_->core().service<emu::SnapshotExport>() != nullptr;
  if (view.can_capture) {
    view.notes.push_back("Load the game from the tape and get it to its title screen, then press Capture: the disk "
                         "will bring the game back just as it is then.");
  }
  view.listing = plan.listing;
  auto* bay = session_->core().service<emu::MediaBay>();
  view.has_drive = bay != nullptr && std::ranges::any_of(bay->slots(), [](const emu::MediaSlot& s) {
                     return std::ranges::find(s.extensions, std::string("dsk")) != s.extensions.end();
                   });
  static constexpr const char* kTypes[] = {"BASIC", "Number array", "Character array", "CODE"};
  for (const auto& f : plan.files) {
    view.files.push_back({f.tape_name, f.disk_name, kTypes[static_cast<int>(f.type)],
                          std::to_string(f.data.size()), !f.checksum_ok});
  }
  if (plan.screen) {
    view.screen = tape_disk_screen(plan.files[static_cast<std::size_t>(*plan.screen)].data);
  }
  ui_->tape_disk_tool().open(view);
}

// A Spectrum screen as a picture for the tool (a new name each time: the UI caches pictures by name).
std::filesystem::path App::tape_disk_screen(std::span<const std::uint8_t> screen) {
  const auto pixels = cores::zx::render_screen(screen);
  const emu::VideoView v{pixels.data(), 256, 192, 256, 256, 192};
  const auto png = host::encode_png(v);
  const auto dir = data_dir("paths/cache", "cache");
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  auto path = dir / ("tape-screen-" + std::to_string(++tape_disk_screens_) + ".png");
  std::ofstream out(path, std::ios::binary);
  out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
  return out ? path : std::filesystem::path{};
}

// The snapshot route: the running game, taken at the next instruction (one frame, run through the
// input chain like any other so a movie stays in step), and the disk it would make.
void App::capture_tape_disk() {
  auto* exporter = session_ ? session_->core().service<emu::SnapshotExport>() : nullptr;
  if (exporter == nullptr) {
    return;
  }
  exporter->request_snapshot();
  session_->run_frame(latch_input(), frame_flags(true, false));
  dump_frame();
  frame_ready_ = true;
  const auto bytes = exporter->take_snapshot();
  if (!bytes) {
    notify("The machine is halted (or never runs from RAM): nothing to capture");
    return;
  }
  const auto* deck = session_->core().service<emu::TapeDeckStatus>();
  adopt_tape_disk_capture(*bytes, deck != nullptr ? std::max(0, deck->current_block()) : 0,
                          exporter->tape_loading_screen());
}

// The tape-to-disk tool's "Capture as it loads": the tape back to its start, the machine off and
// on, the capture armed (SnapshotExport::arm_load_capture) and the load typed - Enter on a 128's
// menu (Loader), LOAD "" on a 48K. When the tape has finished, update_tape_disk_capture takes it.
// It goes as fast as it can: blocks the ROM loads are flash-loaded (the machine restarts with Flash
// loading on for it, and as a +3, the user's own settings saved as they were, so the next reset puts
// them back), and the rest of the tape plays at full speed (tape_racing).
void App::capture_tape_disk_loading() {
  if (session_ == nullptr || session_->core().service<emu::SnapshotExport>() == nullptr) {
    return;
  }
  tape_action("rewind", false);
  const auto& factory = session_->factory();
  if (factory.sync_schema().find("flash_load") != nullptr) {
    // the saved machine settings (any pending change applies now, as with any restart), flash loading on
    // on a +3, which the disk is for: a game captured on another model has run on that model's 48K
    // ROM, and the +3's differs (in the part the 48K leaves spare, and a few bytes more)
    auto sync = host::load_sync_settings(config_, factory, nullptr, "ZXSpectrum128Plus3");
    sync.set("flash_load", true);
    restart_machine(false, std::move(sync));
  } else {
    reset_machine(true);
  }
  auto* exporter = session_ ? session_->core().service<emu::SnapshotExport>() : nullptr;
  if (exporter == nullptr) {
    return;
  }
  exporter->arm_load_capture(true);
  tape_disk_armed_ = true;
  const auto& machine = session_->sync_settings().get_string("machine");
  const bool is_48k = machine == "ZXSpectrum16" || machine == "ZXSpectrum48";
  type_script(is_48k ? "~120J\"\"\n" : "~150\n"); // the menu's first item: Tape Loader, or the +3's Loader
  if (state_ != State::Running) {
    set_state(State::Running);
  }
  ui_->tape_disk_tool().close_quietly();
  notify("Loading the tape on a +3: the game is captured the moment it has loaded");
}

// While a capture is armed: the typing, and the capture once the tape has finished.
void App::update_tape_disk_capture() {
  if (!tape_disk_armed_ || !session_) {
    return;
  }
  auto* exporter = session_->core().service<emu::SnapshotExport>();
  if (exporter == nullptr) {
    tape_disk_armed_ = false;
    return;
  }
  if (auto capture = exporter->take_load_capture()) {
    exporter->arm_load_capture(false);
    tape_disk_armed_ = false;
    adopt_tape_disk_capture(capture->snapshot, capture->next_block, std::move(capture->loading_screen));
    notify("Captured: the game the moment loading ended");
  }
}

// A capture for the tool (manual or as loading ended): the multi-load set if the game has more to
// load through the ROM, and the loading screen - from the tape's own blocks, else as loading left
// the screen, else Spectrum Computing's, else the capture's own screen.
void App::adopt_tape_disk_capture(const std::vector<std::uint8_t>& bytes, int tape_block,
                                  std::vector<std::uint8_t> core_screen) {
  try {
    tape_disk_snapshot_ = cores::zx::read_z80(bytes);
  } catch (const std::exception& e) {
    notify(std::string("Could not capture the game: ") + e.what());
    return;
  }
  tape_disk_loading_screen_.clear();
  tape_disk_screen_from_.clear();
  // a multi-load game: the tape has more to come and the game loads it through the ROM
  tape_disk_multiload_.reset();
  const auto* deck = session_->core().service<emu::TapeDeckStatus>();
  const auto* tape = deck != nullptr ? session_->current_media(deck->media_slot()) : nullptr;
  if (tape != nullptr) {
    if (auto found = cores::zx::find_loading_screen(tape->image)) {
      tape_disk_loading_screen_ = std::move(found->screen);
      tape_disk_screen_from_ = "The loading screen: from the tape's own blocks.";
    } else if (core_screen.size() == 6912) {
      tape_disk_loading_screen_ = std::move(core_screen);
      tape_disk_screen_from_ = "The loading screen: as the tape left it when it finished loading.";
    } else if (const auto art = artwork_ ? artwork_->artwork(media_md5(*tape)) : std::nullopt;
               art && !art->loading_screen.empty()) {
      std::ifstream in(art->loading_screen, std::ios::binary);
      std::vector<std::uint8_t> scr((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
      if (scr.size() == 6912) {
        tape_disk_loading_screen_ = std::move(scr);
        tape_disk_screen_from_ = "The loading screen: Spectrum Computing's.";
      }
    }
    TapeDiskMultiload ml{tape->image, {}};
    ml.options.tape_block = tape_block;
    // a tape in several files (side A, side B...) queued in the slot: all of them, in order, with the
    // first as the tape and the capture's position in the one that is in
    const auto slot = deck->media_slot();
    const auto sources = session_->queue_sources(slot);
    const auto* bay = session_->core().service<emu::MediaBay>();
    const auto in = bay != nullptr ? bay->current(slot) : std::nullopt;
    std::vector<std::size_t> files;
    int side_in = 0;
    for (std::size_t q = 0; q < sources.size(); ++q) {
      if (std::ranges::find(files, sources[q]) == files.end()) {
        files.push_back(sources[q]);
      }
      if (in && *in == q) {
        side_in = static_cast<int>(std::ranges::find(files, sources[q]) - files.begin());
      }
    }
    if (files.size() > 1) {
      ml.tape = session_->media()[files[0]].image;
      for (std::size_t i = 1; i < files.size(); ++i) {
        ml.options.more_sides.push_back(session_->media()[files[i]].image);
      }
      ml.options.tape_side = side_in;
    }
    const auto plan = cores::zx::plan_multiload(*tape_disk_snapshot_, ml.tape, ml.options);
    const auto blocks = deck->blocks();
    const bool more = (deck->current_block() >= 0 && deck->current_block() + 1 < static_cast<int>(blocks.size())) ||
                      ml.options.tape_side < static_cast<int>(ml.options.more_sides.size());
    if (plan.possible && more) {
      tape_disk_multiload_ = std::move(ml);
    }
  }
  if (tape_disk_multiload_) {
    tape_disk_multiload_->options.loading_screen = tape_disk_loading_screen_;
  }
  show_tape_disk_capture();
}

// The tool after a capture: the snapshot route's disk, or a multi-load game's set.
void App::show_tape_disk_capture() {
  if (!tape_disk_snapshot_) {
    return;
  }
  cores::zx::SnapshotDiskPlan plan = cores::zx::plan_snapshot_disk(*tape_disk_snapshot_);
  TapeDiskTool::View view;
  view.tape = tape_disk_name_;
  view.can_make = plan.possible;
  view.can_capture = true;  // again, if this wasn't the moment
  view.route = plan.possible ? "The snapshot route: the game as it was just now"
                             : "The snapshot route: this game can't be put on a disk yet";
  view.notes = plan.notes;
  if (plan.possible) {
    view.notes.push_back("Not the moment you wanted? Carry on and press Capture again.");
    for (const auto& f : plan.files) {
      const bool bank = f.starts_with("BANK");
      const std::string from = bank ? "RAM bank " + f.substr(4) : f == "SCREEN" ? "the screen" : "the loader";
      view.files.push_back({from, f, f == "DISK" ? "BASIC" : "CODE", bank ? "16384" : f == "SCREEN" ? "6912" : "", false});
    }
    view.listing = {plan.listing};
  }
  auto* bay = session_->core().service<emu::MediaBay>();
  view.has_drive = bay != nullptr && std::ranges::any_of(bay->slots(), [](const emu::MediaSlot& s) {
                     return std::ranges::find(s.extensions, std::string("dsk")) != s.extensions.end();
                   });
  if (tape_disk_multiload_) {
    const auto ml = cores::zx::plan_multiload(*tape_disk_snapshot_, tape_disk_multiload_->tape, tape_disk_multiload_->options);
    view.multiload = true;
    view.drive = tape_disk_multiload_->options.three_and_a_half ? "3.5\" disk" : "3\" sides";
    view.can_make = ml.possible;
    view.route = "A multi-load game: its later loads come from the disk";
    view.notes = ml.notes;
    view.notes.push_back("Not the moment you wanted? Carry on and press Capture again.");
    for (int side = 1; side <= ml.disks; ++side) {
      view.files.push_back({"the tape", "TAPE" + std::to_string(side), "side " + std::to_string(side), "", false});
    }
  }
  if (!tape_disk_screen_from_.empty()) {
    view.notes.insert(view.notes.begin(), tape_disk_screen_from_);
  }
  if (tape_disk_loading_screen_.size() == 6912) {
    view.screen = tape_disk_screen(tape_disk_loading_screen_);
  } else if (tape_disk_snapshot_->banks[5]) {
    view.screen = tape_disk_screen(std::span(*tape_disk_snapshot_->banks[5]).first(6912));
  }
  ui_->tape_disk_tool().open(view);
}

void App::save_tape_disk(bool insert) {
  if (!tape_disk_snapshot_ && (!tape_disk_plan_ || !tape_disk_plan_->standard)) {
    return;
  }
  std::vector<std::vector<std::uint8_t>> images;
  try {
    if (tape_disk_snapshot_ && tape_disk_multiload_) {
      images = cores::zx::make_multiload_disks(*tape_disk_snapshot_, tape_disk_multiload_->tape,
                                               tape_disk_multiload_->options);
    } else {
      cores::zx::SnapshotDiskExtras extras;
      extras.loading_screen = tape_disk_loading_screen_;
      images.push_back(tape_disk_snapshot_ ? cores::zx::make_snapshot_disk(*tape_disk_snapshot_, extras)
                                           : cores::zx::make_tape_disk(*tape_disk_plan_));
    }
  } catch (const std::exception& e) {
    notify(std::string("Could not make the disk: ") + e.what());
    return;
  }
  // beside the tape, named after it
  auto start = path_from_utf8(tape_disk_source_.c_str());
  start = start.has_parent_path() ? start.parent_path() / path_from_utf8(tape_disk_name_.c_str()).stem()
                                  : data_dir("paths/media", "media") / path_from_utf8(tape_disk_name_.c_str()).stem();
  start += ".dsk";
  dialogs_->save({{"+3 disk", "dsk"}}, start, [this, images = std::move(images), insert](std::filesystem::path path) {
    if (path.extension().empty()) {
      path += ".dsk";
    }
    // a set of sides: name-1.dsk, name-2.dsk...
    std::vector<std::filesystem::path> paths;
    for (std::size_t i = 0; i < images.size(); ++i) {
      auto p = path;
      if (images.size() > 1) {
        p = path.parent_path() / path.stem();
        p += "-" + std::to_string(i + 1);
        p += path.extension();
      }
      std::ofstream out(p, std::ios::binary);
      out.write(reinterpret_cast<const char*>(images[i].data()), static_cast<std::streamsize>(images[i].size()));
      if (!out) {
        notify("Could not write " + p.filename().string());
        return;
      }
      paths.push_back(p);
    }
    notify(paths.size() == 1 ? "Saved " + paths[0].filename().string()
                             : "Saved " + std::to_string(paths.size()) + " disk sides");
    if (insert) {
      if (auto* bay = session_ ? session_->core().service<emu::MediaBay>() : nullptr) {
        if (const auto slot = host::media_slot_for(paths[0], *bay)) {
          insert_media_files(*slot, paths);
        }
      }
      ui_->tape_disk_tool().close();
    }
  });
}

// The disk panel (View > Disk panel): the report when the disk changes, the head every frame.
namespace {
// Short names for a drive's disks, for its buttons: "Side A" / "Side 2" where the names say which side
// (a double-sided image split in two, or a set named so), else what tells them apart once their
// common start and end are taken off, else "Disk n".
std::vector<std::string> disk_labels(const std::vector<std::string>& names) {
  std::vector<std::string> out;
  const auto lower = [](std::string t) {
    std::transform(t.begin(), t.end(), t.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return t;
  };
  bool all_sides = true;
  for (const auto& n : names) {
    const auto l = lower(n);
    std::size_t at = std::string::npos;
    for (std::size_t from = 0; (from = l.find("side", from)) != std::string::npos; ++from) {
      at = from;  // the last "side" in the name
    }
    std::string which;
    if (at != std::string::npos) {
      std::size_t i = at + 4;
      while (i < n.size() && (n[i] == ' ' || n[i] == '_' || n[i] == '-')) {
        ++i;
      }
      while (i < n.size() && std::isalnum(static_cast<unsigned char>(n[i])) != 0) {
        which += static_cast<char>(std::toupper(static_cast<unsigned char>(n[i])));
        ++i;
      }
    }
    if (which.empty() || which.size() > 2) {
      all_sides = false;
      break;
    }
    out.push_back("Side " + which);
  }
  if (all_sides && !names.empty()) {
    return out;
  }
  out.clear();
  std::size_t prefix = 0;
  std::size_t suffix = 0;
  if (names.size() > 1) {
    const auto& first = names.front();
    while (prefix < first.size() && std::ranges::all_of(names, [&](const std::string& n) {
             return prefix < n.size() && n[prefix] == first[prefix];
           })) {
      ++prefix;
    }
    while (suffix < first.size() - prefix && std::ranges::all_of(names, [&](const std::string& n) {
             return suffix < n.size() - std::min(prefix, n.size()) && n[n.size() - 1 - suffix] == first[first.size() - 1 - suffix];
           })) {
      ++suffix;
    }
  }
  for (std::size_t i = 0; i < names.size(); ++i) {
    const auto& n = names[i];
    std::string part = n.size() > prefix + suffix ? n.substr(prefix, n.size() - prefix - suffix) : std::string();
    while (!part.empty() && (part.front() == ' ' || part.front() == '-' || part.front() == '(' || part.front() == '_')) {
      part.erase(part.begin());
    }
    while (!part.empty() && (part.back() == ' ' || part.back() == '-' || part.back() == ')' || part.back() == '_')) {
      part.pop_back();
    }
    out.push_back(part.empty() || part.size() > 20 ? "Disk " + std::to_string(i + 1) : part);
  }
  return out;
}

} // namespace

// A disk of the drive's queue clicked in the disk panel: in it goes (a disk turned over, say),
// through the Session, so a recording movie logs it.
void App::insert_queued_disk(int index) {
  auto* bay = session_ ? session_->core().service<emu::MediaBay>() : nullptr;
  if (bay == nullptr || index < 0) {
    return;
  }
  const auto drives = host::machine_drives(session_->core());
  const auto shown = static_cast<std::size_t>(disk_panel_drive_);
  if (const auto slot = shown < drives.size() ? drives[shown].slot : std::nullopt;
      slot && static_cast<std::size_t>(index) < bay->queue(*slot).size()) {
    session_->select_media(*slot, static_cast<std::size_t>(index));
  }
}

void App::update_disk_panel() {
  const auto& where = devices_settings_.get_string("disk_panel");
  const auto drives = session_ ? host::machine_drives(session_->core()) : std::vector<host::Drive>{};
  const bool show = !drives.empty() && where != "off" && state_ != State::Launcher;
  disk_panel_docked_ = show && where == "left" ? -1 : show && where == "right" ? 1 : 0;
  auto& panel = ui_->disk_panel();
  if (!show) {
    if (panel.visible()) {
      panel.hide();
    }
    return;
  }
  // the drive shown (a button each when there are two), its disk, and its disks to switch between (a disk's two sides)
  disk_panel_drive_ = std::clamp(disk_panel_drive_, 0, static_cast<int>(drives.size()) - 1);
  const auto& drive = drives[static_cast<std::size_t>(disk_panel_drive_)];
  const auto* bay = session_->core().service<emu::MediaBay>();
  std::vector<std::string> drive_names;
  for (const auto& d : drives) {
    drive_names.push_back(d.name);
  }
  panel.set_drives(drive_names, disk_panel_drive_);
  const auto disk = drive_reports_.report(*session_, drive);
  panel.set_disk(disk.report, disk.reading);
  panel.set_live(host::DriveReports::live(*session_, drive));
  std::vector<DiskPanel::QueueEntry> queue;
  if (bay != nullptr) {
    if (const auto slot = drive.slot) {
      const auto names = bay->queue(*slot);
      const auto labels = disk_labels(names);
      const auto in = bay->current(*slot);
      for (std::size_t i = 0; i < names.size(); ++i) {
        queue.push_back({labels[i], names[i], in && *in == i});
      }
    }
  }
  panel.set_queue(queue);
  ui_->set_floating("disk", where == "floating", window_place("disk"));
  // beside a tape panel docked on the same side
  const float dp = std::max(SDL_GetWindowDisplayScale(window_), 0.5f);
  const float offset = tape_panel_docked_ != 0 && tape_panel_docked_ == disk_panel_docked_ ? TapePanel::kWidthDp * dp : 0.0f;
  panel.show(where == "left" ? DiskPanel::Placement::Left : where == "right" ? DiskPanel::Placement::Right
                                                                             : DiskPanel::Placement::Floating,
             offset);
}

void App::toggle_cart_panel() {
  const auto& now = devices_settings_.get_string("cart_panel");
  if (now != "off") {
    cart_panel_last_ = now;
  }
  devices_settings_.set("cart_panel", now == "off" ? cart_panel_last_ : std::string("off"));
}

void App::update_cart_panel() {
  const auto& where = devices_settings_.get_string("cart_panel");
  const bool show =
      session_ && host::has_cartridge_slot(session_->core()) && where != "off" && state_ != State::Launcher;
  cart_panel_docked_ = show && where == "left" ? -1 : show && where == "right" ? 1 : 0;
  auto& panel = ui_->cartridge_panel();
  if (!show) {
    if (panel.visible()) {
      panel.hide();
    }
    return;
  }
  const auto* info = session_->core().service<emu::CartridgeInfo>();
  panel.set_cartridge(host::cartridge_report(*session_));
  panel.set_live(info != nullptr ? info->cartridge_live() : emu::CartridgeInfo::Live{});
  ui_->set_floating("cartridge", where == "floating", window_place("cartridge"));
  // beside the tape and disk panels docked on the same side
  const float dp = std::max(SDL_GetWindowDisplayScale(window_), 0.5f);
  float offset = 0.0f;
  if (tape_panel_docked_ != 0 && tape_panel_docked_ == cart_panel_docked_) {
    offset += TapePanel::kWidthDp * dp;
  }
  if (disk_panel_docked_ != 0 && disk_panel_docked_ == cart_panel_docked_) {
    offset += DiskPanel::kWidthDp * dp;
  }
  panel.show(where == "left"    ? CartridgePanel::Placement::Left
             : where == "right" ? CartridgePanel::Placement::Right
                                : CartridgePanel::Placement::Floating,
             offset);
}

void App::update_keyboard() {
  const auto* osk = session_ ? session_->core().service<emu::OnScreenKeyboard>() : nullptr;
  const bool show = osk != nullptr && devices_settings_.get_bool("keyboard") &&
                    (state_ == State::Running || state_ == State::Halted);
  // docked panels take their strips of the window first (the disk panel beside the tape panel)
  int panel_left = 0;
  int panel_right = 0;
  {
    const float dp = std::max(SDL_GetWindowDisplayScale(window_), 0.5f);
    if (tape_panel_docked_ != 0) {
      (tape_panel_docked_ < 0 ? panel_left : panel_right) += static_cast<int>(TapePanel::kWidthDp * dp);
    }
    if (disk_panel_docked_ != 0) {
      (disk_panel_docked_ < 0 ? panel_left : panel_right) += static_cast<int>(DiskPanel::kWidthDp * dp);
    }
    if (cart_panel_docked_ != 0) {
      (cart_panel_docked_ < 0 ? panel_left : panel_right) += static_cast<int>(CartridgePanel::kWidthDp * dp);
    }
  }
  ui_->set_dock_strips(static_cast<float>(panel_left), static_cast<float>(panel_right));
  ui_->set_box_art_placement(devices_settings_.get_string("box_art"));
  ui_->set_floating("art", devices_settings_.get_string("box_art") == "floating", window_place("art"));
  if (!show) {
    keyboard_layout_.clear();
    keyboard_keys_.clear();
    presenter_->set_reserved(panel_left, panel_right);
    ui_->set_keyboard({});
    ui_->set_floating("keyboard", false, std::nullopt);
    return;
  }
  keyboard_layout_ = osk->keyboard_layout();
  ui_->set_keyboard(keyboard_layout_, osk->keyboard_style());
  {
    // Beside the picture: as large as the gap between it and the window's edge allows. When that gap
    // is too narrow for comfortable keys, the picture moves over to make room.
    constexpr float kMarginDp = 12.0f;
    constexpr float kSideScale = 0.62f;  // the smallest scale a side keyboard is drawn at
    const auto& side = devices_settings_.get_string("keyboard_position");
    float scale = 1.0f;
    int reserve = 0;
    int w = 0;
    int h = 0;
    SDL_GetWindowSizeInPixels(window_, &w, &h);
    const float dp = std::max(SDL_GetWindowDisplayScale(window_), 0.5f);
    const float keyboard = ui_->keyboard_width_dp() * dp;
    const float margins = 2.0f * kMarginDp * dp;
    // the user's zoom (its - and + buttons), on top of the automatic size
    const float zoom = static_cast<float>(std::clamp<std::int64_t>(devices_settings_.get_int("keyboard_zoom"), 50, 200)) / 100.0f;
    if (side == "floating") {
      // a window of its own over the picture, as big as fits comfortably
      if (w > 0) {
        scale = std::clamp(static_cast<float>(w) * 0.55f / keyboard, 0.4f, 1.0f) * zoom;
      }
    } else if (side != "bottom" && w > 0 && h > 0) {
      const auto video = session_->core().video();
      (void)video;
      presenter_->set_bezel(bezel_model(), true, bezel_fit());
      presenter_->set_tube(machine_tube());
      presenter_->set_reserved(panel_left, panel_right);  // measured with only the panel's strip taken
      const Rect r = presenter_->content_rect(w, h);       // the picture, or the case around it
      const float gap = side == "left" ? static_cast<float>(r.x - panel_left)
                                       : static_cast<float>(w - panel_right - (r.x + r.w));
      const float room = gap - margins;
      if (room >= keyboard * kSideScale) {
        scale = std::min(room / keyboard, 1.0f);
      } else {
        scale = std::min(kSideScale, (static_cast<float>(w) * 0.5f - margins) / keyboard);
        reserve = static_cast<int>(keyboard * scale + margins);
      }
      // zoomed past the room beside the picture: the picture moves over (but leaves half the window)
      scale = std::min(scale * zoom, (static_cast<float>(w) * 0.5f - margins) / keyboard);
      if (keyboard * scale > room) {
        reserve = static_cast<int>(keyboard * scale + margins);
      }
    } else if (w > 0) {
      scale = std::clamp(static_cast<float>(w) * 0.9f / keyboard, 0.4f, 1.0f) * zoom;
    }
    if (w > 0) {
      scale = std::min(scale, static_cast<float>(w) * 0.95f / keyboard);  // never wider than the window
    }
    ui_->set_keyboard_zoom(static_cast<int>(zoom * 100.0f + 0.5f));
    presenter_->set_reserved(panel_left + (side == "left" ? reserve : 0), panel_right + (side == "right" ? reserve : 0));
    ui_->set_keyboard_placement(side, scale, static_cast<float>(side == "left" ? panel_left : side == "right" ? panel_right : 0));
    ui_->set_floating("keyboard", side == "floating", window_place("keyboard"));
  }
  const auto buttons = session_->controller().buttons();
  const auto& frame = input_chain_.current();
  ui_->set_keyboard_down([&](const std::string& control) {
    if (keyboard_keys_.held(control)) {
      return true;
    }
    for (std::size_t i = 0; i < buttons.size() && i < frame.button_count(); ++i) {
      if (buttons[i].name == control) {
        return frame.pressed(i);
      }
    }
    return false;
  });
  const auto lit_keys = osk->lit_keys();
  ui_->set_keyboard_lit([&](const std::string& control) {
    return std::find(lit_keys.begin(), lit_keys.end(), control) != lit_keys.end();
  });
}

// A click on an on-screen key (see KeyPresser for how long it is held).
void App::keyboard_click(const std::string& control) {
  if (control.empty()) {
    return;  // a gap between keys
  }
  for (const auto& row : keyboard_layout_) {
    for (const auto& key : row.keys) {
      if (key.control == control) {
        keyboard_keys_.click(control, key.sticky);
        return;
      }
    }
  }
}

void App::type_script(std::string_view script) {
  typist_.reset();
  if (session_ && !script.empty()) {
    typist_ = std::make_unique<host::Typist>(session_->core(), session_->factory().info().id);
    typist_->type(script);
  }
}

const emu::InputFrame& App::latch_input() {
  if (typist_ != nullptr) {
    const auto& pressed = input_chain_.latch(host_state_);
    bool own = !keyboard_keys_.idle();
    for (std::size_t i = 0; i < pressed.button_count() && !own; ++i) {
      own = pressed.pressed(i);
    }
    if (own || !typist_->busy()) {
      typist_.reset();
    } else {
      for (const auto i : typist_->next_frame()) {
        input_chain_.override_button(i, true);
      }
      for (const auto& axis : typist_->moved()) {
        input_chain_.override_axis(axis.index, axis.value);
      }
    }
  }
  if (!keyboard_keys_.idle()) {
    const auto buttons = session_->controller().buttons();
    for (const auto& name : keyboard_keys_.next_frame()) {
      for (std::size_t i = 0; i < buttons.size(); ++i) {
        if (buttons[i].name == name) {
          input_chain_.override_button(i, true);
        }
      }
    }
  }
  hold_picture_key();
  pointer_axes();
  return input_chain_.latch(host_state_);
}

void App::press_picture_key(const SDL_MouseButtonEvent& click) {
  auto* keyboard = session_ ? session_->core().service<emu::OnScreenKeyboard>() : nullptr;
  if (keyboard == nullptr) {
    return;
  }
  const auto keys = keyboard->picture_keys();
  if (keys.empty()) {
    return;
  }
  int w = 0, h = 0;
  SDL_GetWindowSizeInPixels(window_, &w, &h);
  const auto& layout = presenter_->bezel_layout();
  const Rect pic = layout ? layout->screen : presenter_->content_rect(w, h);
  if (pic.w <= 0 || pic.h <= 0) {
    return;
  }
  const float density = SDL_GetWindowPixelDensity(window_);
  const float x = (click.x * density - static_cast<float>(pic.x)) / static_cast<float>(pic.w);
  const float y = (click.y * density - static_cast<float>(pic.y)) / static_cast<float>(pic.h);
  for (const auto& key : keys) {
    if (x >= key.x && x < key.x + key.width && y >= key.y && y < key.y + key.height) {
      constexpr int kLeastFrames = 4;  // a quick click still has to be seen by the machine's keyboard scan
      picture_key_ = session_->controller().find_button(key.control);
      picture_key_frames_ = kLeastFrames;
      return;
    }
  }
}

void App::hold_picture_key() {
  if (!picture_key_) {
    return;
  }
  const bool held = (SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_LMASK) != 0;
  if (*picture_key_ >= session_->controller().buttons().size() || (!held && picture_key_frames_ <= 0)) {
    picture_key_.reset();  // let go, or another machine is running
    return;
  }
  picture_key_frames_ = std::max(0, picture_key_frames_ - 1);
  input_chain_.override_button(*picture_key_, true);
}

void App::pointer_axes() {
  const auto axes = session_->controller().axes();
  if (axes.empty()) {
    return;
  }
  float mx = 0.0f, my = 0.0f;
  SDL_GetMouseState(&mx, &my);
  const float density = SDL_GetWindowPixelDensity(window_);
  int w = 0, h = 0;
  SDL_GetWindowSizeInPixels(window_, &w, &h);
  const auto& layout = presenter_->bezel_layout();
  const Rect pic = layout ? layout->screen : presenter_->content_rect(w, h);
  for (std::size_t i = 0; i < axes.size(); ++i) {
    const auto& a = axes[i];
    const bool is_x = a.name.ends_with(" X"), is_y = a.name.ends_with(" Y");
    if (a.category == "Mouse" && (is_x || is_y)) {
      // relative: the movement since the last frame, in the machine's counts
      float& rel = is_x ? mouse_rel_x_ : mouse_rel_y_;
      const auto v = static_cast<std::int32_t>(std::lround(rel));
      input_chain_.override_axis(i, std::clamp(v, a.spec.min, a.spec.max));
      rel = 0.0f;
    }
  }
  constexpr float kMoved = 2.0f; // pixels: a table that shakes isn't a hand
  if (std::abs(mx - pointer_x_) >= kMoved || std::abs(my - pointer_y_) >= kMoved) {
    pointer_x_ = mx;
    pointer_y_ = my;
    pointer_leads_ = true;
  }
  const auto pointed = host::pointer_axes(session_->controller());
  if (std::ranges::any_of(pointed, [&](const auto& p) { return input_chain_.axis_pushed(p.axis, host_state_); })) {
    pointer_leads_ = false;
  }
  if (!pointer_leads_ || pic.w <= 0 || pic.h <= 0) {
    return;
  }
  for (const auto& p : pointed) { // where the pointer is over the picture, as a fraction of the axis's range
    const auto& spec = axes[p.axis].spec;
    const float at = p.x ? (mx * density - static_cast<float>(pic.x)) / static_cast<float>(pic.w)
                         : (my * density - static_cast<float>(pic.y)) / static_cast<float>(pic.h);
    const auto v = static_cast<std::int32_t>(at * static_cast<float>(spec.max - spec.min + 1)) + spec.min;
    input_chain_.override_axis(p.axis, std::clamp(v, spec.min, spec.max));
  }
}

const std::string& App::media_md5(const host::InsertedMedia& media) {
  auto it = media_md5_.find(media.sha1);
  if (it == media_md5_.end()) {
    it = media_md5_.emplace(media.sha1, md5_hex(std::as_bytes(std::span(media.image)))).first;
  }
  return it->second;
}

// Box art over the keyboard, from the tape or disk that is in (the tape first), and the tape's own
// scan for the datacorder. Lookups run in the background and are cached by MD5.
void App::open_box_art() {
  const auto found = artwork_ && !box_art_md5_.empty() ? artwork_->artwork(box_art_md5_) : std::nullopt;
  if (!found) {
    return;
  }
  // the box art first, then the release's other front inlays, then its media scans
  std::vector<PictureViewer::Picture> pictures;
  std::size_t first = 0;
  for (std::size_t i = 0; i < found->inlays.size(); ++i) {
    const auto& p = found->inlays[i];
    if (p.file == found->inlay) {
      first = pictures.size();
    }
    pictures.push_back({p.file, p.width, p.height, found->inlays.size() > 1 ? "Inlay " + std::to_string(i + 1) : "Inlay"});
  }
  for (std::size_t i = 0; i < found->media_scans.size(); ++i) {
    const auto& p = found->media_scans[i];
    const auto shape = host::scan_shape(p);
    const std::string what = !shape ? "Media scan" : *shape == host::MediaShape::Disk ? "Disk" : "Cassette";
    pictures.push_back({p.file, p.width, p.height, what + (found->media_scans.size() > 1 ? " " + std::to_string(i + 1) : "")});
  }
  for (const auto& p : found->screens) {  // the title screen and an in-game shot (libretro's)
    pictures.push_back({p.file, p.width, p.height, p.name.starts_with("Named_Titles") ? "Title screen" : "In game"});
  }
  if (pictures.empty()) {
    return;
  }
  const std::string title = found->title + (found->year > 0 ? " (" + std::to_string(found->year) + ")" : "");
  for (auto& p : pictures) {
    p.caption = title + "  ·  " + p.caption;
  }
  resume_after_viewer_ = state_ == State::Running;
  if (resume_after_viewer_) {
    set_state(State::Halted);  // looking, not playing
  }
  ui_->viewer().open(std::move(pictures), first);
}

void App::drive_sound_frame(std::span<std::int16_t> audio) {
  // The recordings seek at about 0.17 of full scale (RMS); a game's music is about 0.07.
  constexpr float kLoudestDrive = 0.4f;
  const auto* activity = session_ ? session_->core().service<emu::DriveActivity>() : nullptr;
  if (activity == nullptr || !drive_sounds_) {
    return;
  }
  const bool on = devices_settings_.get_bool("drive_sounds");
  const auto drives = activity->drives();
  drive_sounds_->frame(on ? audio : std::span<std::int16_t>{}, drives,
                       kLoudestDrive * static_cast<float>(devices_settings_.get_int("drive_sounds_level")) / 100.0f,
                       devices_settings_.get_bool("drive_motor_sound"));
}

void App::update_artwork() {
  std::filesystem::path art;
  box_art_md5_.clear();
  tape_scan_.clear();
  disk_scan_.clear();
  auto* bay = session_ ? session_->core().service<emu::MediaBay>() : nullptr;
  if (bay == nullptr || !devices_settings_.get_bool("artwork")) {
    ui_->set_box_art({});
    return;
  }
  if (!artwork_) {
    artwork_ = std::make_unique<host::ArtworkService>(data_dir("paths/artwork", "artwork"),
                                                      std::string("Vitrine/") + version::kString);
  }
  const auto* deck = session_->core().service<emu::TapeDeckStatus>();
  for (std::size_t slot = 0; slot < bay->slots().size(); ++slot) {
    const auto* media = session_->current_media(slot);
    if (media == nullptr) {
      continue;
    }
    const auto& md5 = media_md5(*media);
    // the Spectrum's from ZXInfo by the file's MD5; the CPC's (and the GX4000's cartridges), the C64's and the
    // Atari 8-bit's from libretro's thumbnails by the game's name; no source for the SAM Coupé or the BBC Micro yet
    const auto& core = session_->factory().info().id;
    if (core == "zxspectrum") {
      artwork_->request(md5);
    } else if (core == "amstradcpc" || core == "c64" || core == "atari800" || core == "c16" || core == "vic20" ||
               core == "msx" || core == "amiga") {
      const char* set = core == "c64"                              ? "Commodore - 64"
                        : core == "amiga"                          ? "Commodore - Amiga"
                        : core == "msx"                            ? "Microsoft - MSX"
                        : core == "c16"                            ? "Commodore - Plus-4"
                        : core == "vic20"                          ? "Commodore - VIC-20"
                        : core == "atari800"                       ? "Atari - 8-bit Family"
                        : bay->slots()[slot].id == "cartridge" ? "Amstrad - GX4000"
                                                                 : "Amstrad - CPC";
      host::ArtworkQuery query{md5, host::ArtworkQuery::Source::Libretro, set,
                               bay->inserted(slot).value_or(media->name)};
      artwork_->request(query);
    } else {
      continue;
    }
    const auto found = artwork_->artwork(md5);
    if (!found) {
      continue;
    }
    if (art.empty()) {
      art = found->inlay;
      box_art_md5_ = md5;
    }
    // a tape's scan is a cassette, a disk's a disk: an entry's scans mix its releases' media
    const bool tape = deck != nullptr && slot == deck->media_slot();
    const auto name = bay->inserted(slot).value_or(media->name);
    const auto pick = host::pick_media_scan(found->media_scans, name,
                                            tape ? host::MediaShape::Cassette : host::MediaShape::Disk);
    if (pick) {
      const auto& scan = found->media_scans[*pick];
      (tape ? tape_scan_ : disk_scan_) = scan.file;
      if (!tape) {
        disk_scan_aspect_ = scan.height > 0 ? static_cast<float>(scan.width) / static_cast<float>(scan.height) : 0.0f;
      }
    }
  }
  ui_->set_box_art(art);
}

// The HUD's datacorder and drive light. The cassette stands in for the light while the tape plays.
void App::update_drive_status() {
  const auto* deck = session_ ? session_->core().service<emu::TapeDeckStatus>() : nullptr;
  const auto& when = devices_settings_.get_string("datacorder");
  const bool cassette = deck != nullptr && deck->loaded() && (when == "loaded" || (when == "playing" && deck->playing()));
  if (cassette) {
    std::string label;
    if (auto* bay = session_->core().service<emu::MediaBay>()) {
      const auto stem = path_from_utf8(bay->inserted(deck->media_slot()).value_or("").c_str()).stem().u8string();
      label.assign(stem.begin(), stem.end());
    }
    ui_->set_cassette(cassette_at(deck->position_seconds(), deck->length_seconds()), label, deck->playing(), tape_scan_);
  } else {
    ui_->set_cassette(std::nullopt, "", false);
  }
  // the disk: shown while its drive runs (and a moment after), or while it is in
  const auto* activity = session_ ? session_->core().service<emu::DriveActivity>() : nullptr;
  bool motor = false;
  bool disk_in = false;
  if (activity != nullptr) {
    for (const auto& d : activity->drives()) {
      motor = motor || d.motor;
      disk_in = disk_in || d.disk;
    }
  }
  const Uint64 now = SDL_GetTicksNS();
  if (motor) {
    disk_motor_seen_ns_ = now;
  }
  const auto& disk_when = devices_settings_.get_string("disk_art");
  const bool disk_shown = !disk_scan_.empty() && disk_in &&
                          (disk_when == "loaded" ||
                           (disk_when == "running" && now - disk_motor_seen_ns_ < kDiskArtHoldNs));
  const auto* light = session_ ? session_->core().service<emu::DriveLight>() : nullptr;
  const bool disk_busy = light != nullptr && light->light_on() && light->light_label() == "Disk";
  ui_->set_disk(disk_shown ? disk_scan_ : std::filesystem::path{}, disk_scan_aspect_, disk_busy || motor);
  std::string label;
  if (light != nullptr && light->light_on() && devices_settings_.get_bool("drive_light")) {
    label = light->light_label();
    if ((cassette && label == "Tape") || (disk_shown && label == "Disk")) {
      label.clear();  // the cassette or the disk shows it
    }
  }
  ui_->set_drive_light(label);
}

void App::tape_action(const std::string& action, bool reopen_media) {
  if (!session_) {
    return;
  }
  const auto* deck = session_->core().service<emu::TapeDeckStatus>();
  if (deck == nullptr) {
    return;
  }
  const auto c = deck->controls();
  const std::string& name = action == "play"     ? c.play
                            : action == "stop"   ? c.stop
                            : action == "rewind" ? c.rewind
                            : action == "record" ? c.record
                            : action == "next"   ? c.next_block
                                                 : c.prev_block;
  if (name.empty()) {
    return;
  }
  if (action == "record") {
    insert_blank_tape_if_empty();
  }
  press_control(name);
  if (reopen_media) {
    open_media();
  }
}

// Record with no tape in: a new blank tape first (decision 20), a file in userdata's tapes folder in the format a
// recording is written back as, put in as any file is, so the recording is kept in it.
void App::insert_blank_tape_if_empty() {
  const auto* deck = session_->core().service<emu::TapeDeckStatus>();
  const auto* bay = session_->core().service<emu::MediaBay>();
  if (deck == nullptr || bay == nullptr || bay->current(deck->media_slot()).has_value()) {
    return;
  }
  const auto blank = deck->blank_tape();
  if (!blank) {
    return;
  }
  const auto stamp = std::format("{:%Y-%m-%d %H.%M.%S}", std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()));
  const auto dir = data_dir("paths/tapes", "tapes");
  const auto path = dir / path_from_utf8(("Blank tape " + stamp + "." + blank->extension).c_str());
  try {
    std::filesystem::create_directories(dir);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(blank->image.data()), static_cast<std::streamsize>(blank->image.size()));
    if (!out) {
      throw std::runtime_error("can't write it");
    }
  } catch (const std::exception& e) {
    notify(std::string("Couldn't make a blank tape: ") + e.what());
    return;
  }
  insert_media_files(deck->media_slot(), {path}, false);
  notify("A blank tape is in: " + path.filename().string() +
         (host_settings_.get_bool("write_back") ? "" : " (turn on writing back to keep what is recorded)"));
}

// A memory card as a file in userdata's cards folder: its path, or nullopt if it can't be written.
std::optional<std::filesystem::path> App::save_card_file(std::string_view name, const emu::MediaBay::Written& card) {
  const auto stamp =
      std::format("{:%Y-%m-%d %H.%M.%S}", std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()));
  const auto dir = data_dir("paths/cards", "cards");
  const auto path = dir / path_from_utf8(std::format("{} {}.{}", name, stamp, card.extension).c_str());
  try {
    std::filesystem::create_directories(dir);
    host::replace_file(path, std::as_bytes(std::span(card.image)));
    return path;
  } catch (const std::exception& e) {
    notify(std::string("Couldn't save the card: ") + e.what());
    return std::nullopt;
  }
}

// A new card, put in as any file is. What is saved on it goes into its file, whatever the writing back of disks is set
// to.
void App::new_card(std::size_t slot) {
  const auto* bay = session_ ? session_->core().service<emu::MediaBay>() : nullptr;
  const auto card = bay != nullptr ? bay->new_card(slot) : std::nullopt;
  if (!card) {
    return;
  }
  if (const auto path = save_card_file(session_->factory().info().system + " card", *card)) {
    insert_media_files(slot, {*path}, false);
    notify("A new card is in: " + path->filename().string());
    open_media();
  }
}

void App::copy_card(std::size_t slot) {
  const auto* bay = session_ ? session_->core().service<emu::MediaBay>() : nullptr;
  const auto card = bay != nullptr ? bay->card(slot) : std::nullopt;
  if (!card) {
    return;
  }
  if (const auto path = save_card_file(session_->factory().info().system + " card, copy", *card)) {
    notify("Saved as " + path->filename().string() + " in " + path->parent_path().string());
  }
}

// Presses one of the machine's own buttons for a frame and runs that frame, through the input chain
// so a movie records it. False if the machine has no such button.
bool App::press_control(const std::string& name) {
  const auto buttons = session_->controller().buttons();
  for (std::size_t i = 0; i < buttons.size(); ++i) {
    if (buttons[i].name == name) {
      input_chain_.override_button(i, true);
      session_->run_frame(latch_input(), frame_flags(true, false));
      dump_frame();
      frame_ready_ = true;
      return true;
    }
  }
  return false;
}

// Reset (the machine's reset button) or a power cycle (its power button), as BizHawk does: the
// media stays in. A machine without the button is restarted with the same media put back.
void App::reset_machine(bool power) {
  if (!session_) {
    return;
  }
  set_state(State::Running);
  // machine settings changed since it started (saved, pending): the machine is built again with them
  if (sync_settings_pending()) {
    restart_machine(true);
    return;
  }
  if (press_control(power ? "Power" : "Reset")) {
    notify(power ? "Power off and on" : "Reset");
    return;
  }
  restart_machine(false);
  notify(power ? "Power off and on" : "Reset");
}

bool App::sync_settings_pending() const {
  if (!session_) {
    return false;
  }
  const auto& factory = session_->factory();
  return machine_sync(factory).to_json() !=
         session_->sync_settings().to_json();
}

// The machine built again from the saved settings (the Machine page's, changed or not), the same
// queues and the same media in.
void App::restart_machine(bool new_settings, std::optional<emu::SettingsValues> sync) {
  const auto media = session_->media();
  const auto history = session_->media_history();
  start_core(session_->factory().info().id, std::move(sync));
  if (!session_) {
    return;
  }
  set_state(State::Running);
  try {
    session_->replay_media(history, media);
  } catch (const std::exception& e) {
    notify(std::string("Could not put the media back: ") + e.what());
  }
  if (new_settings) {
    notify("Restarted with the new machine settings");
  }
}

// The files behind a media screen Recent entry (as last listed), or null.
const std::vector<std::filesystem::path>* App::recent_entry(int slot, int entry) const {
  if (!session_ || slot < 0 || entry < 0 || static_cast<std::size_t>(slot) >= recent_shown_.size() ||
      static_cast<std::size_t>(entry) >= recent_shown_[static_cast<std::size_t>(slot)].size()) {
    return nullptr;
  }
  return &recent_shown_[static_cast<std::size_t>(slot)][static_cast<std::size_t>(entry)];
}

// The media screen's Insert… and Add to queue…: a file dialog for the slot's formats (and archives).
void App::choose_media_file(int slot, bool add_only) {
  auto* bay = session_ ? session_->core().service<emu::MediaBay>() : nullptr;
  if (bay == nullptr || slot < 0 || static_cast<std::size_t>(slot) >= bay->slots().size()) {
    return;
  }
  const auto& info = bay->slots()[static_cast<std::size_t>(slot)];
  std::string pattern;
  for (const auto& ext : info.extensions) {
    pattern += (pattern.empty() ? "" : ";") + ext;
  }
  for (const auto archive : archive_extensions()) {
    pattern += ";" + std::string(archive);
  }
  const bool jukebox = session_->factory().info().id == "jukebox";
  const auto key = core_path(session_->factory().info().id, "last_media_dir");
  // A slot with a queue takes several at once: a game's tapes or disks (host::load_media_set).
  auto chosen = [this, slot, key, add_only](std::vector<std::filesystem::path> paths) {
    config_.set_string(key, paths.front().parent_path().string());
    if (add_only) {
      insert_media_files(static_cast<std::size_t>(slot), std::move(paths), true);
    } else if (put_in(static_cast<std::size_t>(slot), std::move(paths))) {
      return;
    }
    open_media();
  };
  std::vector<FileDialogs::Filter> filters{{info.label, pattern}, {"All files", "*"}};
  if (jukebox) {
    // the jukebox also opens a game's tape, disk or snapshot (zipped or not): its music is found and shown
    std::string games;
    for (const auto& e : jukebox::scannable_extensions()) {
      games += (games.empty() ? "" : ";") + e;
    }
    filters.insert(filters.begin() + 1, {"Tapes, disks and snapshots (find their music)", games});
    filters.front() = {info.label + ", tapes, disks and snapshots", pattern + ";" + games};
  }
  if (info.queues) {
    dialogs_->open_many(filters, config_.get_string(key, ""), std::move(chosen));
  } else {
    dialogs_->open(filters, config_.get_string(key, ""),
                   [chosen](const std::filesystem::path& p) { chosen({p}); });
  }
}

bool App::put_in(std::size_t slot, std::vector<std::filesystem::path> paths) {
  const auto* bay = session_ ? session_->core().service<emu::MediaBay>() : nullptr;
  // Only the first medium starts the machine again: a disk changed in a game is no new game. Nor is a movie cut short.
  bool run = bay != nullptr && host_settings_.get_string("insert_media") == "run" && session_->movie() == nullptr &&
             session_->factory().info().id != "jukebox" && host::media_slot_for(paths.front(), *bay) == slot;
  for (std::size_t i = 0; run && i < bay->slots().size(); ++i) {
    run = !bay->current(i);
  }
  if (run) {
    run_files(paths);
  } else {
    insert_media_files(slot, std::move(paths));
  }
  return run;
}

// Files (and every medium in a zip) into a slot's queue, in the media's own order: the first goes in
// (unless only adding), the rest wait for the machine's Insert Next/Previous or the media screen.
// Media already queued are not added twice.
void App::insert_media_files(std::size_t slot, std::vector<std::filesystem::path> paths, bool add_only) {
  if (!session_ || paths.empty()) {
    return;
  }
  if (session_->factory().info().id == "jukebox") {
    // a game's tape, disk or snapshot in the jukebox: its music is found and shown, not inserted
    std::vector<std::filesystem::path> music, game;
    auto* bay = session_->core().service<emu::MediaBay>();
    for (auto& p : paths) {
      // a zip of .ay files is music; any other zip is a game to find music in
      if (jukebox::is_music_file(p) || (host::is_archive(p) && bay != nullptr && host::media_slot_for(p, *bay))) {
        music.push_back(std::move(p));
      } else {
        game.push_back(std::move(p));
      }
    }
    start_music_scan(std::move(game));  // all of a game's media chosen together: one set
    paths = std::move(music);
    if (paths.empty()) {
      return;
    }
  }
  try {
    const auto r = host::load_media_set(*session_, slot, paths, add_only);
    const auto& info = session_->core().service<emu::MediaBay>()->slots()[slot];
    host::RecentMedia(config_).add(session_->factory().info().id, info.id, paths);
    keep_continue();
    const auto more = r.added + r.already > 1 ? r.added + r.already - 1 : 0;
    std::string text = (add_only ? "Queued " : "Inserted ") + r.first;
    if (more > 0) {
      text += "  (+" + std::to_string(more) + (add_only ? " more)" : " more in the queue)");
    }
    if (r.already > 0 && r.added == 0) {
      text = (add_only ? "Already queued: " : "Inserted (already queued): ") + r.first;
    }
    if (!r.errors.empty()) {
      text += "  ·  skipped " + std::to_string(r.errors.size()) + ": " + r.errors.front();
    }
    notify(text);
  } catch (const emu::MediaNeedsConfig& need) {
    offer_preset_for_media(slot, std::move(paths), need);
  } catch (const std::exception& e) {
    notify(std::string("Could not insert: ") + e.what());
  }
}

// A medium this machine can't take but one of its presets could (a WHDLoad pack on Kickstart 1.3): the user may
// restart as that preset with the medium; the machine is never changed by itself (docs/machine-configuration.md).
void App::offer_preset_for_media(std::size_t slot, std::vector<std::filesystem::path> paths,
                                 const emu::MediaNeedsConfig& need) {
  const auto presets = session_->factory().presets();
  const auto preset = std::ranges::find_if(presets, [&](const emu::MachinePreset& p) { return p.id == need.preset(); });
  if (preset == presets.end()) {
    notify(std::string("Could not insert: ") + need.what());
    return;
  }
  const auto* bay = session_->core().service<emu::MediaBay>();
  const std::string slot_id = bay != nullptr ? bay->slots()[slot].id : std::string();
  ui_->offer(std::string(need.what()) + ".", "Restart as " + preset->label,
             [this, slot_id, paths = std::move(paths), id = preset->id] {
               if (!session_) {
                 return;
               }
               auto values = session_->sync_settings();
               host::apply_preset(session_->factory(), values, id);
               keep_machine_sync(session_->factory(), values);
               save_config();
               restart_machine(true, values);
               // the new machine's slots may be laid out differently: the medium goes to the slot of the same id
               const auto* now = session_ ? session_->core().service<emu::MediaBay>() : nullptr;
               for (std::size_t i = 0; now != nullptr && i < now->slots().size(); ++i) {
                 if (now->slots()[i].id == slot_id) {
                   insert_media_files(i, paths);
                   break;
                 }
               }
             });
}

// Dropping files on the window: a movie plays and firmware installs; media go to the first slot that
// takes their extension, all of one slot's together as a set.
void App::handle_dropped_files(const std::vector<std::filesystem::path>& paths) {
  std::map<std::size_t, std::vector<std::filesystem::path>> sets;  // by slot, in slot order
  std::vector<std::filesystem::path> dropped_games;  // on the jukebox
  std::vector<std::filesystem::path> games;          // on the start screen: the machine for them starts
  for (const auto& path : paths) {
    std::string ext = path.extension().string();
    if (!ext.empty()) {
      ext.erase(0, 1);
    }
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if ("." + ext == host::Movie::kExtension) {
      play_movie(path);
      continue;
    }
    if (install_firmware(path)) {
      continue;
    }
    if (ui_->firmware_open()) {
      notify("Vitrine did not recognise this file as a firmware ROM.");
      continue;
    }
    if (!session_) {
      games.push_back(path);
      continue;
    }
    if (session_->factory().info().id == "jukebox" && !jukebox::is_music_file(path) &&
        !(host::is_archive(path) && session_->core().service<emu::MediaBay>() != nullptr &&
          host::media_slot_for(path, *session_->core().service<emu::MediaBay>()))) {
      dropped_games.push_back(path);  // a game dropped on the jukebox: its media are scanned together
      continue;
    }
    auto* bay = session_->core().service<emu::MediaBay>();
    if (const auto slot = bay != nullptr ? host::media_slot_for(path, *bay) : std::nullopt) {
      const auto* rec = session_->core().service<emu::InputRecording>();
      if (rec != nullptr && *slot == rec->recording_slot()) {
        play_input_recording(path);
      } else {
        sets[*slot].push_back(path);
      }
      continue;
    }
    notify(host::is_archive(path) ? "Nothing in this archive is for this machine"
                                  : "This machine doesn't take ." + ext + " files");
  }
  start_music_scan(std::move(dropped_games));
  if (!games.empty()) {
    std::ranges::sort(games); // a game's disks, in order
    play_files(games);
  }
  for (auto& [slot, set] : sets) {
    if (put_in(slot, std::move(set))) {
      break; // it restarted
    }
  }
}

void App::record_movie(bool from_power_on) {
  if (!session_) {
    return;
  }
  const auto stamp = std::format("{:%Y%m%d-%H%M}", std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()));
  const auto start = data_dir("paths/movies", "movies") / (session_->factory().info().id + "-" + stamp + ".vtm");
  dialogs_->save({{"Vitrine movie", "vtm"}}, start, [this, from_power_on](std::filesystem::path path) {
    if (path.extension() != host::Movie::kExtension) {
      path += host::Movie::kExtension;
    }
    try {
      if (from_power_on) {
        // A fresh machine with the same media in, recording from its first frame.
        const auto media = session_->media();
        const auto history = session_->media_history();
        start_core(session_->factory().info().id);
        session_->replay_media(history, media);
      }
      session_->start_recording(movie_author());
      movie_path_ = path;
      save_movie();
      notify("Recording " + path.filename().string());
      set_state(State::Running);
    } catch (const std::exception& e) {
      notify(std::string("Could not start recording: ") + e.what());
    }
  });
}

void App::play_movie(const std::filesystem::path& path) {
  try {
    host::Movie movie = host::Movie::load(path);
    const std::string core = movie.header("Core");
    const std::string id = core.starts_with("Vitrine.") ? core.substr(8) : core;
    const emu::CoreFactory* factory = cores::find_core(id);
    if (factory == nullptr) {
      throw std::runtime_error("this movie is for a machine Vitrine doesn't have (" + core + ")");
    }
    auto sync = emu::SettingsValues::from_json(factory->sync_schema(), movie.sync_settings);
    playing_.reset();
    start_core(id, sync);
    session_->start_playback(std::move(movie), host::file_media_resolver(path.parent_path()));
    movie_path_ = path;
    notify("Playing " + path.filename().string());
    set_state(State::Running);
  } catch (const std::exception& e) {
    notify(std::string("Could not play the movie: ") + e.what());
  }
}

void App::save_movie() {
  if (session_ && session_->movie() != nullptr && !movie_path_.empty() &&
      session_->movie()->mode() != host::MovieMode::Play) {
    try {
      session_->movie()->movie().save(movie_path_);
      movie_saved_at_ = SDL_GetTicksNS();
    } catch (const std::exception& e) {
      notify(std::string("Could not save the movie: ") + e.what());
    }
  }
}

emu::RunFlags App::frame_flags(bool render, bool audio) const {
  return {.render_video = render || dumper_ != nullptr, .render_audio = audio || dumper_ != nullptr};
}

void App::dump_frame() {
  if (vgm_) {
    vgm_->frame_done();
  }
  if (!dumper_) {
    return;
  }
  try {
    auto video = session_->core().video();
    std::vector<std::uint32_t> display;
    if (dump_display_) {
      int w = 0;
      int h = 0;
      SDL_GetWindowSizeInPixels(window_, &w, &h);
      const auto shown = crop_.frame(video, presenter_->has_bezel());
      display = draw_window(static_cast<Uint32>(w), static_cast<Uint32>(h), &shown, false);
      if (display.empty()) {
        throw std::runtime_error("the display could not be read back");
      }
      video = {display.data(), w, h, w, w, h};
    } else if (dump_crop_) {
      video = dump_crop_->frame(video);
    }
    dumper_->add(video, session_->audio(), session_->core().refresh_rate(), session_->core().counters().frame);
  } catch (const std::exception& e) {
    dumper_.reset();
    ui_->set_video_active(false);
    update_status();
    notify(std::string("Video recording stopped: ") + e.what());
  }
}

// BizHawk's "Record AVI/WAV": the writer chosen in the Recording settings, to a file asked for here.
void App::record_video() {
  if (!session_ || dumper_ || vgm_) {
    return;
  }
  choose_video_file([this](std::filesystem::path path, const host::DumpSettings& settings) { start_video(std::move(path), settings); });
}

void App::choose_video_file(std::function<void(std::filesystem::path path, const host::DumpSettings& settings)> chosen) {
  const auto settings = host::dump_settings(dump_settings_);
  if (settings.writer == "ffmpeg" && ffmpeg_path().empty()) {
    notify(host::ffmpeg_download_available()
               ? "Recording video needs ffmpeg: Video > Get ffmpeg downloads it. Or choose another writer in the "
                 "Recording settings"
               : "Recording video needs ffmpeg: install it, or choose another writer in the Recording settings");
    return;
  }
  std::string extension;
  try {
    extension = host::dump_extension(settings);
  } catch (const std::exception& e) {
    notify(std::string("Could not record video: ") + e.what());
    return;
  }
  const auto stamp =
      std::format("{:%Y%m%d-%H%M}", std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()));
  const auto start =
      data_dir("paths/videos", "videos") / (session_->factory().info().id + "-" + stamp + "." + extension);
  const auto writers = host::video_writers();
  const auto writer =
      std::find_if(writers.begin(), writers.end(), [&](const auto& w) { return w.id == settings.writer; });
  const std::string name(settings.writer == "ffmpeg" ? std::string_view(settings.ffmpeg_format) : writer->name);
  std::vector<FileDialogs::Filter> filters;
  if (!extension.empty()) { // (a custom command need not name its container)
    filters.push_back({name, extension});
  }
  if (settings.writer == "imagesequence") {
    filters.push_back({name + " (JPG)", "jpg"});
  }
  filters.push_back({"Any file", "*"});
  dialogs_->save(std::move(filters), start, [settings, extension, chosen = std::move(chosen)](std::filesystem::path path) {
    const bool named = path.has_extension() && (settings.writer != "syncless" || path.string().ends_with(extension));
    if (!named && !extension.empty()) {
      path += "." + extension;
    }
    chosen(std::move(path), settings);
  });
}

void App::start_video(std::filesystem::path path, host::DumpSettings settings) {
  if (!session_ || dumper_ || vgm_) {
    return;
  }
  try {
#ifdef _WIN32
    if (settings.writer == "vfwavi") { // Windows' own dialog, each time, as in BizHawk
      auto* window =
          SDL_GetPointerProperty(SDL_GetWindowProperties(window_), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
      const auto codec = host::choose_avi_codec(window, settings.avi_codec);
      if (!codec) {
        return;
      }
      settings.avi_codec = *codec;
      dump_settings_.set("avi_codec", *codec);
    }
#endif
    std::optional<host::DumpMovie> movie;
    if (const auto* playing = session_->movie()) {
      const auto& m = playing->movie();
      const auto rate = session_->core().refresh_rate();
      movie = host::DumpMovie{m.header("GameName"), m.header("Author"),
                              static_cast<std::uint64_t>(m.frames.size()) * 1000 * rate.den / rate.num, m.rerecords()};
    }
    dumper_ = std::make_unique<host::AvDumper>(host::make_dump_writer(settings, path, ffmpeg_path(), movie),
                                               settings.dumper_options());
  } catch (const std::exception& e) {
    notify(std::string("Could not record video: ") + e.what());
    return;
  }
  dump_display_ = settings.capture_osd;
  dump_crop_.reset();
  if (settings.crop) {
    dump_crop_.emplace(crop_.current());
  }
  dump_path_ = path;
  ui_->set_video_active(true);
  notify("Recording video to " + path.filename().string());
  set_state(State::Running);
  update_status();
}

// The one named in config.json, the one Get ffmpeg fetched, or one on the PATH.
std::string App::ffmpeg_path() const {
  const auto named = config_.get_string("paths/ffmpeg", "");
  return named.empty() ? host::find_ffmpeg(config_path_.parent_path() / "ffmpeg") : named;
}

void App::get_ffmpeg() {
  if (ffmpeg_download_.valid()) {
    notify(std::format("ffmpeg is downloading: {} of {} MB", ffmpeg_progress_.received / 1'000'000,
                       host::kFfmpegDownloadMegabytes));
    return;
  }
  notify(std::format("Downloading ffmpeg from {} ({} MB)", host::kFfmpegDownloadSite, host::kFfmpegDownloadMegabytes));
  ffmpeg_progress_.received = 0;
  ffmpeg_download_ = std::async(std::launch::async, [this, folder = config_path_.parent_path() / "ffmpeg"] {
    host::download_ffmpeg(folder, &ffmpeg_progress_);
  });
}

// The machine's motors, on the gamepads that play its players. They stand still while it doesn't run.
void App::update_vibration() {
  const auto* machine = session_ ? session_->core().service<emu::Vibration>() : nullptr;
  std::map<int, emu::Vibration::Motors> pads;
  if (machine != nullptr) {
    const bool on = state_ == State::Running && !rewinding_ && host_settings_.get_bool("vibration");
    const auto motors = machine->motors();
    for (std::size_t player = 0; player < motors.size(); ++player) {
      for (const int pad : input_chain_.pads_of(player)) {
        auto& sum = pads[pad]; // one gamepad can play several
        sum.strong = std::max(sum.strong, on ? motors[player].strong : 0.0f);
        sum.weak = std::max(sum.weak, on ? motors[player].weak : 0.0f);
      }
    }
  }
  for (const auto& [pad, motors] : pads) {
    host_input_->vibrate(pad, motors.strong, motors.weak);
  }
}

void App::update_ffmpeg_download() {
  if (!ffmpeg_download_.valid() || ffmpeg_download_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
    return;
  }
  try {
    ffmpeg_download_.get();
    notify("ffmpeg is ready: Video > Record video");
  } catch (const std::exception& e) {
    notify(std::string("Could not get ffmpeg: ") + e.what());
  }
  ui_->set_ffmpeg_missing(ffmpeg_path().empty());
}

void App::record_vgm() {
  if (!session_ || dumper_ || vgm_) {
    return;
  }
  if (session_->core().service<emu::SoundChipLog>() == nullptr) {
    notify(session_->factory().info().name + " can't record its sound chips");
    return;
  }
  const auto stamp = std::format("{:%Y%m%d-%H%M}", std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()));
  const auto start = data_dir("paths/videos", "videos") / (session_->factory().info().id + "-" + stamp + ".vgz");
  dialogs_->save({{"VGM log, gzipped", "vgz"}, {"VGM log", "vgm"}}, start, [this](std::filesystem::path path) {
    if (!session_ || dumper_ || vgm_) {
      return;
    }
    if (path.extension().empty()) {
      path += ".vgz";
    }
    try {
      vgm_ = std::make_unique<jukebox::VgmRecorder>(*session_);
    } catch (const std::exception& e) {
      notify(std::string("Could not record the sound chips: ") + e.what());
      return;
    }
    vgm_path_ = path;
    ui_->set_video_active(true);
    notify("Recording the sound chips to " + path.filename().string());
    set_state(State::Running);
    update_status();
  });
}

void App::finish_vgm() {
  if (!vgm_) {
    return;
  }
  auto rec = std::move(vgm_);
  if (ui_) {
    ui_->set_video_active(false);
    update_status();
  }
  cores::vgm::Tag tag;
  tag.system = session_ ? session_->factory().info().name : std::string();
  tag.notes = "Recorded by Vitrine";
  auto bytes = rec->whole(tag);
  const auto frames = rec->frames();
  rec.reset();  // logging off, while the machine is still there
  auto ext = vgm_path_.extension().string();
  std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  if (ext == ".vgz") {
    if (auto z = gzip(bytes)) {
      bytes = std::move(*z);
    }
  }
  std::error_code ec;
  std::filesystem::create_directories(vgm_path_.parent_path(), ec);
  std::ofstream out(vgm_path_, std::ios::binary);
  out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  if (out) {
    notify(std::format("VGM saved: {} ({} frames)", vgm_path_.filename().string(), frames));
  } else {
    notify("Could not write " + vgm_path_.string());
  }
}

void App::stop_video() {
  finish_vgm();
  if (!dumper_) {
    return;
  }
  auto dumper = std::move(dumper_);
  ui_->set_video_active(false);
  update_status();
  try {
    dumper->finish();
    notify(std::format("Video saved: {} ({} frames)", dump_path_.filename().string(), dumper->frames_written()));
  } catch (const std::exception& e) {
    notify(std::string("Could not finish the video: ") + e.what());
  }
}

void App::stop_movie() {
  if (!session_ || session_->movie() == nullptr) {
    return;
  }
  const bool was_recording = session_->movie()->mode() == host::MovieMode::Record ||
                             (!session_->movie()->read_only() && session_->movie()->mode() == host::MovieMode::Finished);
  if (was_recording) {
    save_movie();
  }
  session_->stop_movie();
  notify(was_recording ? "Movie saved and stopped" : "Movie stopped");
  movie_path_.clear();
  ui_->show(Ui::Screen::Paused);
}

// Per loop: autosave while recording, end-of-movie handling, the HUD badge.
void App::update_movie() {
  const auto* movie = session_ ? session_->movie() : nullptr;
  ui_->set_movie_active(movie != nullptr);
  if (movie == nullptr) {
    // a system's own recording (RZX) playing or being made
    const auto* rec = session_ ? session_->core().service<emu::InputRecording>() : nullptr;
    if (rec != nullptr && rec->recording()) {
      ui_->set_movie_badge("● " + rec->recording_format() + "   " + std::to_string(rec->recorded_frames()), true);
    } else if (const auto p = rec != nullptr ? rec->playback() : emu::InputRecording::Playback{}; p.playing) {
      if (p.frame == 0 && state_ != State::Running) {
        // not started yet: say what this is, and that it waits
        ui_->set_movie_badge(rec->recording_format() + " playback, " + std::to_string(p.frames) + " frames" +
                                 (p.creator.empty() ? "" : " (" + p.creator + ")") +
                                 ". Paused: start a video or a movie now if you want one, then Resume.",
                             false, true);
      } else {
        ui_->set_movie_badge("▶ " + rec->recording_format() + "   " + std::to_string(p.frame) + " / " +
                                 std::to_string(p.frames),
                             false);
      }
    } else {
      ui_->set_movie_badge("", false);
    }
    return;
  }
  if (movie->mode() == host::MovieMode::Record && SDL_GetTicksNS() - movie_saved_at_ > kMovieAutosaveNs) {
    save_movie();
  }
  if (session_->take_movie_ended()) {
    notify("Movie finished");
    if (movie->end_action == host::MovieEndAction::Pause && state_ == State::Running) {
      set_state(State::Halted);
    }
  }
  const auto frame = session_->core().counters().frame;
  const auto total = movie->movie().frames.size();
  switch (movie->mode()) {
  case host::MovieMode::Record:
    ui_->set_movie_badge("● REC   " + std::to_string(frame) + "   ·   rerecords " +
                             std::to_string(movie->movie().rerecords()),
                         true);
    break;
  case host::MovieMode::Play:
    ui_->set_movie_badge("▶ PLAY   " + std::to_string(frame) + " / " + std::to_string(total) +
                             (movie->read_only() ? "" : "   ·   read-write"),
                         false);
    break;
  case host::MovieMode::Finished:
    ui_->set_movie_badge("■ FINISHED   " + std::to_string(total), false);
    break;
  case host::MovieMode::Inactive: ui_->set_movie_badge("", false); break;
  }
}

void App::open_view() {
  open_settings();
  ui_->settings().select_tab(0);
}

void App::open_speed() {
  open_settings();
  ui_->settings().select_tab(1);  // right after View
}

void App::open_recording_settings() {
  open_settings();
  ui_->settings().select_tab(3);
}

// The picture's size now, to choose a size from.
std::string App::recording_note() const {
  std::string note = "How Video > Record video writes its files. Taken up when the next recording starts.";
  if (session_) {
    const auto video = session_->core().video();
    note += std::format(" The picture is {} x {} now", video.width, video.height);
    note += video.width % 4 != 0 || video.height % 4 != 0 ? ": not a multiple of 4, which some codecs refuse." : ".";
  }
  return note;
}

// VSync throttle needs vsync; unthrottled, turbo and fast-forward must not wait for it (BizHawk turns
// vsync off for them too), or the display's refresh caps emulation speed. Otherwise follow the
// setting, falling back to whatever the driver offers. With the clock or audio throttle, a display that refreshes
// more slowly than the machine (an RDP session's 32 Hz under a 50 Hz Amiga) must not hold emulation back either:
// waiting for it ran the machine at the display's rate, and its sound starved. Such a display gets mailbox
// presentation (no tearing, frames dropped) instead. Called every running frame: the machine's rate can change (a
// programmed Amiga beam); SDL is asked only when the mode would change.
void App::update_present_mode() {
  const bool racing = this->racing();
  const bool vsync_throttle = speed_settings_.get_string("throttle") == "vsync";
  bool vsync = (speed_settings_.get_bool("vsync") && !racing) || vsync_throttle;
  bool slow_display = false;
  if (vsync && !vsync_throttle && session_) {
    const SDL_DisplayMode* dm = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window_));
    const Rational rate = session_->core().refresh_rate();
    if (dm != nullptr && dm->refresh_rate > 0 && rate.den > 0) {
      const double machine_hz = static_cast<double>(rate.num) / static_cast<double>(rate.den);
      slow_display = dm->refresh_rate < machine_hz * 0.95;
    }
  }
  const int wanted = !vsync ? 0 : slow_display ? 1 : 2; // 0 no wait, 1 mailbox, 2 vsync
  if (wanted == present_wanted_) {
    return;
  }
  present_wanted_ = wanted;
  SDL_GPUPresentMode mode = SDL_GPU_PRESENTMODE_VSYNC;
  if (wanted == 1 && SDL_WindowSupportsGPUPresentMode(device_, window_, SDL_GPU_PRESENTMODE_MAILBOX)) {
    mode = SDL_GPU_PRESENTMODE_MAILBOX;
  } else if (wanted <= 1) {
    if (SDL_WindowSupportsGPUPresentMode(device_, window_, SDL_GPU_PRESENTMODE_IMMEDIATE)) {
      mode = SDL_GPU_PRESENTMODE_IMMEDIATE;
    } else if (SDL_WindowSupportsGPUPresentMode(device_, window_, SDL_GPU_PRESENTMODE_MAILBOX)) {
      mode = SDL_GPU_PRESENTMODE_MAILBOX;
    }
  }
  if (slow_display) {
    SDL_Log("Vitrine: the display refreshes more slowly than the machine: presenting without waiting for it");
  }
  if (present_mode_ != mode) {
    SDL_SetGPUSwapchainParameters(device_, window_, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, mode);
    present_mode_ = mode;
  }
}

// Backlog 6: with the VSync throttle the machine runs one frame per display refresh, so a display
// far from the machine's rate (an RDP session's 32 Hz, a 120 Hz monitor) changes its speed. Say so.
void App::check_vsync_rate() {
  if (!session_ || speed_settings_.get_string("throttle") != "vsync") {
    return;
  }
  const SDL_DisplayMode* dm = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window_));
  if (dm == nullptr || dm->refresh_rate <= 0) {
    return;
  }
  const auto rate = session_->core().refresh_rate();
  const double machine_hz = static_cast<double>(rate.num) / static_cast<double>(rate.den);
  const double speed = dm->refresh_rate / machine_hz;
  if (speed < 0.98 || speed > 1.02) {
    notify(std::format("This display runs at {:.0f} Hz: with the VSync throttle the machine runs at {:.0f}% speed. "
                       "The clock throttle (Speed settings) runs it at 100%.",
                       dm->refresh_rate, speed * 100.0));
  }
}

void App::apply_speed_settings() {
  update_present_mode();
  check_vsync_rate();
  if (audio_) {
    audio_->silence();  // the pacing source may have changed
  }
  time_debt_ = 0;
  if (ui_) {  // also called from the constructor, before the UI exists
    update_status();
  }
}

void App::change_speed(int direction) {
  const int current = std::stoi(speed_settings_.get_string("speed"));
  auto it = std::find(kSpeedSteps.begin(), kSpeedSteps.end(), current);
  if (it == kSpeedSteps.end()) {
    it = std::find(kSpeedSteps.begin(), kSpeedSteps.end(), 100);
  }
  if (direction > 0 && it + 1 != kSpeedSteps.end()) {
    ++it;
  } else if (direction < 0 && it != kSpeedSteps.begin()) {
    --it;
  }
  speed_settings_.set("speed", std::to_string(*it));
  apply_speed_settings();
  notify("Speed " + std::to_string(*it) + "%");
  save_config();
}

void App::stop_core() {
  if (session_ && session_->movie() != nullptr) {
    stop_movie();
  }
  stop_video();
  finish_midi();
  save_printout(true);
  keep_continue();
  save_config();
  keep_session();
  keep_screen();
  keep_written_media(true); // first: what is in its file then needn't be among the saved games
  keep_save_ram();
  keep_image_changes(true);
  lua_.reset();
  api_.reset();
  input_chain_ = {};
  debug_->attach(nullptr);
  ui_->timeline_strip().reset();
  typist_.reset();
  session_.reset();
  playing_.reset();
  frame_ready_ = false;
  update_window_title(nullptr, nullptr);
  set_state(State::Launcher);
  if (selected_game() != nullptr) {
    if (shelf_recent_ && shelf_selected_ >= 0) {
      list_shelf(); // the game just played is the first now
      select_game(0);
    } else {
      select_game(shelf_selected_); // back where it was chosen
    }
  } else {
    select_machine(config_.get_string("launcher/last_core", "zxspectrum"));
  }
}

void App::update_window_title(const emu::CoreFactory* factory, const emu::SettingsValues* sync) {
  std::string title = "Vitrine";
  if (factory != nullptr) {
    title += " - " + factory->info().system;
    // the model as the launcher's picker names it
    if (const auto* field = host::model_field(*factory); field != nullptr && sync != nullptr) {
      const auto value = sync->get_string(field->key);
      for (const auto& o : field->options) {
        if (o.value == value) {
          title += " - " + o.label;
          break;
        }
      }
    }
  }
  if (window_ != nullptr) {
    SDL_SetWindowTitle(window_, title.c_str());
  }
}

void App::set_state(State state) {
  state_ = state;
  frame_advance_pending_ = false;
  if (state != State::Running) {
    audio_->silence();
    fast_forward_ = false;
    rewinding_ = false;
    turbo_ = false;
    update_present_mode();
  }
  switch (state) {
  case State::Launcher:
    show_continue();
    ui_->show(Ui::Screen::Launcher);
    break;
  case State::Running:
    time_debt_ = 0;
    last_ticks_ns_ = SDL_GetTicksNS();
    ui_->show(Ui::Screen::Running);
    break;
  case State::Halted: break;
  case State::Menu: ui_->show(Ui::Screen::Paused); break;
  }
  update_status();
}

void App::set_fast_forward(bool on) {
  if (on == fast_forward_) {
    return;
  }
  fast_forward_ = on;
  // The audio stream restarts cleanly either way (fast-forward is heard in snatches: push_racing).
  audio_->silence();
  update_present_mode();
  update_status();
}

void App::update_status() {
  if (state_ == State::Halted && !frame_advance_held_since_) {
    ui_->set_status("Paused  ·  " + hotkeys_.primary(Hotkey::FrameAdvance) + " frame advance  ·  " +
                    hotkeys_.primary(Hotkey::Pause) + " resume");
  } else if (rewinding_) {
    ui_->set_status("Rewinding");
  } else if (turbo_) {
    ui_->set_status("Turbo");
  } else if (tape_racing_) {
    ui_->set_status(tape_disk_armed_ ? "Capturing as it loads: the tape at full speed" : "Loading the tape at full speed");
  } else if (fast_forward_) {
    ui_->set_status("Fast forward  ·  " + speed_settings_.get_string("fast_forward_speed") + "%");
  } else if (speed_settings_.get_bool("unthrottled")) {
    ui_->set_status("Unthrottled");
  } else if (vgm_) {
    ui_->set_status("Recording the sound chips");
  } else if (dumper_) {
    ui_->set_status("Recording video");
  } else {
    ui_->set_status("");
  }
}

// Runs `count` frames and decides which are drawn (BizHawk's frame skip):
//  - auto-minimise on: when catching up, only the last frame of the pass is drawn;
//  - frame skip N: at most one frame in N+1 is drawn (with auto-minimise, only while behind).
// Every frame's audio goes to the device when `with_audio` (`direct`: audio throttle, no rate control).
// `racing` (away from normal speed): frames are heard only as the device has room (push_racing).
// Instant response: the picture to show is the machine's a frame or two from now.
void App::look_ahead(const emu::InputFrame& input) {
  ahead_ = nullptr;
  const int frames = speed_settings_.get_string("run_ahead")[0] - '0';
  if (frames <= 0 || ahead_too_slow_ || racing() || state_ != State::Running) {
    return;
  }
  const auto started = SDL_GetTicksNS();
  ahead_ = session_->look_ahead(input, frames);
  const double took = static_cast<double>(SDL_GetTicksNS() - started) * 1e-9;
  ahead_seconds_ += (took - ahead_seconds_) * 0.02;
  const Rational rate = session_->core().refresh_rate();
  if (ahead_seconds_ > 0.6 * static_cast<double>(rate.den) / static_cast<double>(rate.num)) {
    ahead_too_slow_ = true;
    ahead_ = nullptr;
    notify("Instant response is off: this machine takes too much of the computer's time for it");
  }
}

void App::run_frames(int count, bool with_audio, bool direct, bool racing) {
  const int skip = std::stoi(speed_settings_.get_string("frame_skip"));
  const bool auto_minimize = speed_settings_.get_bool("auto_minimize_skipping");
  if (count > 0) {
    speed_meter_.begins(SDL_GetTicksNS());
    speed_meter_.ran(count);
  }
  for (int i = 0; i < count; ++i) {
    if (lua_) {
      lua_->before_frame();  // onframestart may call joypad.set for this very frame
    }
    const auto& input = latch_input();
    const bool last = i == count - 1;
    bool render = last;
    if (!auto_minimize && skip > 0) {
      render = skip_counter_ >= static_cast<std::uint64_t>(skip);
    } else if (auto_minimize && skip > 0 && count > 1) {
      render = last || skip_counter_ >= static_cast<std::uint64_t>(skip);
    }
    skip_counter_ = render ? 0 : skip_counter_ + 1;
    const bool heard = with_audio || (racing && audio_->racing_room());
    session_->run_frame(input, frame_flags(render, heard));
    dump_frame();
    if (lua_) {
      lua_->after_frame();
    }
    if (heard) {
      const auto samples = session_->audio().samples;
      mixed_audio_.assign(samples.begin(), samples.end());
      drive_sound_frame(mixed_audio_);
      if (!with_audio) {
        audio_->push_racing(mixed_audio_);
      } else if (direct) {
        audio_->push_direct(mixed_audio_);
      } else {
        audio_->push_frame(mixed_audio_);
      }
    } else {
      drive_sound_frame({});
    }
    if (render) {
      frame_ready_ = true;
      look_ahead(input);
    }
    if (!options_.click_keys.empty()) {
      // the dev clicks: from the given frame, one on-screen key every 12 frames
      const auto colon = options_.click_keys.find(':');
      const auto from = std::strtoull(options_.click_keys.c_str(), nullptr, 10);
      const auto frame = session_->core().counters().frame;
      if (colon != std::string::npos && frame >= from && (frame - from) % 12 == 0) {
        auto rest = options_.click_keys.substr(colon + 1);
        const auto bar = rest.find('|');
        const auto control = rest.substr(0, bar);
        const auto landed = ui_->simulate_key_click(control);
        SDL_Log("Vitrine: --click-keys %s at frame %llu: %s", control.c_str(), static_cast<unsigned long long>(frame),
                landed.empty() ? "no such key" : landed.c_str());
        options_.click_keys = bar == std::string::npos
                                  ? std::string()
                                  : std::to_string(frame + 12) + ":" + rest.substr(bar + 1);
      }
    }
    if (options_.pause_at && session_->core().counters().frame == *options_.pause_at && !options_.drag_window.empty()) {
      // the dev drag: pause, then drag the window by its bar (floating windows move while paused)
      options_.pause_at.reset();
      frame_ready_ = true;
      set_state(State::Menu);
      const auto colon = options_.drag_window.find(':');
      float dx = 0;
      float dy = 0;
      const auto id = options_.drag_window.substr(0, colon);
      if (colon == std::string::npos || std::sscanf(options_.drag_window.c_str() + colon + 1, "%f,%f", &dx, &dy) != 2 ||
          !ui_->simulate_drag(id, dx, dy)) {
        SDL_Log("Vitrine: --drag-window %s: no such floating window", options_.drag_window.c_str());
      }
    }
    if (options_.pause_at && session_->core().counters().frame == *options_.pause_at) {
      options_.pause_at.reset();
      frame_ready_ = true;
      set_state(State::Menu);
      if (options_.pause_screen == "states:save" || options_.pause_screen == "states:load") {
        open_states(options_.pause_screen == "states:save" ? StatesScreen::Mode::Save : StatesScreen::Mode::Load);
      } else if (options_.pause_screen == "media") {
        open_media();
      } else if (options_.pause_screen.starts_with("media:recent:")) {
        open_media();
        ui_->media().open_recent(std::atoi(options_.pause_screen.c_str() + 13));
      } else if (options_.pause_screen.starts_with("media:run:")) { // as its Run button does
        run_slot(static_cast<std::size_t>(std::atoi(options_.pause_screen.c_str() + 10)));
      } else if (options_.pause_screen.starts_with("reshoot:")) {  // with that movie
        open_reshoot(options_.pause_screen.substr(8));
      } else if (options_.pause_screen.starts_with("tapedisk")) {
        open_tape_disk_tool();
        if (options_.pause_screen == "tapedisk:capture") {
          capture_tape_disk();
        } else if (options_.pause_screen == "tapedisk:load") {
          capture_tape_disk_loading();
        }
      } else if (options_.pause_screen.starts_with("reset:")) { // what the settings' reset buttons do
        reset_to_defaults(options_.pause_screen.substr(6));
      } else if (options_.pause_screen.starts_with("menu:")) {
        ui_->open_dropdown(options_.pause_screen.substr(5));
      } else if (options_.pause_screen == "viewer") {
        update_artwork();
        open_box_art();
      } else if (options_.pause_screen == "view") {
        open_view();
      } else if (options_.pause_screen.starts_with("machine")) {
        // "machine", "machine:<page>" or "machine:<page>:<section>"
        std::istringstream parts(options_.pause_screen);
        std::string page, section;
        std::getline(parts, page, ':');
        page.clear();
        std::getline(parts, page, ':');
        std::getline(parts, section, ':');
        open_core_settings(page);
        if (!section.empty()) {
          ui_->settings().jump(std::atoi(section.c_str()));
        }
      } else if (options_.pause_screen.starts_with("settings")) {
        open_settings();
        const auto colon = options_.pause_screen.find(':');
        if (colon != std::string::npos) {
          ui_->settings().select_tab(std::stoi(options_.pause_screen.substr(colon + 1)));
        }
      }
      return;
    }
  }
  if (with_audio && !direct && count > 0) {
    audio_->update();
  }
}

// Unthrottled / turbo: as many frames as fit in the time budget, drawing only the last. Heard in
// snatches (push_racing) unless "Sound away from normal speed" is off.
void App::run_unthrottled(Uint64 budget_ns) {
  const bool racing = racing_sound();
  const auto frame = [&](bool render) {
    const bool heard = racing && audio_->racing_room();
    session_->run_frame(latch_input(), frame_flags(render, heard));
    dump_frame();
    if (heard) {
      const auto samples = session_->audio().samples;
      mixed_audio_.assign(samples.begin(), samples.end());
      drive_sound_frame(mixed_audio_);
      audio_->push_racing(mixed_audio_);
    } else {
      drive_sound_frame({});
    }
  };
  const Uint64 start = SDL_GetTicksNS();
  speed_meter_.begins(start);
  int frames = 0;
  while (SDL_GetTicksNS() - start < budget_ns && frames < 1000) {
    frame(false);
    ++frames;
  }
  frame(true);
  speed_meter_.ran(frames + 1);
  frame_ready_ = true;
}

bool App::racing() const {
  return turbo_ || fast_forward_ || speed_settings_.get_bool("unthrottled") || tape_racing_;
}

bool App::tape_racing() const {
  if (!session_ || state_ != State::Running || dumper_) {
    return false;  // a video is recorded at normal speed, to be watched as it is made
  }
  if (tape_disk_armed_) {
    return true;
  }
  const auto* deck = session_->core().service<emu::TapeDeckStatus>();
  if (deck != nullptr && deck->playing() && devices_settings_.get_string("tape_speed") == "fast") {
    return true;
  }
  // a disk loading: any drive's motor turning (Devices > Disk loading)
  if (devices_settings_.get_string("disk_speed") == "fast") {
    if (const auto* activity = session_->core().service<emu::DriveActivity>()) {
      const auto drives = activity->drives();
      return std::any_of(drives.begin(), drives.end(), [](const emu::DriveActivity::Drive& d) { return d.motor && d.disk; });
    }
  }
  return false;
}

// Once a loop: into or out of fast tape loading (the display stops waiting for vsync meanwhile).
void App::update_tape_racing() {
  if (const bool now = tape_racing(); now != tape_racing_) {
    tape_racing_ = now;
    time_debt_ = 0;
    if (audio_) {
      audio_->silence();
    }
    update_present_mode();
    update_status();
  }
}

bool App::racing_sound() const {
  return state_ == State::Running && speed_settings_.get_bool("sound_off_speed") && audio_->available();
}

// Pacing: the wall clock decides how many frames are due (plan §10). Presentation happens on vsync
// afterwards; audio follows through rate control.
void App::step_emulation() {
  const Uint64 now = SDL_GetTicksNS();
  const double elapsed = static_cast<double>(now - last_ticks_ns_) / 1e9;
  last_ticks_ns_ = now;
  if (!session_) {
    return;
  }

  if (state_ == State::Halted) {
    const bool continuous = frame_advance_held_since_ && now - *frame_advance_held_since_ >= kFrameAdvanceHoldNs;
    if (frame_advance_pending_) {
      frame_advance_pending_ = false;
      run_frames(1, false, false);
      return;
    }
    if (!continuous) {
      return;
    }
  } else if (state_ != State::Running) {
    return;
  }

  const Rational rate = session_->core().refresh_rate();
  const double period = static_cast<double>(rate.den) / static_cast<double>(rate.num);

  if (rewinding_) {
    // BizHawk's rewind: each step loads the newest state from before the previous frame and runs one
    // frame to refresh the picture. At normal speed, muted.
    time_debt_ += elapsed;
    const int due = static_cast<int>(std::min(time_debt_ / period, static_cast<double>(kMaxCatchUpFrames)));
    time_debt_ -= due * period;
    if (due > 0) {
      speed_meter_.begins(SDL_GetTicksNS());
    }
    for (int i = 0; i < due; ++i) {
      if (!session_->rewind_step()) {
        if (!rewind_exhausted_noted_) {
          notify("Rewound as far as the buffer goes");
          rewind_exhausted_noted_ = true;
        }
        time_debt_ = 0;
        break;
      }
      session_->run_frame(latch_input(), frame_flags(i == due - 1, false));
      speed_meter_.ran(1);
      dump_frame();
      drive_sound_frame({});
      frame_ready_ = true;
    }
    return;
  }

  // Unthrottled, turbo or a tape loading fast: as fast as possible (a slice of each display refresh,
  // so the UI stays live; a larger one for a tape, which is watched rather than played).
  if (turbo_ || speed_settings_.get_bool("unthrottled") || tape_racing_) {
    run_unthrottled(tape_racing_ && !turbo_ ? 28'000'000 : 12'000'000);
    time_debt_ = 0;
    return;
  }

  const std::string throttle = speed_settings_.get_string("throttle");
  if (throttle == "vsync" && !fast_forward_) {
    // One frame per display refresh: the loop is paced by vsync in render().
    run_frames(1, state_ == State::Running, false);
    time_debt_ = 0;
    return;
  }
  if (throttle == "audio" && !fast_forward_ && audio_->available()) {
    // The sound card's clock paces emulation: run frames until its queue is topped up.
    const double samples_per_frame = static_cast<double>(emu::kAudioSampleRate) * period;
    const int room = audio_->buffer_samples() - audio_->queued();
    const int due = std::clamp(static_cast<int>(room / samples_per_frame), 0, kMaxCatchUpFrames);
    run_frames(due, true, true);
    time_debt_ = 0;
    return;
  }

  // Clock throttle (the default), at the chosen speed.
  const double speed = fast_forward_ ? std::stoi(speed_settings_.get_string("fast_forward_speed")) / 100.0
                                     : std::stoi(speed_settings_.get_string("speed")) / 100.0;
  const int max_frames = fast_forward_ ? kMaxFastForwardFramesPerPass : kMaxCatchUpFrames;
  time_debt_ += elapsed * speed;
  const int due = static_cast<int>(std::min(time_debt_ / period, static_cast<double>(max_frames)));
  time_debt_ -= due * period;
  if (time_debt_ > period * max_frames) {
    time_debt_ = 0;  // too far behind (debugger, window drag): resync rather than race to catch up
  }
  // Sound plays smoothly at exactly 100%; at any other speed, in snatches (or not at all).
  const bool with_audio = state_ == State::Running && !fast_forward_ && speed == 1.0;
  run_frames(due, with_audio, false, !with_audio && racing_sound());
}

// CRT-like motion for the refresh about to be drawn: only in play at a steady speed, on a display with the refreshes for it.
void App::update_beam(bool new_frame) {
  const auto now = SDL_GetTicksNS();
  if (new_frame) {
    beam_clock_.frame();
    frame_came_ns_ = now;
  }
  const auto& wanted = view_settings_.get_string("crt_motion");
  const Rational rate = session_ ? session_->core().refresh_rate() : Rational{0, 1};
  double machine_hz = rate.den > 0 ? static_cast<double>(rate.num) / static_cast<double>(rate.den) : 0;
  machine_hz *= std::stoi(speed_settings_.get_string("speed")) / 100.0;
  const SDL_DisplayMode* dm = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window_));
  double refreshes = dm != nullptr && machine_hz > 0 ? dm->refresh_rate / machine_hz : 0;
  bool on = wanted != "off" && state_ == State::Running && present_mode_ == SDL_GPU_PRESENTMODE_VSYNC &&
            speed_settings_.get_string("throttle") != "vsync" && !racing();
  if (options_.beam > 0) {
    refreshes = options_.beam;
    on = session_ != nullptr;
  }
  if (!on || refreshes < 1.9) {
    beam_clock_.reset();
    presenter_->set_beam({});
    return;
  }
  const double since = static_cast<double>(now - frame_came_ns_) * 1e-9 * machine_hz;
  const auto window = beam_clock_.refresh(1.0 / refreshes, since);
  presenter_->set_beam(Presenter::Beam{window.from, window.to, wanted == "sharpest" ? 0.3 : wanted == "sharp" ? 0.55 : 1.0});
}

void App::render() {
  SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device_);
  if (cmd == nullptr) {
    return;
  }
  SDL_GPUTexture* swapchain = nullptr;
  Uint32 w = 0;
  Uint32 h = 0;
  // The wait for the display, without the lock: the emulation thread runs the machine meanwhile. Before taking the
  // lock back, a step waiting for it goes first.
  if (frame_lock_ != nullptr && frame_lock_->owns_lock()) {
    frame_lock_->unlock();
  }
  const bool acquired = SDL_WaitAndAcquireGPUSwapchainTexture(cmd, window_, &swapchain, &w, &h);
  if (frame_lock_ != nullptr && !frame_lock_->owns_lock()) {
    emu_thread_->handoff();
    frame_lock_->lock();
  }
  if (!acquired || swapchain == nullptr) {
    SDL_CancelGPUCommandBuffer(cmd);  // minimised: nothing to draw into
    return;
  }
  bool new_frame = false;
  if (presenter_->upload_pending(cmd)) {
    frame_ready_ = false;  // a loaded state's picture replaces the stale core buffer
  } else if (session_ && frame_ready_) {
    presenter_->upload(cmd,
                       crop_.frame(ahead_ != nullptr ? *ahead_ : session_->core().video(), presenter_->has_bezel()));
    ahead_ = nullptr;
    frame_ready_ = false;
    new_frame = true;
  }
  update_beam(new_frame);
  Presenter::Mode mode = Presenter::Mode::Clear;
  if (session_ && state_ != State::Launcher) {
    // Paused, the game stays as it is under the menu bar and its dropdowns (no frosting).
    mode = Presenter::Mode::Picture;
  }
  presenter_->set_bezel(bezel_model(), state_ != State::Launcher, bezel_fit());
  presenter_->set_tube(machine_tube());
  presenter_->draw(cmd, swapchain, w, h, mode);
  update_bezel_text();
  ui_->render(cmd, swapchain, w, h);
  debug_->render(cmd, swapchain);
  SDL_SubmitGPUCommandBuffer(cmd);

  constexpr std::uint64_t kTabEarlier = 500; // for the marks' transitions
  if (options_.tab > 0 &&
      SDL_GetTicksNS() - start_ns_ + kTabEarlier * 1'000'000 >= options_.capture_at_ms * 1'000'000) {
    ui_->simulate_tab(std::exchange(options_.tab, 0));
  }
  if (!options_.capture.empty() && !captured_ && SDL_GetTicksNS() - start_ns_ >= options_.capture_at_ms * 1'000'000) {
    captured_ = true;
    capture_window(swapchain, w, h);
    running_ = false;
  }
}

// The same drawing as render()'s into a texture that can be read back (a swapchain image may not be copyable).
std::vector<std::uint32_t> App::draw_window(Uint32 w, Uint32 h, const emu::VideoView* video, bool debug) {
  SDL_GPUTextureCreateInfo info{};
  info.type = SDL_GPU_TEXTURETYPE_2D;
  info.format = SDL_GetGPUSwapchainTextureFormat(device_, window_);
  info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
  info.width = w;
  info.height = h;
  info.layer_count_or_depth = 1;
  info.num_levels = 1;
  SDL_GPUTexture* target = SDL_CreateGPUTexture(device_, &info);
  SDL_GPUTransferBufferCreateInfo tinfo{};
  tinfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
  tinfo.size = w * h * 4;
  SDL_GPUTransferBuffer* buffer = SDL_CreateGPUTransferBuffer(device_, &tinfo);
  if (target == nullptr || buffer == nullptr) {
    SDL_Log("Vitrine: capture failed: %s", SDL_GetError());
    SDL_ReleaseGPUTransferBuffer(device_, buffer);
    SDL_ReleaseGPUTexture(device_, target);
    return {};
  }
  SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device_);
  if (video != nullptr) {
    presenter_->upload(cmd, *video);
  }
  Presenter::Mode mode = Presenter::Mode::Clear;
  if (session_ && state_ != State::Launcher) {
    mode = Presenter::Mode::Picture;
  }
  presenter_->draw(cmd, target, w, h, mode);
  ui_->render(cmd, target, w, h);
  if (debug) {
    debug_->render(cmd, target);
  }
  SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
  SDL_GPUTextureRegion src{};
  src.texture = target;
  src.w = w;
  src.h = h;
  src.d = 1;
  SDL_GPUTextureTransferInfo dst{};
  dst.transfer_buffer = buffer;
  SDL_DownloadFromGPUTexture(copy, &src, &dst);
  SDL_EndGPUCopyPass(copy);
  SDL_GPUFence* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
  SDL_WaitForGPUFences(device_, true, &fence, 1);
  SDL_ReleaseGPUFence(device_, fence);
  const auto* bytes = static_cast<const std::uint8_t*>(SDL_MapGPUTransferBuffer(device_, buffer, false));
  std::vector<std::uint32_t> pixels(static_cast<std::size_t>(w) * h);
  const bool bgra = info.format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM || info.format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB;
  for (std::size_t i = 0; i < pixels.size(); ++i) {
    const auto* p = bytes + i * 4;
    const std::uint32_t r = bgra ? p[2] : p[0], g = p[1], b = bgra ? p[0] : p[2];
    pixels[i] = 0xFF000000u | (r << 16) | (g << 8) | b;
  }
  SDL_UnmapGPUTransferBuffer(device_, buffer);
  SDL_ReleaseGPUTransferBuffer(device_, buffer);
  SDL_ReleaseGPUTexture(device_, target);
  return pixels;
}

void App::capture_window(SDL_GPUTexture*, Uint32 w, Uint32 h) {
  const auto pixels = draw_window(w, h, nullptr, true);
  if (pixels.empty()) {
    return;
  }
  const emu::VideoView view{pixels.data(),       static_cast<int>(w), static_cast<int>(h),
                            static_cast<int>(w), static_cast<int>(w), static_cast<int>(h)};
  const auto png = host::encode_png(view);
  std::ofstream out(options_.capture, std::ios::binary);
  out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
  SDL_Log("Vitrine: captured %s", options_.capture.string().c_str());
}

// ---- battery-backed memory ----

std::filesystem::path App::save_ram_path() const {
  if (!session_ || session_->save_ram_name().empty()) {
    return {};
  }
  return data_dir("paths/saveram", "saveram") / (session_->factory().info().id + "-" + session_->save_ram_name() + ".sav");
}

// ---- writing changed media back (decision 20) ----

// Every couple of seconds: the saved games, and what else the machine has written while that option is on.
void App::update_written_media() {
  const Uint64 now = SDL_GetTicksNS();
  if (now - written_media_checked_ns_ < 2'000'000'000ull) {
    return;
  }
  written_media_checked_ns_ = now;
  save_saved_games(false);
  keep_written_media();
  if (session_) {
    session_->save_image_changes(false);
  }
}

// The machine's changes to large images, saved as it stops (or is built again).
void App::keep_image_changes(bool stopping) {
  if (!session_) {
    return;
  }
  session_->save_image_changes(true);
  if (stopping) {
    session_->write_images();
  }
}

// The media the machine has written to, saved to their files (or beside them): see the "write_back" option.
void App::keep_written_media(bool stopping) {
  if (!session_ || session_->movie() != nullptr) {
    return;
  }
  const bool all = host_settings_.get_bool("write_back");
  const auto cards = data_dir("paths/cards", "cards");
  const auto to_utf8 = [](const std::filesystem::path& p) {
    const auto u = p.u8string();
    return std::string(u.begin(), u.end());
  };
  for (auto& w : session_->written_media()) {
    if (w.path.empty()) {
      continue;  // (made by the machine itself, or from memory: no file to keep it with)
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(w.image)));
    const auto bar = w.path.find('|');
    const std::filesystem::path source = path_from_utf8(w.path.substr(0, bar).c_str());
    const bool made_here = source.parent_path() == cards; // a card, which keeps what is saved on it
    if (!all && !made_here) {
      continue;
    }
    std::string from_ext = source.extension().string();
    std::transform(from_ext.begin(), from_ext.end(), from_ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::filesystem::path target;
    if (bar == std::string::npos && from_ext == "." + w.extension && !w.converted) {
      target = source;  // over the file it came from
    } else {
      // beside it: an archive's entry, or another format (a NIB's tracks as a G64)
      const std::filesystem::path entry = path_from_utf8((bar == std::string::npos ? source.filename().string()
                                                                                   : w.path.substr(w.path.rfind('|') + 1)).c_str());
      target = source.parent_path() / path_from_utf8((entry.stem().string() + " (written)." + w.extension).c_str());
    }
    const auto key = to_utf8(target);
    const auto saved = [&] {
      if (stopping && target == source) {
        session_->core().service<emu::MediaBay>()->in_its_file(w.slot, w.index);
      }
    };
    if (const auto it = written_media_saved_.find(key); it != written_media_saved_.end() && it->second == hash) {
      saved();
      continue;  // as saved last time
    }
    if (w.image.empty()) {
      notify(w.name + ": " + w.note);
      written_media_saved_[key] = hash;
      continue;
    }
    try {
      if (made_here && cards_gone_back_[key] != session_->times_gone_back()) {
        host::copy_to_older(target);
      }
      if (target == source && !made_here) {
        auto backup = source;
        backup += ".bak";
        if (!std::filesystem::exists(backup)) {
          std::filesystem::copy_file(source, backup);  // the original, once
        }
      }
      host::replace_file(target, std::as_bytes(std::span(w.image)));
      cards_gone_back_[key] = session_->times_gone_back();
      saved();
      if (!written_media_saved_.contains(key)) {
        notify(w.note.empty() ? "Saved the changes to " + to_utf8(target.filename())
                              : to_utf8(target.filename()) + ": " + w.note);
      }
      written_media_saved_[key] = hash;
    } catch (const std::exception& e) {
      SDL_Log("Vitrine: writing %s back: %s", key.c_str(), e.what());
      notify("Could not save the changes to " + to_utf8(target.filename()) + ": " + e.what());
      written_media_saved_[key] = hash;  // (not tried again until it changes)
    }
  }
}

// A printer fitted (a sync setting): each session's print job goes to its own file in userdata/printer, opened as
// the machine first prints.
void App::attach_printer() {
  if (!session_->has_printer()) {
    return;
  }
  session_->set_printer_sink([this, job = std::shared_ptr<std::ofstream>()](std::span<const std::uint8_t> bytes) mutable {
    if (!job) {
      const std::time_t t = std::time(nullptr);
      std::tm local{};
#ifdef _WIN32
      localtime_s(&local, &t);
#else
      localtime_r(&t, &local);
#endif
      char stamp[32];
      std::strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", &local);
      const auto dir = data_dir("paths/printer", "printer");
      std::error_code ec;
      std::filesystem::create_directories(dir, ec);
      const auto path = dir / (session_->factory().info().id + "-" + stamp + ".prn");
      job = std::make_shared<std::ofstream>(path, std::ios::binary);
      if (!*job) {
        SDL_Log("Vitrine: can't write %s", path.string().c_str());
        job.reset();  // (tried again at the next print)
        return;
      }
      notify("Printing to " + path.filename().string());
    }
    job->write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    job->flush();
  });
  if (session_->prints_pictures()) { // each its own file
    session_->set_printer_picture_sink([this, count = 0](const emu::Printer::PrintedPicture& picture) mutable {
      const std::time_t t = std::time(nullptr);
      std::tm local{};
#ifdef _WIN32
      localtime_s(&local, &t);
#else
      localtime_r(&t, &local);
#endif
      char stamp[32];
      std::strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", &local);
      const auto dir = data_dir("paths/printer", "printer");
      std::error_code ec;
      std::filesystem::create_directories(dir, ec);
      const auto path = dir / std::format("{}-{}-{}.png", session_->factory().info().id, stamp, ++count);
      const auto png = host::printed_png(picture);
      std::ofstream out(path, std::ios::binary);
      out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
      notify((out ? "Printed " : "Could not write ") + path.filename().string());
    });
  }
  if (session_->printer_dot_width() != 0) {
    session_->set_printer_dots_sink([this](int width, std::span<const std::uint8_t> rows) {
      const auto frame = session_->core().counters().frame;
      if (!printout_) {
        const std::time_t t = std::time(nullptr);
        std::tm local{};
#ifdef _WIN32
        localtime_s(&local, &t);
#else
        localtime_r(&t, &local);
#endif
        char stamp[32];
        std::strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", &local);
        printout_path_ = data_dir("paths/printer", "printer") / (session_->factory().info().id + "-" + stamp + ".png");
        printout_ = std::make_unique<host::DotPrintout>();
        printout_saved_frame_ = frame;
        notify("Printing to " + printout_path_.filename().string());
      }
      printout_->add(width, rows);
      if (frame - printout_saved_frame_ >= 250) {
        printout_saved_frame_ = frame;
        save_printout(false);
      }
    });
    session_->set_printer_text_sink([this](std::span<const char> text) {
      if (printout_ != nullptr) {
        printout_->add_text(text);
      }
    });
  }
}

// The printout so far as a PNG (the whole of it each time: a few hundred rows of 256 dots); `finished` as the
// session ends, which lets it go.
void App::save_printout(bool finished) {
  if (!printout_) {
    return;
  }
  const auto png = printout_->png();
  std::error_code ec;
  std::filesystem::create_directories(printout_path_.parent_path(), ec);
  std::ofstream out(printout_path_, std::ios::binary);
  out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
  if (!out) {
    notify("Could not write " + printout_path_.string());
  } else if (finished) {
    notify(std::format("Printout saved: {} ({} rows)", printout_path_.filename().string(), printout_->rows()));
  }
  if (!printout_->text().empty()) {
    auto text_path = printout_path_;
    text_path.replace_extension(".txt");
    std::ofstream text(text_path);
    text.write(printout_->text().data(), static_cast<std::streamsize>(printout_->text().size()));
  }
  if (finished) {
    printout_.reset();
  }
}

// MIDI out, when the machine's "Record MIDI out" is on: each session's to its own file in userdata/midi, begun as
// the machine first sends, and saved every 10 seconds of play and as the session ends.
void App::attach_midi() {
  if (!session_->has_midi_out()) {
    return;
  }
  session_->set_midi_sink([this](std::span<const emu::MidiOut::Byte> bytes) {
    const auto* m = session_->core().service<emu::MidiOut>();
    if (m == nullptr || !m->record_midi()) {
      return;
    }
    const auto frame = session_->core().counters().frame;
    if (!midi_) {
      const std::time_t t = std::time(nullptr);
      std::tm local{};
#ifdef _WIN32
      localtime_s(&local, &t);
#else
      localtime_r(&t, &local);
#endif
      char stamp[32];
      std::strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", &local);
      midi_path_ = data_dir("paths/midi", "midi") / (session_->factory().info().id + "-" + stamp + ".mid");
      midi_ = std::make_unique<host::MidiFileWriter>();
      midi_saved_frame_ = frame;
      notify("Recording MIDI to " + midi_path_.filename().string());
    }
    midi_->add(bytes);
    if (frame - midi_saved_frame_ >= 500) {
      midi_saved_frame_ = frame;
      const auto smf = midi_->smf();
      std::error_code ec;
      std::filesystem::create_directories(midi_path_.parent_path(), ec);
      std::ofstream out(midi_path_, std::ios::binary);
      out.write(reinterpret_cast<const char*>(smf.data()), static_cast<std::streamsize>(smf.size()));
    }
  });
}

void App::finish_midi() {
  if (!midi_) {
    return;
  }
  const auto rec = std::move(midi_);
  const auto smf = rec->smf();
  std::error_code ec;
  std::filesystem::create_directories(midi_path_.parent_path(), ec);
  std::ofstream out(midi_path_, std::ios::binary);
  out.write(reinterpret_cast<const char*>(smf.data()), static_cast<std::streamsize>(smf.size()));
  if (out) {
    notify(std::format("MIDI saved: {} ({} messages)", midi_path_.filename().string(), rec->messages()));
  } else {
    notify("Could not write " + midi_path_.string());
  }
}

// As the machine starts: what it held when it was last switched off, if anything.
void App::restore_save_ram() {
  const auto path = save_ram_path();
  if (path.empty()) {
    return;
  }
  try {
    session_->keep_save_ram_in(path);
  } catch (const std::exception& e) {
    SDL_Log("Vitrine: %s: %s", path.string().c_str(), e.what());
  }
}

// As the machine goes: kept, unless a movie put the defaults in (the user's settings stay as they were).
void App::keep_save_ram() { save_saved_games(true); }

void App::save_saved_games(bool now) {
  if (!session_) {
    return;
  }
  try {
    session_->update_save_ram(now);
    save_ram_problem_.clear();
  } catch (const std::exception& e) {
    if (save_ram_problem_ != e.what()) { // once, not every two seconds
      save_ram_problem_ = e.what();
      SDL_Log("Vitrine: %s", e.what());
      notify("The saved games can't be kept: " + save_ram_problem_);
    }
  }
}

// ---- the joystick ports swapped, per game ----

std::vector<std::string> App::media_sha1s() const {
  std::vector<std::string> out;
  if (session_) {
    for (const auto& m : session_->media()) {
      if (!m.sha1.empty() && std::find(out.begin(), out.end(), m.sha1) == out.end()) {
        out.push_back(m.sha1);
      }
    }
  }
  std::sort(out.begin(), out.end());
  return out;
}

bool App::remembered_for_media(std::string_view key) const {
  const auto saved = config_.get_string_map(core_path(session_->factory().info().id, std::string(key)));
  return std::ranges::any_of(media_sha1s(), [&](const std::string& h) { return saved.contains(h); });
}

// For every medium that is in: a game's other disks or tape sides with it.
void App::remember_for_media(std::string_view key, bool on) {
  const auto path = core_path(session_->factory().info().id, std::string(key));
  auto saved = config_.get_string_map(path);
  for (const auto& h : media_sha1s()) {
    if (on) {
      saved[h] = "1";
    } else {
      saved.erase(h);
    }
  }
  config_.set_string_map(path, saved);
  save_config();
}

void App::update_port_swap() {
  if (!session_) {
    return;
  }
  std::string key;
  for (const auto& h : media_sha1s()) {
    key += h;
  }
  if (key == port_swap_media_key_) {
    return;
  }
  port_swap_media_key_ = key;
  // swapped if any medium in was played swapped
  const bool swapped = input_chain_.can_swap_ports() && remembered_for_media("port_swap");
  const bool keys = remembered_for_media("keyboard_joystick");
  if (swapped != input_chain_.ports_swapped()) {
    input_chain_.set_ports_swapped(swapped);
    if (swapped) {
      notify("Joystick ports swapped for this game");
    }
    update_core_menu();
  }
  if (keys != input_chain_.keyboard_joystick()) {
    set_keyboard_joystick(keys);
    if (keys) {
      notify("The cursor keys and Right Ctrl play the joystick for this game");
    }
    update_core_menu();
  }
}

void App::toggle_port_swap() {
  if (!session_ || !input_chain_.can_swap_ports()) {
    return;
  }
  const bool on = !input_chain_.ports_swapped();
  input_chain_.set_ports_swapped(on);
  remember_for_media("port_swap", on);
  notify(std::string(on ? "Joystick ports swapped" : "Joystick ports as wired") +
         (media_sha1s().empty() ? "" : " (remembered for this game)"));
  update_core_menu();
}

void App::set_keyboard_joystick(bool on) {
  input_chain_.set_keyboard_joystick(on ? host::keyboard_joystick(default_bindings_, session_->controller())
                                        : host::Bindings{});
}

void App::toggle_keyboard_joystick() {
  if (!session_) {
    return;
  }
  const bool on = !input_chain_.keyboard_joystick();
  set_keyboard_joystick(on);
  if (on && !input_chain_.keyboard_joystick()) {
    notify("This machine has no joystick");
    return;
  }
  remember_for_media("keyboard_joystick", on);
  notify(
      std::string(on ? "The cursor keys and Right Ctrl play the joystick" : "The cursor keys are the machine's own") +
      (media_sha1s().empty() ? "" : " (remembered for this game)"));
  update_core_menu();
}

// ---- a machine's mouse: the host's captured ----

bool App::machine_has_mouse() const {
  if (!session_) {
    return false;
  }
  const auto axes = session_->controller().axes();
  return std::any_of(axes.begin(), axes.end(), [](const auto& a) { return a.category == "Mouse"; });
}

void App::set_mouse_captured(bool on) {
  if (on == mouse_captured_) {
    return;
  }
  mouse_captured_ = on;
  SDL_SetWindowRelativeMouseMode(window_, on);
  mouse_rel_x_ = mouse_rel_y_ = 0.0f;
  if (on) {
    notify("The mouse is the machine's: the menu (" + hotkeys_.primary(Hotkey::Menu) + ") gives it back");
  } else {
    SDL_ShowCursor();
    last_mouse_move_ns_ = SDL_GetTicksNS();
  }
}

} // namespace vitrine::frontend
