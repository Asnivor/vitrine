// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/mame/sega/sg1000.cpp, src/devices/bus/sg1000_exp/sk1100.cpp and
// src/lib/formats/sc3000_bit.cpp (the machine's memory and I/O maps, the SK-1100 keyboard, the .bit tape)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The Sega SC-3000, SC-3000H, SG-1000 and SG-1000 II, Vitrine's own. Written from the machines' service data
// and MAME's references above for the wiring and the cartridge boards. See docs/sc3000.md.
//
// The machine: a Z80 at 3.579545 MHz (the 10.738635 MHz crystal / 3) with a TMS9918A (60 Hz) or TMS9929A
// (50 Hz, the export SC-3000) on the crystal / 2 (5.369 MHz dots) with 16K of VRAM, its interrupt on the Z80's
// /INT; an SN76489A on the CPU clock with its three tones and noise; the cartridge in the slot at &0000-&BFFF;
// 1K of RAM on the SG-1000 or 2K on the SC-3000 (at &C000, mirrored to &FFFF). The SC-3000 has the SK-1100
// built in: an 8255 PPI reading the keyboard (port C's low three bits select the row; row 7 lets the joysticks
// read on the same ports) and the cassette's data in and out (port B bit 7 in, port C bit 4 out). The SC-3000's
// I/O decoding uses the port address's bits as chip selects; the SG-1000's maps three fixed ranges.

#include "cores/sc3000/sc3000.h"

#include "common/hash.h"
#include "cores/sc3000/cartridge.h"
#include "cores/sc3000/keyboard.h"
#include "cores/sc3000/multivision.h"
#include "cores/sc3000/sf7000.h"
#include "cores/sc3000/tape.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/printer/serial_printer/serial_printer.h"
#include "devices/sound/sn76489/sn76489.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/tms9918/tms9918.h"
#include "devices/video/tv_decoder/tv_decoder.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;
using namespace sc3000;
using devices::Tms9918;

// The 10.738635 MHz crystal: the CPU is its /3 (3.579545 MHz), the VDP's dots its /2 (5.3693175 MHz).
constexpr int kCpuHz = 3'579'545;
constexpr std::uint32_t kPrinterBaud = 4750; // BASIC's own delays: 753 cycles a bit
constexpr double kCpuHzExact = 3'579'545.0;
constexpr std::uint64_t kMasterNum = 21'477'270; // 2 x the crystal, the VDP's dots are /4
constexpr std::int64_t kDotsPerCycleNum = 3, kDotsPerCycleDen = 2;
constexpr std::int64_t dot_of(std::int64_t cycle) { return cycle * kDotsPerCycleNum / kDotsPerCycleDen; }
constexpr std::int64_t cycle_of(std::int64_t dot) {
  return (dot * kDotsPerCycleDen + kDotsPerCycleNum - 1) / kDotsPerCycleNum; // the first cycle at or after
}

enum class Model : std::uint8_t { Sc3000, Sc3000Pal, Sg1000, Sg1000II };

struct Machine {
  bool pal = false;
  bool keyboard = true;  // the SK-1100 built in (the SC-3000 and SC-3000H)
  bool sc3000_io = true; // the SC-3000's address-bit I/O decoding (also the SG-1000 II's board)
  bool sg1000 = false;   // the original console (1K of RAM)
  std::size_t ram_size = 0x800;
  bool multivision = false; // Tsukuda's consoles: a game in ROM, keys on the case, ports of their own
  int sticks = 2;
};

Machine machine_of(const std::string& model) {
  if (model == "SC-3000PAL") {
    return {true, true, true, false, 0x800};
  }
  if (model == "SG-1000") {
    return {false, false, false, true, 0x400};
  }
  if (model == "SG-1000II") {
    return {false, false, true, false, 0x800};
  }
  if (model == "FG-1000" || model == "FG-2000") {
    return {false, false, false, false, 0x800, true, model == "FG-1000" ? 1 : 2};
  }
  return {false, true, true, false, 0x800};
}

constexpr const char* kMultivisionRom = "sc3000.multivision";
constexpr std::size_t kMultivisionRomSize = 0x4000;

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model",
               "The machine. The SC-3000 and SC-3000H (the same computer, with a different keyboard mechanism; "
               "NTSC in Japan and PAL for the export machines sold by Yeno, John Sands and Grandstand), or the "
               "consoles without the keyboard: the SG-1000 (1K of RAM) and SG-1000 II (the SC-3000's board, 2K). "
               "All take the same cartridges; BASIC is a cartridge. Tsukuda's Othello Multivision has Othello "
               "built in and keys for its board; the FG-2000 also has a socket for a second joystick.",
               "SC-3000",
               {{"SC-3000", "SC-3000 / SC-3000H (NTSC)"},
                {"SC-3000PAL", "SC-3000 / SC-3000H (PAL)"},
                {"SG-1000", "SG-1000"},
                {"SG-1000II", "SG-1000 II"},
                {"FG-1000", "Othello Multivision FG-1000"},
                {"FG-2000", "Othello Multivision FG-2000"}});
    s.add_enum("cartridge", "Cartridge mapper",
               "How the cartridge in the slot uses its memory. Automatic recognises the standard boards: plain "
               "ROMs, SC-3000 BASIC Level III and the Music Editor (32K ROM with 32K RAM at &8000), the Othello "
               "cartridge (RAM at &8000) and Terebi Oekaki. Pick one for a RAM cartridge or a board it gets "
               "wrong.",
               "Automatic",
               {{"Automatic", "Automatic (from the image)"},
                {"Plain", "Plain ROM"},
                {"BasicL3", "SC-3000 BASIC Level III (32K ROM + 32K RAM)"},
                {"MusicEditor", "Sega Music Editor (32K ROM + 32K RAM)"},
                {"Ram4K", "4K RAM cartridge"},
                {"Ram8K", "8K RAM cartridge"},
                {"Ram32K", "32K RAM cartridge"},
                {"Othello", "Othello (RAM at &8000)"},
                {"TerebiOekaki", "Terebi Oekaki"}});
    s.add_enum("vdp_timing", "VDP access timing",
               "How the video chip serves the CPU's VRAM reads and writes. Real: at its own access slots, so a "
               "program that writes faster than the chip allows loses bytes, as on the machine. Ideal: every "
               "access at once, as most emulators do.",
               "Real", {{"Real", "Real (the chip's access slots)"}, {"Ideal", "Ideal (at once)"}});
    s.add_bool("accelerate_loaders", "Accelerate loaders",
               "While BASIC's tape routine waits for the signal's next edge, the tape is moved on to just before "
               "it: every bit is still read from the signal, in a fraction of the time. Off, it loads in real "
               "time.",
               true);
    s.add_bool("sf7000", "SF-7000 disk unit",
               "Fits Sega's SF-7000 Super Control Station in the cartridge slot: 64K of RAM, its 8K IPL ROM "
               "(sc3000.sf7000 from the firmware manager) and a 3\" single-sided disk drive (.sf7 disks). It "
               "replaces the cartridge slot; without the IPL ROM the core can't start with it fitted.", false);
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
               "The picture as the VDP's colours (clean), or as a TV shows the composite signal (its luminance "
               "and colour on the subcarrier, decoded through the TV's filters: colour smears a little and fine "
               "detail fringes).",
               "Clean", {{"Clean", "Clean"}, {"Composite", "Composite (a TV)"}});
    s.add_int("sound_volume", "Sound volume", "The SN76489A's volume.", 75, 0, 100);
    for (int ch = 0; ch < 4; ++ch) {
      const auto n = std::to_string(ch);
      const auto name = ch < 3 ? "Tone " + std::to_string(ch + 1) : std::string("Noise");
      s.add_int("gain_" + n, name + " level", name + "'s level in the mix, in percent.", 100, 0, 200);
    }
    return s;
  }();
  return schema;
}

class Sc3000;

struct Link {
  Sc3000* m;
  std::uint8_t FetchMemory(std::uint16_t a);
  std::uint8_t ReadMemory(std::uint16_t a);
  void WriteMemory(std::uint16_t a, std::uint8_t v);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t v);
  std::uint8_t FetchDB() { return 0xFF; } // (nothing drives the bus: IM 1)
  void OnExecFetch(std::uint16_t a);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

constexpr const char* kStick[] = {"Up", "Down", "Left", "Right", "B1", "B2"};

class Sc3000 final : public Core,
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
  friend class devices::Ppi8255<Sc3000>;

public:
  explicit Sc3000(const CoreCreateParams& params)
      : machine_(machine_of(params.sync_settings.get_string("model"))), cpu_(Link{this}), ppi_(*this),
        vdp_(machine_.pal ? Tms9918::Model::Tms9929A : Tms9918::Model::Tms9918A, 16384),
        tape_link_{[this] {
          TapeLink l;
          l.m = this;
          return l;
        }()},
        deck_(tape_link_, kCpuHzExact / 3'500'000.0),
        controller_def_(machine_.keyboard      ? "SC-3000 Controller"
                        : machine_.multivision ? "Othello Multivision Controller"
                        : machine_.sg1000  ? "SG-1000 Controller"
                                           : "SG-1000 II Controller") {
    const auto& sync = params.sync_settings;
    ram_.assign(machine_.ram_size, 0);
    ram_mask_ = static_cast<std::uint32_t>(ram_.size() - 1);
    const std::string& cart_choice = sync.get_string("cartridge");
    cart_auto_ = cart_choice == "Automatic";
    cart_forced_ = mapper_from_key(cart_choice);
    if (sync.get_bool("sf7000")) {
      if (!machine_.sc3000_io) {
        throw std::runtime_error("The SF-7000 needs an SC-3000 or SG-1000 II board");
      }
      const auto ipl = params.firmware ? params.firmware("sc3000.sf7000") : std::nullopt;
      if (!ipl || ipl->size() != 0x2000) {
        throw std::runtime_error("The SF-7000 needs its IPL ROM (sc3000.sf7000, 8K): see the firmware manager.");
      }
      sf7000_ = std::make_unique<Sf7000>(*ipl, kCpuHz);
    }
    if (machine_.multivision) {
      auto rom = params.firmware ? params.firmware(kMultivisionRom) : std::nullopt;
      if (!rom || rom->size() != kMultivisionRomSize) {
        throw std::runtime_error("The Othello Multivision needs its ROM (sc3000.multivision, 16K): see the firmware "
                                 "manager. Without it, its cartridges run on the SG-1000 II.");
      }
      multivision_rom_ = std::move(*rom);
      multivision_keyboard_ = std::make_unique<MatrixKeyboard>(controller_def_, multivision_keys());
    }
    vdp_.set_ideal_timing(sync.get_string("vdp_timing") == "Ideal");
    accelerate_ = sync.get_bool("accelerate_loaders");

    sn_.set_variant(0x0009, 16, false); // Sega's SN76489A: 16-bit noise LFSR, taps 0 and 3
    sn_.set_volume(75);
    synth_.set_rates(kCpuHzExact, kAudioSampleRate);

    if (machine_.keyboard) {
      keyboard_ = std::make_unique<Keyboard>(controller_def_, machine_.pal ? Layout::Export : Layout::Japanese);
    }
    for (std::size_t p = 0; p < static_cast<std::size_t>(machine_.sticks); ++p) {
      for (std::size_t b = 0; b < 6; ++b) {
        stick_index_[p][b] = controller_def_.add_button("P" + std::to_string(p + 1) + " " + kStick[b],
                                                        "Joystick (port " + std::to_string(p + 1) + ")");
      }
    }
    if (machine_.keyboard) {
      for (const char* t :
           {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"}) {
        tape_buttons_.push_back(static_cast<std::uint32_t>(controller_def_.add_button(t, "Tape")));
      }
    }
    if (!machine_.multivision) {
      btn_nmi_ = machine_.keyboard ? controller_def_.add_button("Key Reset", "Keyboard")
                                   : controller_def_.add_button("Pause", "Console");
    }
    btn_reset_ = controller_def_.add_button("Reset", "Power");
    btn_power_ = controller_def_.add_button("Power", "Power");

    if (sf7000_) {
      media_slots_.push_back({"disk", "SF-7000 disk", devices::with_flux_extensions({"sf7"})});
    } else {
      media_slots_.push_back({"cartridge", "Cartridge", {"rom", "bin", "sg"}});
    }
    if (machine_.keyboard) {
      media_slots_.push_back({"tape", "Tape", {"bit", "wav", "csw"}});
    }
    find_tape_loops();
    put_settings(params.settings);
    power_on();
  }

  // ---- Core ----

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    chip_log_.clear();
    printer_.clear_printed();
    if (sf7000_) {
      sf7000_->printer().begin_frame();
    }
    const bool power = input.pressed(btn_power_), reset = input.pressed(btn_reset_);
    if (power && !power_held_) {
      power_on();
    } else if (!reset && reset_held_) {
      reset_machine();
    }
    power_held_ = power;
    reset_held_ = reset;
    cpu_.SetNonMaskableInterrupt(btn_nmi_ && input.pressed(*btn_nmi_));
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
        cpu_.TotalExecutedCycles = std::min<std::int64_t>(frame_end, next_sync_ - frame_base_);
        continue;
      }
      cpu_.ExecuteOne();
    }
    sync();
    if (sf7000_) {
      sf7000_->catch_up(now());
    }
    sn_catch_up(now());
    const auto cycles = static_cast<std::uint32_t>(frame_end);
    vdp_.run_to(vdp_frame_end_);
    if (composite_ && flags.render_video) {
      decode_tv();
    }
    printer_.advance(now());
    cpu_.TotalExecutedCycles -= frame_end;
    frame_base_ += frame_end;
    sn_cycle_ -= frame_end;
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

  [[nodiscard]] VideoView video() const override {
    const int w = Tms9918::kVisibleWidth, h = vdp_.visible_lines();
    const auto* pixels = composite_ && !decoded_.empty() ? decoded_.data() : vdp_.pixels();
    return {pixels, w, h, w, machine_.pal ? w * 206 / 75 : w * 16 / 7, h * 2};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{kMasterNum, 4 * static_cast<std::uint64_t>(vdp_.frame_dots())};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void put_settings(const SettingsValues& s) override {
    composite_ = s.get_string("signal") == "Composite";
    if (composite_) {
      devices::TvDecoder::Params p;
      p.standard = machine_.pal ? devices::TvDecoder::Standard::Pal : devices::TvDecoder::Standard::Ntsc;
      p.subcarrier_num = machine_.pal ? 33 : 2;
      p.subcarrier_den = machine_.pal ? 40 : 3;
      p.pixel_hz = kCpuHzExact * 1.5;
      p.luma_hz = machine_.pal ? 3'000'000.0 : 2'800'000.0;
      p.chroma_hz = 800'000.0;
      p.delay_line = machine_.pal;
      p.chroma_scale = 1.0f;
      decoder_.set_params(p);
      const auto size =
          static_cast<std::size_t>(Tms9918::kVisibleWidth) * static_cast<std::size_t>(vdp_.visible_lines());
      sig_y_.resize(size);
      sig_u_.resize(size);
      sig_v_.resize(size);
      decoded_.resize(size);
    }
    const auto& p = s.get_string("palette");
    vdp_.set_palette(p == "Memu"         ? Tms9918::Palette::Memu
                     : p == "Monochrome" ? Tms9918::Palette::Monochrome
                                         : Tms9918::Palette::Datasheet);
    sn_.set_volume(static_cast<int>(s.get_int("sound_volume")));
    for (int ch = 0; ch < 4; ++ch) {
      sn_.set_channel_gain(ch, static_cast<int>(s.get_int("gain_" + std::to_string(ch))));
    }
  }

  void sync_state(StateArchive& ar) override {
    ar.section("sc3000", 2, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.section("machine", 1, [&] {
        ar.sync("frame_base", frame_base_);
        ar.sync("vdp_frame_end", vdp_frame_end_);
        ar.sync("keylatch", keylatch_);
        ar.sync("tape_out", tape_out_);
        ar.sync("sound_latch", sound_latch_);
        ar.sync("sn_write", sn_write_);
        ar.sync("sn_cycle", sn_cycle_);
        ar.sync("power_held", power_held_);
        ar.sync("reset_held", reset_held_);
        ar.sync_array("tape_held", std::span(tape_held_));
        ar.sync_array("stick", std::span(stick_));
        ar.sync_array("ram", std::span(ram_));
        ar.sync("timer_loop", timer_loop_);
        ar.sync("window_loop", window_loop_);
      });
      ppi_.sync_state(ar);
      if (sf7000_) {
        ar.section("sf7000", 1, [&] {
          sf7000_->sync_state(ar);
          sf_disks_.sync_state(ar, "sc3000/disk");
          if (ar.is_reading() && sf_disks_.current() != in_sf_drive_) {
            load_sf_drive();
          }
          for (auto& e : sf_disks_.entries()) {
            e.value->sync_writes(ar);
          }
        });
      }
      ar.section("cartridge", 1, [&] { cart_.sync_state(ar); });
      ar.section("tape", 1, [&] {
        tapes_.sync_state(ar, "sc3000/tape");
        if (ar.is_reading() && tapes_.current() != in_deck_) {
          load_tape();
        }
        deck_.sync_state(ar);
      });
      cpu_.sync_state(ar);
      vdp_.sync_state(ar);
      sn_.sync_state(ar);
      synth_.sync_state(ar);
      if (ar.section_version() >= 2) {
        printer_.sync_state(ar);
      }
    });
    if (ar.is_reading()) {
      next_sync_ = now();
    }
  }

  // ---- the memory bus ----

  [[nodiscard]] std::uint8_t read(std::uint16_t address) const {
    if (sf7000_) {
      return sf7000_->read_cpu(address);
    }
    if (address < 0xC000) {
      if (cart_.loaded()) {
        return cart_.read_low(address);
      }
      if (address < multivision_rom_.size()) {
        return multivision_rom_[address];
      }
      // The empty cartridge slot: the floating bus reads &C9 (RET), so a machine without a cartridge idles
      // rather than pushing return addresses on an uninitialised stack with RST 38h.
      return 0xC9;
    }
    if (cart_.loaded() && cart_.maps_upper_ram()) {
      return cart_.read_upper(address);
    }
    return ram_[static_cast<std::size_t>(address) & ram_mask_];
  }
  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t address) const { return read(address); }

  void write(std::uint16_t address, std::uint8_t value) {
    if (ram_access_hook_) [[unlikely]] {
      ram_access_hook_(address, true);
    }
    if (sf7000_) {
      sf7000_->write_cpu(address, value);
      return;
    }
    if (address < 0xC000) {
      if (cart_.loaded()) {
        cart_.write_low(address, value);
      }
      return;
    }
    if (cart_.loaded() && cart_.maps_upper_ram()) {
      cart_.write_upper(address, value);
      return;
    }
    ram_[static_cast<std::size_t>(address) & ram_mask_] = value;
  }

  // ---- the I/O ports ----

  [[nodiscard]] std::uint8_t vdp_read(int port, std::int64_t t) {
    const auto v = port == 0 ? vdp_.read_data(dot_of(t)) : vdp_.read_status(dot_of(t));
    next_sync_ = t;
    return v;
  }
  void vdp_write(int port, std::uint8_t value, std::int64_t t) {
    if (port == 0) {
      vdp_.write_data(value, dot_of(t));
    } else {
      vdp_.write_control(value, dot_of(t));
    }
    next_sync_ = t;
  }

  [[nodiscard]] std::uint8_t peripheral_read(int offset) {
    if (machine_.keyboard && keylatch_ != 7) {
      return static_cast<std::uint8_t>(ppi_.read(offset & 3));
    }
    polled_ = true;
    const std::uint8_t p1 = stick_[0];
    const std::uint8_t p2 = stick_[1];
    if ((offset & 1) != 0) {
      std::uint8_t high = 0xF0;
      if (machine_.keyboard) {
        high = static_cast<std::uint8_t>(0x70 | (tape_line() ? 0x80 : 0));
      }
      return static_cast<std::uint8_t>(((p2 >> 2) & 0x0F) | high);
    }
    return static_cast<std::uint8_t>((p1 & 0x3F) | ((p2 & 0x03) << 6));
  }

  void peripheral_write(int offset, std::uint8_t value) {
    if (!machine_.keyboard) {
      return;
    }
    ppi_.write(offset & 3, value);
    if ((offset & 3) == 3) {
      update_ppi_outputs(ppi_.port_c_latch());
    }
  }

  [[nodiscard]] std::uint8_t in(std::uint16_t port) {
    const auto t = now();
    const auto p = static_cast<std::uint8_t>(port & 0xFF);
    if (machine_.sc3000_io) {
      std::uint8_t data = 0xFF;
      if (sf7000_) {
        sf7000_->catch_up(t);
        data = sf7000_->read_io(p);
      }
      if ((p & 0x40) == 0) {
        data = static_cast<std::uint8_t>(data & vdp_read(p & 1, t));
      }
      if ((p & 0x20) == 0) {
        data = static_cast<std::uint8_t>(data & peripheral_read(p & 3));
      }
      return data;
    }
    if ((p & 0xC0) == 0x80) {
      return vdp_read(p & 1, t);
    }
    if (machine_.multivision && p >= 0xC0) {
      polled_ = true;
      return multivision_port(*multivision_keyboard_, stick_[0], stick_[1], p);
    }
    if (p >= 0xDC && p <= 0xDF) {
      return peripheral_read(p & 3);
    }
    return 0xFF;
  }

  void out(std::uint16_t port, std::uint8_t value) {
    if (port_write_hook_) [[unlikely]] {
      port_write_hook_(port, value);
    }
    const auto t = now();
    const auto p = static_cast<std::uint8_t>(port & 0xFF);
    if (machine_.sc3000_io) {
      if (sf7000_) {
        sf7000_->catch_up(t);
        sf7000_->write_io(p, value);
      }
      if ((p & 0x80) == 0) {
        psg_write(value, t);
      }
      if ((p & 0x40) == 0) {
        vdp_write(p & 1, value, t);
      }
      if ((p & 0x20) == 0) {
        peripheral_write(p & 3, value);
      }
      return;
    }
    if ((p & 0xC0) == 0x40) {
      psg_write(value, t);
    } else if ((p & 0xC0) == 0x80) {
      vdp_write(p & 1, value, t);
    } else if (p >= 0xDC && p <= 0xDF) {
      peripheral_write(p & 3, value);
    }
  }

  // ---- the SN76489A ----

  void psg_write(std::uint8_t value, std::int64_t t) {
    sn_catch_up(t);
    sound_latch_ = value;
    sn_write_ = true;
  }

  // The chip's clock is the CPU's / 16: one tick every 16 T-states, on which a latched byte is taken.
  void sn_catch_up(std::int64_t t) {
    while (frame_base_ + sn_cycle_ + 16 <= t) {
      sn_cycle_ += 16;
      const auto at = static_cast<std::uint32_t>(std::max<std::int64_t>(sn_cycle_, 0));
      if (sn_write_ && chip_logging_ && chip_log_.size() < chip_log_.capacity()) {
        chip_log_.push_back({at, SoundChipLog::Kind::Sn76489, 0, sound_latch_});
      }
      sn_.tick(sn_write_, sound_latch_, synth_, at);
      sn_write_ = false;
    }
  }

  // ---- the SK-1100's PPI (Ppi8255's listener) ----

  void update_ppi_outputs(int latch) {
    keylatch_ = static_cast<std::uint8_t>(latch & 0x07);
    const bool out = (latch & 0x10) != 0;
    if (out != tape_out_) {
      tape_out_ = out;
      deck_.record_level(out, now());
    }
    printer_.line(now(), (latch & 0x20) == 0); // the socket's data line, upside down
  }

  // ---- Printer: the one on the keyboard's socket, or the SF-7000's ----
  [[nodiscard]] std::span<const std::uint8_t> printed() const override {
    return sf7000_ && printer_.printed().empty() ? sf7000_->printer().printed() : std::span(printer_.printed());
  }
  void ppi_port_a_output(int) {}
  int ppi_port_a_input() {
    polled_ = true;
    return keyboard_ ? keyboard_->port_a(keylatch_) : 0xFF;
  }
  int ppi_port_b_input() {
    polled_ = true;
    std::uint8_t data = keyboard_ ? keyboard_->port_b(keylatch_) : 0x0F;
    data = static_cast<std::uint8_t>(data | 0x10); // /CONT from the cartridge slot, pulled high
    data = static_cast<std::uint8_t>(data | 0x20); // /FAULT from the printer's socket
    // Bit 6 is the printer's BUSY, and ours never is.
    if (tape_line()) {
      data = static_cast<std::uint8_t>(data | 0x80);
    }
    return data;
  }
  void ppi_port_c_output(int latch, bool, bool) { update_ppi_outputs(latch); }
  int ppi_port_c_pins() { return 0xFF; }

  [[nodiscard]] bool tape_line() {
    if (!machine_.keyboard || !deck_.playing()) {
      return false;
    }
    return deck_.ear_bit(now());
  }

  // ---- the TV's decoder (cosmetic) ----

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
    const double ratio = machine_.pal ? 33.0 / 40.0 : 2.0 / 3.0;
    const double per_line = std::fmod(Tms9918::kLineDots * ratio, 1.0);
    const double per_frame = std::fmod(per_line * vdp_.lines(), 1.0);
    const double phase0 = std::fmod(per_frame * static_cast<double>(counters_.frame % 1024), 1.0);
    decoder_.decode(sig_y_.data(), sig_u_.data(), sig_v_.data(), w, h, w, phase0, per_line,
                    (counters_.frame & 1) != 0, decoded_.data(), w);
  }

  // ---- the devices' clocks ----

  void sync() {
    const auto t = now();
    vdp_.run_to(dot_of(t));
    cpu_.FlagI = vdp_.interrupt();
    next_sync_ = std::max(cycle_of(vdp_.next_event()), t + 1);
  }

  // ---- the keyboard, joysticks and tape controls ----

  void read_controls(const InputFrame& input) {
    if (keyboard_) {
      keyboard_->sample(input);
    }
    if (multivision_keyboard_) {
      multivision_keyboard_->sample(input);
    }
    for (std::size_t p = 0; p < static_cast<std::size_t>(machine_.sticks); ++p) {
      std::uint8_t v = 0xFF;
      for (std::size_t b = 0; b < 6; ++b) {
        if (input.pressed(stick_index_[p][b])) {
          v = static_cast<std::uint8_t>(v & ~(1u << b));
        }
      }
      stick_[p] = v;
    }
  }

  // ---- the tape ----

  struct TapeLink final : devices::TapeHost {
    Sc3000* m = nullptr;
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

  // ---- loader acceleration: BASIC's tape-read timing loops (found in the cartridge ROM) ----

  // BASIC's edge timer (3AE5 in Level III, 3995 in Level II):
  //   LD C,0 : IN A,(DD) : AND 80h : INC C : XOR D : JP Z,loop : XOR D : LD D,A : RET
  // It counts passes (36 T-states each) until port DD's bit 7 (the cassette input) changes. Each pass is
  // found by its bytes, so another BASIC's copy is found where it is.
  void find_tape_loops() {
    timer_loop_ = -1;
    static constexpr std::uint8_t kPattern[] = {0x0E, 0x00, 0xDB, 0xDD, 0xE6, 0x80, 0x0C, 0xAA, 0xCA};
    const auto rom = cart_.rom();
    for (std::size_t i = 0; i + 14 <= rom.size(); ++i) {
      bool match = true;
      for (std::size_t k = 0; k < sizeof(kPattern); ++k) {
        if (rom[i + k] != kPattern[k]) {
          match = false;
          break;
        }
      }
      if (!match || rom[i + 11] != 0xAA || rom[i + 12] != 0x57 || rom[i + 13] != 0xC9) {
        continue;
      }
      const auto target = static_cast<std::uint16_t>(rom[i + 9] | (rom[i + 10] << 8));
      if (target == static_cast<std::uint16_t>(i + 2)) {
        timer_loop_ = static_cast<int>(target);
        return;
      }
    }
  }

  void on_exec_fetch(std::uint16_t a) {
    if (accelerate_ && deck_.playing() && a == timer_loop_) {
      accelerate();
    }
  }

  void step_r(int m1s) {
    auto& r = cpu_.Regs[Cpu::R];
    r = static_cast<std::uint16_t>((r & 0x80) | ((r + m1s) & 0x7F));
  }

  // While the timer waits for the next edge, the passes before it are made at once: C and R advance as they
  // would and the tape moves on by their time. The loop then meets the edge itself, with the count it would
  // have had in real time.
  static constexpr int kTimerPass = 36, kTimerMargin = 1;
  void accelerate() {
    const auto t = now();
    const bool level = deck_.ear_bit(t);
    const bool old = (cpu_.Regs[Cpu::D] & 0x80) != 0;
    if (level != old) {
      return; // (already at an edge: the first pass ends the loop)
    }
    const auto to_edge = deck_.cycles_to_next_edge(t);
    if (to_edge < 0) {
      return;
    }
    const auto passes = to_edge / kTimerPass - kTimerMargin;
    if (passes <= 0) {
      return;
    }
    cpu_.Regs[Cpu::C] = static_cast<std::uint16_t>((cpu_.Regs[Cpu::C] + passes) & 0xFF);
    step_r(static_cast<int>(passes) * 5);
    deck_.advance(t, passes * kTimerPass);
  }

  // ---- power and reset ----

  void power_on() {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});

    const auto cycles = cpu_.TotalExecutedCycles;
    cpu_.Reset();
    cpu_.TotalExecutedCycles = cycles;
    vdp_.power_on();
    sn_.reset(true);
    cart_.power_on();
    if (sf7000_) {
      sf7000_->power_on();
    }
    reset_machine();
  }

  void reset_machine() {
    cpu_.ResetLine();
    vdp_.reset();
    ppi_.reset();
    keylatch_ = 0;
    tape_out_ = false;
    stick_ = {0xFF, 0xFF};
    if (sf7000_) {
      sf7000_->reset(now());
    }
    next_sync_ = now();
  }

  // ---- MediaBay: the cartridge and the tape ----

  static constexpr std::size_t kCartSlot = 0, kTapeSlot = 1;

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  void load_sf_drive() {
    const auto* entry = sf_disks_.current_entry();
    if (sf7000_ != nullptr) {
      sf7000_->load_disk(entry != nullptr ? entry->value : nullptr);
    }
    in_sf_drive_ = sf_disks_.current();
  }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (sf7000_ && slot == kCartSlot) {
      std::shared_ptr<devices::FluxDisk> disk;
      try {
        disk = std::make_shared<devices::FluxDisk>(load_sf7(image));
      } catch (const devices::DiskFormatError& e) {
        throw std::runtime_error(e.what());
      }
      const auto hash = fnv1a64(std::as_bytes(std::span(image)));
      const auto index = sf_disks_.add(std::move(name), hash, std::move(disk));
      if (!sf_disks_.current()) {
        select(slot, index);
      }
      return index;
    }
    if (slot == kCartSlot) {
      const auto mapper = cart_auto_ ? guess_mapper(image) : cart_forced_;
      cart_.load(std::move(image), std::move(name), mapper);
      find_tape_loops();
      power_on();
      return 0;
    }
    if (slot == kTapeSlot && machine_.keyboard) {
      std::vector<devices::TapeBlock> blocks;
      try {
        blocks = sc3000::read_cassette(image);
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
    throw std::out_of_range("no such slot on this machine");
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (sf7000_ && slot == kCartSlot) {
      sf_disks_.set_current(index);
      load_sf_drive();
      return;
    }
    if (slot == kCartSlot) {
      if (!index && cart_.loaded()) {
        cart_.eject();
        find_tape_loops();
        power_on();
      }
      return;
    }
    if (slot != kTapeSlot || !machine_.keyboard) {
      return;
    }
    tapes_.set_current(index);
    load_tape();
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (sf7000_ && slot == kCartSlot) {
      if (sf_disks_.current() == index) {
        select(slot, std::nullopt);
      }
      sf_disks_.remove(index);
      in_sf_drive_ = sf_disks_.current();
      return;
    }
    if (slot == kCartSlot) {
      select(slot, std::nullopt);
      return;
    }
    if (slot != kTapeSlot || !machine_.keyboard) {
      return;
    }
    if (tapes_.current() == index) {
      select(slot, std::nullopt);
    }
    tapes_.remove(index);
    in_deck_ = tapes_.current();
  }

  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    if (sf7000_ && slot == kCartSlot) {
      return sf_disks_.names();
    }
    if (slot == kCartSlot) {
      return cart_.loaded() ? std::vector<std::string>{cart_.name()} : std::vector<std::string>{};
    }
    return slot == kTapeSlot && machine_.keyboard ? tapes_.names() : std::vector<std::string>{};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    if (sf7000_ && slot == kCartSlot) {
      return sf_disks_.current();
    }
    if (slot == kCartSlot) {
      return cart_.loaded() ? std::optional<std::size_t>(0) : std::nullopt;
    }
    return slot == kTapeSlot && machine_.keyboard ? tapes_.current() : std::nullopt;
  }
  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != kTapeSlot || !machine_.keyboard || position >= deck_.blocks().size()) {
      return false;
    }
    deck_.set_current_block(static_cast<int>(position));
    next_sync_ = now();
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == kTapeSlot && machine_.keyboard && deck_.loaded()
               ? std::optional<std::size_t>(static_cast<std::size_t>(deck_.current_block()))
               : std::nullopt;
  }
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    if (sf7000_ && slot == kCartSlot) {
      const auto* e = sf_disks_.current_entry();
      return e != nullptr ? std::optional<bool>(e->value->write_protected) : std::nullopt;
    }
    return std::nullopt;
  }
  bool set_write_protected(std::size_t slot, bool on) override {
    if (sf7000_ && slot == kCartSlot) {
      const auto* e = sf_disks_.current_entry();
      if (e == nullptr) {
        return false;
      }
      e->value->write_protected = on;
      return true;
    }
    return false;
  }
  // A flux dump's files, one for each track, make a disk together.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                                     std::span<const NamedFile> files) const override {
    return sf7000_ && slot == kCartSlot ? devices::merge_flux_streams(files) : std::nullopt;
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (sf7000_ && slot == kCartSlot) {
      if (index >= sf_disks_.entries().size() || !sf_disks_.entries()[index].value->has_writes()) {
        return std::nullopt;
      }
      const auto& disk = *sf_disks_.entries()[index].value;
      if (auto captured = devices::written_capture(disk, sf_disks_.entries()[index].name)) {
        return captured;
      }
      return devices::checked_disk(disk, sf7_from_flux(disk), "sf7", load_sf7);
    }
    if (slot != kTapeSlot || !machine_.keyboard || tapes_.current() != index || !deck_.has_recordings()) {
      return std::nullopt;
    }
    return Written{devices::write_csw(deck_.blocks()), "csw"};
  }

  // ---- OnScreenKeyboard ----

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override {
    if (multivision_keyboard_) {
      return multivision_keyboard_->layout();
    }
    return Keyboard::rows(machine_.pal ? Layout::Export : Layout::Japanese);
  }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"sc3000"}; }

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

  [[nodiscard]] bool light_on() const override {
    const bool disk = sf7000_ && (sf7000_->fdc().active() || sf7000_->drive().motor_on);
    return deck_.playing() || disk;
  }
  [[nodiscard]] std::string light_label() const override {
    return sf7000_ && (sf7000_->fdc().active() || sf7000_->drive().motor_on) ? "Disk" : "Tape";
  }

  // ---- DriveActivity and DiskInfo: the SF-7000's 3" single-sided drive ----

  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> out;
    if (sf7000_) {
      const auto& d = sf7000_->drive();
      DriveActivity::Drive a;
      a.kind = "3inch";
      a.motor = d.motor_on;
      a.disk = d.disk != nullptr;
      a.steps = d.steps_taken;
      a.step_ms = 12;
      out.push_back(a);
    }
    return out;
  }
  [[nodiscard]] int disk_drives() const override { return sf7000_ ? 1 : 0; }
  [[nodiscard]] DiskInfo::Live disk_live(int) const override {
    const auto& d = sf7000_->drive();
    return {d.current_cylinder(), d.motor_on};
  }
  [[nodiscard]] std::string drive_slot_id(int) const override { return sf7000_ ? "disk" : std::string(); }
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int drive) const override {
    if (!sf7000_ || drive != 0) {
      return std::nullopt;
    }
    const devices::FluxDisk* disk = sf7000_->drive().disk.get();
    if (disk == nullptr) {
      return std::nullopt;
    }
    if (disk != sf_report_disk_ || disk->changes() != sf_report_changes_) {
      sf_report_disk_ = disk;
      sf_report_changes_ = disk->changes();
      std::string name;
      if (const auto c = sf_disks_.current(); c && *c < sf_disks_.entries().size()) {
        name = sf_disks_.entries()[*c].name;
      }
      sf_report_ = devices::disk_info_report(devices::analyse_disk(*disk), std::move(name));
    }
    return sf_report_;
  }

  // ---- SoundChipLog ----

  [[nodiscard]] std::vector<SoundChipLog::Chip> sound_chips() const override {
    SoundChipLog::Chip c;
    c.kind = SoundChipLog::Kind::Sn76489;
    c.clock = kCpuHz;
    c.sn_feedback = 0x0009;
    c.sn_width = 16;
    c.sn_flags = 0;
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
    if (chip != SoundChipLog::Kind::Sn76489) {
      return {};
    }
    const auto b = sn_.restore_bytes();
    return {b.begin(), b.end()};
  }

  // ---- CartridgeInfo ----

  [[nodiscard]] std::optional<CartridgeInfo::Report> cartridge_report() const override {
    if (sf7000_) {
      CartridgeInfo::Report r;
      r.name = "SF-7000";
      r.type = "SF-7000 Super Control Station";
      r.ram = "64K";
      return r;
    }
    if (!cart_.loaded()) {
      return std::nullopt;
    }
    CartridgeInfo::Report r;
    r.name = cart_.name();
    r.type = mapper_name(cart_.mapper());
    r.rom = cart_.rom().empty() ? std::string() : std::to_string(cart_.rom().size()) + " bytes";
    r.ram = cart_.ram().empty() ? std::string() : std::to_string(cart_.ram().size() / 1024) + "K";
    return r;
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
            {"IM", static_cast<std::uint64_t>(c.InterruptMode()), 8},
            {"IFF1", c.IFF1() ? 1u : 0u, 1},
            {"IFF2", c.IFF2() ? 1u : 0u, 1},
            {"Key row", keylatch_, 8}};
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
    Sc3000* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      return m->peek_bus(static_cast<std::uint16_t>(a));
    }
    void poke(std::uint64_t a, std::uint8_t v) override { m->poke_bus(static_cast<std::uint16_t>(a), v); }
  };
  struct VdpRegsDomain final : MemoryDomain {
    const Sc3000* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "VDP Registers"; }
    [[nodiscard]] std::uint64_t size() const override { return 9; }
    [[nodiscard]] bool writable() const override { return false; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      return a < 8 ? m->vdp_.reg(static_cast<int>(a)) : m->vdp_.status();
    }
    void poke(std::uint64_t, std::uint8_t) override {}
  };
  struct CartRomDomain final : MemoryDomain {
    const Sc3000* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "Cartridge ROM"; }
    [[nodiscard]] std::uint64_t size() const override { return std::max<std::uint64_t>(1, m->cart_.rom().size()); }
    [[nodiscard]] bool writable() const override { return false; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      const auto rom = m->cart_.rom();
      return a < rom.size() ? rom[static_cast<std::size_t>(a)] : 0xFF;
    }
    void poke(std::uint64_t, std::uint8_t) override {}
  };
  struct CartRamDomain final : MemoryDomain {
    Sc3000* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "Cartridge RAM"; }
    [[nodiscard]] std::uint64_t size() const override { return std::max<std::uint64_t>(1, m->cart_.ram().size()); }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      const auto ram = m->cart_.ram();
      return a < ram.size() ? ram[static_cast<std::size_t>(a)] : 0xFF;
    }
    void poke(std::uint64_t a, std::uint8_t v) override {
      if (a < m->cart_.ram().size()) {
        m->cart_.write_low(static_cast<std::uint16_t>(0x8000 + a), v);
      }
    }
  };

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      ram_domain_.rebind(sf7000_ ? sf7000_->ram() : std::span<std::uint8_t>(ram_));
      vram_domain_.rebind(vdp_.vram());
      bus_domain_.m = this;
      vdp_regs_domain_.m = this;
      cart_rom_domain_.m = this;
      cart_ram_domain_.m = this;
      domain_ptrs_ = {&ram_domain_, &bus_domain_, &vram_domain_, &vdp_regs_domain_, &cart_rom_domain_,
                      &cart_ram_domain_};
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return domains()[0]; }

  void poke_bus(std::uint16_t address, std::uint8_t value) {
    if (sf7000_) {
      sf7000_->write_cpu(address, value);
      return;
    }
    if (address < 0xC000) {
      if (cart_.loaded()) {
        cart_.write_low(address, value);
      }
      return;
    }
    if (cart_.loaded() && cart_.maps_upper_ram()) {
      cart_.write_upper(address, value);
      return;
    }
    ram_[static_cast<std::size_t>(address) & ram_mask_] = value;
  }

protected:
  [[nodiscard]] void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains:
      return static_cast<MemoryDomains*>(this);
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(this);
    case ServiceId::OnScreenKeyboard:
      return machine_.keyboard || machine_.multivision ? static_cast<OnScreenKeyboard*>(this) : nullptr;
    case ServiceId::DriveLight:
      return (machine_.keyboard || sf7000_) ? static_cast<DriveLight*>(this) : nullptr;
    case ServiceId::TapeDeck:
      return machine_.keyboard ? static_cast<TapeDeckStatus*>(this) : nullptr;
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
      return sf7000_ ? static_cast<DriveActivity*>(this) : nullptr;
    case ServiceId::DiskInfo:
      return sf7000_ ? static_cast<DiskInfo*>(this) : nullptr;
    case ServiceId::Printer:
      return machine_.keyboard ? static_cast<Printer*>(this) : nullptr;
    default:
      return nullptr;
    }
  }

private:
  [[nodiscard]] std::int64_t now() const { return frame_base_ + cpu_.TotalExecutedCycles; }

  Machine machine_;
  Cpu cpu_;
  devices::Ppi8255<Sc3000> ppi_;
  devices::SerialPrinter printer_{kCpuHz, kPrinterBaud};
  Tms9918 vdp_;
  devices::Sn76489 sn_;
  devices::StereoSynth synth_;
  std::unique_ptr<Keyboard> keyboard_;
  std::unique_ptr<MatrixKeyboard> multivision_keyboard_;
  std::vector<std::uint8_t> multivision_rom_; // empty on the others
  Cartridge cart_;
  std::unique_ptr<Sf7000> sf7000_;
  MediaQueue<std::shared_ptr<devices::FluxDisk>> sf_disks_;
  std::optional<std::size_t> in_sf_drive_;
  mutable const devices::FluxDisk* sf_report_disk_ = nullptr;
  mutable std::uint64_t sf_report_changes_ = 0;
  mutable std::optional<DiskInfo::Report> sf_report_;
  bool cart_auto_ = true;
  Mapper cart_forced_ = Mapper::Plain;
  std::vector<std::uint8_t> ram_;
  std::uint32_t ram_mask_ = 0x7FF;
  std::uint8_t keylatch_ = 0;
  bool tape_out_ = false;
  bool accelerate_ = true;
  int timer_loop_ = -1, window_loop_ = -1;
  bool polled_ = false;
  bool power_held_ = false, reset_held_ = false;
  FrameCounters counters_;
  std::int64_t frame_base_ = 0;
  std::int64_t vdp_frame_end_ = 0;
  std::int64_t next_sync_ = 0;
  std::array<std::uint8_t, 2> stick_{0xFF, 0xFF};
  std::uint8_t sound_latch_ = 0;
  bool sn_write_ = false;
  std::int64_t sn_cycle_ = 0;
  std::vector<std::uint32_t> tape_buttons_;
  std::array<bool, 6> tape_held_{};

  TapeLink tape_link_;
  devices::TapeDeck deck_;
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::optional<std::size_t> in_deck_;

  ControllerDefinition controller_def_;
  std::array<std::array<std::size_t, 6>, 2> stick_index_{};
  std::size_t btn_reset_ = 0, btn_power_ = 0;
  std::optional<std::size_t> btn_nmi_; // the keyboard's RESET, or a console's Pause: neither resets anything

  // the TV's decoder (cosmetic)
  bool composite_ = false;
  devices::TvDecoder decoder_;
  std::vector<float> sig_y_, sig_u_, sig_v_;
  std::vector<std::uint32_t> decoded_;

  // sound chip logging (not state)
  bool chip_logging_ = false;
  std::vector<SoundChipLog::Write> chip_log_;
  std::uint32_t logged_cycles_ = 0;
  std::span<const std::int16_t> audio_;

  // debug hooks (not state)
  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool interrupt_taken_ = false;

  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain vram_domain_{"VRAM", {}};
  VdpRegsDomain vdp_regs_domain_;
  CartRomDomain cart_rom_domain_;
  CartRamDomain cart_ram_domain_;
  SystemBusDomain bus_domain_;
  std::vector<MemoryDomain*> domain_ptrs_;
  std::vector<MediaSlot> media_slots_;
};

std::uint8_t Link::FetchMemory(std::uint16_t a) { return m->read(a); }
std::uint8_t Link::ReadMemory(std::uint16_t a) {
  if (m->ram_access_hook_) [[unlikely]] {
    m->ram_access_hook_(a, false);
  }
  return m->read(a);
}
void Link::WriteMemory(std::uint16_t a, std::uint8_t v) { m->write(a, v); }
std::uint8_t Link::ReadHardware(std::uint16_t port) { return m->in(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t v) { m->out(port, v); }
void Link::OnExecFetch(std::uint16_t a) { m->on_exec_fetch(a); }

class Sc3000Factory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "Sega ");
    for (auto& preset : presets) { // not Sega's
      if (const auto at = preset.label.find("Othello"); at != std::string::npos) {
        preset.label = "Tsukuda " + preset.label.substr(at);
      }
    }
    presets.push_back({"sc3000-sf7000",
                       "Sega SC-3000 with the SF-7000",
                       "The SC-3000 (NTSC) with the SF-7000 disk unit.",
                       {{"model", emu::SettingValue(std::string("SC-3000"))}, {"sf7000", emu::SettingValue(true)}}});
    return presets;
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"sc3000",
                                "SC3000",
                                "Sega SC-3000",
                                "SC-3000",
                                "Vitrine contributors",
                                "The Sega SC-3000 and SC-3000H computers and the SG-1000 and SG-1000 II consoles: "
                                "cartridges (SC-3000 BASIC and the game library), the SK-1100 keyboard, joysticks, "
                                "TMS9918A/TMS9929A video, SN76489 sound and cassettes. With them the Othello Multivision, "
                                "Tsukuda's SG-1000 with Othello in it.",
                                "Sega", 1983};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 3.58 MHz", "Texas Instruments TMS9918A", "Texas Instruments SN76489A", "2K",
         "cartridge, cassette, 3-inch disk (NEC uPD765A)"},
        {"SC-3000PAL", "", "Texas Instruments TMS9929A", "", "", ""},
        {"SG-1000", "", "", "", "1K", "cartridge"},
        {"SG-1000II|FG-1000|FG-2000", "", "", "", "2K", "cartridge"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"sc3000.sf7000",
         "SF-7000 Super Control Station IPL ROM (8K; needed when the SF-7000 is fitted)",
         false,
         {{"77339a6db2593aadc638bed77b8e9bed5d9d87e3", 8192, "SF-7000 IPL ROM (ipl.rom)", S::Ideal}}},
        {kMultivisionRom,
         "Othello Multivision ROM (16K; needed for the FG-1000 and FG-2000)",
         false,
         {{"6d7c64dd60dee4a33061d3d3a7c2ed190d895cdb", kMultivisionRomSize, "Othello Multivision ROM (omvbios.bin)",
           S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Sc3000>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    auto b = Keyboard::default_bindings();
    b["Pause"] = "Space, Pad1 Start";
    for (int p = 1; p <= 2; ++p) {
      const auto pad = "Pad" + std::to_string(p) + " ";
      const auto n = "P" + std::to_string(p) + " ";
      b[n + "Up"] = pad + "Up, " + pad + "LStickUp";
      b[n + "Down"] = pad + "Down, " + pad + "LStickDown";
      b[n + "Left"] = pad + "Left, " + pad + "LStickLeft";
      b[n + "Right"] = pad + "Right, " + pad + "LStickRight";
      b[n + "B1"] = pad + "A";
      b[n + "B2"] = pad + "B";
    }
    return b;
  }
};

} // namespace

const emu::CoreFactory& sc3000_factory() {
  static const Sc3000Factory factory;
  return factory;
}

} // namespace vitrine::cores
