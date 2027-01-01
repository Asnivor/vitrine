// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/zx81/zx81.h"

#include "common/hash.h"
#include "cores/shared/zx_tape_loops.h"
#include "cores/zx81/keyboard.h"
#include "cores/zx81/lambda8300.h"
#include "cores/zx81/zx81_disk.h"
#include "cores/zx81/zx81_graphics.h"
#include "cores/zx81/zx81_tape.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/printer/zx_printer/zx_printer.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/core.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <filesystem>
#include <memory>
#include <optional>
#include <utility>

namespace vitrine::cores {
namespace {

using namespace emu;

constexpr int kClock = 3'250'000;
constexpr int kLine = 207;
constexpr int kHsyncStart = 16;
constexpr int kHsyncEnd = 32;
constexpr int kWidth = 336;
constexpr int kMaxHeight = 256;
constexpr int kLeft = 102;
constexpr std::uint8_t kWhite = 0;
constexpr std::uint8_t kBlack = 1;
constexpr std::uint8_t kFirstColor = 2;   // a field byte from here is one of the Lambda's eight colours
constexpr std::uint8_t kFirstChroma = 10; // and from here one of the Chroma 81's sixteen
constexpr int kPrinterDotCycles = 408;    // the ZX Printer's 440 at the Spectrum's 3.5 MHz
constexpr int kLarkenLdosBytes = 2048;
constexpr std::size_t kTk85RomBytes = 10240; // the ZX81's 8K, and 2K of tape and array routines at &2000
constexpr int kPsgClock = kClock / 2;

// The forty keys, left to right and top to bottom.
constexpr const char* kKeys[4][10] = {
    {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0"},
    {"Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P"},
    {"A", "S", "D", "F", "G", "H", "J", "K", "L", "NewLine"},
    {"Shift", "Z", "X", "C", "V", "B", "N", "M", "Period", "Space"},
};
constexpr int kMatrixRow[4][2] = {{3, 4}, {2, 5}, {1, 6}, {0, 7}};
constexpr TapeDeckStatus::Controls tape_controls() {
  return {"Play Tape", "Stop Tape", "Rewind Tape", "Next Tape Block", "Previous Tape Block", "Record Tape"};
}

int default_ram(std::string_view model) { return model == "ts1000" ? 2 : 16; }

const SettingsSchema& zx81_sync_schema() {
  static const auto schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model", "The machine and its TV standard.", "zx81",
               {{"zx81", "Sinclair ZX81 (50 Hz)"},
                {"ts1000", "Timex Sinclair 1000 (60 Hz)"},
                {"ts1500", "Timex Sinclair 1500 (60 Hz)"},
                {"lambda8300", "Lambda 8300 (50 Hz)"},
                {"tk85", "Microdigital TK85 (60 Hz)"},
                {"ringo470", "Ritas do Brasil Ringo R-470 (60 Hz)"}});
    s.add_enum(
        "ram", "RAM", "Total installed RAM, including expansion packs.", "auto",
        {{"auto", "Model default"}, {"1", "1 KB"}, {"2", "2 KB"}, {"16", "16 KB"}, {"32", "32 KB"}, {"48", "48 KB"}});
    s.add_enum("disk", "Disk interface", "The Larken LDOS disk system.", "none",
               {{"none", "None"}, {"larken", "Larken LDOS"}});
    s.add_bool("lambda_color", "Lambda colour module",
               "The Lambda 8300's plug-in colour module, for INK, PAPER and BORDER. The other machines ignore it.",
               false);
    s.add_bool("sound", "Sound generator",
               "An AY-3-8912 at ports &DF and &0F: Bi-Pak's ZonX-81 on the ZX81, and the chip that the TK85 has a "
               "place for on its own board.",
               false)
        .for_models({"zx81", "ts1000", "ts1500", "tk85", "ringo470"});
    s.add_bool("high_resolution", "High-resolution graphics",
               "RAM that answers while the Z80 refreshes it, as static RAM does and Sinclair's own 16K pack doesn't. "
               "Programs that draw in 256 by 192 dots (\"WRX\") need it. The 1K or 2K inside the machine always does.",
               true)
        .for_models({"zx81", "ts1000", "ts1500", "tk85", "ringo470"});
    s.add_enum("low_ram", "RAM at 8192", "8K of RAM after the ROM, for characters of a program's own.", "none",
               {{"none", "None"},
                {"64", "8 KB, with 64 characters to redefine"},
                {"128", "8 KB, with 128 characters to redefine (CHR$128)"}})
        .for_models({"zx81", "ts1000", "ts1500", "ringo470"});
    s.add_bool(
         "character_board", "QS Character Board",
         "Quicksilva's board of 128 characters that a program can redraw, for QS Scramble, QS Asteroids and others. "
         "The characters are blank until a program draws them.",
         false)
        .for_models({"zx81", "ts1000", "ts1500", "ringo470"});
    s.add_bool(
         "chroma", "Chroma 81 colour",
         "Paul Farrow's colour interface, with 16K more RAM at 49152. A game's colour file (.col) goes in its own "
         "slot.",
         false)
        .for_models({"zx81", "ts1000", "ts1500", "ringo470"});
    s.add_bool("zx_printer", "ZX Printer", "Sinclair's ZX Printer, for LPRINT, LLIST and COPY.", false)
        .for_models({"zx81", "ts1000", "ts1500", "tk85", "ringo470"});
    s.add_bool("flash_load", "Flash load", "Pass program image bytes to the ROM loader without cassette delays.",
               false);
    s.add_bool(
        "accelerate", "Accelerate tape loader",
        "The waits between a tape's pulses are cut short; every bit is still read from the signal and the memory "
        "loaded is identical. Off, tapes load in real time.",
        true);
    return s;
  }();
  return schema;
}

// One of the debugger's registers: its byte or two in the processor's file.
struct Register {
  const char* name;
  std::uint16_t low;
  std::uint16_t high = 0;
  std::uint8_t bits = 16;
};

class Zx81;
struct Link {
  Zx81* machine;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t address);
  void OnInstructionEnd();
  void IRQCallback();
  void IRQACKCallback();
  void NMICallback();
};

class Zx81 final : public Core,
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
                   public DiskInfo,
                   public Printer {
public:
  using Cpu = devices::Z80<Link>;

  explicit Zx81(const CoreCreateParams& params)
      : cpu_(Link{this}), tape_link_(*this), deck_(tape_link_, kClock / 3'500'000.0), bus_domain_(*this),
        domains_{&bus_domain_, &ram_domain_, &rom_domain_} {
    const auto& sync = params.sync_settings;
    const auto& model = sync.get_string("model");
    lambda_ = model == "lambda8300";
    tk85_ = model == "tk85";
    ringo_ = model == "ringo470";
    ntsc_ = model != "zx81" && !lambda_;
    sound_board_ = !lambda_ && sync.get_bool("sound");
    color_module_ = lambda_ && sync.get_bool("lambda_color");
    const auto& ram = sync.get_string("ram");
    const int kb = ram == "auto" ? default_ram(model) : std::stoi(ram);
    if (((model == "ts1000" || lambda_) && kb < 2) || ((model == "ts1500" || tk85_ || ringo_) && kb < 16)) {
      throw SettingsError("The RAM setting is smaller than the machine's built-in RAM");
    }
    ram_.resize(static_cast<std::size_t>(kb) * 1024);
    larken_ = !lambda_ && sync.get_string("disk") == "larken";
    high_resolution_ = kb <= 2 || sync.get_bool("high_resolution");
    if (!lambda_ && !tk85_) {
      using LowRam = zx81::PictureBoards::LowRam;
      const auto& low = sync.get_string("low_ram");
      boards_.fit({low == "64"    ? LowRam::Characters64
                   : low == "128" ? LowRam::Characters128
                                  : LowRam::None,
                   sync.get_bool("character_board"), sync.get_bool("chroma")});
    }
    if (!lambda_ && sync.get_bool("zx_printer")) {
      printer_.emplace(frame_cycles(), kPrinterDotCycles);
    }
    // LDOS calls the later ROMs' FAST/SLOW entry points at &0F23 and &0F2B; the first edition has
    // other code there (see docs/zx81.md).
    const std::string id = lambda_             ? "zx81.lambda"
                           : model == "ts1500" ? "zx81.ts1500"
                           : tk85_             ? "zx81.tk85"
                           : ringo_            ? "zx81.ringo470"
                           : larken_           ? "zx81.rom_larken"
                                               : "zx81.rom";
    auto rom = params.firmware ? params.firmware(id) : std::nullopt;
    if (!rom || rom->size() != (tk85_ ? kTk85RomBytes : 8192)) {
      throw std::runtime_error("Missing ZX81 firmware (" + id + ")");
    }
    rom_ = std::move(*rom);
    if (lambda_) {
      auto font = params.firmware ? params.firmware("zx81.lambdafont") : std::nullopt;
      if (!font || font->size() != zx81::kLambdaFontBytes) {
        throw std::runtime_error("Missing 512-byte Lambda 8300 character generator (zx81.lambdafont)");
      }
      font_ = std::move(*font);
      tape_rom_ = zx81::kLambdaTape;
      paper_ = kBlack;
      ink_ = kWhite;
      field_.fill(paper_);
      completed_.fill(paper_);
      beeper_.set_volume(70);
    }
    if (lambda_ || sound_board_) {
      synth_.set_rates(kClock, kAudioSampleRate);
      psg_.init_variable(kPsgClock, kClock);
      psg_.set_variant(devices::Ay3891x::Variant::AY_3_8912);
      psg_.set_pan(devices::Ay3891x::Pan::Mono);
    }
    flash_ = sync.get_bool("flash_load");
    accelerate_ = sync.get_bool("accelerate");
    if (larken_) {
      auto ldos = params.firmware ? params.firmware("zx81.larken") : std::nullopt;
      if (!ldos || ldos->size() != kLarkenLdosBytes) {
        throw std::runtime_error("Missing 2 KB Larken LDOS firmware (zx81.larken)");
      }
      ldos_rom_ = std::move(*ldos);
      larken_ram_.assign(zx81::kLarkenBufferBytes, 0);
    }
    ram_domain_.rebind(ram_);
    rom_domain_.rebind(rom_);
    for (const auto& row : kKeys) {
      for (const auto* key : row) {
        controller_.add_button(std::string("Key ") + key, "Keyboard");
      }
    }
    if (ringo_) {
      for (std::size_t i = 0; i < zx81::kRingoKeys.size(); ++i) {
        ringo_buttons_[i] = controller_.add_button(zx81::kRingoKeys[i].control, "Keyboard");
      }
      inverse_button_ = controller_.add_button(zx81::kRingoInverseKey, "Keyboard");
    }
    constexpr std::array kStick{"P1 Up", "P1 Down", "P1 Left", "P1 Right", "P1 Button"};
    for (std::size_t i = 0; i < kStick.size(); ++i) {
      stick_buttons_[i] = controller_.add_button(kStick[i], "Joystick");
    }
    reset_button_ = controller_.add_button("Reset");
    power_button_ = controller_.add_button("Power");
    const auto controls = tape_controls();
    const std::array names{controls.play, controls.stop, controls.rewind, controls.next_block, controls.prev_block,
                           controls.record};
    for (std::size_t i = 0; i < names.size(); ++i) {
      tape_buttons_[i] = controller_.add_button(names[i], "Tape");
    }
    media_slots_.push_back({"tape", "Tape", {"p", "81", "p81", "tzx", "wav", "csw"}});
    if (larken_) {
      disk_slots_[0] = media_slots_.size();
      media_slots_.push_back({"disk", "Drive 1", {"lark"}});
      disk_slots_[1] = media_slots_.size();
      media_slots_.push_back({"disk2", "Drive 2", {"lark"}});
    }
    if (boards_.fitted().chroma) {
      color_slot_ = media_slots_.size();
      media_slots_.push_back({"colours", "Colours", {"col"}});
    }
    if (boards_.fitted().character_board) {
      character_slot_ = media_slots_.size();
      media_slots_.push_back({"characters", "Characters", {"chr"}});
    }
    present(false);
  }

  const ControllerDefinition& controller() const override { return controller_; }
  Rational refresh_rate() const override { return {kClock, static_cast<std::uint64_t>(frame_cycles())}; }
  FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  void put_settings(const SettingsValues&) override {}
  AudioView audio() const override {
    return lambda_ || sound_board_ ? AudioView{audio_} : AudioView{std::span(silence_).first(audio_samples_)};
  }
  VideoView video() const override { return {pixels_.data(), kWidth, height(), kWidth, height() * 4 / 3, height()}; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    read_controls(input);
    polled_ = false;
    if (printer_) {
      printer_->clear_printed();
    }
    const auto start = now();
    const auto end = start + frame_cycles();
    frame_start_ = start;
    while (now() < end) {
      if (++horizontal_ == kLine) {
        horizontal_ = 0;
      } else if (horizontal_ == kHsyncStart) {
        scanline_ = std::min(scanline_ + 1, kMaxHeight + top() + 1);
        if (color_on_) {
          draw_border(0, border_);
        } else if (boards_.colors_on()) {
          draw_border(0, static_cast<std::uint8_t>(kFirstChroma + boards_.border()));
        }
        if (vsync_) {
          glyph_row_ = 0;
        } else {
          glyph_row_ = (glyph_row_ + 1) & 7;
          cpu_.SetNonMaskableInterrupt(nmi_enabled_);
        }
      } else if (horizontal_ == kHsyncEnd) {
        cpu_.SetNonMaskableInterrupt(false);
      }
      // The ULA holds /WAIT during its NMI pulse unless the CPU is halted.
      cpu_.FlagW = cpu_.NonMaskableInterrupt() && !cpu_.halted;
      cpu_.ExecuteOne();
    }
    if (deck_.playing()) {
      deck_.ear_bit(now());
    }
    const bool locked = now() - last_field_ < frame_cycles() * 2;
    if (flags.render_video) {
      present(locked);
    }
    const auto audio_start = (start % kClock) * kAudioSampleRate;
    const auto audio_end = audio_start + frame_cycles() * std::int64_t{kAudioSampleRate};
    if (lambda_ || sound_board_) {
      if (sound_board_) {
        psg_.end_frame(synth_, static_cast<int>(now() - start));
      }
      const auto samples = synth_.end_frame(static_cast<std::uint32_t>(now() - start));
      audio_ = flags.render_audio ? samples : std::span<const std::int16_t>{};
    }
    audio_samples_ = flags.render_audio ? static_cast<std::size_t>(2 * (audio_end / kClock - audio_start / kClock)) : 0;
    counters_.is_lag = !polled_;
    counters_.lag_count += !polled_;
    ++counters_.frame;
    return {!polled_, static_cast<std::uint64_t>(frame_cycles())};
  }

  void sync_state(StateArchive& ar) override {
    ar.section("ZX81", 3, [&] {
      cpu_.sync_state(ar);
      if (ar.section_version() >= 3) {
        tape_skip_.sync_state(ar);
      }
      ar.sync_array("RAM", std::span(ram_));
      ar.sync_array("Matrix", std::span(matrix_));
      ar.sync("Frame", counters_.frame);
      ar.sync("Lag", counters_.lag_count);
      ar.sync("Lagged", counters_.is_lag);
      ar.sync("Power held", power_held_);
      ar.sync("Reset held", reset_held_);
      ar.sync_array("Tape buttons held", std::span(tape_held_));
      ar.sync("Horizontal", horizontal_);
      ar.sync("Scanline", scanline_);
      ar.sync("Character row", glyph_row_);
      ar.sync("NMI enabled", nmi_enabled_);
      ar.sync("VSYNC", vsync_);
      ar.sync("Sync start", sync_start_);
      ar.sync("Last field", last_field_);
      ar.sync_array("Field", std::span(field_));
      ar.sync_array("Completed field", std::span(completed_));
      ar.sync("Loading", loading_);
      const auto previous = tapes_.current();
      tapes_.sync_state(ar, "ZX81 tape");
      if (ar.is_reading() && previous != tapes_.current()) {
        load_tape();
      }
      deck_.sync_state(ar);
      ar.sync("Flash byte", flash_byte_);
      if (lambda_) {
        ar.section("Lambda", 1, [&] {
          ar.sync("Character line", font_line_);
          ar.sync("Character", font_code_);
          ar.sync("Colour on", color_on_);
          ar.sync("Border", border_);
          ar.sync_array("Colour RAM", std::span(color_ram_));
          beeper_.sync_state(ar);
          synth_.sync_state(ar);
        });
      }
      if (sound_board_) {
        ar.section("Sound board", 1, [&] {
          psg_.sync_state(ar);
          synth_.sync_state(ar);
        });
      }
      if (ringo_) {
        ar.sync("Inverse", inverse_);
        ar.sync("Inverse held", inverse_held_);
      }
      if (larken_) {
        ar.sync_array("Larken RAM", std::span(larken_ram_));
        disk_controller_.sync_state(ar);
        ar.section("Larken media", 1, [&] {
          for (int d = 0; d < 2; ++d) {
            disks_[static_cast<std::size_t>(d)].sync_state(ar, "zx81/disk" + std::to_string(d));
          }
        });
        if (ar.is_reading()) {
          bind_disks();
        }
        for (int d = 0; d < 2; ++d) {
          for (auto& entry : disks_[static_cast<std::size_t>(d)].entries()) {
            if (entry.value) {
              entry.value->sync_state(ar);
            }
          }
        }
      }
      if (ar.section_version() >= 2) {
        if (boards_.any()) {
          boards_.sync_state(ar);
          for (std::size_t i = 0; i < pictures_.size(); ++i) {
            pictures_[i].sync_state(ar, "zx81/pictures" + std::to_string(i));
          }
        }
        if (printer_) {
          printer_->sync_state(ar);
        }
      }
      if (ar.is_reading()) {
        present(now() - last_field_ < frame_cycles() * 2);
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
      return larken_ ? static_cast<DriveActivity*>(this) : nullptr;
    case ServiceId::DiskInfo:
      return larken_ ? static_cast<DiskInfo*>(this) : nullptr;
    case ServiceId::Printer:
      return printer_ ? static_cast<Printer*>(this) : nullptr;
    default:
      return nullptr;
    }
  }

private:
  friend struct Link;
  [[nodiscard]] std::int64_t now() const { return cpu_.TotalExecutedCycles; }
  // As many lines as the ROM makes by the keyboard's bit 6: 55 or 31 above and below the 192, with the row of the first
  // HALT and the sync between.
  [[nodiscard]] int frame_cycles() const { return kLine * (ntsc_ ? 262 : 310); }
  [[nodiscard]] int height() const { return ntsc_ ? 224 : kMaxHeight; }
  [[nodiscard]] int top() const { return ntsc_ ? 16 : 24; }

  [[nodiscard]] int ram_offset(std::uint16_t address) const {
    if (address >= 0x8000 && address < 0xC000 && ram_.size() > 16384) {
      return address - 0x4000;
    }
    if (address >= 0xC000 && ram_.size() == 49152) {
      return address - 0x4000;
    }
    return (address & 0x4000) ? (address & 0x3FFF) % static_cast<int>(ram_.size()) : -1;
  }
  [[nodiscard]] std::uint8_t read(std::uint16_t address) const {
    if (larken_ && address >= 0x3000 && address < 0x3800) {
      return larken_ram_[static_cast<std::size_t>(address - 0x3000)];
    }
    if (larken_ && address >= 0x3800 && address < 0x4000) {
      return ldos_rom_[static_cast<std::size_t>(address - 0x3800)];
    }
    if (color_module_ && address >= 0x2000 && address < 0x3000) {
      return color_ram_[address % zx81::kLambdaColorBytes];
    }
    if (boards_.any()) {
      if (const int extra = boards_.offset(address, ram_.size() > 16384); extra >= 0) {
        return boards_.read(extra);
      }
    }
    const int offset = ram_offset(address);
    if (offset >= 0) {
      return ram_[static_cast<std::size_t>(offset)];
    }
    return tk85_ && (address & 0x2000) ? rom_[0x2000U + (address & 0x7FF)] : rom_[address & 0x1FFF];
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (larken_ && address >= 0x3000 && address < 0x3800) {
      larken_ram_[static_cast<std::size_t>(address - 0x3000)] = value;
      return;
    }
    if (color_module_ && address >= 0x2000 && address < 0x4000) {
      if (address < 0x3000) {
        color_ram_[address % zx81::kLambdaColorBytes] = value;
      } else {
        // Any write to an odd address here turns the module on, to an even one off.
        color_on_ = (address & 1) != 0;
      }
      return;
    }
    if (boards_.any()) {
      if (const int extra = boards_.offset(address, ram_.size() > 16384); extra >= 0) {
        boards_.write(extra, value);
        return;
      }
    }
    const int offset = ram_offset(address);
    if (offset >= 0) {
      ram_[static_cast<std::size_t>(offset)] = value;
    }
  }
  [[nodiscard]] std::uint8_t opcode(std::uint16_t address) const {
    const auto byte = read(address >= 0xC000 ? address & 0x7FFF : address);
    return (address & 0x8000) && !(byte & 0x40) ? 0 : byte;
  }

  void present(bool locked) {
    for (std::size_t i = 0; i < pixels_.size(); ++i) {
      const std::uint8_t shade = locked ? completed_[i] : paper_;
      pixels_[i] = shade >= kFirstChroma           ? zx81::kChromaColors[shade - kFirstChroma]
                   : shade >= kFirstColor          ? zx81::kLambdaColors[shade - kFirstColor]
                   : (shade == kBlack) != inverse_ ? 0xFF000000
                                                   : 0xFFFFFFFF;
    }
  }

  // A coloured border from `x` to the end of the line.
  void draw_border(int x, std::uint8_t color) {
    const int y = scanline_ - top();
    if (vsync_ || y < 0 || y >= height() || x >= kWidth) {
      return;
    }
    const auto line = field_.begin() + y * kWidth;
    std::fill(line + std::max(0, x), line + kWidth, color);
  }

  // The eight dots for a character: from the ROM on the ZX81, whose I register supplies A9-A15 and the ULA A0-A8;
  // from a generator of its own on the Lambda, whatever I holds. The ULA doesn't reach the RAM's address lines, so with
  // I there the byte is the one that the Z80 refreshes, at I and R: true high resolution, if the RAM answers.
  [[nodiscard]] std::uint8_t glyph(std::uint8_t code) const {
    if (lambda_) {
      return font_[static_cast<std::size_t>((code & 0x3F) * 8 + glyph_row_)];
    }
    const auto i = cpu_.Regs[Cpu::I];
    if (i >= 0x40) {
      return high_resolution_ ? read(static_cast<std::uint16_t>((i << 8) | cpu_.Regs[Cpu::R])) : 0xFF;
    }
    if (const int own = boards_.bitmap(i, code, glyph_row_); own >= 0) {
      return boards_.read(own);
    }
    return read(static_cast<std::uint16_t>((i & 0xFE) * 256 + (code & 0x3F) * 8 + glyph_row_));
  }

  std::uint8_t fetch(std::uint16_t address) {
    const auto byte = read(address >= 0xC000 ? address & 0x7FFF : address);
    const int x = horizontal_ * 2 - kLeft;
    if (!(address & 0x8000) || (byte & 0x40)) {
      if (color_on_ && address >= 0xC000 && byte == 0x76) {
        // The module takes each line's border from the attribute of the HALT that ends it.
        border_ = paper_color(address);
        draw_border(x, border_);
      }
      return byte;
    }
    const int y = scanline_ - top();
    if (!vsync_ && y >= 0 && y < height() && x > -8 && x < kWidth) {
      const auto bits = glyph(byte) ^ ((byte & 0x80) ? 0xFF : 0);
      auto ink = color_on_ ? ink_color(address) : ink_;
      auto paper = color_on_ ? paper_color(address) : paper_;
      if (boards_.colors_on()) {
        const auto colors = boards_.attribute(address, byte, glyph_row_);
        ink = static_cast<std::uint8_t>(kFirstChroma + (colors & 0x0F));
        paper = static_cast<std::uint8_t>(kFirstChroma + (colors >> 4));
      }
      for (int i = std::max(0, -x); i < std::min(8, kWidth - x); ++i) {
        field_[static_cast<std::size_t>(y * kWidth + x + i)] = (bits & (0x80 >> i)) ? ink : paper;
      }
    }
    return 0;
  }

  // The module's attribute for the display file's byte: ink in bits 0-2, paper and border in bits 4-6. The module
  // looks it up a character late, by the address after the byte's: the ROM keeps the attribute of the HALT at &409E in
  // &209F and those of the 32 characters after it from &20A0.
  [[nodiscard]] std::uint8_t color_attribute(std::uint16_t address) const {
    return color_ram_[(address + 1) % zx81::kLambdaColorBytes];
  }
  [[nodiscard]] std::uint8_t ink_color(std::uint16_t address) const {
    return static_cast<std::uint8_t>(kFirstColor + (color_attribute(address) & 7));
  }
  [[nodiscard]] std::uint8_t paper_color(std::uint16_t address) const {
    return static_cast<std::uint8_t>(kFirstColor + ((color_attribute(address) >> 4) & 7));
  }

  // The Lambda decodes the whole low byte of the port. Its ROM reads the character generator through &F5 and &F6
  // while the line NMI is on, which the ZX81's one-bit decoding would turn off.
  std::uint8_t lambda_in(std::uint16_t port) {
    switch (port & 0xFF) {
    case 0x7E:
      return 0xFE; // the PAL diode, from A7 to the keyboard's bit 0
    case 0xF5:
      beeper_.set_level(synth_, static_cast<std::uint32_t>(now() - frame_start_), !beeper_.level());
      return 0xFF;
    case 0xF6:
      return font_[static_cast<std::size_t>(font_code_ * 8 + font_line_)];
    default:
      return 0xFF; // &FB too: no printer
    }
  }

  // The printer decodes A2 alone. The Larken's ports have it low too: with both, the printer has &FB.
  [[nodiscard]] bool printer_answers(std::uint16_t port) const {
    return printer_ && (port & 1) != 0 && (larken_ ? (port & 0xFF) == 0xFB : devices::ZxPrinter::decodes(port));
  }

  std::uint8_t in(std::uint16_t port) {
    if (lambda_ && (port & 0xFF) != 0xFE) {
      return lambda_in(port);
    }
    if ((port & 1) != 0) {
      if (boards_.fitted().chroma && port == zx81::PictureBoards::kChromaPort) {
        return 0xDF; // bit 5 low: the colours are there
      }
      if (printer_answers(port)) {
        return printer_->read(now());
      }
      return larken_ ? disk_controller_.read(port, now()) : 0xFF;
    }
    if (!nmi_enabled_ && !vsync_) {
      vsync_ = true;
      // The cassette output is the inverse of the sync: SAVE's pulses are the short gaps between its OUT,
      // which ends the sync, and its next IN from port &FE, which starts it again; between bursts the ROM
      // polls the keyboard, which holds the sync on and the output low.
      deck_.record_level(false, now());
      sync_start_ = now();
      glyph_row_ = 0;
    }
    std::uint8_t result = ntsc_ ? 0xBF : 0xFF;
    for (std::size_t row = 0; row < matrix_.size(); ++row) {
      if ((port & (0x100 << row)) == 0) {
        result &= matrix_[row];
        polled_ = true;
      }
    }
    const bool level = deck_.playing() && deck_.ear_bit(now());
    tape_skip_.seen(level);
    if (!level) {
      result &= 0x7F;
    }
    return result;
  }

  void out(std::uint16_t port, std::uint8_t value) {
    if (lambda_ && (port & 0xFF) < 0xFD) {
      if ((port & 0xFF) == 0xF5) {
        font_line_ = value & 7;
      } else if ((port & 0xFF) == 0xF6) {
        font_code_ = value & 0x3F;
      }
      return;
    }
    if (sound_board_ && (port & 0x0F) == 0x0F) {
      if (port & 0x80) {
        psg_.select_register(value & 0x0F);
      } else {
        psg_.update(synth_, static_cast<int>(now() - frame_start_));
        psg_.write(value);
      }
    }
    if (boards_.fitted().chroma && port == zx81::PictureBoards::kChromaPort) {
      boards_.write_port(value);
    }
    if (printer_answers(port)) {
      printer_->write(value, now());
    } else if (larken_ && (port & 1) != 0) {
      disk_controller_.write(port, value, now());
    }
    if (vsync_) {
      vsync_ = false;
      deck_.record_level(true, now());
      if (now() - sync_start_ >= 2 * kLine) {
        completed_.swap(field_);
        field_.fill(paper_);
        scanline_ = 0;
        last_field_ = now();
      }
    }
    if ((port & 2) == 0) {
      nmi_enabled_ = false;
      cpu_.SetNonMaskableInterrupt(false);
    } else if ((port & 1) == 0) {
      nmi_enabled_ = true;
    }
  }

  void read_controls(const InputFrame& input) {
    const bool power = input.pressed(power_button_);
    const bool reset = input.pressed(reset_button_);
    if ((power && !power_held_) || (reset && !reset_held_)) {
      if (power && !power_held_) {
        std::ranges::fill(ram_, std::uint8_t{0});
        // The colour module is off until the ROM turns it on; the reset key leaves it as it is.
        color_ram_.fill(0);
        color_on_ = false;
        inverse_ = false;
        if (sound_board_) {
          psg_.update(synth_, static_cast<int>(now() - frame_start_));
          psg_.reset();
        }
        boards_.power_on();
        put_pictures();
      }
      boards_.reset();
      if (const auto* colors = pictures_[0].current_entry(); colors && boards_.fitted().chroma) {
        boards_.put_colors(colors->value.bytes, colors->value.border);
      }
      if (printer_) {
        printer_->reset(now());
      }
      cpu_.ResetLine();
      nmi_enabled_ = vsync_ = loading_ = false;
      flash_byte_ = 0;
      last_field_ = -1'000'000;
      horizontal_ = scanline_ = glyph_row_ = 0;
      field_.fill(paper_);
      completed_.fill(paper_);
      deck_.stop(false);
      if (larken_) {
        disk_controller_.reset();
        if (power && !power_held_) {
          std::ranges::fill(larken_ram_, std::uint8_t{0});
        }
      }
    }
    power_held_ = power;
    reset_held_ = reset;
    matrix_.fill(0xFF);
    for (int row = 0; row < 4; ++row) {
      for (int col = 0; col < 10; ++col) {
        if (input.pressed(static_cast<std::size_t>(row * 10 + col))) {
          const int bit = col < 5 ? col : 9 - col;
          matrix_[static_cast<std::size_t>(kMatrixRow[row][col / 5])] &= static_cast<std::uint8_t>(~(1 << bit));
        }
      }
    }
    if (ringo_) {
      const auto close = [this](int row, int col) {
        const int bit = col < 5 ? col : 9 - col;
        matrix_[static_cast<std::size_t>(kMatrixRow[row][col / 5])] &= static_cast<std::uint8_t>(~(1 << bit));
      };
      for (std::size_t i = 0; i < ringo_buttons_.size(); ++i) {
        if (input.pressed(ringo_buttons_[i])) {
          close(3, 0);
          close(zx81::kRingoKeys[i].row, zx81::kRingoKeys[i].column);
        }
      }
      const bool inverse = input.pressed(inverse_button_);
      inverse_ ^= inverse && !inverse_held_;
      inverse_held_ = inverse;
    }
    if (!lambda_) {
      // A cursor joystick: the 7, 6, 5, 8 and 0 keys.
      constexpr std::array<std::array<int, 2>, 5> kStickKeys{{{4, 0x08}, {4, 0x10}, {3, 0x10}, {4, 0x04}, {4, 0x01}}};
      for (std::size_t i = 0; i < kStickKeys.size(); ++i) {
        if (input.pressed(stick_buttons_[i])) {
          matrix_[static_cast<std::size_t>(kStickKeys[i][0])] &= static_cast<std::uint8_t>(~kStickKeys[i][1]);
        }
      }
    }
    if (lambda_) {
      // The joystick socket joins keyboard bit 3 to A11 (up), A10 (down), A12 (left), A9 (right) and A13 (fire):
      // the 4, R, 7, F and U keys.
      constexpr std::array<std::size_t, 5> kStickRow{3, 2, 4, 1, 5};
      for (std::size_t i = 0; i < kStickRow.size(); ++i) {
        if (input.pressed(stick_buttons_[i])) {
          matrix_[kStickRow[i]] &= 0xF7;
        }
      }
    }
    for (std::size_t i = 0; i < tape_buttons_.size(); ++i) {
      const bool down = input.pressed(tape_buttons_[i]);
      if (down && !tape_held_[i]) {
        switch (i) {
        case 0:
          deck_.play();
          break;
        case 1:
          deck_.stop(false);
          break;
        case 2:
          deck_.rewind();
          flash_byte_ = 0;
          break;
        case 3:
          deck_.skip_block(true);
          break;
        case 4:
          deck_.skip_block(false);
          break;
        case 5:
          deck_.record();
          break;
        }
      }
      tape_held_[i] = down;
    }
  }

  void tape_fetch(std::uint16_t address) {
    if (address == tape_rom_.load) {
      loading_ = true;
      const auto* entry = tapes_.current_entry();
      if (!(flash_ && entry && entry->value.program)) {
        deck_.play();
      }
    } else if (address == tape_rom_.read_byte) {
      const auto* entry = tapes_.current_entry();
      if (flash_ && entry && entry->value.program && !deck_.playing()) {
        const auto& bytes = entry->value.blocks.front().data;
        if (flash_byte_ < bytes.size()) {
          const auto sp = cpu_.reg16(Cpu::SPl, Cpu::SPh);
          if ((read(sp) | (read(static_cast<std::uint16_t>(sp + 1)) << 8)) == tape_rom_.leader_return) {
            // The initial wait discards its own return address when the leader ends.
            cpu_.set_reg16(Cpu::PCl, Cpu::PCh, tape_rom_.found_leader);
            return;
          }
          // The byte reader returns C with carry set. Its callers handle name matching,
          // the RAM payload length and the post-load BASIC state.
          const auto byte = bytes[flash_byte_++];
          cpu_.Regs[Cpu::C] = byte;
          cpu_.Regs[Cpu::B] = 0;
          const int parity = std::popcount(byte) % 2 == 0 ? 4 : 0;
          cpu_.Regs[Cpu::F] = static_cast<std::uint8_t>((byte & 0xA8) | 1 | (byte == 0 ? 0x40 : 0) | parity);
          cpu_.set_reg16(Cpu::PCl, Cpu::PCh, tape_rom_.return_byte);
        }
      }
    } else if (address == tape_rom_.restore_display) {
      loading_ = false;
      deck_.stop(false);
    } else if (accelerate_ && address == tape_rom_.wait_for_burst && deck_.playing() && !cpu_.IFF1() && !nmi_enabled_ &&
               !deck_.ear_bit(now())) {
      // The byte reader ignores the length of the initial silence. Leave the tail of
      // the silence and the burst itself to the ROM's timing and BREAK polling.
      const auto gap = deck_.cycles_to_next_edge(now());
      if (gap > kClock / 10) {
        deck_.advance(now(), gap - kClock / 20);
      }
    }
  }

  struct TapeLink final : devices::TapeHost {
    explicit TapeLink(const Zx81& machine) : machine(machine) {}
    const Zx81& machine;
    std::int64_t total_cycles() const override { return machine.now(); }
  };
  struct Tape {
    bool program = false;
    std::vector<devices::TapeBlock> blocks;
  };
  // A colour or character file, as the boards' RAM takes it.
  struct PictureTable {
    std::vector<std::uint8_t> bytes;
    std::uint8_t border = 0;
  };
  [[nodiscard]] int table_of(std::size_t slot) const {
    return slot == color_slot_ ? 0 : slot == character_slot_ ? 1 : -1;
  }
  void put_pictures() {
    if (const auto* colors = pictures_[0].current_entry()) {
      boards_.put_colors(colors->value.bytes, colors->value.border);
    }
    if (const auto* characters = pictures_[1].current_entry()) {
      boards_.put_characters(characters->value.bytes);
    }
  }
  std::size_t add_table(int which, std::span<const std::uint8_t> image, std::string name) {
    PictureTable table;
    if (which == 0) {
      const auto file = zx81::read_color_file(image);
      table.bytes.assign(file.table.begin(), file.table.end());
      table.border = file.border;
    } else {
      const auto bitmaps = zx81::read_character_file(image, std::span(rom_).subspan(0x1E00, 512));
      table.bytes.assign(bitmaps.begin(), bitmaps.end());
    }
    auto& queue = pictures_[static_cast<std::size_t>(which)];
    const auto index = queue.add(std::move(name), fnv1a64(std::as_bytes(image)), std::move(table));
    if (!queue.current()) {
      queue.set_current(index);
      put_pictures();
    }
    return index;
  }

  void load_tape() {
    if (const auto* entry = tapes_.current_entry()) {
      deck_.load(entry->value.blocks);
    } else {
      deck_.eject();
    }
    flash_byte_ = 0;
  }
  std::span<const MediaSlot> slots() const override { return media_slots_; }
  [[nodiscard]] int drive_of(std::size_t slot) const {
    return slot == disk_slots_[0] ? 0 : slot == disk_slots_[1] ? 1 : -1;
  }
  void bind_disks() {
    for (std::size_t d = 0; d < disks_.size(); ++d) {
      const auto* entry = disks_[d].current_entry();
      disk_controller_.bind_disk(static_cast<int>(d), entry ? entry->value.get() : nullptr);
    }
  }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (const int drive = drive_of(slot); drive >= 0) {
      if (!zx81::is_larken_image(image)) {
        throw std::runtime_error("Unsupported Larken disk image (expected 158,720 bytes: 80 tracks of 1,984)");
      }
      const auto hash = fnv1a64(std::as_bytes(std::span(image)));
      auto disk = std::make_shared<zx81::LarkenDisk>(std::move(image));
      const auto index = disks_[static_cast<std::size_t>(drive)].add(std::move(name), hash, std::move(disk));
      if (!disks_[static_cast<std::size_t>(drive)].current()) {
        select(slot, index);
      }
      return index;
    }
    if (const int which = table_of(slot); which >= 0) {
      return add_table(which, image, std::move(name));
    }
    if (slot != 0) {
      throw std::runtime_error("Unknown ZX81 media slot");
    }
    auto ext = std::filesystem::path(name).extension().string();
    std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    Tape tape;
    if (ext == ".p" || ext == ".81" || ext == ".p81") {
      tape.program = true;
      tape.blocks.push_back(ext != ".p" && !image.empty() && image[0] != 0 ? zx81::named_program_tape(image)
                                                                           : zx81::program_tape(image));
    } else if (devices::is_tzx(image)) {
      tape.blocks = devices::read_tzx(image);
    } else if (devices::is_wav(image)) {
      tape.blocks = devices::read_wav(image);
    } else if (devices::is_csw(image)) {
      tape.blocks = devices::read_csw(image);
    } else {
      throw std::runtime_error("Unsupported ZX81 tape format");
    }
    const auto index = tapes_.add(std::move(name), fnv1a64(std::as_bytes(std::span(image))), std::move(tape));
    if (!tapes_.current()) {
      select(0, index);
    }
    return index;
  }
  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot == 0) {
      if (index != tapes_.current()) {
        tapes_.set_current(index);
        load_tape();
      }
      return;
    }
    if (const int drive = drive_of(slot); drive >= 0) {
      auto& queue = disks_[static_cast<std::size_t>(drive)];
      queue.set_current(index);
      bind_disks();
    }
    if (const int which = table_of(slot); which >= 0) {
      pictures_[static_cast<std::size_t>(which)].set_current(index);
      if (index) {
        put_pictures();
      } else if (which == 0) {
        boards_.reset();
      }
    }
  }
  void remove(std::size_t slot, std::size_t index) override {
    if (slot == 0) {
      if (tapes_.current() == index) {
        select(0, std::nullopt);
      }
      tapes_.remove(index);
      return;
    }
    if (const int drive = drive_of(slot); drive >= 0) {
      auto& queue = disks_[static_cast<std::size_t>(drive)];
      if (queue.current() == index) {
        select(slot, std::nullopt);
      }
      queue.remove(index);
      bind_disks();
    }
    if (const int which = table_of(slot); which >= 0) {
      auto& queue = pictures_[static_cast<std::size_t>(which)];
      if (queue.current() == index) {
        select(slot, std::nullopt);
      }
      queue.remove(index);
    }
  }
  std::vector<std::string> queue(std::size_t slot) const override {
    if (slot == 0) {
      return tapes_.names();
    }
    if (const int drive = drive_of(slot); drive >= 0) {
      return disks_[static_cast<std::size_t>(drive)].names();
    }
    if (const int which = table_of(slot); which >= 0) {
      return pictures_[static_cast<std::size_t>(which)].names();
    }
    return {};
  }
  std::optional<std::size_t> current(std::size_t slot) const override {
    if (slot == 0) {
      return tapes_.current();
    }
    if (const int drive = drive_of(slot); drive >= 0) {
      return disks_[static_cast<std::size_t>(drive)].current();
    }
    if (const int which = table_of(slot); which >= 0) {
      return pictures_[static_cast<std::size_t>(which)].current();
    }
    return std::nullopt;
  }
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    const int drive = drive_of(slot);
    if (drive < 0) {
      return std::nullopt;
    }
    const auto& queue = disks_[static_cast<std::size_t>(drive)];
    const auto* entry = queue.current_entry();
    return entry && entry->value ? std::optional<bool>(entry->value->write_protected) : std::nullopt;
  }
  bool set_write_protected(std::size_t slot, bool on) override {
    const int drive = drive_of(slot);
    if (drive < 0) {
      return false;
    }
    auto& queue = disks_[static_cast<std::size_t>(drive)];
    auto* entry = queue.current_entry();
    if (!entry || !entry->value) {
      return false;
    }
    entry->value->write_protected = on;
    return true;
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot == 0) {
      if (tapes_.current() == index && deck_.has_recordings()) {
        return Written{devices::write_csw(deck_.blocks()), "csw"};
      }
      return std::nullopt;
    }
    const int drive = drive_of(slot);
    if (drive < 0) {
      return std::nullopt;
    }
    const auto& queue = disks_[static_cast<std::size_t>(drive)];
    if (index >= queue.entries().size() || !queue.entries()[index].value ||
        !queue.entries()[index].value->has_writes()) {
      return std::nullopt;
    }
    return Written{queue.entries()[index].value->image(), "lark"};
  }
  bool seek(std::size_t slot, std::size_t pos) override {
    if (slot != 0 || pos >= deck_.blocks().size()) {
      return false;
    }
    deck_.stop(false);
    if (static_cast<int>(pos) == deck_.current_block()) {
      if (pos == 0) {
        deck_.rewind();
      }
    } else {
      deck_.set_current_block(static_cast<int>(pos));
    }
    flash_byte_ = 0;
    return true;
  }
  std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == 0 && current_block() >= 0 ? std::optional{static_cast<std::size_t>(current_block())} : std::nullopt;
  }
  std::size_t media_slot() const override { return 0; }
  bool loaded() const override { return deck_.loaded(); }
  bool playing() const override { return deck_.playing(); }
  int current_block() const override { return deck_.current_block(); }
  double position_seconds() const override { return static_cast<double>(deck_.elapsed_tstates()) / 3'500'000; }
  double length_seconds() const override { return static_cast<double>(deck_.length_tstates()) / 3'500'000; }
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
  bool light_on() const override { return playing() || (larken_ && disk_controller_.motor_on()); }
  std::string light_label() const override { return larken_ && disk_controller_.motor_on() ? "Disk" : "Tape"; }

  // ---- Printer: the ZX Printer, which prints dots and no bytes ----

  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return {}; }
  [[nodiscard]] int dot_width() const override { return devices::ZxPrinter::kWidth; }
  [[nodiscard]] std::span<const std::uint8_t> printed_dots() const override { return printer_->printed(); }
  [[nodiscard]] std::span<const char> printed_text() const override { return printer_->printed_text(); }

  // ---- DriveActivity and DiskInfo ----

  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> out;
    if (!larken_) {
      return out;
    }
    for (int d = 0; d < 2; ++d) {
      DriveActivity::Drive activity;
      activity.kind = "5.25inch";
      activity.motor = disk_controller_.motor_on(d);
      const auto* entry = disks_[static_cast<std::size_t>(d)].current_entry();
      activity.disk = entry != nullptr && entry->value != nullptr;
      activity.steps = disk_controller_.steps(d);
      activity.bumps = disk_controller_.bumps(d);
      activity.step_ms = 6;
      out.push_back(std::move(activity));
    }
    return out;
  }
  [[nodiscard]] int disk_drives() const override { return larken_ ? 2 : 0; }
  [[nodiscard]] DiskInfo::Live disk_live(int drive) const override {
    const int d = drive & 1;
    return {disk_controller_.cylinder(d), disk_controller_.motor_on(d)};
  }
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int drive) const override {
    if (!larken_) {
      return std::nullopt;
    }
    const auto d = static_cast<std::size_t>(drive & 1);
    const auto* entry = disks_[d].current_entry();
    if (entry == nullptr || !entry->value) {
      return std::nullopt;
    }
    const auto& disk = *entry->value;
    if (report_disk_[d] != &disk || report_changes_[d] != disk.changes()) {
      report_disk_[d] = &disk;
      report_changes_[d] = disk.changes();
      DiskInfo::Report report;
      report.name = entry->name;
      report.cylinders = zx81::kLarkenCylinders;
      report.sides = 2;
      report.layout = "80 tracks of 1984 bytes";
      report.filesystem = "Larken LDOS";
      const auto directory = zx81::read_larken_directory(disk.image());
      report.free_bytes = directory.free_tracks * 1960;
      for (const auto& file : directory.files) {
        DiskInfo::File out;
        out.name = file.name;
        out.size = file.size;
        out.detail = std::to_string(file.blocks) + (file.blocks == 1 ? " block" : " blocks");
        report.files.push_back(std::move(out));
      }
      for (int track = 0; track < zx81::kLarkenTracks; ++track) {
        DiskInfo::Track t;
        t.cylinder = track / 2;
        t.side = track & 1;
        t.present = true;
        report.tracks.push_back(std::move(t));
      }
      report_[d] = std::move(report);
    }
    return report_[d];
  }

  KeyboardStyle keyboard_style() const override {
    return {lambda_ ? "lambda8300" : tk85_ ? "tk85" : ringo_ ? "ringo470" : "zx81"};
  }
  std::vector<KeyboardRow> keyboard_layout() const override {
    if (lambda_) {
      return zx81::lambda_keyboard_rows();
    }
    return ringo_ ? zx81::ringo_keyboard_rows() : zx81::sinclair_keyboard_rows();
  }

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
    return false;
  }
  std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(now()); }
  std::string cpu_name() const override { return "Z80"; }
  std::string pc_register() const override { return "PC"; }
  Disassembly disassemble(std::uint64_t address) const override {
    const auto a = static_cast<std::uint16_t>(address);
    auto d = devices::disassemble_z80(a, [this, a](std::uint16_t p) { return p == a ? opcode(p) : read(p); });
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
      if (event) {
        interrupt_taken_ = true;
        if (trace_sink_) {
          trace_sink_({event, {}});
        }
        return;
      }
      const auto pc = cpu_.reg16(Cpu::PCl, Cpu::PCh);
      if (trace_sink_) {
        const auto peek = [this, pc](std::uint16_t a) { return a == pc ? opcode(a) : read(a); };
        trace_sink_({devices::z80_trace_disassembly(pc, peek), devices::z80_trace_registers(cpu_)});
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
  struct BusDomain final : MemoryDomain {
    explicit BusDomain(Zx81& machine) : machine(machine) {}
    Zx81& machine;
    std::string_view name() const override { return "System Bus"; }
    std::uint64_t size() const override { return 65536; }
    std::uint8_t peek(std::uint64_t a) const override { return machine.read(static_cast<std::uint16_t>(a)); }
    void poke(std::uint64_t a, std::uint8_t v) override { machine.poke(static_cast<std::uint16_t>(a), v); }
  };
  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override { return &ram_domain_; }

  Cpu cpu_;
  std::vector<std::uint8_t> rom_, ram_;
  zx81::TapeRoutines tape_rom_ = zx81::kSinclairTape;

  // The Lambda 8300: its character generator, speaker and colour module.
  bool lambda_ = false, color_module_ = false, color_on_ = false;
  std::vector<std::uint8_t> font_;
  std::uint8_t font_line_ = 0, font_code_ = 0;
  std::array<std::uint8_t, zx81::kLambdaColorBytes> color_ram_{};
  std::uint8_t border_ = kFirstColor;
  std::uint8_t paper_ = kWhite, ink_ = kBlack; // the composite picture's two levels: the Lambda's are inverted
  devices::StereoSynth synth_{4096};
  devices::OneBitBeeper beeper_{"Lambda"};
  std::span<const std::int16_t> audio_;
  std::int64_t frame_start_ = 0;

  // The TK85's longer ROM, the Ringo's keyboard, and the sound board.
  bool tk85_ = false, ringo_ = false, sound_board_ = false, inverse_ = false, inverse_held_ = false;
  std::array<std::size_t, zx81::kRingoKeys.size()> ringo_buttons_{};
  std::size_t inverse_button_ = 0;
  devices::Ay3891x psg_;

  // The boards that change the picture, with the files put into their RAM, and the printer.
  bool high_resolution_ = true;
  zx81::PictureBoards boards_;
  std::array<MediaQueue<PictureTable>, 2> pictures_; // colours, characters
  std::size_t color_slot_ = ~std::size_t{0}, character_slot_ = ~std::size_t{0};
  std::optional<devices::ZxPrinter> printer_;

  bool larken_ = false;
  std::vector<std::uint8_t> ldos_rom_, larken_ram_;
  zx81::LarkenController disk_controller_;
  std::array<MediaQueue<std::shared_ptr<zx81::LarkenDisk>>, 2> disks_;
  std::array<std::size_t, 2> disk_slots_{~std::size_t{0}, ~std::size_t{0}};
  ControllerDefinition controller_{"ZX81 Keyboard"};
  std::array<std::uint8_t, 8> matrix_{};
  std::size_t reset_button_ = 0, power_button_ = 0;
  std::array<std::size_t, 5> stick_buttons_{};
  std::array<std::size_t, 6> tape_buttons_{};
  std::array<bool, 6> tape_held_{};
  bool ntsc_ = false, polled_ = false, power_held_ = false, reset_held_ = false;
  FrameCounters counters_;
  std::array<std::int16_t, 2 * 960> silence_{};
  std::size_t audio_samples_ = 0;

  int horizontal_ = 0, scanline_ = 0, glyph_row_ = 0;
  bool nmi_enabled_ = false, vsync_ = false;
  std::int64_t sync_start_ = 0, last_field_ = -1'000'000;
  std::array<std::uint8_t, kWidth * kMaxHeight> field_{}, completed_{};
  std::array<std::uint32_t, kWidth * kMaxHeight> pixels_{};

  TapeLink tape_link_;
  devices::TapeDeck deck_;
  MediaQueue<Tape> tapes_;
  std::vector<MediaSlot> media_slots_;
  bool flash_ = false, accelerate_ = true, loading_ = false;
  Z80TapeSkip tape_skip_{zx_tape_loops::kLoops, kClock / 50};
  std::uint32_t flash_byte_ = 0;

  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_hook_;
  std::function<void(std::uint64_t, bool)> ram_hook_;
  bool interrupt_taken_ = false;
  mutable std::array<const zx81::LarkenDisk*, 2> report_disk_{};
  mutable std::array<std::uint64_t, 2> report_changes_{};
  mutable std::array<DiskInfo::Report, 2> report_;
  BusDomain bus_domain_;
  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain rom_domain_{"ROM", {}, false};
  std::array<MemoryDomain*, 3> domains_;
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine->fetch(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  if (machine->ram_hook_ && machine->ram_offset(address) >= 0) [[unlikely]] {
    machine->ram_hook_(address, false);
  }
  return machine->read(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  if (machine->ram_hook_ && machine->ram_offset(address) >= 0) [[unlikely]] {
    machine->ram_hook_(address, true);
  }
  machine->poke(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine->in(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  if (machine->port_hook_) [[unlikely]] {
    machine->port_hook_(port, value);
  }
  machine->out(port, value);
}
void Link::OnExecFetch(std::uint16_t address) {
  const auto& rom = machine->tape_rom_;
  if (address == rom.load || (machine->loading_ && (address == rom.read_byte || address == rom.wait_for_burst ||
                                                    address == rom.restore_display))) [[unlikely]] {
    machine->tape_fetch(address);
  }
  if (machine->loading_ && machine->accelerate_ && !machine->nmi_enabled_ && machine->deck_.playing() &&
      !machine->deck_.recording()) [[unlikely]] {
    machine->tape_skip_.at_instruction(machine->cpu_, machine->deck_, {.now = machine->now()}, address,
                                       [this](std::uint16_t at) { return machine->read(at); });
  }
}
void Link::OnInstructionEnd() {
  // R appears on the low address lines during refresh, before it counts on, and A6 drives the active-low /INT input. It
  // is the HALT's first repeat, then, that ends a line, 207 cycles after the last one's end.
  machine->cpu_.FlagI = ((machine->cpu_.Regs[Zx81::Cpu::R] - 1) & 0x40) == 0;
}
void Link::IRQCallback() {}
void Link::IRQACKCallback() {
  // The display routine's interrupt acknowledge restarts the ULA's horizontal counter.
  machine->horizontal_ = 0;
}
void Link::NMICallback() {}

class Zx81Factory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "");
    presets.push_back(
        {"zx81-1k",
         "Sinclair ZX81 (1K)",
         "The ZX81 as sold, with its own 1K.",
         {{"model", emu::SettingValue(std::string("zx81"))}, {"ram", emu::SettingValue(std::string("1"))}}});
    presets.push_back(
        {"zx81-larken",
         "Sinclair ZX81 with Larken LDOS",
         "The ZX81 with the Larken disk interface.",
         {{"model", emu::SettingValue(std::string("zx81"))}, {"disk", emu::SettingValue(std::string("larken"))}}});
    presets.push_back({"zx81-chroma",
                       "Sinclair ZX81 with Chroma 81",
                       "The ZX81 in colour, with 8K of RAM for a program's own characters.",
                       {{"model", emu::SettingValue(std::string("zx81"))},
                        {"chroma", true},
                        {"low_ram", emu::SettingValue(std::string("64"))}}});
    presets.push_back(
        {"zx81-qs",
         "Sinclair ZX81 with the QS boards",
         "The ZX81 with Quicksilva's Character Board and an AY sound board.",
         {{"model", emu::SettingValue(std::string("zx81"))}, {"character_board", true}, {"sound", true}}});
    presets.push_back({"lambda8300-colour",
                       "Lambda 8300 with the colour module",
                       "The Lambda 8300 with its plug-in colour module, which INK, PAPER and BORDER need.",
                       {{"model", emu::SettingValue(std::string("lambda8300"))}, {"lambda_color", true}}});
    presets.push_back({"tk85-sound",
                       "Microdigital TK85 with its sound generator",
                       "The TK85 with the AY-3-8912 that Microdigital sold for the place on its board.",
                       {{"model", emu::SettingValue(std::string("tk85"))}, {"sound", true}}});
    return presets;
  }

  const CoreInfo& info() const override {
    static const CoreInfo info{
        "zx81",
        "ZX81",
        "Sinclair ZX81",
        "Sinclair ZX81",
        "Vitrine contributors",
        "Sinclair's ZX81, the Timex Sinclair 1000 and 1500, the Lambda 8300, and Brazil's TK85 and "
        "Ringo R-470.",
        "Sinclair / Timex / Lambda / Microdigital / Ritas do Brasil",
        1981};
    return info;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 3.25 MHz", "Ferranti ULA, drawn by the Z80", "", "1K", "cassette"},
        {"ts1000", "", "", "", "2K", ""},
        {"ts1500", "", "", "", "16K", ""},
        {"lambda8300", "", "", "beeper", "2K", ""},
        {"tk85", "", "", "AY-3-8912 (option)", "16K", ""},
        {"ringo470", "", "", "", "16K", ""},
    };
    return kParts;
  }
  const SettingsSchema& sync_schema() const override { return zx81_sync_schema(); }
  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema schema;
    return schema;
  }
  std::span<const FirmwareRequirement> firmware() const override {
    using Status = KnownDump::Status;
    static const std::array requirements{
        FirmwareRequirement{
            "zx81.rom",
            "Sinclair ZX81 / Timex Sinclair 1000 BASIC ROM",
            true,
            {{"a0ade36540561cc1691bb6f0c42ceae12484a102", 8192, "ZX81 first edition (zx81.rom)"},
             {"7b143ee964e9ada89d1f9e88f0bd48d919184cfc", 8192, "ZX81 second edition (zx81a.rom)", Status::Acceptable},
             {"c6d8e06cb936989f6e1cc7a56d1f092da854a515", 8192, "ZX81 third edition (zx81b.rom)", Status::Acceptable}}},
        FirmwareRequirement{"zx81.ts1500",
                            "Timex Sinclair 1500 BASIC ROM (required for TS1500)",
                            false,
                            {{"3eb437359221b4406d236085ec66fa02278e7495", 8192, "TS1500 (ts1500_d2364c_649.u2)"}}},
        FirmwareRequirement{"zx81.rom_larken",
                            "Later Sinclair ZX81 BASIC ROM (second or third edition; required for the Larken disk)",
                            false,
                            {{"7b143ee964e9ada89d1f9e88f0bd48d919184cfc", 8192, "ZX81 second edition (zx81a.rom)"},
                             {"c6d8e06cb936989f6e1cc7a56d1f092da854a515", 8192, "ZX81 third edition (zx81b.rom)"}}},
        FirmwareRequirement{"zx81.larken",
                            "Larken LDOS 2 KB EPROM (required for the Larken disk system)",
                            false,
                            {{"94320d9a265730a74de8f360d2cb66a4c851c45d", 2048, "Larken LDOS (larken81.rom)"}}},
        FirmwareRequirement{"zx81.lambda",
                            "Lambda 8300 BASIC ROM (required for the Lambda 8300)",
                            false,
                            {{"9b22daf2f3a991aa6a358ef95b091654c3ca1bdf", 8192, "Lambda 8300 (lambda.rom)"}}},
        FirmwareRequirement{"zx81.lambdafont",
                            "Lambda 8300 character generator (required for the Lambda 8300)",
                            false,
                            {{"34a7a5afee511dc8bba28eccf305c873d80a557a", 512, "Lambda 8300 (8300_fnt.bin)"}}},
        FirmwareRequirement{"zx81.tk85",
                            "Microdigital TK85 BASIC ROM, 10K (required for the TK85)",
                            false,
                            {{"7b961a1733fc047eb682150a32e17bca10a018d2", 10240, "TK85 (tk85.rom)"}}},
        FirmwareRequirement{"zx81.ringo470",
                            "Ringo R-470 BASIC ROM (required for the Ringo)",
                            false,
                            {{"191c4994adfffe4f83b98dc3959dde2724b1dbac", 8192, "Ringo R-470 (ringo470.rom)"}}},
    };
    return requirements;
  }
  std::vector<std::string> per_model_sync_keys() const override { return {"ram"}; }
  std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    return {{"ram", std::to_string(default_ram(model))}};
  }
  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Zx81>(params); }
  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> bindings;
    for (const auto& row : kKeys) {
      for (const auto* key : row) {
        const std::string name = key;
        if (name.size() == 1) {
          bindings["Key " + name] = name;
        }
      }
    }
    bindings["Key Shift"] = "Left Shift, Right Shift";
    bindings["Key NewLine"] = "Return, Keypad Enter";
    bindings["Key Period"] = ".";
    bindings["Key Space"] = "Space";
    // The Ringo's own.
    bindings["Key Left"] = "Left";
    bindings["Key Down"] = "Down";
    bindings["Key Up"] = "Up";
    bindings["Key Right"] = "Right";
    bindings["Key Delete"] = "Backspace, Delete";
    bindings["Key Graphics"] = "Tab";
    bindings["Key Function"] = "Left Ctrl";
    bindings["Key Inverse Video"] = "Home";
    // The joystick: the Lambda 8300's own, a cursor one on the others.
    bindings["P1 Up"] = "Pad1 Up, Pad1 LStickUp";
    bindings["P1 Down"] = "Pad1 Down, Pad1 LStickDown";
    bindings["P1 Left"] = "Pad1 Left, Pad1 LStickLeft";
    bindings["P1 Right"] = "Pad1 Right, Pad1 LStickRight";
    bindings["P1 Button"] = "Pad1 A";
    return bindings;
  }
};

} // namespace

const emu::CoreFactory& zx81_factory() {
  static const Zx81Factory factory;
  return factory;
}

} // namespace vitrine::cores
