// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Jupiter Cantab Jupiter Ace (1982), Vitrine's own. Written from the Ace's Users Manual (Jupiter Cantab,
// 1982: the memory map and the video RAM's two doors in chapter 24, the keyboard and the character set in
// chapters 2 and 12, the tape in chapter 14, the ports and the loudspeaker in chapter 23) and checked against
// MAME's jupace driver (the memory map's mirrors, the video generator, the port &FE wiring and the .ace
// snapshot format). See docs/jupace.md.
//
// The machine is a Z80 at 3.25 MHz (the 6.5 MHz dot clock halved) with one custom chip, a ULA that, as the
// Spectrum's does, turns the top of memory into the picture:
//   &0000-&1FFF  the 8K ROM: Ace FORTH and the character set it copies into RAM at boot
//   &2000-&27FF  the 1K video RAM (32 x 24 characters), mirrored over &400; the CPU's "front door" to it is
//                &2000-&23FF and its "back door" &2400-&27FF
//   &2800-&2FFF  the 1K character generator RAM, mirrored over &400, likewise with two doors; the CPU can only
//                write to it (Users Manual chapter 14, exercise 2)
//   &3000-&3FFF  the 1K of user RAM the Ace has, mirrored over &C00: the system variables, the stacks and the
//                start of the dictionary
//   &4000-&FFFF  a RAM pack, from 16K (the machine is sold as "3K": 1K of RAM and the 2K the display needs)
// The ULA reads the video RAM and the character RAM itself, a character at a time, and shifts the pattern out as
// the picture: 32 x 24 characters in a 256 x 192 window, black and white. It raises the frame interrupt for
// eight lines after the last visible line.
//
// Port &FE: the keyboard is eight rows of five keys selected by the address lines A8-A15 (a low line selects
// its row), read on the low five bits; bit 5 is the EAR socket's signal (the tape); bits 6 and 7 float high.
// Reading the port pushes the loudspeaker's cone in and writing it pushes the cone out (chapter 23), which is
// how BEEP makes its sound: the speaker is a latch the CPU drives with reads and writes, not a level.

#include "cores/jupace/jupace.h"

#include "common/hash.h"
#include "cores/jupace/deep_thought.h"
#include "cores/jupace/dti.h"
#include "cores/jupace/jupace_tape.h"
#include "cores/jupace/keyboard.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/sp0256/sp0256_clocked.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/snapshot/ace/ace_snapshot.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/crt_monitor/crt_monitor.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace emu;
using jupace::all_keys;
using jupace::DeepThought;
using jupace::DeepThoughtMedium;
using jupace::dti_catalogue;
using jupace::Key;
using jupace::is_ace_tap;
using jupace::keyboard_layout;
using devices::read_ace_snapshot;
using jupace::read_ace_tap;
using jupace::read_dti;
using jupace::write_dti;

// ---- the clocks ----
constexpr int kCpuHz = 3'250'000;  // the 6.5 MHz dot clock halved
constexpr int kDotsPerLine = 416;  // 15.625 kHz
constexpr int kLines = 312;        // 50.08 Hz
constexpr int kLineCycles = kDotsPerLine / 2;
constexpr int kFrameCycles = kLineCycles * kLines;
constexpr int kSamplesPerFrame = (kFrameCycles * emu::kAudioSampleRate + kCpuHz - 1) / kCpuHz + 8;

// ---- the picture ----
// The ULA's own picture is 336 x 304 dots: 40 dots of border, the 256 x 192 character window, 40 dots more, and
// 56 lines above and below it. It sits in MAME's 416-dot line.
constexpr int kVisibleWidth = 336;
constexpr int kVisibleHeight = 304;
constexpr int kTextLeft = 40;
constexpr int kTextTop = 56;
constexpr int kTextColumns = 32;
constexpr int kTextRows = 24;
// the line and field sync, in the blanking MAME's screen gives
constexpr int kSyncStart = 360;
constexpr int kSyncEnd = 391;
constexpr int kVSyncFirst = 304;
constexpr int kVSyncLines = 4;
// the frame interrupt: MAME asserts it at scanline 31*8 and clears it at 32*8
constexpr int kIrqFirst = 31 * 8;
constexpr int kIrqLast = 32 * 8;

// ---- the memory ----
constexpr std::uint16_t kRomEnd = 0x2000;
constexpr std::uint16_t kVideoMirrorEnd = 0x2800;
constexpr std::uint16_t kCharMirrorEnd = 0x3000;
constexpr std::uint16_t kBaseMirrorEnd = 0x4000;
constexpr std::uint16_t kDosRomStart = 0xF000;  // the Deep Thought DOS ROM when the interface is fitted
constexpr std::size_t kVramSize = 0x400;
constexpr std::size_t kBaseRamSize = 0x400;

constexpr std::uint32_t kBlack = 0xFF000000u;
constexpr std::uint32_t kWhite = 0xFFFFFFFFu;

// The tape loader's acceleration (see accelerate_tape): the ROM polls port &FE every 59 T-states once past
// &1915's 20-iteration delay loop, and reads a bit as one whole period of the signal.
constexpr std::uint16_t kRomWaitEdge = 0x1915;
constexpr int kPollCycles = 59;
constexpr int kFirstPoll = 342;

enum class Model { Ace, Ace16K, Ace32K, Ace48K };

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model",
               "The machine and its RAM pack. The Ace as sold is a \"3K\" machine: 1K of user RAM and the 2K "
               "the display uses (the video and character RAM the ULA reads). The RAM packs plug into the back "
               "and take the dictionary and stacks up to &FFFF; most software in the archives needs 16K.",
               "Ace",
               {{"Ace", "Jupiter Ace (3K)"},
                {"Ace16K", "Jupiter Ace with 16K RAM pack (19K)"},
                {"Ace32K", "Jupiter Ace with 32K RAM pack (35K)"},
                {"Ace48K", "Jupiter Ace with 48K RAM pack (51K)"}});
    s.add_bool("accelerate", "Accelerate tape loader",
               "While the ROM's tape loader waits for the next edge of the signal, the tape is moved on to just "
               "before it, every bit still read from the waveform with the count it would have had. Off, tapes "
               "load in real time.",
               true);
    s.add_bool("speech", "Speech (SP0256-AL2)",
               "The optional speech synthesiser: an SP0256-AL2 with its allophone ROM behind an 8255 at ports "
               "&41-&47, as the Ace's speech add-on was. It needs the chip's ROM (jupace.sp0256).",
               false);
    s.add_bool("deepthought", "Deep Thought disk interface",
               "The optional Deep Thought disk interface: an MC6821 PIA and an MC6850 ACIA driving a 5.25\" "
               "Shugart drive, with its DOS ROM at &F000-&FFFF and the two boot-ROM patches applied. It needs "
               "the DOS ROM (jupace.dos) and a .dti disk image.",
               false);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_int("beeper_volume", "Beeper volume", "The loudspeaker's volume.", 60, 0, 100);
    return s;
  }();
  return schema;
}

Model model_of(const std::string& value) {
  if (value == "Ace16K") {
    return Model::Ace16K;
  }
  if (value == "Ace32K") {
    return Model::Ace32K;
  }
  if (value == "Ace48K") {
    return Model::Ace48K;
  }
  return Model::Ace;
}

std::size_t expansion_kb(Model model) {
  switch (model) {
  case Model::Ace16K: return 16;
  case Model::Ace32K: return 32;
  case Model::Ace48K: return 48;
  case Model::Ace: break;
  }
  return 0;
}

constexpr TapeDeckStatus::Controls tape_controls() {
  return {"Play Tape", "Stop Tape", "Rewind Tape", "Next Tape Block", "Previous Tape Block", "Record Tape"};
}

// One of the debugger's registers: its byte or two in the processor's file.
struct Register {
  const char* name;
  std::uint16_t low;
  std::uint16_t high = 0;
  std::uint8_t bits = 16;
};

} // namespace

class JupiterAce;
struct Link {
  JupiterAce* machine;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return 0xFF; }  // an interrupt acknowledge reads &FF: RST 38 in mode 0
  void OnExecFetch(std::uint16_t address);
  void OnInstructionEnd() {}
  void IRQCallback() {}
  void IRQACKCallback() {}
  void NMICallback() {}
};

class JupiterAce final : public Core,
                         public MemoryDomains,
                         public Debuggable,
                         public Disassembler,
                         public Tracer,
                         public ExecHooks,
                         public MediaBay,
                         public TapeDeckStatus,
                         public OnScreenKeyboard,
                         public DriveLight,
                         public DriveActivity,
                         public DiskInfo {
public:
  using Cpu = devices::Z80<Link>;

  explicit JupiterAce(const CoreCreateParams& params)
      : cpu_(Link{this}), tape_link_(*this), deck_(tape_link_, static_cast<double>(kCpuHz) / 3'500'000.0),
        beeper_("Speaker"), synth_(kSamplesPerFrame), monitor_(monitor_profile()), bus_domain_(*this) {
    const auto& sync = params.sync_settings;
    media_slots_.push_back({"tape", "Tape", {"tap", "wav", "csw"}});
    media_slots_.push_back({"snapshot", "Snapshot", {"ace"}, false});
    model_ = model_of(sync.get_string("model"));
    expansion_.resize(expansion_kb(model_) * 1024);
    const auto rom_a = params.firmware ? params.firmware("jupace.rom-a") : std::nullopt;
    const auto rom_b = params.firmware ? params.firmware("jupace.rom-b") : std::nullopt;
    if (!rom_a || rom_a->size() != 0x1000) {
      throw std::runtime_error("Missing the Jupiter Ace's first ROM half (jupace.rom-a)");
    }
    if (!rom_b || rom_b->size() != 0x1000) {
      throw std::runtime_error("Missing the Jupiter Ace's second ROM half (jupace.rom-b)");
    }
    rom_ = *rom_a;
    rom_.insert(rom_.end(), rom_b->begin(), rom_b->end());
    accelerate_ = sync.get_bool("accelerate");
    speech_fitted_ = sync.get_bool("speech");
    if (speech_fitted_) {
      auto rom = params.firmware ? params.firmware("jupace.sp0256") : std::nullopt;
      if (!rom || rom->size() != 2048) {
        throw std::runtime_error("The speech synthesiser needs the SP0256-AL2 ROM (jupace.sp0256)");
      }
      speech_ = std::make_unique<devices::Sp0256Clocked>(std::move(*rom), 3'120'000, kCpuHz);
    }
    deep_thought_fitted_ = sync.get_bool("deepthought");
    if (deep_thought_fitted_) {
      auto dos = params.firmware ? params.firmware("jupace.dos") : std::nullopt;
      if (!dos || dos->size() != 0x1000) {
        throw std::runtime_error("The Deep Thought disk interface needs its DOS ROM (jupace.dos)");
      }
      dos_rom_ = std::move(*dos);
      // The boot ROM's two patches (docs/jupace.md): the cold start jumps to the DOS's Setup through its
      // jump table (&F815), and QUIT's link points at the DOS's first word, DLOAD (&FFFD).
      rom_[0x002F] = 0xC3;
      rom_[0x0030] = 0x15;
      rom_[0x0031] = 0xF8;
      rom_[0x0096] = 0xFD;
      rom_[0x0097] = 0xFF;
      deep_thought_ = std::make_unique<DeepThought>();
      disk_slot_ = media_slots_.size();
      media_slots_.push_back({"disk", "Disk", {"dti"}});
    }
    put_settings(params.settings);

    for (const Key* key : all_keys()) {
      keys_.push_back(controller_.add_button(std::string("Key ") + key->name, "Keyboard"));
    }
    static constexpr const char* kDirections[] = {"Up", "Down", "Right", "Left"};
    for (int i = 0; i < 4; ++i) {
      joystick_[static_cast<std::size_t>(i)] =
          controller_.add_button(std::string("P1 ") + kDirections[i], "Joystick");
    }
    joystick_fire_ = controller_.add_button("P1 Fire", "Joystick");
    reset_button_ = controller_.add_button("Reset");
    power_button_ = controller_.add_button("Power");
    const auto controls = tape_controls();
    const std::array names{controls.play, controls.stop, controls.rewind, controls.next_block, controls.prev_block,
                           controls.record};
    for (std::size_t i = 0; i < names.size(); ++i) {
      tape_buttons_[i] = controller_.add_button(names[i], "Tape");
    }

    wire_domains();
    power_on();
    synth_.set_rates(static_cast<double>(kCpuHz), emu::kAudioSampleRate);
    synth_.end_frame(static_cast<std::uint32_t>(kFrameCycles));
    synth_.clear();
  }

  // ---- the contract ----
  const ControllerDefinition& controller() const override { return controller_; }
  Rational refresh_rate() const override { return {kCpuHz, static_cast<std::uint64_t>(kFrameCycles)}; }
  FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  AudioView audio() const override { return {audio_}; }

  VideoView video() const override {
    // the monitor draws two buffer rows a scanline (its 15.6 kHz signal at 50 Hz)
    return {monitor_.picture().data(), monitor_.width(), monitor_.height(), monitor_.width(), monitor_.width(),
            monitor_.virtual_height(), 2};
  }

  void put_settings(const SettingsValues& settings) override {
    beeper_.set_volume(static_cast<int>(settings.get_int("beeper_volume")));
  }

  // The picture and the sound are made every frame whatever the run flags say: the monitor's own state (its
  // oscillator's lock) must not depend on whether anyone looked, or a frame dropped in fast-forward would change
  // the next rendered one.
  FrameResult run_frame(const InputFrame& input, RunFlags) override {
    read_controls(input);
    polled_ = false;
    frame_start_ = cpu_.TotalExecutedCycles;
    apply_pending_snapshot(frame_start_);
    for (int line = 0; line < kLines; ++line) {
      irq_line_ = line >= kIrqFirst && line < kIrqLast;
      cpu_.FlagI = irq_line_;  // the frame interrupt's pulse, eight lines after the picture
      if (line < kVisibleHeight) {
        capture_line(line);
      }
      const auto target = frame_start_ + (line + 1) * kLineCycles;
      while (cpu_.TotalExecutedCycles < target) {
        cpu_.ExecuteOne();
      }
    }
    if (speech_) {
      speech_->end_frame(kFrameCycles, synth_);
    }
    audio_ = synth_.end_frame(static_cast<std::uint32_t>(kFrameCycles));
    present();
    counters_.is_lag = !polled_;
    counters_.lag_count += polled_ ? 0 : 1;
    ++counters_.frame;
    return {!polled_, static_cast<std::uint64_t>(kFrameCycles)};
  }

  void sync_state(StateArchive& ar) override {
    ar.section("JupiterAce", 2, [&] {
      cpu_.sync_state(ar);
      ar.sync_array("VideoRAM", std::span(video_ram_));
      ar.sync_array("CharacterRAM", std::span(char_ram_));
      ar.sync_array("RAM", std::span(ram_));
      ar.sync_vector("Expansion", expansion_);
      ar.sync_array("Matrix", std::span(matrix_));
      ar.sync_array("Tape buttons", std::span(tape_held_));
      ar.sync("Joystick", joystick_bits_);
      ar.sync("Polled", polled_);
      ar.sync("IRQ", irq_line_);
      ar.sync("Power held", power_held_);
      ar.sync("Reset held", reset_held_);
      ar.sync("Frame", counters_.frame);
      ar.sync("Lag", counters_.lag_count);
      ar.sync("Lagged", counters_.is_lag);
      ar.sync("Snapshot at", snapshot_apply_at_);
      ar.sync_vector("Pending snapshot", snapshot_image_);
      beeper_.sync_state(ar);
      synth_.sync_state(ar);
      monitor_.sync_state(ar);
      if (speech_) {
        ar.section("Speech", 1, [&] { speech_->sync_fields(ar); });
      }
      if (deep_thought_) {
        deep_thought_->sync_state(ar, now());
        disks_.sync_state(ar, "Jupiter Ace disk");
        for (auto& entry : disks_.entries()) {
          entry.value->sync_writes(ar);
        }
        if (ar.is_reading()) {
          load_disk();
        }
      }
      const auto previous = tapes_.current();
      tapes_.sync_state(ar, "Jupiter Ace tape");
      if (ar.is_reading() && previous != tapes_.current()) {
        load_tape();
      }
      deck_.sync_state(ar);
      if (ar.section_version() >= 2) {
        ar.sync_array("Speech board port", std::span(ppi_));
      }
    });
  }

  void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains:
      return static_cast<MemoryDomains*>(this);
    case ServiceId::Debuggable:
      return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler:
      return static_cast<Disassembler*>(this);
    case ServiceId::Tracer:
      return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks:
      return static_cast<ExecHooks*>(this);
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(this);
    case ServiceId::TapeDeck:
      return static_cast<TapeDeckStatus*>(this);
    case ServiceId::OnScreenKeyboard:
      return static_cast<OnScreenKeyboard*>(this);
    case ServiceId::DriveLight:
      return static_cast<DriveLight*>(this);
    case ServiceId::DriveActivity:
      return deep_thought_ ? static_cast<DriveActivity*>(this) : nullptr;
    case ServiceId::DiskInfo:
      return deep_thought_ ? static_cast<DiskInfo*>(this) : nullptr;
    default:
      return nullptr;
    }
  }

private:
  friend struct Link;

  [[nodiscard]] std::int64_t now() const { return cpu_.TotalExecutedCycles; }

  // ---- power and reset ----
  void power_on() {
    std::ranges::fill(ram_, std::uint8_t{0});
    std::ranges::fill(video_ram_, std::uint8_t{0});
    std::ranges::fill(char_ram_, std::uint8_t{0});
    std::ranges::fill(expansion_, std::uint8_t{0});
    cpu_.Reset();
    irq_line_ = false;
    polled_ = false;
    snapshot_image_.clear();
    snapshot_apply_at_ = -1;
    deck_.eject();
    if (deep_thought_) {
      deep_thought_->power_on();
    }
  }

  void reset() {
    cpu_.ResetLine();
    irq_line_ = false;
    polled_ = false;
    deck_.stop(false);
    if (deep_thought_) {
      deep_thought_->reset();
    }
  }

  // ---- memory ----
  [[nodiscard]] std::uint8_t read(std::uint16_t address) const {
    if (address < kRomEnd) {
      return rom_[address];
    }
    if (address < kVideoMirrorEnd) {
      return video_ram_[address & (kVramSize - 1)];
    }
    if (address < kCharMirrorEnd) {
      // the character generator RAM cannot be read back: the bus floats high (Users Manual chapter 24)
      return 0xFF;
    }
    if (address < kBaseMirrorEnd) {
      return ram_[address & (kBaseRamSize - 1)];
    }
    if (deep_thought_fitted_ && address >= kDosRomStart) {
      return dos_rom_[address - kDosRomStart];
    }
    const auto offset = static_cast<std::size_t>(address - kBaseMirrorEnd);
    return offset < expansion_.size() ? expansion_[offset] : 0xFF;
  }

  void write(std::uint16_t address, std::uint8_t value) {
    if (address < kRomEnd) {
      return;
    }
    if (address < kVideoMirrorEnd) {
      video_ram_[address & (kVramSize - 1)] = value;
      return;
    }
    if (address < kCharMirrorEnd) {
      char_ram_[address & (kVramSize - 1)] = value;
      return;
    }
    if (address < kBaseMirrorEnd) {
      ram_[address & (kBaseRamSize - 1)] = value;
      return;
    }
    if (deep_thought_fitted_ && address >= kDosRomStart) {
      return;  // the DOS ROM overlays the top of the RAM pack
    }
    const auto offset = static_cast<std::size_t>(address - kBaseMirrorEnd);
    if (offset < expansion_.size()) {
      expansion_[offset] = value;
    }
  }

  // The user RAM only, for the RAM-access hook: not the ROM, the video or the character RAM.
  [[nodiscard]] bool is_user_ram(std::uint16_t address) const {
    if (deep_thought_fitted_ && address >= kDosRomStart) {
      return false;  // the DOS ROM overlays the top of the RAM pack
    }
    if (address >= kBaseMirrorEnd) {
      return address - kBaseMirrorEnd < expansion_.size();
    }
    return address >= kCharMirrorEnd;
  }

  // ---- the video ----
  // The ULA fetches a character's code and its eight pattern bytes while the line is drawn, so a write the CPU
  // makes during a line shows on the next one.
  void capture_line(int y) {
    auto* row = field_.data() + static_cast<std::size_t>(y) * kVisibleWidth;
    std::fill(row, row + kVisibleWidth, kBlack);
    if (y < kTextTop || y >= kTextTop + kTextRows * 8) {
      return;
    }
    const int text_line = y - kTextTop;
    const int char_row = text_line / 8;
    const int raster = text_line % 8;
    for (int column = 0; column < kTextColumns; ++column) {
      const auto code = video_ram_[static_cast<std::size_t>(char_row * kTextColumns + column)];
      const auto pattern = static_cast<std::uint8_t>(
          char_ram_[static_cast<std::size_t>(((code & 0x7F) << 3) | raster)] ^ ((code & 0x80) != 0 ? 0xFF : 0x00));
      auto* pixels = row + kTextLeft + column * 8;
      for (int bit = 0; bit < 8; ++bit) {
        pixels[bit] = (pattern & (0x80 >> bit)) != 0 ? kWhite : kBlack;
      }
    }
  }

  // The whole signal a line at a time: the picture in the active window, the line and field sync in the
  // blanking, through the television the Ace was plugged into.
  void present() {
    for (int line = 0; line < kLines; ++line) {
      const std::uint32_t* row = line < kVisibleHeight ? field_.data() + static_cast<std::size_t>(line) * kVisibleWidth
                                                       : nullptr;
      const bool v_sync = line >= kVSyncFirst && line < kVSyncFirst + kVSyncLines;
      std::array<std::uint32_t, kDotsPerLine> dots;
      dots.fill(kBlack);
      if (row != nullptr) {
        std::copy_n(row, kVisibleWidth, dots.data());
      }
      monitor_.video_line(dots.data(), kDotsPerLine, kSyncStart, kSyncEnd, v_sync, true);
    }
    monitor_.end_frame();
  }

  static devices::CrtMonitor::Profile monitor_profile() {
    // The Ace's signal as a 1982 black-and-white television took it: 416 dots to the line and 312 lines to the
    // field, the picture 56 dots after the line sync's leading edge and 8 lines after the field sync's, with a
    // TV's overscan.
    devices::CrtMonitor::Profile::Signal signal;
    signal.pixel_hz = kCpuHz * 2;
    signal.line_pixels = kDotsPerLine;
    signal.field_lines = kLines;
    signal.sync_pixels = kSyncEnd - kSyncStart;
    signal.pal = true;
    signal.active_start = kDotsPerLine - kSyncStart;
    signal.active_width = kVisibleWidth;
    signal.active_first_line = kLines - kVSyncFirst;
    signal.active_lines = kVisibleHeight;
    return devices::CrtMonitor::Profile::tv(signal);
  }

  // ---- the ports ----
  std::uint8_t in(std::uint16_t port) {
    const auto low = static_cast<std::uint8_t>(port & 0xFF);
    if (low == 0xFE) {
      press_speaker(false);
      std::uint8_t data = 0xFF;
      for (int row = 0; row < 8; ++row) {
        if ((port & (0x100U << row)) == 0) {
          data &= matrix_[static_cast<std::size_t>(row)];
        }
      }
      if (deck_.ear_bit(now())) {
        data &= 0xDF;  // bit 5 low: the EAR socket's signal is high (port &FE, chapter 23)
      }
      polled_ = true;
      return data;
    }
    if (low == 0x01) {
      return joystick_bits_;  // the joystick interface, as MAME's port &01
    }
    if (speech_fitted_ && (low == 0x41 || low == 0x43 || low == 0x45 || low == 0x47)) {
      return ppi_read(low);
    }
    if (deep_thought_) {
      return deep_thought_->read_port(port, now());
    }
    return 0xFF;
  }

  void out(std::uint16_t port, std::uint8_t value) {
    const auto low = static_cast<std::uint8_t>(port & 0xFF);
    if (low == 0xFE) {
      // bit 3 is the MIC socket (the deck takes it when it is recording); the speaker's cone is pushed out by
      // any write
      deck_.record_level((value & 0x08) != 0, now());
      press_speaker(true);
      return;
    }
    if (speech_fitted_ && (low == 0x41 || low == 0x43 || low == 0x45 || low == 0x47)) {
      ppi_write(low, value);
    }
    if (deep_thought_) {
      deep_thought_->write_port(port, value, now());
    }
  }

  // The diaphragm: in on a read, out on a write (Users Manual chapter 23). BEEP reads and writes the port in
  // turn, so the level changes are its sound.
  void press_speaker(bool outwards) {
    beeper_.set_level(synth_, static_cast<std::uint32_t>(now() - frame_start_), outwards);
  }

  // ---- the speech add-on: an 8255 at &41-&47 with the SP0256 on port B ----
  std::uint8_t ppi_read(std::uint8_t port) {
    switch (port) {
    case 0x41: return ppi_[0];
    case 0x43: {
      // SBY on bit 0, high while the chip is not talking
      const auto& chip = speech_->at(static_cast<int>(now() - frame_start_), synth_);
      return static_cast<std::uint8_t>((ppi_[1] & 0xFE) | (chip.standby() ? 0x01 : 0x00));
    }
    case 0x45: return ppi_[2];
    case 0x47: return ppi_[3];
    default: return 0xFF;
    }
  }

  void ppi_write(std::uint8_t port, std::uint8_t value) {
    switch (port) {
    case 0x41: ppi_[0] = value; break;
    case 0x43:
      ppi_[1] = value;
      if ((value & 0x40) == 0) {  // PA6 is _ALD: low while an allophone is offered
        speech_->write(static_cast<std::uint8_t>(value & 0x3F), static_cast<int>(now() - frame_start_), synth_);
      }
      break;
    case 0x45: ppi_[2] = value; break;
    case 0x47: ppi_[3] = value; break;
    default: break;
    }
  }

  // ---- the tape loader's acceleration ----
  // The ROM's loader (&18A7) measures each bit by calling &1911, which falls through from its RET NC into &1915:
  // two waits, so one whole period of the signal, which &18FC shifts into a byte (most significant first; the
  // LD L,1 sentinel makes the eighth RL L leave the loop). A bit is a period that takes more than a count of
  // B=&E2 in &1915's poll loop: 476 us for a 0 and 975 us for a 1 with the .tap's timings. At each wait the tape
  // is moved on to just before the edge the CPU would have waited for, and B is given the count it would have
  // reached, so every bit is still measured from the waveform; the loader then runs at the CPU's speed.
  void accelerate_tape() {
    if (!accelerate_ || !deck_.playing() || cpu_.IFF1()) {
      return;
    }
    const auto t = now();
    const bool level = deck_.ear_bit(t);
    // &1915 waits while the port still shows the level it last saw (inverted: the ULA's bit 5 is low for a high
    // signal), which it keeps in bit 4 of C.
    const bool stored = (cpu_.Regs[Cpu::C] & 0x10) != 0;
    if ((!level) != stored) {
      return;
    }
    const auto gap = deck_.cycles_to_next_edge(t);
    if (gap <= kFirstPoll + kPollCycles) {
      return;
    }
    const int counts = 1 + static_cast<int>((gap - kFirstPoll + kPollCycles - 1) / kPollCycles);
    const int capacity = 0xFF - cpu_.Regs[Cpu::B];
    if (capacity <= 0) {
      return;
    }
    const int skip = std::min(counts - 1, capacity);
    const int advance = static_cast<int>(gap) - kFirstPoll - (counts - 1 - skip) * kPollCycles;
    if (skip <= 0 || advance <= 0) {
      return;
    }
    cpu_.Regs[Cpu::B] = static_cast<std::uint8_t>(cpu_.Regs[Cpu::B] + skip);
    deck_.advance(t, advance);
  }

  // ---- input ----
  void read_controls(const InputFrame& input) {
    const bool power = input.pressed(power_button_);
    const bool reset_pressed = input.pressed(reset_button_);
    if (power && !power_held_) {
      power_on();
    } else if (reset_pressed && !reset_held_) {
      reset();
    }
    power_held_ = power;
    reset_held_ = reset_pressed;

    matrix_.fill(0xFF);
    for (std::size_t i = 0; i < keys_.size(); ++i) {
      if (input.pressed(keys_[i])) {
        const Key& key = *all_keys()[i];
        matrix_[static_cast<std::size_t>(key.row)] &= static_cast<std::uint8_t>(~(1U << key.bit));
      }
    }
    joystick_bits_ = 0;
    if (input.pressed(joystick_[0])) {
      joystick_bits_ |= 0x01;  // up
    }
    if (input.pressed(joystick_[1])) {
      joystick_bits_ |= 0x02;  // down
    }
    if (input.pressed(joystick_[2])) {
      joystick_bits_ |= 0x04;  // right
    }
    if (input.pressed(joystick_[3])) {
      joystick_bits_ |= 0x08;  // left
    }
    if (input.pressed(joystick_fire_)) {
      joystick_bits_ |= 0x20;
    }

    for (std::size_t i = 0; i < tape_buttons_.size(); ++i) {
      const bool down = input.pressed(tape_buttons_[i]);
      if (down && !tape_held_[i]) {
        switch (i) {
        case 0: deck_.play(); break;
        case 1: deck_.stop(false); break;
        case 2: deck_.rewind(); break;
        case 3: deck_.skip_block(true); break;
        case 4: deck_.skip_block(false); break;
        case 5: deck_.record(); break;
        }
      }
      tape_held_[i] = down;
    }
  }

  // ---- media ----
  struct Tape {
    std::vector<devices::TapeBlock> blocks;
  };

  struct TapeLink final : devices::TapeHost {
    explicit TapeLink(const JupiterAce& machine) : machine(machine) {}
    const JupiterAce& machine;
    std::int64_t total_cycles() const override { return machine.now(); }
  };

  void load_tape() {
    if (const auto* entry = tapes_.current_entry()) {
      deck_.load(entry->value.blocks);
    } else {
      deck_.eject();
    }
  }

  void load_disk() {
    if (deep_thought_) {
      const auto* entry = disks_.current_entry();
      deep_thought_->set_medium(entry != nullptr ? entry->value.get() : nullptr);
    }
  }

  std::span<const MediaSlot> slots() const override { return media_slots_; }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (slot == tape_slot_) {
      Tape tape;
      if (is_ace_tap(image)) {
        try {
          tape.blocks = read_ace_tap(image);
        } catch (const devices::TapeFormatError& e) {
          throw std::runtime_error(e.what());
        }
      } else if (devices::is_wav(image)) {
        tape.blocks = devices::read_wav(image);
      } else if (devices::is_csw(image)) {
        tape.blocks = devices::read_csw(image);
      } else {
        throw std::runtime_error("Not a Jupiter Ace tape: a .tap (1A 00), a WAV or a CSW");
      }
      const auto index = tapes_.add(std::move(name), fnv1a64(std::as_bytes(std::span(image))), std::move(tape));
      if (!tapes_.current()) {
        select(tape_slot_, index);
      }
      return index;
    }
    if (slot == snapshot_slot_) {
      if (expansion_.empty()) {
        throw std::runtime_error("A .ace snapshot needs a 16K machine or larger: the image covers &2000-&7FFF");
      }
      (void)read_ace_snapshot(image);  // decoded now, so a bad image is refused with its message
      const auto index = snapshots_.add(std::move(name), fnv1a64(std::as_bytes(std::span(image))), std::move(image));
      select(snapshot_slot_, index);
      return index;
    }
    if (deep_thought_ && slot == disk_slot_) {
      auto medium = std::make_shared<DeepThoughtMedium>(read_dti(image));
      const auto index =
          disks_.add(std::move(name), fnv1a64(std::as_bytes(std::span(image))), std::move(medium));
      if (!disks_.current()) {
        select(disk_slot_, index);
      }
      return index;
    }
    throw std::runtime_error("Unknown Jupiter Ace media slot");
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot == tape_slot_) {
      if (index != tapes_.current()) {
        tapes_.set_current(index);
        load_tape();
      }
      return;
    }
    if (slot == snapshot_slot_) {
      snapshots_.set_current(index);
      if (const auto* entry = snapshots_.current_entry()) {
        snapshot_image_ = entry->value;
        // MAME's quickload waits a second before it patches the image in, so the ROM has booted and the machine
        // is at its FORTH prompt rather than still setting itself up.
        snapshot_apply_at_ = now() + kCpuHz;
      } else {
        snapshot_image_.clear();
        snapshot_apply_at_ = -1;
      }
      return;
    }
    if (deep_thought_ && slot == disk_slot_) {
      disks_.set_current(index);
      load_disk();
      return;
    }
    throw std::runtime_error("Unknown Jupiter Ace media slot");
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (slot == tape_slot_) {
      if (tapes_.current() == index) {
        select(tape_slot_, std::nullopt);
      }
      tapes_.remove(index);
      return;
    }
    if (slot == snapshot_slot_) {
      if (snapshots_.current() == index) {
        select(snapshot_slot_, std::nullopt);
      }
      snapshots_.remove(index);
      return;
    }
    if (deep_thought_ && slot == disk_slot_) {
      if (disks_.current() == index) {
        select(disk_slot_, std::nullopt);
      }
      disks_.remove(index);
      return;
    }
  }

  std::vector<std::string> queue(std::size_t slot) const override {
    if (slot == tape_slot_) {
      return tapes_.names();
    }
    if (slot == snapshot_slot_) {
      return snapshots_.names();
    }
    return deep_thought_ && slot == disk_slot_ ? disks_.names() : std::vector<std::string>{};
  }

  std::optional<std::size_t> current(std::size_t slot) const override {
    if (slot == tape_slot_) {
      return tapes_.current();
    }
    if (slot == snapshot_slot_) {
      return snapshots_.current();
    }
    return deep_thought_ && slot == disk_slot_ ? disks_.current() : std::nullopt;
  }

  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != tape_slot_ || position >= deck_.blocks().size()) {
      return false;
    }
    deck_.stop(false);
    deck_.set_current_block(static_cast<int>(position));
    return true;
  }

  std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == tape_slot_ && current_block() >= 0 ? std::optional{static_cast<std::size_t>(current_block())}
                                                      : std::nullopt;
  }

  std::size_t media_slot() const override { return tape_slot_; }
  bool loaded() const override { return deck_.loaded(); }
  bool playing() const override { return deck_.playing(); }
  int current_block() const override { return deck_.current_block(); }
  double position_seconds() const override { return static_cast<double>(deck_.elapsed_tstates()) / 3'500'000.0; }
  double length_seconds() const override { return static_cast<double>(deck_.length_tstates()) / 3'500'000.0; }
  Controls controls() const override { return tape_controls(); }
  bool tape_recording() const override { return deck_.recording(); }
  std::optional<BlankTape> blank_tape() const override { return BlankTape{devices::write_csw({}), "csw"}; }
  std::vector<std::string> blocks() const override {
    std::vector<std::string> result;
    for (int i = 0; i < static_cast<int>(deck_.blocks().size()); ++i) {
      result.push_back(deck_.block_info(i));
    }
    return result;
  }
  bool light_on() const override { return playing() || (deep_thought_ && deep_thought_->motor_on()); }
  std::string light_label() const override {
    return deep_thought_ && deep_thought_->motor_on() ? "Disk" : "Tape";
  }

  // ---- the disk interface's MediaBay, DriveActivity and DiskInfo ----
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    if (deep_thought_ && slot == disk_slot_) {
      if (const auto* entry = disks_.current_entry()) {
        return entry->value->write_protected;
      }
    }
    return std::nullopt;
  }

  bool set_write_protected(std::size_t slot, bool on) override {
    if (deep_thought_ && slot == disk_slot_) {
      if (auto* entry = disks_.current_entry()) {
        entry->value->write_protected = on;
        return true;
      }
    }
    return false;
  }

  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot == tape_slot_ && tapes_.current() == index && deck_.has_recordings()) {
      return Written{devices::write_csw(deck_.blocks()), "csw"};
    }
    if (!deep_thought_ || slot != disk_slot_ || index >= disks_.entries().size()) {
      return std::nullopt;
    }
    const auto& medium = *disks_.entries()[index].value;
    if (!medium.has_writes()) {
      return std::nullopt;
    }
    try {
      return Written{write_dti(medium.to_dti()), "dti"};
    } catch (const std::exception&) {
      return std::nullopt;
    }
  }

  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    if (!deep_thought_) {
      return {};
    }
    DriveActivity::Drive drive;
    drive.kind = "5.25inch";
    drive.motor = deep_thought_->motor_on();
    drive.disk = disks_.current_entry() != nullptr;
    drive.steps = deep_thought_->steps();
    drive.step_ms = 5;
    drive.bumps = deep_thought_->bumps();
    return {drive};
  }

  [[nodiscard]] int disk_drives() const override { return deep_thought_ ? 1 : 0; }

  [[nodiscard]] DiskInfo::Live disk_live(int drive) const override {
    if (!deep_thought_ || drive != 0) {
      return {};
    }
    return {deep_thought_->head_track(), deep_thought_->motor_on()};
  }

  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int drive) const override {
    if (!deep_thought_ || drive != 0) {
      return std::nullopt;
    }
    const auto* entry = disks_.current_entry();
    if (entry == nullptr) {
      report_disk_ = nullptr;
      return std::nullopt;
    }
    const DeepThoughtMedium* medium = entry->value.get();
    if (report_disk_ != medium || report_changes_ != medium->changes()) {
      report_disk_ = medium;
      report_changes_ = medium->changes();
      DiskInfo::Report report;
      report.name = entry->name;
      report.cylinders = medium->tracks_per_side();
      report.sides = medium->sides();
      report.layout = "Deep Thought tracks";
      if (const auto catalogue = dti_catalogue(medium->to_dti())) {
        report.filesystem = "Deep Thought DOS";
        report.layout = std::to_string(catalogue->tracks) + " tracks of " +
                        std::to_string(catalogue->block_length) + " bytes";
        report.free_bytes = static_cast<int>(std::clamp<std::int64_t>(catalogue->free_bytes, 0, 0x7FFFFFFF));
        for (const auto& file : catalogue->files) {
          DiskInfo::File out;
          out.name = file.name;
          out.size = file.length;
          if (file.address == 0) {
            out.detail = "DICT";
          } else {
            char detail[24];
            std::snprintf(detail, sizeof(detail), "start &%04X", file.address);
            out.detail = detail;
          }
          report.files.push_back(std::move(out));
        }
      }
      report_ = std::move(report);
    }
    return report_;
  }

  // The tape panel's list: the files on the tape, a header block starting one and the data block after it
  // belonging to it (the ROM reads them in that order).
  std::vector<Block> block_details() const override {
    std::vector<Block> details;
    const auto& blocks = deck_.blocks();
    int program = -1;
    for (std::size_t i = 0; i < blocks.size(); ++i) {
      const auto& block = blocks[i];
      Block detail;
      detail.type = devices::tape_block_type_name(block.type);
      std::string name;
      for (const auto& [kind, value] : block.info) {
        if (kind == devices::TapeInfo::BlockId) {
          continue;
        }
        detail.fields.emplace_back(devices::tape_info_name(kind), value);
        if (kind == devices::TapeInfo::Program) {
          name = value;
        }
      }
      const bool header = block.type == devices::TapeBlockType::StandardSpeedData && block.data.size() == 0x1A;
      if (header) {
        ++program;
        detail.starts_program = true;
        detail.program_name = name.empty() ? "unnamed" : name;
        detail.title = "Program: " + (name.empty() ? std::string("unnamed") : name);
      } else if (program >= 0) {
        detail.program_name = details.back().program_name;
        detail.title = "Data, " + std::to_string(block.data.size()) + " bytes";
      } else {
        detail.title = "Data, " + std::to_string(block.data.size()) + " bytes";
      }
      detail.program = program < 0 ? 0 : program;
      detail.start_seconds = static_cast<double>(deck_.block_start_tstates(static_cast<int>(i))) / 3'500'000.0;
      double length = 0;
      for (const int period : block.periods) {
        length += period;
      }
      detail.length_seconds = length / 3'500'000.0;
      details.push_back(std::move(detail));
    }
    return details;
  }

  std::string loader() const override { return accelerate_ ? "ROM loader (accelerated)" : "ROM loader"; }

  // ---- the .ace snapshot ----
  void apply_pending_snapshot(std::int64_t current) {
    if (snapshot_image_.empty() || current < snapshot_apply_at_) {
      return;
    }
    const auto snapshot = read_ace_snapshot(snapshot_image_);
    for (std::uint32_t address = 0x2000; address < 0x8000; ++address) {
      write(static_cast<std::uint16_t>(address), snapshot.memory[address]);
    }
    if (snapshot.registers) {
      cpu_.set_reg16(Cpu::F, Cpu::A, snapshot.af);
      cpu_.set_reg16(Cpu::C, Cpu::B, snapshot.bc);
      cpu_.set_reg16(Cpu::E, Cpu::D, snapshot.de);
      cpu_.set_reg16(Cpu::L, Cpu::H, snapshot.hl);
      cpu_.set_reg16(Cpu::Ixl, Cpu::Ixh, snapshot.ix);
      cpu_.set_reg16(Cpu::Iyl, Cpu::Iyh, snapshot.iy);
      cpu_.set_reg16(Cpu::F_s, Cpu::A_s, snapshot.af2);
      cpu_.set_reg16(Cpu::C_s, Cpu::B_s, snapshot.bc2);
      cpu_.set_reg16(Cpu::E_s, Cpu::D_s, snapshot.de2);
      cpu_.set_reg16(Cpu::L_s, Cpu::H_s, snapshot.hl2);
      if (snapshot.stack_pointer) {
        cpu_.set_reg16(Cpu::SPl, Cpu::SPh, snapshot.sp);
      }
      cpu_.SetInterruptMode(snapshot.interrupt_mode);
      cpu_.SetIFF1(snapshot.iff1 != 0);
      cpu_.SetIFF2(snapshot.iff2 != 0);
      cpu_.Regs[Cpu::I] = snapshot.i;
      cpu_.Regs[Cpu::R] = snapshot.r;
      cpu_.RegPC = snapshot.pc;
      cpu_.DiscardResetSequence();
    }
    snapshot_image_.clear();
    snapshot_apply_at_ = -1;
  }

  // ---- the on-screen keyboard ----
  KeyboardStyle keyboard_style() const override { return {"jupace"}; }
  std::vector<KeyboardRow> keyboard_layout() const override { return cores::jupace::keyboard_layout(); }

  // ---- the debugger ----
  static constexpr Register kRegisters[] = {
      {"AF", Cpu::F, Cpu::A},
      {"BC", Cpu::C, Cpu::B},
      {"DE", Cpu::E, Cpu::D},
      {"HL", Cpu::L, Cpu::H},
      {"IX", Cpu::Ixl, Cpu::Ixh},
      {"IY", Cpu::Iyl, Cpu::Iyh},
      {"PC", Cpu::PCl, Cpu::PCh},
      {"SP", Cpu::SPl, Cpu::SPh},
      {"Shadow AF", Cpu::F_s, Cpu::A_s},
      {"Shadow BC", Cpu::C_s, Cpu::B_s},
      {"Shadow DE", Cpu::E_s, Cpu::D_s},
      {"Shadow HL", Cpu::L_s, Cpu::H_s},
      {"A", Cpu::A, 0, 8},
      {"F", Cpu::F, 0, 8},
      {"I", Cpu::I, 0, 8},
      {"R", Cpu::R, 0, 8},
  };
  std::vector<RegisterValue> registers() const override {
    std::vector<RegisterValue> result;
    for (const auto& reg : kRegisters) {
      result.push_back({reg.name, reg.bits == 16 ? cpu_.reg16(reg.low, reg.high) : cpu_.Regs[reg.low], reg.bits});
    }
    result.push_back({"IM", static_cast<std::uint64_t>(cpu_.InterruptMode()), 8});
    result.push_back({"IFF1", cpu_.IFF1(), 1});
    result.push_back({"IFF2", cpu_.IFF2(), 1});
    return result;
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    for (const auto& reg : kRegisters) {
      if (reg.name == name) {
        if (reg.bits == 16) {
          cpu_.set_reg16(reg.low, reg.high, static_cast<std::uint16_t>(value));
        } else {
          cpu_.Regs[reg.low] = static_cast<std::uint8_t>(value);
        }
        return true;
      }
    }
    if (name == "IM") {
      cpu_.SetInterruptMode(static_cast<int>(value));
      return true;
    }
    return false;
  }
  std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(now()); }
  std::string cpu_name() const override { return "Z80"; }
  std::string pc_register() const override { return "PC"; }
  Disassembly disassemble(std::uint64_t address) const override {
    const auto a = static_cast<std::uint16_t>(address);
    auto d = devices::disassemble_z80(a, [this](std::uint16_t p) { return read(p); });
    return {std::move(d.text), d.length};
  }
  std::string trace_header() const override { return devices::kZ80TraceHeader; }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override {
    trace_sink_ = std::move(sink);
    hook_cpu();
  }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override {
    exec_hook_ = std::move(hook);
    hook_cpu();
  }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_hook_ = std::move(hook);
    hook_cpu();
    return true;
  }
  bool set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) override {
    port_hook_ = std::move(hook);
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    ram_hook_ = std::move(hook);
    return true;
  }
  void hook_cpu() {
    interrupt_taken_ = false;
    if (!trace_sink_ && !exec_hook_ && !step_hook_) {
      cpu_.TraceCallback = nullptr;
      return;
    }
    cpu_.TraceCallback = [this](const char* event) {
      if (event != nullptr) {
        interrupt_taken_ = true;
        if (trace_sink_) {
          trace_sink_({event, {}});
        }
        return;
      }
      const auto pc = cpu_.reg16(Cpu::PCl, Cpu::PCh);
      if (trace_sink_) {
        trace_sink_({devices::z80_trace_disassembly(pc, [this](std::uint16_t a) { return read(a); }),
                     devices::z80_trace_registers(cpu_)});
      }
      if (exec_hook_) {
        exec_hook_(pc);
      }
      if (step_hook_) {
        step_hook_({pc, cpu_.reg16(Cpu::SPl, Cpu::SPh), interrupt_taken_});
      }
      interrupt_taken_ = false;
    };
  }

  // ---- memory domains ----
  struct BusDomain final : MemoryDomain {
    explicit BusDomain(JupiterAce& machine) : machine(machine) {}
    JupiterAce& machine;
    std::string_view name() const override { return "System Bus"; }
    std::uint64_t size() const override { return 65536; }
    std::uint8_t peek(std::uint64_t address) const override {
      return machine.read(static_cast<std::uint16_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      machine.write(static_cast<std::uint16_t>(address), value);
    }
  };

  void wire_domains() {
    ram_domain_.rebind(ram_);
    vram_domain_.rebind(video_ram_);
    char_domain_.rebind(char_ram_);
    rom_domain_.rebind(rom_);
    domains_ = {&bus_domain_, &ram_domain_, &vram_domain_, &char_domain_, &rom_domain_};
    if (!expansion_.empty()) {
      expansion_domain_.rebind(expansion_);
      domains_.push_back(&expansion_domain_);
    }
    if (deep_thought_fitted_) {
      dos_domain_.rebind(dos_rom_);
      domains_.push_back(&dos_domain_);
    }
  }

  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override { return &ram_domain_; }

  // ---- state ----
  std::int64_t frame_start_ = 0;
  Model model_ = Model::Ace;

  Cpu cpu_;
  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, kBaseRamSize> ram_{};
  std::vector<std::uint8_t> expansion_;
  std::array<std::uint8_t, kVramSize> video_ram_{};
  std::array<std::uint8_t, kVramSize> char_ram_{};
  std::array<std::uint8_t, 8> matrix_{};
  std::array<std::uint8_t, 4> ppi_{};

  ControllerDefinition controller_{"Jupiter Ace Keyboard"};
  std::vector<std::size_t> keys_;
  std::array<std::size_t, 4> joystick_{};
  std::size_t joystick_fire_ = 0;
  std::size_t reset_button_ = 0, power_button_ = 0;
  std::array<std::size_t, 6> tape_buttons_{};
  std::array<bool, 6> tape_held_{};
  std::uint8_t joystick_bits_ = 0;
  bool power_held_ = false, reset_held_ = false, polled_ = false, irq_line_ = false;

  FrameCounters counters_;
  devices::OneBitBeeper beeper_;
  devices::StereoSynth synth_;
  devices::CrtMonitor monitor_;
  bool speech_fitted_ = false;
  std::unique_ptr<devices::Sp0256Clocked> speech_;
  bool deep_thought_fitted_ = false;
  std::unique_ptr<DeepThought> deep_thought_;
  std::vector<std::uint8_t> dos_rom_;
  std::span<const std::int16_t> audio_;
  std::array<std::uint32_t, kVisibleWidth * kVisibleHeight> field_{};

  TapeLink tape_link_;
  devices::TapeDeck deck_;
  MediaQueue<Tape> tapes_;
  MediaQueue<std::vector<std::uint8_t>> snapshots_;
  MediaQueue<std::shared_ptr<DeepThoughtMedium>> disks_;
  bool accelerate_ = true;
  std::size_t tape_slot_ = 0, snapshot_slot_ = 1, disk_slot_ = 0;
  std::vector<std::uint8_t> snapshot_image_;
  std::int64_t snapshot_apply_at_ = -1;
  std::vector<MediaSlot> media_slots_;
  mutable const DeepThoughtMedium* report_disk_ = nullptr;
  mutable std::uint64_t report_changes_ = 0;
  mutable std::optional<DiskInfo::Report> report_;

  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_hook_;
  std::function<void(std::uint64_t, bool)> ram_hook_;
  bool interrupt_taken_ = false;
  BusDomain bus_domain_;
  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain expansion_domain_{"Expansion RAM", {}};
  ByteSpanDomain vram_domain_{"Video RAM", {}};
  ByteSpanDomain char_domain_{"Character RAM", {}};
  ByteSpanDomain rom_domain_{"ROM", {}, false};
  ByteSpanDomain dos_domain_{"DOS ROM", {}, false};
  std::vector<MemoryDomain*> domains_;
};

// ---- the bus ----
std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine->read(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  if (machine->ram_hook_ && machine->is_user_ram(address)) [[unlikely]] {
    machine->ram_hook_(address, false);
  }
  return machine->read(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  if (machine->ram_hook_ && machine->is_user_ram(address)) [[unlikely]] {
    machine->ram_hook_(address, true);
  }
  machine->write(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine->in(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  if (machine->port_hook_) [[unlikely]] {
    machine->port_hook_(port, value);
  }
  machine->out(port, value);
}
void Link::OnExecFetch(std::uint16_t address) {
  if (address == kRomWaitEdge) [[unlikely]] {
    machine->accelerate_tape();
  }
}

namespace {

class JupiterAceFactory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "");
    return presets;
  }

  const CoreInfo& info() const override {
    static const CoreInfo info{"jupace",
                               "",
                               "Jupiter Ace",
                               "Jupiter Ace",
                               "Vitrine contributors",
                               "Jupiter Cantab's Jupiter Ace, the 1982 home computer that ran FORTH instead of "
                               "BASIC, as a 3K machine or with a 16K, 32K or 48K RAM pack, and the Deep Thought "
                               "disk interface.",
                               "Jupiter Cantab", 1982};
    return info;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 3.25 MHz", "discrete logic", "beeper", "3K", "cassette, disk"},
        {"Ace16K", "", "", "", "19K", ""},
        {"Ace32K", "", "", "", "35K", ""},
        {"Ace48K", "", "", "", "51K", ""},
    };
    return kParts;
  }
  const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  std::span<const FirmwareRequirement> firmware() const override {
    using Status = KnownDump::Status;
    static const std::array requirements{
        FirmwareRequirement{"jupace.rom-a",
                            "Jupiter Ace ROM, first half (jupace_rom-a.z1)",
                            true,
                            {{"8fa97eb71e5dd17c7d190c6587ee3840f839347c", 0x1000, "Jupiter Ace rom-a.z1"}}},
        FirmwareRequirement{"jupace.rom-b",
                            "Jupiter Ace ROM, second half (jupace_rom-b.z2)",
                            true,
                            {{"98c5d4bcd74bcf014268cf4c00b2007ea5cc21f3", 0x1000, "Jupiter Ace rom-b.z2"}}},
        FirmwareRequirement{"jupace.sp0256",
                            "SP0256-AL2 speech ROM (jupace_sp0256-al2.ic1), for the speech add-on",
                            false,
                            {{"e60fcb5fa16ff3f3b69d36c7a6e955744d3feafc", 0x800, "SP0256-AL2", Status::Ideal}}},
        FirmwareRequirement{"jupace.dos",
                            "Deep Thought DOS ROM (jupace_dos_4.bin), for the disk interface",
                            false,
                            {{"53ddcced6ae2feafd687a3b55864726656b71412", 0x1000, "Deep Thought DOS 4",
                              Status::Ideal}}},
    };
    return requirements;
  }
  std::map<std::string, std::string> default_bindings() const override { return jupace::default_bindings(); }
  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<JupiterAce>(params);
  }
};

} // namespace

const emu::CoreFactory& jupace_factory() {
  static const JupiterAceFactory factory;
  return factory;
}

} // namespace vitrine::cores
