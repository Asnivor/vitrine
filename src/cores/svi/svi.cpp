// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Spectravideo SVI-318 and SVI-328, from the machines' service manual (the memory map, the I/O port table, the
// bank switching and the cassette circuit) and MAME's svi318.cpp (GPL-2.0-or-later, used under GPL-3.0-or-later)
// for the wiring: the bank register on the PSG's port B, the PPI's keyboard rows and cassette lines, the two
// joysticks, the models. See docs/svi.md.
//
// The machine: a Z80A at 3.58 MHz (the 10.738635 MHz crystal / 3) with an M1 wait state, a TMS9918A (60 Hz) or
// TMS9929A (50 Hz) on the crystal / 2 with 16K of VRAM, an AY-3-8910 (the PSG) on the crystal / 6 whose port A reads
// the joysticks and whose port B is the memory bank register, an 8255 PPI (port A the joystick triggers and the
// cassette, port B the keyboard row, port C the row select, the cassette motor and data, and the key click). The
// 32K BASIC ROM sits at &0000-&7FFF over 16K (SVI-318; RAM at &C000) or 64K of RAM (SVI-328; RAM at &8000 and,
// with bank 21 in, &0000). A 32K cartridge slot, the SV-801 disk controller, SV-803/SV-807 RAM cards and the
// SV-806 80-column card and the SV-802 printer interface hang off the expander bus. The printer's ports are as
// MAME's bus/svi3x8/slot/sv802.cpp has them.

#include "cores/svi/svi.h"

#include "common/hash.h"
#include "cores/svi/disk.h"
#include "cores/svi/keyboard.h"
#include "cores/svi/text_card.h"
#include "cores/shared/parallel_printer.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/formats/imd/imd.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/tms9918/tms9918.h"
#include "devices/video/tv_decoder/tv_decoder.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;
using devices::Tms9918;
using svi::kMatrix;

// The 10.738635 MHz crystal: /3 for the CPU, /2 for the VDP's dots (the same 3:2 ratio as the MSX's 21.477 MHz).
constexpr std::int64_t kCrystalHz = 10'738'635;
constexpr int kCpuHz = 3'579'545;
constexpr double kCpuHzExact = static_cast<double>(kCrystalHz) / 3.0;
constexpr int kPsgHz = kCrystalHz / 6; // 1.789 MHz
constexpr std::int64_t dot_of(std::int64_t cycle) { return cycle * 3 / 2; }
constexpr std::int64_t cycle_of(std::int64_t dot) { return (dot * 2 + 2) / 3; } // the first cycle at or after

// The models: the SVI-318's 16K of user RAM and rubber keyboard, the SVI-328's 64K and full-travel keyboard with
// its numeric keypad, each in a PAL (TMS9929A) or NTSC (TMS9918A) version, as MAME has them.
struct Model {
  const char* id;
  bool pal;
  bool ram64;
  bool keypad;
};
constexpr std::array<Model, 4> kModels = {{
    {"318", true, false, false},
    {"318N", false, false, false},
    {"328", true, true, true},
    {"328N", false, true, true},
}};

const Model& model_of(const std::string& id) {
  for (const auto& m : kModels) {
    if (id == m.id) {
      return m;
    }
  }
  return kModels[2];
}

// The RAM cards of the expander bus: none, the SV-803's 16K at &8000-&BFFF, or the SV-807's 64K in two 32K banks
// switched by BK31 and BK22 (its S2/S3 switches on, as the SVI wants them).
enum class Expansion { None, Sv803, Sv807 };

// The firmware ids, by BIOS version. The MAME driver's three ROMs are the SVI's BASIC v1.0, v1.1 and v1.11.
constexpr const char* kFirmware111 = "svi.bios111";
constexpr const char* kFirmware110 = "svi.bios110";
constexpr const char* kFirmware100 = "svi.bios100";
constexpr const char* kFirmwareText = "svi.sv806";
constexpr const char* kFirmwareTextSwedish = "svi.sv806se";

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model",
               "The machine: the SVI-318 (16K of user RAM, the rubber keyboard with its built-in cursor joystick) or "
               "the SVI-328 (64K, sold as 80K with the VDP's 16K; the full-travel keyboard with its numeric keypad), "
               "each in its PAL (50 Hz, the TMS9929A) or NTSC (60 Hz, the TMS9918A) version.",
               "328",
               {{"318", "SVI-318 (PAL)"},
                {"318N", "SVI-318 (NTSC)"},
                {"328", "SVI-328 (PAL)"},
                {"328N", "SVI-328 (NTSC)"}});
    s.add_enum("bios", "BIOS",
               "Which SV extended BASIC: version 1.11 (the last, and the default), 1.1 or 1.0. Each is a local "
               "firmware image the firmware manager resolves.",
               "Automatic",
               {{"Automatic", "Automatic (the newest present)"},
                {"1.11", "SV BASIC 1.11"},
                {"1.1", "SV BASIC 1.1"},
                {"1.0", "SV BASIC 1.0"}});
    s.add_enum("ram_expansion", "RAM card",
               "A RAM card in the expander bus: the SV-803's 16K at &8000-&BFFF, or the SV-807's 64K in two 32K banks "
               "(the lower one in place of the BASIC ROM while BK31 is on, the upper in place of the internal RAM "
               "while BK22 is on). None: the machine as it came.",
               "None",
               {{"None", "None"}, {"SV-803", "SV-803 (16K)"}, {"SV-807", "SV-807 (64K)"}});
    s.add_enum("psg", "Sound chip",
               "The PSG: General Instrument's AY-3-8910, or Yamaha's YM2149 (its volume steps are finer).",
               "AY-3-8910", {{"AY-3-8910", "AY-3-8910"}, {"YM2149", "YM2149"}});
    s.add_bool("auto_tape", "Auto-load/stop tape",
               "The tape plays and stops as the BIOS turns the cassette's motor on and off (the PPI's port C).", true);
    s.add_bool("accelerate_loaders", "Accelerate loaders",
               "While the BIOS's cassette loops wait for the signal's next edge, the tape is moved on to just before "
               "it: every bit is still read from the signal, in a fraction of the time. Off, it loads in real time.",
               true);
    s.add_enum("disk_drives", "Disk drives",
               "The SV-801 disk controller in the expander bus: a WD1793 with one or two 5.25\" drives, its registers "
               "at ports &30-&38. It has no ROM of its own: Disk BASIC (the SV-902 cartridge) is needed to use it.",
               "None", {{"None", "None"}, {"1", "One"}, {"2", "Two"}});
    s.add_enum(
        "text_card", "80-column card",
        "The SV-806 in the expander bus, which shows 80 columns of text on a second monitor. CP/M 2.24, ZCPR3 and "
        "Disk BASIC can use it.",
        "None", {{"None", "None"}, {"English", "SV-806"}, {"Swedish", "SV-806 with Swedish letters"}});
    s.add_enum("printer", "Printer",
               "The SV-802 printer interface in the expander bus. What is printed is kept in a file.", "None",
               {{"None", "None"}, {"SV-802", "SV-802 parallel printer"}});
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("palette", "Palette",
               "The VDP's colours: from TI's data manual's levels, MEMU's, or black and white (the luminance).",
               "Datasheet",
               {{"Datasheet", "TMS9918A data manual"}, {"Memu", "MEMU"}, {"Monochrome", "Black and white"}});
    s.add_enum("signal", "Signal",
               "The picture as the VDP's colours (clean), or as a TV shows the composite signal (colour smears a "
               "little and fine detail fringes).",
               "Clean", {{"Clean", "Clean"}, {"Composite", "Composite (a TV)"}});
    s.add_enum("display", "Monitor or TV",
               "The set drawn round the picture: a TV, as the SVI computers were plugged into, or a monitor.",
               "TV", {{"TV", "TV"}, {"Monitor", "Monitor"}});
    s.add_enum("screen", "Screen",
               "Which picture to show when the 80-column card is fitted: its monitor once a program has set it up, the "
               "TV, or the monitor.",
               "Auto", {{"Auto", "Automatic"}, {"TV", "TV"}, {"Monitor", "80-column monitor"}});
    s.add_enum("phosphor", "80-column monitor's colour", "The colour of the text on the 80-column card's monitor.",
               "Green", {{"Green", "Green"}, {"Amber", "Amber"}, {"White", "White"}});
    s.add_int("psg_volume", "PSG volume", "The PSG's volume.", 75, 0, 100);
    s.add_int("click_volume", "Key click volume", "The keyboard's click (the PPI's port C bit 7).", 50, 0, 100);
    return s;
  }();
  return schema;
}

// The BIOS and how the machine is set up, worked out before the chips are made (the VDP's model depends on it).
struct Setup {
  bool pal = true;
  bool ram64 = true;
  bool keypad = true;
  std::vector<std::uint8_t> bios; // 32K: the BIOS and SV extended BASIC
  std::vector<std::uint8_t> text_characters; // the 80-column card's, when it is fitted
};

Setup make_setup(const CoreCreateParams& params) {
  const auto& sync = params.sync_settings;
  Setup s;
  const auto& model = model_of(sync.get_string("model"));
  s.pal = model.pal;
  s.ram64 = model.ram64;
  s.keypad = model.keypad;
  const auto get = [&](const char* id) { return params.firmware ? params.firmware(id) : std::nullopt; };
  const auto& choice = sync.get_string("bios");
  const std::array<std::pair<const char*, const char*>, 3> versions = {
      {{"1.11", kFirmware111}, {"1.1", kFirmware110}, {"1.0", kFirmware100}}};
  for (const auto& [name, id] : versions) {
    if (choice != "Automatic" && choice != name) {
      continue;
    }
    auto rom = get(id);
    if (rom && rom->size() == 0x8000) {
      s.bios = std::move(*rom);
      break;
    }
  }
  if (s.bios.empty()) {
    throw std::runtime_error("The SVI needs its BIOS and BASIC (svi111.rom, svi110.rom or svi100.rom): see the "
                             "firmware manager.");
  }
  if (const auto& card = sync.get_string("text_card"); card != "None") {
    auto rom = get(card == "Swedish" ? kFirmwareTextSwedish : kFirmwareText);
    if (!rom || rom->size() != svi::TextCard::kRomSize) {
      throw std::runtime_error("The SV-806 80-column card needs its character ROM (sv806.ic27 or sv806se.ic27): see "
                               "the firmware manager.");
    }
    s.text_characters = std::move(*rom);
  }
  return s;
}

class Svi;

struct Link {
  Svi* m;
  std::uint8_t FetchMemory(std::uint16_t a);
  std::uint8_t ReadMemory(std::uint16_t a);
  void WriteMemory(std::uint16_t a, std::uint8_t v);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t v);
  std::uint8_t FetchDB() { return 0xFF; } // (nothing drives the bus: IM 1)
  void OnExecFetch(std::uint16_t a);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback();
};
using Cpu = devices::Z80<Link>;

constexpr const char* kStick[] = {"Up", "Down", "Left", "Right", "B1"};

class Svi final : public Core,
                  private MemoryDomains,
                  private MediaBay,
                  private OnScreenKeyboard,
                  private DriveLight,
                  private TapeDeckStatus,
                  private SoundChipLog,
                  private Debuggable,
                  private Disassembler,
                  private Tracer,
                  private ExecHooks,
                  private CartridgeInfo,
                  private DriveActivity,
                  private DiskInfo,
                  private Printer {
  friend struct Link;
  friend class devices::Ppi8255<Svi>;

public:
  explicit Svi(const CoreCreateParams& params)
      : setup_(make_setup(params)), cpu_(Link{this}), ppi_(*this),
        vdp_(setup_.pal ? Tms9918::Model::Tms9929A : Tms9918::Model::Tms9918A, 16384),
        controller_def_("Spectravideo SVI") {
    const auto& sync = params.sync_settings;
    ram_.assign(static_cast<std::size_t>(setup_.ram64 ? 0x10000 : 0x4000), 0);
    const auto& expansion = sync.get_string("ram_expansion");
    expansion_ = expansion == "SV-803" ? Expansion::Sv803 : expansion == "SV-807" ? Expansion::Sv807 : Expansion::None;
    if (expansion_ == Expansion::Sv803) {
      card_ram_.assign(0x4000, 0xFF);
    } else if (expansion_ == Expansion::Sv807) {
      card_ram_.assign(0x10000, 0xFF); // two 32K banks: BK31 low, BK22 high
    }
    auto_tape_ = sync.get_bool("auto_tape");
    accelerate_ = sync.get_bool("accelerate_loaders");

    // the SV-801 disk controller (its own card, with no ROM: Disk BASIC is a cartridge)
    const auto& drives = sync.get_string("disk_drives");
    if (drives != "None") {
      disk_ = std::make_unique<svi::DiskInterface>(kCpuHz);
      disk_->set_drive_count(drives == "2" ? 2 : 1);
      media_slots_.push_back({"disk1", "Drive A", devices::with_flux_extensions({"dsk", "imd"})});
      if (drives == "2") {
        media_slots_.push_back({"disk2", "Drive B", devices::with_flux_extensions({"dsk", "imd"})});
      }
    }
    if (!setup_.text_characters.empty()) {
      text_card_ = std::make_unique<svi::TextCard>(setup_.text_characters);
    }
    printer_fitted_ = sync.get_string("printer") == "SV-802";

    for (std::size_t row = 0; row < kMatrix.size(); ++row) {
      for (std::size_t bit = 0; bit < 8; ++bit) {
        key_index_[row][bit] = static_cast<int>(controller_def_.add_button(kMatrix[row][bit], "Keyboard"));
      }
    }
    for (std::size_t p = 0; p < 2; ++p) {
      for (std::size_t b = 0; b < 5; ++b) {
        stick_index_[p][b] = controller_def_.add_button("P" + std::to_string(p + 1) + " " + kStick[b],
                                                        "Joystick (port " + std::to_string(p + 1) + ")");
      }
    }
    for (const char* t : {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"}) {
      tape_buttons_.push_back(controller_def_.add_button(t, "Tape"));
    }
    btn_reset_ = controller_def_.add_button("Reset", "Power");
    btn_power_ = controller_def_.add_button("Power", "Power");

    psg_.set_variant(sync.get_string("psg") == "YM2149" ? devices::Ay3891x::Variant::YM2149
                                                        : devices::Ay3891x::Variant::AY_3_8910);
    psg_.init_variable(kPsgHz, kPsgHz * 2);
    psg_.set_pan(devices::Ay3891x::Pan::Mono);
    psg_.port_a_input = [this] { return psg_port_a(); };
    synth_.set_rates(kCpuHzExact, kAudioSampleRate);
    vdp_frame_end_ = vdp_.frame_dots();
    find_tape_loops();
    put_settings(params.settings);
    power_on();
  }

  // ---- Core ----

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    chip_log_.clear();
    printer_.begin_frame();
    const bool power = input.pressed(btn_power_), reset = input.pressed(btn_reset_);
    if (power && !power_held_) {
      power_on();
    } else if (!reset && reset_held_) {
      reset_machine(); // the machine comes out of reset as the button is let go
    }
    power_held_ = power;
    reset_held_ = reset;
    for (std::size_t b = 0; b < tape_buttons_.size(); ++b) {
      const bool down = input.pressed(tape_buttons_[b]);
      if (down && !tape_held_[b]) {
        tape_button(static_cast<int>(b));
      }
      tape_held_[b] = down;
    }
    read_controls(input);
    polled_ = false;

    const auto frame_end = cycle_of(vdp_frame_end_) - frame_base_;
    while (cpu_.TotalExecutedCycles < frame_end) {
      if (now() >= next_sync_) {
        sync();
      }
      if (reset_held_) {
        // the reset button held: the CPU waits; the rest of the machine runs on
        cpu_.TotalExecutedCycles = std::min<std::int64_t>(frame_end, next_sync_ - frame_base_);
        continue;
      }
      cpu_.ExecuteOne();
    }
    sync();
    const auto cycles = static_cast<std::uint32_t>(frame_end);
    vdp_.run_to(vdp_frame_end_);
    if (disk_) {
      disk_->catch_up(now());
    }
    if (text_card_) {
      text_card_->end_frame(flags.render_video && show_text());
    }
    if (composite_ && flags.render_video && !show_text()) {
      decode_tv();
    }
    psg_.end_frame(synth_, static_cast<int>(cycles));
    cpu_.TotalExecutedCycles -= frame_end;
    frame_base_ += frame_end;
    vdp_frame_end_ += vdp_.frame_dots();
    audio_ = synth_.end_frame(cycles);
    if (!flags.render_audio) {
      audio_ = {};
    }
    logged_cycles_ = cycles;
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, static_cast<std::uint64_t>(cycles)};
  }

  // Whether the 80-column card's monitor is the picture, and not the TV.
  [[nodiscard]] bool show_text() const {
    return text_card_ && (screen_ == Screen::Monitor || (screen_ == Screen::Auto && text_card_->programmed()));
  }

  [[nodiscard]] VideoView video() const override {
    if (show_text()) {
      constexpr int w = svi::TextCard::kWidth, h = svi::TextCard::kHeight;
      return {text_card_->pixels(), w, h, w, w, w * 3 / 4};
    }
    const int w = Tms9918::kVisibleWidth, h = vdp_.visible_lines();
    const auto* pixels = composite_ && !decoded_.empty() ? decoded_.data() : vdp_.pixels();
    // a dot is 5.369 MHz: square pixels are 12.27 MHz at 480 lines (NTSC), 14.75 MHz at 576 (PAL)
    return {pixels, w, h, w, setup_.pal ? w * 206 / 75 : w * 16 / 7, h * 2};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printer_.printed(); }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{kCrystalHz, 2 * static_cast<std::uint64_t>(vdp_.frame_dots())};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void put_settings(const SettingsValues& s) override {
    composite_ = s.get_string("signal") == "Composite";
    const auto& screen = s.get_string("screen");
    screen_ = screen == "TV" ? Screen::Tv : screen == "Monitor" ? Screen::Monitor : Screen::Auto;
    if (text_card_) {
      const auto& phosphor = s.get_string("phosphor");
      text_card_->set_colour(phosphor == "Amber" ? 0xFFFFB000 : phosphor == "White" ? 0xFFF0F0F0 : 0xFF33FF66);
    }
    if (composite_) {
      devices::TvDecoder::Params p;
      p.standard = setup_.pal ? devices::TvDecoder::Standard::Pal : devices::TvDecoder::Standard::Ntsc;
      // the subcarrier against the 5.369 MHz dots: NTSC's is exactly 2/3 of it; PAL's 4.4336 MHz about 33/40
      p.subcarrier_num = setup_.pal ? 33 : 2;
      p.subcarrier_den = setup_.pal ? 40 : 3;
      p.pixel_hz = kCpuHzExact * 1.5;
      p.luma_hz = setup_.pal ? 3'000'000.0 : 2'800'000.0;
      p.chroma_hz = 800'000.0;
      p.delay_line = setup_.pal;
      p.chroma_scale = 1.0f;
      decoder_.set_params(p);
      const auto size =
          static_cast<std::size_t>(Tms9918::kVisibleWidth) * static_cast<std::size_t>(vdp_.visible_lines());
      sig_y_.resize(size); // (room made here: run_frame allocates nothing)
      sig_u_.resize(size);
      sig_v_.resize(size);
      decoded_.resize(size);
    }
    const auto& p = s.get_string("palette");
    vdp_.set_palette(p == "Memu"         ? Tms9918::Palette::Memu
                     : p == "Monochrome" ? Tms9918::Palette::Monochrome
                                         : Tms9918::Palette::Datasheet);
    psg_.set_volume(static_cast<int>(s.get_int("psg_volume")));
    click_amp_ = static_cast<int>(s.get_int("click_volume")) * 60;
  }

  void sync_state(StateArchive& ar) override {
    ar.section("svi", 2, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.section("machine", 2, [&] {
        ar.sync("frame_base", frame_base_);
        ar.sync("vdp_frame_end", vdp_frame_end_);
        ar.sync("bank", bank_);
        ar.sync("click", click_);
        ar.sync("click_level", click_level_);
        ar.sync("tape_out", tape_out_);
        ar.sync("motor", motor_);
        ar.sync("power_held", power_held_);
        ar.sync("reset_held", reset_held_);
        ar.sync_array("tape_held", std::span(tape_held_));
        ar.sync_array("matrix", std::span(matrix_));
        ar.sync_array("stick", std::span(stick_));
        ar.sync_array("buttons", std::span(stick_button_));
        ar.sync_array("ram", std::span(ram_));
        ar.sync_array("card_ram", std::span(card_ram_));
        if (ar.section_version() >= 2) {
          printer_.sync_state(ar);
        }
      });
      ppi_.sync_state(ar);
      ar.section("cart", 1, [&] { ar.sync_array("rom", std::span(cart_)); });
      ar.section("tape", 1, [&] {
        tapes_.sync_state(ar, "svi/tape");
        if (ar.is_reading() && tapes_.current() != in_deck_) {
          load_tape();
        }
        deck_.sync_state(ar);
      });
      if (disk_) {
        ar.section("disks", 1, [&] {
          disk_->sync_state(ar);
          for (std::size_t d = 0; d < 2; ++d) {
            disks_[d].sync_state(ar, "svi/disk" + std::to_string(d + 1));
            if (ar.is_reading() && disks_[d].current() != in_drive_[d]) {
              load_drive(d);
            }
          }
          for (auto& q : disks_) {
            for (auto& e : q.entries()) {
              e.value->sync_writes(ar);
            }
          }
        });
      }
      if (text_card_) {
        text_card_->sync_state(ar);
      }
      cpu_.sync_state(ar);
      vdp_.sync_state(ar);
      psg_.sync_state(ar);
      synth_.sync_state(ar);
    });
    if (ar.is_reading()) {
      next_sync_ = now();
    }
  }

  // ---- the bus ----

  [[nodiscard]] std::uint8_t read(std::uint16_t a) const {
    if (text_card_ && text_card_->answers(a)) {
      return text_card_->read(a); // (it turns the RAM off)
    }
    // the cartridge: bank 0 at &0000-&7FFF (the cartridge's presence pulls /ROMDIS low), ROM 2 at &8000-&BFFF and
    // ROM 3 at &C000-&FFFF, each switched by a low bit of the PSG's port B
    if (cart_present_) {
      const auto bit = a < 0x8000 ? 0x01 : a < 0xC000 ? 0x40 : 0x80;
      if ((bank_ & bit) == 0 && a < cart_.size()) {
        return cart_[a];
      }
    }
    // the expander bus's RAM cards
    if (expansion_ == Expansion::Sv803 && a >= 0x8000 && a < 0xC000) {
      return card_ram_[a - 0x8000];
    }
    if (expansion_ == Expansion::Sv807) {
      if ((bank_ & 0x08) == 0 && a < 0x8000) {
        return card_ram_[a]; // BK31
      }
      if ((bank_ & 0x04) == 0 && a >= 0x8000) {
        return card_ram_[a]; // BK22
      }
    }
    if (a < 0x8000) {
      // bank 21: the SVI-328's lower 32K of RAM, in place of the ROM when it is switched in
      if (setup_.ram64 && (bank_ & 0x02) == 0) {
        return ram_[a];
      }
      // the BASIC ROM (the cartridge holds /ROMDIS low)
      return cart_present_ ? 0xFF : setup_.bios[a];
    }
    // the internal RAM: all 64K on the SVI-328, the 16K at &C000 on the SVI-318
    if (setup_.ram64) {
      return ram_[a];
    }
    return a >= 0xC000 ? ram_[a - 0xC000] : 0xFF;
  }

  // The same without side effects (the debugger's view).
  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t a) const { return read(a); }

  void write(std::uint16_t a, std::uint8_t v) {
    if (ram_access_hook_) [[unlikely]] {
      ram_access_hook_(a, true); // (the debugger's Write watchpoints)
    }
    write_memory(a, v);
  }

  // The map's write, without the watchpoint (the debugger's POKE and its System Bus domain).
  void write_memory(std::uint16_t a, std::uint8_t v) {
    if (text_card_ && text_card_->answers(a)) {
      text_card_->write(a, v);
      return;
    }
    if (cart_present_) {
      const auto bit = a < 0x8000 ? 0x01 : a < 0xC000 ? 0x40 : 0x80;
      if ((bank_ & bit) == 0 && a < cart_.size()) {
        return; // the cartridge's ROM
      }
    }
    if (expansion_ == Expansion::Sv803) {
      if (a >= 0x8000 && a < 0xC000) {
        card_ram_[a - 0x8000] = v;
        return;
      }
    } else if (expansion_ == Expansion::Sv807) {
      if ((bank_ & 0x08) == 0 && a < 0x8000) {
        card_ram_[a] = v;
        return;
      }
      if ((bank_ & 0x04) == 0 && a >= 0x8000) {
        card_ram_[a] = v;
        return;
      }
    }
    if (a < 0x8000) {
      // bank 21, else the ROM (or nothing with a cartridge in and its bank off)
      if (setup_.ram64 && (bank_ & 0x02) == 0) {
        ram_[a] = v;
      }
      return;
    }
    if (setup_.ram64) {
      ram_[a] = v;
      return;
    }
    if (a >= 0xC000) {
      ram_[a - 0xC000] = v;
    }
  }

  // The cycle of a port access (no wait states on the SVI's I/O).
  std::int64_t io_time(std::uint16_t) { return now(); }

  std::uint8_t in(std::uint16_t port) {
    const auto t = io_time(port);
    const auto p = static_cast<std::uint8_t>(port & 0xFF);
    if (printer_fitted_ && p == kPrinterStatus) {
      return 0xFE; // bit 0 would be the printer's BUSY
    }
    if (disk_ && p >= 0x30 && p <= 0x38) {
      std::uint8_t value = 0xFF;
      disk_->read(p, t, value);
      return value;
    }
    if (text_card_ && svi::TextCard::has_port(p)) {
      return text_card_->read_port(p);
    }
    if ((p & 0xC0) == 0x80) { // the internal I/O, mirrored in bit 5 (MAME's .mirror(0x22))
      switch (p & 0x1F) {
      case 0x04: {
        const auto v = vdp_.read_data(dot_of(t));
        next_sync_ = t;
        return v;
      }
      case 0x05: {
        const auto v = vdp_.read_status(dot_of(t));
        next_sync_ = t; // (the interrupt line drops)
        return v;
      }
      case 0x10:
        psg_time_ = t;
        if (psg_.selected_register() == 14) {
          polled_ = true;
        }
        return static_cast<std::uint8_t>(psg_.read());
      case 0x18:
      case 0x19:
      case 0x1A:
        return static_cast<std::uint8_t>(ppi_.read(p & 3));
      default:
        return 0xFF;
      }
    }
    return 0xFF; // (the printer's status and the rest read as pulled up)
  }

  void out(std::uint16_t port, std::uint8_t v) {
    if (port_write_hook_) [[unlikely]] {
      port_write_hook_(port, v);
    }
    const auto t = io_time(port);
    const auto p = static_cast<std::uint8_t>(port & 0xFF);
    if (printer_fitted_) {
      if (p == kPrinterData) {
        printer_.data(v);
        return;
      }
      if (p == kPrinterStrobe) {
        printer_.strobe((v & 0x01) == 0);
        return;
      }
    }
    if (disk_ && p >= 0x30 && p <= 0x38) {
      disk_->write(p, v, t);
      return;
    }
    if (text_card_ && svi::TextCard::has_port(p)) {
      text_card_->write_port(p, v);
      return;
    }
    if ((p & 0xC0) == 0x80) { // the internal I/O, mirrored in bit 5
      switch (p & 0x1F) {
      case 0x00:
        vdp_.write_data(v, dot_of(t));
        next_sync_ = t;
        return;
      case 0x01:
        vdp_.write_control(v, dot_of(t));
        next_sync_ = t;
        return;
      case 0x08:
        psg_.select_register(v & 0x0F);
        return;
      case 0x0C: {
        psg_.update(synth_, static_cast<int>(std::max<std::int64_t>(cpu_.TotalExecutedCycles, 0)));
        const int reg = psg_.selected_register();
        if (chip_logging_ && chip_log_.size() < chip_log_.capacity()) {
          chip_log_.push_back({static_cast<std::uint32_t>(std::max<std::int64_t>(cpu_.TotalExecutedCycles, 0)),
                               SoundChipLog::Kind::Ay, static_cast<std::uint8_t>(reg), v});
        }
        psg_.write(v);
        if (reg == 15) {
          // the bank register: bit 0 the cartridge, 1 bank 21, 2 bank 22, 3 bank 31, 4 bank 32, 5 the CAPS lamp,
          // 6 ROM 2 (the &8000 cartridge bank), 7 ROM 3 (the &C000 one); all active low
          bank_ = v;
        }
        return;
      }
      case 0x14:
      case 0x15:
      case 0x16:
      case 0x17:
        ppi_.write(p & 3, v);
        return;
      default:
        return;
      }
    }
  }

  // ---- the PPI's ports (Ppi8255's listener) ----

  void ppi_port_a_output(int) {}
  int ppi_port_a_input() {
    polled_ = true;
    int v = 0x3F;
    v &= stick_button_[0] ? ~0x10 : 0xFF; // the joysticks' triggers, low when pressed
    v &= stick_button_[1] ? ~0x20 : 0xFF;
    if (!deck_.loaded()) {
      v |= 0x40; // (no cassette: the "cassette in" line high)
    }
    if (cassette_input(now())) {
      v |= 0x80; // the cassette's input (the interface inverts the signal: the tape's low level reads as bit 7 high)
    }
    return v;
  }
  int ppi_port_b_input() {
    polled_ = true;
    const int row = ppi_.port_c_latch() & 0x0F;
    return row < static_cast<int>(kMatrix.size()) ? matrix_[static_cast<std::size_t>(row)] : 0xFF;
  }
  void ppi_port_c_output(int latch, bool, bool upper_out) {
    if (!upper_out) {
      return;
    }
    const auto t = now();
    const bool motor = (latch & 0x10) == 0; // bit 4 low: the motor runs
    if (motor != motor_) {
      motor_ = motor;
      next_sync_ = t;
    }
    if (auto_tape_ && deck_.loaded()) {
      // the motor line is a level, and SV BASIC leaves it on between its commands: a stopped tape starts whenever
      // the motor is on, and stops when it goes off
      if (motor && !deck_.playing() && !deck_.recording()) {
        deck_.play();
        next_sync_ = t;
      } else if (!motor && deck_.playing()) {
        deck_.stop(false);
        next_sync_ = t;
      }
    }
    const bool out = (latch & 0x20) != 0;
    if (out != tape_out_) {
      tape_out_ = out;
      deck_.record_level(out, t);
    }
    const bool click = (latch & 0x80) != 0;
    if (click != click_) {
      click_ = click;
      const int level = click ? click_amp_ : 0;
      synth_.add_delta(static_cast<std::uint32_t>(std::max<std::int64_t>(cpu_.TotalExecutedCycles, 0)),
                       level - click_level_, level - click_level_);
      click_level_ = level;
    }
  }
  int ppi_port_c_pins() { return 0xFF; }

protected:
  [[nodiscard]] void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains:
      return static_cast<MemoryDomains*>(this);
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(this);
    case ServiceId::OnScreenKeyboard:
      return static_cast<OnScreenKeyboard*>(this);
    case ServiceId::DriveLight:
      return static_cast<DriveLight*>(this);
    case ServiceId::TapeDeck:
      return static_cast<TapeDeckStatus*>(this);
    case ServiceId::SoundChipLog:
      return static_cast<SoundChipLog*>(this);
    case ServiceId::Debuggable:
      return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler:
      return static_cast<Disassembler*>(this);
    case ServiceId::Tracer:
      return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks:
      return static_cast<ExecHooks*>(this);
    case ServiceId::CartridgeInfo:
      return static_cast<CartridgeInfo*>(this);
    case ServiceId::DriveActivity:
      return disk_ ? static_cast<DriveActivity*>(this) : nullptr;
    case ServiceId::DiskInfo:
      return disk_ ? static_cast<DiskInfo*>(this) : nullptr;
    case ServiceId::Printer:
      return printer_fitted_ ? static_cast<Printer*>(this) : nullptr;
    default:
      return nullptr;
    }
  }

private:
  [[nodiscard]] std::int64_t now() const { return frame_base_ + cpu_.TotalExecutedCycles; }

  // The cassette's EAR level as the PPI sees it: the tape's own level inverted (the SVI's interface inverts the
  // signal, so the reader's falling-edge wait is the waveform's rising edge and it measures one bit's high and low).
  [[nodiscard]] bool cassette_input(std::int64_t t) { return !deck_.ear_bit(t); }

  // ---- the TV: the VDP's Y, R-Y and B-Y levels on the subcarrier, and a TV's decoding (MSX's) ----
  void decode_tv() {
    static constexpr std::array<std::array<int, 3>, 16> kLevels = {{{0, 47, 47},
                                                                    {0, 47, 47},
                                                                    {53, 7, 20},
                                                                    {67, 17, 27},
                                                                    {40, 40, 100},
                                                                    {53, 43, 93},
                                                                    {47, 83, 30},
                                                                    {73, 0, 70},
                                                                    {53, 93, 27},
                                                                    {67, 93, 27},
                                                                    {73, 57, 7},
                                                                    {80, 57, 17},
                                                                    {47, 13, 23},
                                                                    {53, 73, 67},
                                                                    {80, 47, 47},
                                                                    {100, 47, 47}}};
    const int w = Tms9918::kVisibleWidth, h = vdp_.visible_lines();
    const auto size = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
    const auto to = devices::TvDecoder::differences(decoder_.params().standard);
    const auto* idx = vdp_.colour_indices();
    for (std::size_t i = 0; i < size; ++i) {
      const auto& l = kLevels[idx[i] & 15];
      sig_y_[i] = static_cast<float>(l[0]) / 100.0f;
      sig_u_[i] = static_cast<float>(l[2] - 47) / 100.0f * to.u;
      sig_v_[i] = static_cast<float>(l[1] - 47) / 100.0f * to.v;
    }
    const double ratio = setup_.pal ? 33.0 / 40.0 : 2.0 / 3.0;
    const double per_line = std::fmod(Tms9918::kLineDots * ratio, 1.0);
    const double per_frame = std::fmod(per_line * vdp_.lines(), 1.0);
    const double phase0 = std::fmod(per_frame * static_cast<double>(counters_.frame % 1024), 1.0);
    decoder_.decode(sig_y_.data(), sig_u_.data(), sig_v_.data(), w, h, w, phase0, per_line, (counters_.frame & 1) != 0,
                    decoded_.data(), w);
  }

  void sync() {
    const auto t = now();
    vdp_.run_to(dot_of(t));
    cpu_.FlagI = vdp_.interrupt();
    next_sync_ = std::max(cycle_of(vdp_.next_event()), t + 1);
  }

  // The PSG's port A: the joysticks' directions, active low (P1 in bits 0-3, P2 in 4-7).
  std::uint8_t psg_port_a() {
    polled_ = true;
    return static_cast<std::uint8_t>((stick_[0] & 0x0F) | ((stick_[1] & 0x0F) << 4));
  }

  // ---- loader acceleration: the BIOS's four poll loops that time the tape's signal ----
  //
  // SV BASIC's reader (&2164) counts passes of a poll loop between the signal's falling edges: a "0" is about 37
  // samples of the CAS waveform (about 2900 T-states) and a "1" about 18 (about 1430). Each loop is
  //   INC C : JR Z,out : IN A,(98) : RLCA : JR cc,loop
  // and a pass is 43 CPU cycles with the M1 wait. Where the next edge is further off than a few passes, the passes
  // before it are made at once: C and R step as they would and the tape moves on by their time, so every bit is
  // still read from the signal with the count it would have had, in a fraction of the time.
  static constexpr int kPassCycles = 43, kPassM1 = 5, kMarginPasses = 3;
  struct TapeLoop {
    int address = -1;
    bool high = false; // the loop's JR cc repeats while bit 7 of the port is high (JR C) or low (JR NC)
  };

  void find_tape_loops() {
    const auto& b = setup_.bios;
    for (std::size_t i = 0; i + 8 < b.size(); ++i) {
      if (b[i] == 0x0C && b[i + 1] == 0x28 && b[i + 3] == 0xDB && b[i + 4] == 0x98 && b[i + 5] == 0x07 &&
          (b[i + 6] == 0x30 || b[i + 6] == 0x38) && b[i + 7] == 0xF8) {
        loops_.push_back({static_cast<int>(i), b[i + 6] == 0x38});
      }
    }
  }

  void step_r(int m1s) {
    auto& r = cpu_.Regs[Cpu::R];
    r = static_cast<std::uint16_t>((r & 0x80) | ((r + m1s) & 0x7F));
  }

  void accelerate(std::uint16_t a) {
    if (cart_present_ || !deck_.playing()) {
      return; // (the BIOS's loops, with its ROM at &0000)
    }
    const TapeLoop* loop = nullptr;
    for (const auto& candidate : loops_) {
      if (candidate.address == static_cast<int>(a)) {
        loop = &candidate;
        break;
      }
    }
    if (loop == nullptr) {
      return;
    }
    const auto t = now();
    if (cassette_input(t) != loop->high) {
      return; // (the input already differs: the first pass sees the edge)
    }
    const auto to_edge = deck_.cycles_to_next_edge(t);
    if (to_edge < 0) {
      return;
    }
    const int c = cpu_.Regs[Cpu::C];
    auto passes = static_cast<int>(to_edge / kPassCycles) - kMarginPasses;
    passes = std::min(passes, 254 - c); // (C mustn't reach the loop's overflow exit early)
    if (passes <= 0) {
      return;
    }
    cpu_.Regs[Cpu::C] = static_cast<std::uint16_t>(c + passes);
    step_r(passes * kPassM1);
    deck_.advance(t, passes * kPassCycles);
    ++accelerated_;
  }

  // ---- the joysticks and keyboard ----

  void read_controls(const InputFrame& input) {
    for (std::size_t row = 0; row < kMatrix.size(); ++row) {
      std::uint8_t bits = 0xFF;
      // (the SVI-318 has no keypad: its rows 9 and 10 read released however the input asks)
      if (setup_.keypad || row < 9) {
        for (std::size_t bit = 0; bit < 8; ++bit) {
          if (input.pressed(static_cast<std::size_t>(key_index_[row][bit]))) {
            bits = static_cast<std::uint8_t>(bits & ~(1u << bit));
          }
        }
      }
      matrix_[row] = bits;
    }
    for (std::size_t p = 0; p < 2; ++p) {
      std::uint8_t v = 0xFF;
      for (std::size_t b = 0; b < 4; ++b) {
        if (input.pressed(stick_index_[p][b])) {
          v = static_cast<std::uint8_t>(v & ~(1u << b));
        }
      }
      stick_[p] = v;
      stick_button_[p] = input.pressed(stick_index_[p][4]);
    }
  }

  // ---- power and reset ----

  void power_on() {
    // RAM at power-on: a fixed pattern (&00 and &FF in alternate 128-byte runs), so runs repeat
    for (std::size_t i = 0; i < ram_.size(); ++i) {
      ram_[i] = (i & 0x80) == 0 ? 0x00 : 0xFF;
    }
    for (std::size_t i = 0; i < card_ram_.size(); ++i) {
      card_ram_[i] = 0xFF;
    }
    const auto cycles = cpu_.TotalExecutedCycles;
    cpu_.Reset();
    cpu_.TotalExecutedCycles = cycles;
    vdp_.power_on();
    if (text_card_) {
      text_card_->power_on();
    }
    psg_.reset();
    // A cartridge in the slot pulls /ROMDIS low and starts the machine: the bank lines are low at power-on (the
    // PSG's port B is not yet an output), so its bank 0 is on and the CPU runs its &0000.
    bank_ = cart_present_ ? 0x00 : 0xFF;
    psg_.select_register(15);
    psg_.write(bank_);
    reset_machine();
  }

  void reset_machine() {
    cpu_.ResetLine();
    vdp_.reset();
    psg_.update(synth_, static_cast<int>(std::max<std::int64_t>(cpu_.TotalExecutedCycles, 0)));
    psg_.reset();
    // the bank lines as at power-on: a cartridge's machine starts in it, else the BIOS with every bank off
    bank_ = cart_present_ ? 0x00 : 0xFF;
    psg_.select_register(15);
    psg_.write(bank_);
    ppi_.reset();
    matrix_.fill(0xFF);
    stick_ = {0xFF, 0xFF};
    stick_button_ = {false, false};
    motor_ = false;
    click_ = false;
    if (disk_) {
      disk_->reset(now());
    }
    if (text_card_) {
      text_card_->reset();
    }
    next_sync_ = now();
  }

  // ---- the tape ----

  struct TapeLink final : devices::TapeHost {
    Svi* m = nullptr;
    [[nodiscard]] std::int64_t total_cycles() const override { return m->now(); }
  };

  void tape_button(int b) {
    switch (b) {
    case 0:
      deck_.play();
      break;
    case 1:
      deck_.stop();
      break;
    case 2:
      deck_.rewind();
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
    default:
      break;
    }
    next_sync_ = now();
  }

  void load_tape() {
    in_deck_ = tapes_.current();
    const auto* e = tapes_.current_entry();
    deck_.eject();
    if (e != nullptr) {
      deck_.load(e->value);
    }
    next_sync_ = now();
  }

  void on_exec_fetch(std::uint16_t a) {
    if (!accelerate_ || loops_.empty()) {
      return;
    }
    for (const auto& loop : loops_) {
      if (loop.address == static_cast<int>(a)) {
        accelerate(a);
        return;
      }
    }
  }

  // ---- MediaBay: the cartridge and the tape ----

  static constexpr std::size_t kCartSlot = 0, kTapeSlot = 1, kDiskSlot = 2;

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  [[nodiscard]] bool disk_slot(std::size_t slot) const {
    return disk_ && slot >= kDiskSlot && slot < media_slots_.size();
  }

  void load_drive(std::size_t d) {
    in_drive_[d] = disks_[d].current();
    const auto* e = disks_[d].current_entry();
    disk_->drive(static_cast<int>(d)).disk = e != nullptr ? e->value : nullptr;
  }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (disk_slot(slot)) {
      devices::FluxDisk flux;
      try {
        flux = devices::is_flux_image(image) ? devices::load_disk_image(image)
               : devices::is_imd(image)      ? svi::load_svi_disk(svi::svi_dsk_from_imd(image))
                                             : svi::load_svi_disk(image);
      } catch (const devices::DiskFormatError& e) {
        throw std::runtime_error(e.what());
      }
      const auto d = slot - kDiskSlot;
      const auto hash = fnv1a64(std::as_bytes(std::span(image)));
      const auto index = disks_[d].add(std::move(name), hash, std::make_shared<devices::FluxDisk>(std::move(flux)));
      if (!disks_[d].current()) {
        select(slot, index);
      }
      return index;
    }
    if (slot == kCartSlot) {
      cart_ = std::move(image);
      cart_present_ = !cart_.empty();
      power_on(); // (a cartridge changed with the power on would crash the machine: it starts again)
      return 0;
    }
    if (slot != kTapeSlot) {
      throw std::out_of_range("no such slot on this SVI");
    }
    std::vector<devices::TapeBlock> blocks;
    try {
      blocks = devices::is_svi_cas(image) ? devices::read_svi_cas(image) : devices::read_tape(image);
    } catch (const devices::TapeFormatError& e) {
      throw std::runtime_error(e.what());
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    const auto index = tapes_.add(std::move(name), hash, std::move(blocks));
    if (!tapes_.current()) {
      select(slot, index);
    }
    return index;
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (disk_slot(slot)) {
      disk_->catch_up(now());
      disks_[slot - kDiskSlot].set_current(index);
      load_drive(slot - kDiskSlot);
      return;
    }
    if (slot == kCartSlot) {
      if (!index && cart_present_) {
        cart_.clear();
        cart_present_ = false;
        power_on();
      }
      return;
    }
    if (slot != kTapeSlot) {
      return;
    }
    tapes_.set_current(index);
    load_tape();
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (disk_slot(slot)) {
      auto& q = disks_[slot - kDiskSlot];
      if (q.current() == index) {
        select(slot, std::nullopt);
      }
      q.remove(index);
      in_drive_[slot - kDiskSlot] = q.current();
      return;
    }
    if (slot == kCartSlot) {
      select(slot, std::nullopt);
      return;
    }
    if (slot != kTapeSlot) {
      return;
    }
    if (tapes_.current() == index) {
      select(slot, std::nullopt);
    }
    tapes_.remove(index);
    in_deck_ = tapes_.current();
  }
  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    if (disk_slot(slot)) {
      return disks_[slot - kDiskSlot].names();
    }
    if (slot == kCartSlot) {
      return cart_present_ ? std::vector<std::string>{"Cartridge"} : std::vector<std::string>{};
    }
    return slot == kTapeSlot ? tapes_.names() : std::vector<std::string>{};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    if (disk_slot(slot)) {
      return disks_[slot - kDiskSlot].current();
    }
    if (slot == kCartSlot) {
      return cart_present_ ? std::optional<std::size_t>(0) : std::nullopt;
    }
    return slot == kTapeSlot ? tapes_.current() : std::nullopt;
  }
  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != kTapeSlot || position >= deck_.blocks().size()) {
      return false;
    }
    deck_.set_current_block(static_cast<int>(position));
    next_sync_ = now();
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == kTapeSlot && deck_.loaded()
               ? std::optional<std::size_t>(static_cast<std::size_t>(deck_.current_block()))
               : std::nullopt;
  }
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                                     std::span<const NamedFile> files) const override {
    return disk_slot(slot) ? devices::merge_flux_streams(files) : std::nullopt;
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (disk_slot(slot)) {
      const auto& q = disks_[slot - kDiskSlot];
      if (index >= q.entries().size() || !q.entries()[index].value->has_writes()) {
        return std::nullopt;
      }
      const auto& disk = *q.entries()[index].value;
      if (auto captured = devices::written_capture(disk, q.entries()[index].name)) {
        return captured;
      }
      return devices::checked_disk(disk, svi::svi_dsk_from_flux(disk), "dsk", svi::load_svi_disk);
    }
    if (slot != kTapeSlot || tapes_.current() != index || !deck_.has_recordings()) {
      return std::nullopt;
    }
    return Written{devices::write_csw(deck_.blocks()), "csw"};
  }
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    const auto* e = disk_slot(slot) ? disks_[slot - kDiskSlot].current_entry() : nullptr;
    return e != nullptr ? std::optional<bool>(e->value->write_protected) : std::nullopt;
  }
  bool set_write_protected(std::size_t slot, bool on) override {
    const auto* e = disk_slot(slot) ? disks_[slot - kDiskSlot].current_entry() : nullptr;
    if (e == nullptr) {
      return false;
    }
    e->value->write_protected = on;
    return true;
  }

  // ---- CartridgeInfo ----

  [[nodiscard]] std::optional<CartridgeInfo::Report> cartridge_report() const override {
    if (!cart_present_) {
      return std::nullopt;
    }
    CartridgeInfo::Report r;
    r.name = "Cartridge";
    r.type = "Plain ROM (32K at &0000-&7FFF)";
    r.rom = std::to_string(cart_.size() / 1024) + "K";
    return r;
  }

  // ---- TapeDeckStatus ----

  [[nodiscard]] std::size_t media_slot() const override { return kTapeSlot; }
  [[nodiscard]] bool loaded() const override { return deck_.loaded(); }
  [[nodiscard]] bool playing() const override { return deck_.playing(); }
  [[nodiscard]] int current_block() const override { return deck_.current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override {
    std::vector<std::string> out;
    for (const auto& b : deck_.blocks()) {
      std::string title;
      for (const auto& [k, v] : b.info) {
        if (k == devices::TapeInfo::Title) {
          title = v;
        }
      }
      out.push_back(title.empty() ? devices::tape_block_type_name(b.type) : title);
    }
    return out;
  }
  [[nodiscard]] double position_seconds() const override {
    return static_cast<double>(deck_.elapsed_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] double length_seconds() const override {
    return static_cast<double>(deck_.length_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] Controls controls() const override {
    return {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"};
  }
  [[nodiscard]] bool tape_recording() const override { return deck_.recording(); }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_csw({}), "csw"};
  }

  // ---- DriveLight ----
  [[nodiscard]] bool light_on() const override { return deck_.playing() || (disk_ && disk_->busy()); }
  [[nodiscard]] std::string light_label() const override { return disk_ && disk_->busy() ? "Disk" : "Tape"; }

  // ---- DriveActivity and DiskInfo: the SV-801's drives ----

  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> out;
    for (int d = 0; d < disk_->drive_count(); ++d) {
      const auto& drive = disk_->drive(d);
      DriveActivity::Drive a;
      a.kind = "5.25inch";
      a.motor = drive.motor_on;
      a.disk = drive.disk != nullptr;
      a.steps = drive.steps_taken;
      a.step_ms = 6;
      out.push_back(a);
    }
    return out;
  }
  [[nodiscard]] int disk_drives() const override { return disk_->drive_count(); }
  [[nodiscard]] DiskInfo::Live disk_live(int drive) const override {
    const auto& d = disk_->drive(drive);
    return {d.current_cylinder(), d.motor_on};
  }
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int drive) const override {
    const auto d = static_cast<std::size_t>(drive & 1);
    const devices::FluxDisk* disk = disk_->drive(drive).disk.get();
    if (disk == nullptr) {
      return std::nullopt;
    }
    if (disk != report_disk_[d] || disk->changes() != report_changes_[d]) {
      report_disk_[d] = disk;
      report_changes_[d] = disk->changes();
      std::string name;
      if (const auto c = disks_[d].current(); c && *c < disks_[d].entries().size()) {
        name = disks_[d].entries()[*c].name;
      }
      report_[d] = devices::disk_info_report(devices::analyse_disk(*disk), std::move(name));
    }
    return report_[d];
  }

  // ---- OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override {
    return svi::keyboard_rows(setup_.keypad ? svi::Layout::Svi328 : svi::Layout::Svi318);
  }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"svi"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override {
    return (bank_ & 0x20) == 0 ? std::vector<std::string>{"Key Caps"} : std::vector<std::string>{};
  }

  // ---- SoundChipLog ----
  [[nodiscard]] std::vector<SoundChipLog::Chip> sound_chips() const override {
    SoundChipLog::Chip c;
    c.kind = SoundChipLog::Kind::Ay;
    c.clock = kPsgHz;
    c.ay_type = psg_.variant() == devices::Ay3891x::Variant::YM2149 ? 0x10 : 0x00;
    return {c};
  }
  [[nodiscard]] std::uint32_t log_hz() const override { return kCpuHz; }
  void set_chip_logging(bool on) override {
    chip_logging_ = on;
    chip_log_.clear();
    if (on) {
      chip_log_.reserve(1 << 16);
    }
  }
  [[nodiscard]] std::span<const SoundChipLog::Write> chip_writes() const override { return chip_log_; }
  [[nodiscard]] std::uint32_t logged_frame_cycles() const override { return logged_cycles_; }
  [[nodiscard]] std::vector<std::uint8_t> chip_registers(SoundChipLog::Kind chip) const override {
    if (chip != SoundChipLog::Kind::Ay) {
      return {};
    }
    std::vector<std::uint8_t> out;
    for (const int r : psg_.registers()) {
      out.push_back(static_cast<std::uint8_t>(r));
    }
    return out;
  }

  [[nodiscard]] CartridgeInfo::Live cartridge_live() const override { return {}; }

  // ---- Debuggable, Disassembler, Tracer and ExecHooks ----

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& c = cpu_;
    using C = Cpu;
    auto r16 = [&](std::uint16_t lo, std::uint16_t hi) -> std::uint64_t { return c.reg16(lo, hi); };
    return {{"A", c.Regs[C::A], 8},
            {"F", c.Regs[C::F], 8},
            {"AF", r16(C::F, C::A), 16},
            {"BC", r16(C::C, C::B), 16},
            {"DE", r16(C::E, C::D), 16},
            {"HL", r16(C::L, C::H), 16},
            {"IX", r16(C::Ixl, C::Ixh), 16},
            {"IY", r16(C::Iyl, C::Iyh), 16},
            {"SP", r16(C::SPl, C::SPh), 16},
            {"PC", r16(C::PCl, C::PCh), 16},
            {"I", c.Regs[C::I], 8},
            {"R", c.Regs[C::R], 8},
            {"Shadow AF", r16(C::F_s, C::A_s), 16},
            {"Shadow BC", r16(C::C_s, C::B_s), 16},
            {"Shadow DE", r16(C::E_s, C::D_s), 16},
            {"Shadow HL", r16(C::L_s, C::H_s), 16},
            {"IM", static_cast<std::uint64_t>(c.InterruptMode()), 8},
            {"IFF1", c.IFF1() ? 1u : 0u, 1},
            {"IFF2", c.IFF2() ? 1u : 0u, 1},
            {"Banks", bank_, 8}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    auto& c = cpu_;
    using C = Cpu;
    const auto v16 = static_cast<std::uint16_t>(value);
    const auto v8 = static_cast<std::uint16_t>(value & 0xFF);
    struct Pair {
      std::string_view name;
      std::uint16_t lo, hi;
    };
    static constexpr Pair kPairs[] = {{"AF", C::F, C::A},     {"BC", C::C, C::B},     {"DE", C::E, C::D},
                                      {"HL", C::L, C::H},     {"IX", C::Ixl, C::Ixh}, {"IY", C::Iyl, C::Iyh},
                                      {"SP", C::SPl, C::SPh}, {"PC", C::PCl, C::PCh}};
    for (const auto& p : kPairs) {
      if (name == p.name) {
        c.set_reg16(p.lo, p.hi, v16);
        return true;
      }
    }
    struct Single {
      std::string_view name;
      std::uint16_t r;
    };
    static constexpr Single kSingles[] = {{"A", C::A}, {"F", C::F}, {"I", C::I}, {"R", C::R}};
    for (const auto& s : kSingles) {
      if (name == s.name) {
        c.Regs[s.r] = v8;
        return true;
      }
    }
    if (name == "Banks") {
      bank_ = static_cast<std::uint8_t>(v8);
      return true;
    }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(now()); }

  [[nodiscard]] std::string cpu_name() const override { return "Z80"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override {
    auto d = devices::disassemble_z80(static_cast<std::uint16_t>(address), peek());
    return {std::move(d.text), d.length};
  }
  [[nodiscard]] std::string trace_header() const override { return devices::kZ80TraceHeader; }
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
    port_write_hook_ = std::move(hook);
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    ram_access_hook_ = std::move(hook);
    return true;
  }
  void hook_cpu() {
    if (!trace_sink_ && !exec_hook_ && !step_hook_) {
      cpu_.TraceCallback = nullptr;
      return;
    }
    cpu_.TraceCallback = [this](const char* event) {
      if (event != nullptr) {
        if (trace_sink_) {
          trace_sink_({event, {}});
        }
        interrupt_taken_ = true;
        return;
      }
      const auto pc = cpu_.reg16(Cpu::PCl, Cpu::PCh);
      if (trace_sink_) {
        trace_sink_({devices::z80_trace_disassembly(pc, peek()), devices::z80_trace_registers(cpu_)});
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
  [[nodiscard]] std::function<std::uint8_t(std::uint16_t)> peek() const {
    return [this](std::uint16_t a) { return peek_bus(a); };
  }

  // ---- MemoryDomains ----
  struct SystemBusDomain final : MemoryDomain {
    Svi* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      return m->peek_bus(static_cast<std::uint16_t>(a));
    }
    void poke(std::uint64_t a, std::uint8_t v) override { m->write_memory(static_cast<std::uint16_t>(a), v); }
  };
  struct VdpRegsDomain final : MemoryDomain {
    const Svi* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "VDP Registers"; }
    [[nodiscard]] std::uint64_t size() const override { return 9; }
    [[nodiscard]] bool writable() const override { return false; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      return a < 8 ? m->vdp_.reg(static_cast<int>(a)) : m->vdp_.status();
    }
    void poke(std::uint64_t, std::uint8_t) override {}
  };
  struct CartDomain final : MemoryDomain {
    const Svi* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "Cartridge ROM"; }
    [[nodiscard]] std::uint64_t size() const override { return std::max<std::uint64_t>(1, m->cart_.size()); }
    [[nodiscard]] bool writable() const override { return false; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      return a < m->cart_.size() ? m->cart_[static_cast<std::size_t>(a)] : 0xFF;
    }
    void poke(std::uint64_t, std::uint8_t) override {}
  };

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      ram_domain_.rebind(ram_);
      bios_domain_.rebind(setup_.bios);
      vram_domain_.rebind(vdp_.vram());
      bus_domain_.m = this;
      cart_domain_.m = this;
      vdp_regs_domain_.m = this;
      domain_ptrs_ = {&ram_domain_, &bus_domain_, &vram_domain_, &bios_domain_, &cart_domain_, &vdp_regs_domain_};
      if (text_card_) {
        text_domain_.rebind(text_card_->memory());
        domain_ptrs_.push_back(&text_domain_);
      }
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return domains()[0]; }

  // ---- the machine ----
  Setup setup_;

  std::unique_ptr<svi::TextCard> text_card_; // the SV-806, when fitted
  static constexpr std::uint8_t kPrinterData = 0x10, kPrinterStrobe = 0x11, kPrinterStatus = 0x12; // the SV-802's ports
  ParallelPrinter printer_;
  bool printer_fitted_ = false;
  enum class Screen { Auto, Tv, Monitor };
  Screen screen_ = Screen::Auto;
  Cpu cpu_;
  devices::Ppi8255<Svi> ppi_;
  Tms9918 vdp_;
  devices::Ay3891x psg_;
  devices::StereoSynth synth_;
  std::vector<std::uint8_t> ram_;   // 16K (SVI-318) or 64K (SVI-328)
  Expansion expansion_ = Expansion::None;
  std::vector<std::uint8_t> card_ram_; // the SV-803's 16K or the SV-807's two 32K banks
  std::vector<std::uint8_t> cart_;
  bool cart_present_ = false;
  std::uint8_t bank_ = 0xFF; // the PSG's port B latch, active low
  // the keyboard and joysticks (active low)
  std::array<std::uint8_t, kMatrix.size()> matrix_{};
  std::array<std::uint8_t, 2> stick_{{0xFF, 0xFF}};
  std::array<bool, 2> stick_button_{};
  bool click_ = false, tape_out_ = false, motor_ = false;
  int click_level_ = 0, click_amp_ = 3000;
  std::int64_t frame_base_ = 0;    // the cycles of the frames before this one
  std::int64_t vdp_frame_end_ = 0; // the dot at which this frame ends
  std::int64_t next_sync_ = 0;
  std::int64_t psg_time_ = 0; // when the PSG's port is being read (for the tape)
  bool polled_ = false;
  bool power_held_ = false, reset_held_ = false;
  FrameCounters counters_;

  // the SV-801 disk controller (when fitted) and its drives' queues
  std::unique_ptr<svi::DiskInterface> disk_;
  std::array<MediaQueue<std::shared_ptr<devices::FluxDisk>>, 2> disks_;
  std::array<std::optional<std::size_t>, 2> in_drive_;
  mutable std::array<const devices::FluxDisk*, 2> report_disk_{};
  mutable std::array<std::uint64_t, 2> report_changes_{};
  mutable std::array<std::optional<DiskInfo::Report>, 2> report_{};

  // the tape
  TapeLink tape_link_ = [this] {
    TapeLink l;
    l.m = this;
    return l;
  }();
  devices::TapeDeck deck_{tape_link_, kCpuHzExact / 3'500'000.0}; // tape timings are 3.5 MHz T-states
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::optional<std::size_t> in_deck_;
  bool auto_tape_ = true, accelerate_ = true;
  std::uint64_t accelerated_ = 0; // (loop runs skipped: not state, for tests)
  std::vector<TapeLoop> loops_;
  std::vector<std::size_t> tape_buttons_;
  std::array<bool, 6> tape_held_{};

  // the TV's decoder (cosmetic: not state)
  bool composite_ = false;
  devices::TvDecoder decoder_;
  std::vector<float> sig_y_, sig_u_, sig_v_;
  std::vector<std::uint32_t> decoded_;

  // the controls
  ControllerDefinition controller_def_;
  std::array<std::array<int, 8>, kMatrix.size()> key_index_{};
  std::array<std::array<std::size_t, 5>, 2> stick_index_{};
  std::size_t btn_reset_ = 0, btn_power_ = 0;

  // sound chip logging (not state)
  bool chip_logging_ = false;
  std::vector<SoundChipLog::Write> chip_log_;
  std::uint32_t logged_cycles_ = 0;
  std::span<const std::int16_t> audio_;

  // the debug hooks (not state)
  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool interrupt_taken_ = false;

  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain vram_domain_{"VRAM", {}};
  ByteSpanDomain text_domain_{"80-column RAM", {}};
  ByteSpanDomain bios_domain_{"BIOS ROM", {}, false};
  CartDomain cart_domain_;
  VdpRegsDomain vdp_regs_domain_;
  SystemBusDomain bus_domain_;
  std::vector<MemoryDomain*> domain_ptrs_;
  std::vector<MediaSlot> media_slots_{{"cart", "Cartridge", {"rom", "bin"}, false},
                                      {"tape", "Tape", {"cas", "wav", "csw"}}};
};

// Every M1 cycle (an opcode or prefix fetch, an interrupt acknowledge) has one wait state: the SVI engine adds it.
std::uint8_t Link::FetchMemory(std::uint16_t a) {
  ++m->cpu_.TotalExecutedCycles;
  return m->read(a);
}
std::uint8_t Link::ReadMemory(std::uint16_t a) {
  if (m->ram_access_hook_) [[unlikely]] {
    m->ram_access_hook_(a, false); // (the debugger's Read watchpoints)
  }
  return m->read(a);
}
void Link::WriteMemory(std::uint16_t a, std::uint8_t v) { m->write(a, v); }
std::uint8_t Link::ReadHardware(std::uint16_t port) { return m->in(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t v) { m->out(port, v); }
void Link::IRQACKCallback() { ++m->cpu_.TotalExecutedCycles; }
void Link::OnExecFetch(std::uint16_t a) { m->on_exec_fetch(a); }

class SviFactory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "Spectravideo ");
    presets.push_back(
        {"328-disk",
         "Spectravideo SVI-328 with a disk drive",
         "The SVI-328 (PAL) with one disk drive.",
         {{"model", emu::SettingValue(std::string("328"))}, {"disk_drives", emu::SettingValue(std::string("1"))}}});
    presets.push_back({"328-disk-80",
                       "Spectravideo SVI-328 with a disk drive and 80 columns",
                       "The SVI-328 (PAL) with one disk drive and the SV-806 80-column card, for CP/M.",
                       {{"model", emu::SettingValue(std::string("328"))},
                        {"disk_drives", emu::SettingValue(std::string("1"))},
                        {"text_card", emu::SettingValue(std::string("English"))}}});
    return presets;
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"svi",
                                "SVI",
                                "Spectravideo SVI-318 / SVI-328",
                                "Spectravideo SVI",
                                "Vitrine contributors",
                                "Spectravideo's SVI-318 and SVI-328, the MSX's direct ancestors: a Z80, a TMS9918A or "
                                "TMS9929A, an AY-3-8910 and an 8255, with cartridges, cassettes and the SV-801 disk "
                                "controller.",
                                "Spectravideo", 1983};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 3.58 MHz", "Texas Instruments TMS9929A", "General Instrument AY-3-8910", "64K",
         "cassette, cartridge, 5.25-inch disk (WD1793)"},
        {"318|318N", "", "", "", "16K", ""},
        {"318N|328N", "", "Texas Instruments TMS9918A", "", "", ""},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"svi.bios111",
         "SV extended BASIC version 1.11 (the BIOS and BASIC, 32K)",
         false,
         {{"10349ce675f6d6d47f0976e39cb7188eba858d89", 32768, "svi111.rom", S::Ideal}}},
        {"svi.bios110",
         "SV extended BASIC version 1.1 (the BIOS and BASIC, 32K)",
         false,
         {{"7d8daf52f78371ca2c9443e04827c8e1f98c8f2c", 32768, "svi110.rom", S::Ideal}}},
        {"svi.bios100",
         "SV extended BASIC version 1.0 (the BIOS and BASIC, 32K)",
         false,
         {{"07758272df475e5e06187aa3574241df1b14035b", 32768, "svi100.rom", S::Ideal}}},
        {"svi.sv806",
         "SV-806 80-column card character ROM (4K, English)",
         false,
         {{"ed45cb0e9bd18a9d7bd74f87e620f016a7ae840f", 4096, "sv806.ic27", S::Ideal}}},
        {"svi.sv806se",
         "SV-806 80-column card character ROM (4K, Swedish)",
         false,
         {{"3f16d5513ad35692488ae7d864f660e76c6e8ed3", 4096, "sv806se.ic27", S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Svi>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> b{
        {"Key F1", "F1"},
        {"Key F2", "F2"},
        {"Key F3", "F3"},
        {"Key F4", "F4"},
        {"Key F5", "F5"},
        {"Key Print", "Page Up"},
        {"Key Esc", "Escape"},
        {"Key Backspace", "Backspace"},
        {"Key Tab", "Tab"},
        {"Key Ctrl", "Left Ctrl, Right Ctrl"},
        {"Key Caps", "CapsLock"},
        {"Key Shift", "Left Shift, Right Shift"},
        {"Key Graph", "Left Alt"},
        {"Key Code", "Right Alt"},
        {"Key Return", "Return"},
        {"Key Space", "Space"},
        {"Key Minus", "-"},
        {"Key Equals", "="},
        {"Key Backslash", "\\"},
        {"Key Left Bracket", "["},
        {"Key Right Bracket", "]"},
        {"Key Colon", ";"},
        {"Key Quote", "'"},
        {"Key Comma", ","},
        {"Key Period", "."},
        {"Key Slash", "/"},
        {"Key Home", "Home"},
        {"Key Ins", "Insert"},
        {"Key Del", "Delete"},
        {"Key Select", "End"},
        {"Key Stop", "Page Down"},
        {"Key Left", "Left"},
        {"Key Right", "Right"},
        {"Key Up", "Up"},
        {"Key Down", "Down"},
        {"Key Pad *", "Keypad *"},
        {"Key Pad +", "Keypad +"},
        {"Key Pad /", "Keypad /"},
        {"Key Pad -", "Keypad -"},
        {"Key Pad ,", "Keypad ."},
        {"Key Pad Enter", "Keypad Enter"},
    };
    for (char c = '0'; c <= '9'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
      b[std::string("Key Pad ") + c] = std::string("Keypad ") + c;
    }
    for (char c = 'A'; c <= 'Z'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
    }
    for (int p = 1; p <= 2; ++p) {
      const auto pad = "Pad" + std::to_string(p) + " ";
      const auto n = "P" + std::to_string(p) + " ";
      b[n + "Up"] = pad + "Up, " + pad + "LStickUp";
      b[n + "Down"] = pad + "Down, " + pad + "LStickDown";
      b[n + "Left"] = pad + "Left, " + pad + "LStickLeft";
      b[n + "Right"] = pad + "Right, " + pad + "LStickRight";
      b[n + "B1"] = pad + "A";
    }
    return b;
  }
};

} // namespace

const emu::CoreFactory& svi_factory() {
  static const SviFactory factory;
  return factory;
}

} // namespace vitrine::cores
