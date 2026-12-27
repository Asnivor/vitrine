// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME src/mame/coleco/adam.cpp, adam.h (memory banking, the master 6801's DMA, the MIOC, the
// controllers and the input map), src/devices/bus/adamnet/*.cpp (the ADAMnet devices), src/lib/formats/adam_cas.cpp
// (the Digital Data Pack waveform) and src/lib/formats/adam_dsk.cpp (the .dsk layout)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The Coleco Adam (see docs/adam.md): a Z80 at 3.579545 MHz with a TMS9928A, an SN76489A, 64K of RAM plus the
// 64K expansion, the MIOC memory switch, and the ADAMnet of 6801 microcontrollers at 1 MHz: the master (DMA
// into the Z80's RAM), the keyboard, the two-drive Digital Data Pack, the two WD2793 floppy controllers and
// the daisy-wheel printer. Without SmartWRITER the machine runs ColecoVision cartridges through the OS7
// (ColecoVision BIOS) in the game memory mode.

#include "cores/adam/adam.h"

#include "common/hash.h"
#include "cores/adam/disk.h"
#include "cores/adam/firmware.h"
#include "cores/adam/keyboard.h"
#include "devices/bus/adamnet/adamnet.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/sound/sn76489/sn76489.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/video/tms9918/tms9918.h"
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
using devices::AdamNet;
using devices::DdpImage;
using devices::FluxDisk;
using devices::Tms9918;

// The Z80 and the SN76489A run at 3.579545 MHz (the 7.159090 MHz crystal / 2); the 6801s at 1 MHz (4 MHz / 4).
constexpr int kCpuHz = 3'579'545;
constexpr double kCpuHzExact = 3'579'545.0;
constexpr std::uint64_t kMasterNum = 21'477'270; // 2 x the 10.738635 MHz VDP crystal, 4 x the dot rate
constexpr std::int64_t kFrameCycles = 59'736;    // 89604 VDP dots at 3 dots per 2 T-states
constexpr std::int64_t kNetClockNumerator = 3'579'545;
constexpr std::int64_t kNetClockDenominator = 1'000'000;

constexpr std::int64_t dot_of(std::int64_t cycle) { return cycle * 3 / 2; }
constexpr std::int64_t cycle_of(std::int64_t dot) { return (dot * 2 + 2) / 3; }

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("fdc", "Disk controller",
               "Which 6803 + WD2793 disk controller board each drive has (MAME's adam_fdc variants): the original "
               "160K single-sided 5.25\" controller, the 320K double-sided modification, or the 720K / 1.44M 3.5\" "
               "modifications. The controller ROM is resolved from the firmware manager.",
               "160K",
               {{"160K", "160K 5.25\" (Coleco adam_fdc)"},
                {"320K", "320K 5.25\" (320ta)"},
                {"720K", "720K 3.5\" (A720DIPI)"},
                {"720K FastPack", "720K 3.5\" (FastPack 720A(T))"},
                {"1.44M", "1.44M 3.5\" (Micro Innovations HD-DD)"}});
    s.add_bool("expansion_ram", "64K RAM expansion",
               "Fits the Adam's 64K RAM expansion card (MAME fits it in the right-hand expansion slot): the MIOC's "
               "memory switch can map either half of the address space to it.",
               true);
    s.add_enum("vdp_timing", "VDP access timing",
               "How the TMS9928A serves the CPU's VRAM accesses: Real at the chip's own slots (writes faster than "
               "the chip can take lose bytes, as on the machine) or Ideal at once.",
               "Real", {{"Real", "Real (the chip's access slots)"}, {"Ideal", "Ideal (at once)"}});
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("palette", "Palette", "The TMS9928A's colours: the TI data manual's levels, MEMU's or black and white.",
               "Datasheet",
               {{"Datasheet", "TMS9918A data manual"}, {"Memu", "MEMU"}, {"Monochrome", "Black and white"}});
    s.add_int("sound_volume", "Sound volume", "The SN76489A's volume.", 75, 0, 100);
    return s;
  }();
  return schema;
}

class AdamCore;

struct Link {
  AdamCore* m = nullptr;
  std::uint8_t FetchMemory(std::uint16_t a);
  std::uint8_t ReadMemory(std::uint16_t a);
  void WriteMemory(std::uint16_t a, std::uint8_t v);
  std::uint8_t ReadHardware(std::uint16_t p);
  void WriteHardware(std::uint16_t p, std::uint8_t v);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t a);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

struct Cartridge {
  std::vector<std::uint8_t> rom;
  std::string name;
};

class AdamCore final : public Core,
                       private MemoryDomains,
                       private MediaBay,
                       private OnScreenKeyboard,
                       private DriveLight,
                       private Debuggable,
                       private Disassembler,
                       private Tracer,
                       private ExecHooks,
                       private DriveActivity,
                       private DiskInfo,
                       private CartridgeInfo,
                       private SoundChipLog {
  friend struct Link;

public:
  explicit AdamCore(const CoreCreateParams& params)
      : controller_def_("Coleco Adam Controller"), ram_(0x10000, 0), xram_(0x10000, 0), net_(ram_),
        vdp_(Tms9918::Model::Tms9928A, 16384), cpu_(Link{this}) {
    const auto& sync = params.sync_settings;
    adam::Roms roms = adam::load_roms(params.firmware);
    const std::string& fdc_choice = sync.get_string("fdc");
    std::string fdc_id = "adam.fdc";
    if (fdc_choice == "320K") {
      fdc_id = "adam.fdc.320ta";
    } else if (fdc_choice == "720K") {
      fdc_id = "adam.fdc.a720dipi";
      fdc35_ = true;
      a720dipi_ = true;
    } else if (fdc_choice == "720K FastPack") {
      fdc_id = "adam.fdc.fp720at";
      fdc35_ = true;
    } else if (fdc_choice == "1.44M") {
      fdc_id = "adam.fdc.mihddd";
      fdc35_ = true;
    }
    if (fdc_id != "adam.fdc") {
      const auto alt = params.firmware ? params.firmware(fdc_id) : std::nullopt;
      if (!alt || alt->size() != 0x1000) {
        throw std::runtime_error("The selected disk controller firmware " + fdc_id +
                                 " is missing: see the firmware manager (docs/adam.md).");
      }
      std::copy(alt->begin(), alt->end(), roms.fdc.begin());
    }
    expansion_ram_ = sync.get_bool("expansion_ram");
    boot_rom_ = std::move(roms.boot);
    os7_rom_ = std::move(roms.os7);
    net_.set_roms(std::vector<std::uint8_t>(roms.master.begin(), roms.master.end()),
                  std::vector<std::uint8_t>(roms.keyboard.begin(), roms.keyboard.end()),
                  std::vector<std::uint8_t>(roms.ddp.begin(), roms.ddp.end()),
                  std::vector<std::uint8_t>(roms.fdc.begin(), roms.fdc.end()),
                  std::vector<std::uint8_t>(roms.printer.begin(), roms.printer.end()));
    for (int i = 0; i < 2; ++i) {
      auto& unit = net_.fdc(i);
      unit.drive.set_profile(fdc35_ ? devices::FloppyDriveProfile::kFloppy35 : devices::FloppyDriveProfile::kFloppy525);
      unit.a720dipi = a720dipi_;
    }
    vdp_.set_ideal_timing(sync.get_string("vdp_timing") == "Ideal");

    sn_.set_variant(0x0009, 16, false); // the SN76489A: 16-bit noise LFSR, taps 0 and 3, as the SC-3000's
    sn_.set_volume(75);
    synth_.set_rates(kCpuHzExact, kAudioSampleRate);

    build_controller();

    media_slots_.push_back({"cartridge", "Cartridge", {"col", "rom", "bin"}});
    media_slots_.push_back({"disk1", "Disk drive 1", devices::with_flux_extensions({"dsk"})});
    media_slots_.push_back({"disk2", "Disk drive 2", devices::with_flux_extensions({"dsk"})});
    media_slots_.push_back({"ddp1", "DDP drive 1", {"ddp"}});
    media_slots_.push_back({"ddp2", "DDP drive 2", {"ddp"}});

    put_settings(params.settings);
    power_on();
  }

  // ---- Core ----

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    chip_log_.clear();
    const bool power = input.pressed(btn_power_);
    if (power && !power_held_) {
      power_on();
    }
    power_held_ = power;
    const bool reset = input.pressed(btn_reset_);
    if (reset && !reset_held_) {
      reset_computer();
    }
    reset_held_ = reset;
    const bool cart_reset = input.pressed(btn_cart_reset_);
    if (cart_reset && !cart_reset_held_) {
      reset_cartridge();
    }
    cart_reset_held_ = cart_reset;

    read_controls(input);
    net_.clear_input_read();
    polled_ = false;

    while (cpu_.TotalExecutedCycles < kFrameCycles) {
      if (now() >= next_sync_) {
        sync();
      }
      // The 6801s run on the 1 MHz clock: the Z80's T-states accumulate into it.
      ++z80_total_cycles_;
      net_frac_ += kNetClockDenominator;
      if (net_frac_ >= kNetClockNumerator) {
        net_frac_ -= kNetClockNumerator;
        ++net_target_cycles_;
        net_.run_to(net_target_cycles_);
      }
      cpu_.ExecuteOne();
    }
    sn_catch_up(frame_base_ + kFrameCycles);
    vdp_.run_to(vdp_frame_end_);
    const auto cycles = static_cast<std::uint32_t>(kFrameCycles);
    cpu_.TotalExecutedCycles -= kFrameCycles;
    frame_base_ += kFrameCycles;
    sn_cycle_ -= kFrameCycles;
    vdp_frame_end_ += vdp_.frame_dots();
    audio_ = synth_.end_frame(cycles);
    if (!flags.render_audio) {
      audio_ = {};
    }
    polled_ = polled_ || net_.input_read();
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
    return {vdp_.pixels(), w, h, w, w * 16 / 7, h * 2, 2};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{kMasterNum, 4 * static_cast<std::uint64_t>(vdp_.frame_dots())};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void put_settings(const SettingsValues& s) override {
    const auto& p = s.get_string("palette");
    vdp_.set_palette(p == "Memu"         ? Tms9918::Palette::Memu
                     : p == "Monochrome" ? Tms9918::Palette::Monochrome
                                         : Tms9918::Palette::Datasheet);
    sn_.set_volume(static_cast<int>(s.get_int("sound_volume")));
  }

  void sync_state(StateArchive& ar) override {
    ar.section("adam", 1, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.section("machine", 1, [&] {
        ar.sync("mioc", mioc_);
        ar.sync("game", game_);
        ar.sync("joy_mode", joy_mode_);
        ar.sync("frame_base", frame_base_);
        ar.sync("vdp_frame_end", vdp_frame_end_);
        ar.sync("z80_total_cycles", z80_total_cycles_);
        ar.sync("net_frac", net_frac_);
        ar.sync("net_target_cycles", net_target_cycles_);
        ar.sync("power_held", power_held_);
        ar.sync("reset_held", reset_held_);
        ar.sync("cart_reset_held", cart_reset_held_);
        ar.sync("sound_latch", sound_latch_);
        ar.sync("sn_write", sn_write_);
        ar.sync("sn_cycle", sn_cycle_);
        ar.sync_array("joy", std::span(joy_));
        ar.sync_array("keypad", std::span(keypad_));
        ar.sync_array("fire2", std::span(fire2_));
        ar.sync_array("ram", std::span(ram_));
        ar.sync_array("xram", std::span(xram_));
        ar.sync_vector("cart_rom", cart_rom_);
      });
      cpu_.sync_state(ar);
      vdp_.sync_state(ar);
      sn_.sync_state(ar);
      synth_.sync_state(ar);
      net_.sync_state(ar);
      ar.section("media", 1, [&] {
        cart_media_.sync_state(ar, "adam/cartridge");
        for (int i = 0; i < 2; ++i) {
          disks_[static_cast<std::size_t>(i)].sync_state(ar, i == 0 ? "adam/disk1" : "adam/disk2");
          ddps_[static_cast<std::size_t>(i)].sync_state(ar, i == 0 ? "adam/ddp1" : "adam/ddp2");
        }
        for (auto& queue : disks_) {
          for (auto& entry : queue.entries()) {
            entry.value->sync_writes(ar);
          }
        }
        if (ar.is_reading()) {
          mount_all_media();
          next_sync_ = now();
        }
      });
    });
  }

  // ---- the memory bus (MAME's mreq_r / mreq_w) ----

  enum LoMode { kLoSmartWriter = 0, kLoInternalRam = 1, kLoRamExpansion = 2, kLoOs7InternalRam = 3 };
  enum HiMode { kHiInternalRam = 0, kHiRomExpansion = 1, kHiRamExpansion = 2, kHiCartridgeRom = 3 };

  struct Decode {
    bool cas1 = false;
    bool cas2 = false;
    bool boot = false;
    bool aux = false;
  };

  [[nodiscard]] Decode decode(std::uint16_t address) const {
    Decode d;
    if (address < 0x8000) {
      switch (mioc_ & 0x03) {
      case kLoSmartWriter:
        d.boot = true;
        break;
      case kLoInternalRam:
        d.cas1 = true;
        break;
      case kLoRamExpansion:
        d.cas2 = expansion_ram_;
        break;
      case kLoOs7InternalRam:
        if (address < 0x2000) {
          d.aux = true;
        } else {
          d.cas1 = true;
        }
        break;
      default:
        break;
      }
    } else {
      switch ((mioc_ >> 2) & 0x03) {
      case kHiInternalRam:
        d.cas1 = true;
        break;
      case kHiRomExpansion:
        break;
      case kHiRamExpansion:
        if (game_) {
          d.aux = true;
        } else {
          d.cas2 = expansion_ram_;
        }
        break;
      case kHiCartridgeRom:
        d.aux = true;
        break;
      default:
        break;
      }
    }
    return d;
  }

  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) const {
    const Decode d = decode(address);
    std::uint8_t data = 0xFF;
    if (d.cas1) {
      data = ram_[address];
    }
    if (d.cas2) {
      data = xram_[address];
    }
    if (d.boot) {
      const int eos = (net_.control_read() & 0x02) != 0 ? 1 : 0;
      if (address < 0x6000) {
        data = boot_rom_[address];
      } else {
        data = boot_rom_[static_cast<std::size_t>((eos << 13) + address)];
      }
    }
    if (d.aux) {
      const auto page = static_cast<unsigned>(address >> 13);
      if (page == 0) {
        data = os7_rom_[address & 0x1FFF];
      } else if (page >= 4) {
        const std::uint16_t offset = static_cast<std::uint16_t>(address & 0x7FFF);
        data = offset < cart_rom_.size() ? cart_rom_[offset] : std::uint8_t{0xFF};
      }
    }
    return data;
  }

  void write_memory(std::uint16_t address, std::uint8_t value) {
    bool cas1 = false;
    bool cas2 = false;
    if (address < 0x8000) {
      switch (mioc_ & 0x03) {
      case kLoInternalRam:
        cas1 = true;
        break;
      case kLoRamExpansion:
        cas2 = expansion_ram_;
        break;
      case kLoOs7InternalRam:
        if (address >= 0x2000) {
          cas1 = true;
        }
        break;
      default:
        break;
      }
    } else {
      switch ((mioc_ >> 2) & 0x03) {
      case kHiInternalRam:
        cas1 = true;
        break;
      case kHiRamExpansion:
        if (!game_) {
          cas2 = expansion_ram_;
        }
        break;
      default:
        break;
      }
    }
    if (cas1) {
      ram_[address] = value;
    }
    if (cas2) {
      xram_[address] = value;
    }
  }

  [[nodiscard]] bool is_ram(std::uint16_t address) const {
    const Decode d = decode(address);
    return d.cas1 || d.cas2;
  }

  // ---- the I/O ports ----

  [[nodiscard]] std::uint8_t in(std::uint16_t port) {
    const auto p = static_cast<std::uint8_t>(port & 0xFF);
    const auto t = now();
    switch ((p >> 5) & 0x07) {
    case 1:
      return net_.control_read();
    case 3:
      return static_cast<std::uint8_t>(mioc_ & 0x0F);
    case 5: {
      const std::uint8_t data = (p & 0x01) != 0 ? vdp_.read_status(dot_of(t)) : vdp_.read_data(dot_of(t));
      next_sync_ = t;
      return data;
    }
    case 7: {
      polled_ = true;
      const int player = (p & 0x02) != 0 ? 1 : 0;
      return static_cast<std::uint8_t>(read_joy(player) & 0x7F);
    }
    default:
      return 0;
    }
  }

  void out(std::uint16_t port, std::uint8_t value) {
    if (port_write_hook_) [[unlikely]] {
      port_write_hook_(port, value);
    }
    const auto p = static_cast<std::uint8_t>(port & 0xFF);
    const auto t = now();
    switch ((p >> 5) & 0x07) {
    case 1:
      net_.control_write(value);
      break;
    case 3:
      mioc_ = value;
      break;
    case 4:
      joy_mode_ = 0; // keypad mode
      break;
    case 5:
      if ((p & 0x01) != 0) {
        vdp_.write_control(value, dot_of(t));
      } else {
        vdp_.write_data(value, dot_of(t));
      }
      next_sync_ = t;
      break;
    case 6:
      joy_mode_ = 1; // joystick mode
      break;
    case 7:
      psg_write(value, t);
      break;
    default:
      break;
    }
  }

  // ---- the controllers ----

  [[nodiscard]] std::uint8_t read_joy(int player) const {
    const auto i = static_cast<std::size_t>(player & 1);
    if (joy_mode_ == 0) {
      // Keypad mode: bits 3-0 the key (AND of pressed keys), bit 6 the second fire button (active low).
      std::uint8_t data = static_cast<std::uint8_t>(0x30 | (keypad_[i] & 0x0F));
      data = static_cast<std::uint8_t>(data | (fire2_[i] ? 0x00 : 0x40));
      return data;
    }
    return joy_[i];
  }

  void read_controls(const InputFrame& input) {
    std::array<std::uint8_t, 13> rows{};
    adam::scan(input, key_buttons_, rows);
    net_.set_key_matrix(rows);
    static constexpr std::array<std::uint8_t, 12> kKeyCodes = {0x0a, 0x0d, 0x07, 0x0c, 0x02, 0x03,
                                                               0x0e, 0x05, 0x01, 0x0b, 0x06, 0x09};
    for (std::size_t p = 0; p < 2; ++p) {
      const auto& c = pads_[p];
      std::uint8_t joy = 0x7F;
      if (input.pressed(c.up)) {
        joy = static_cast<std::uint8_t>(joy & ~0x01);
      }
      if (input.pressed(c.right)) {
        joy = static_cast<std::uint8_t>(joy & ~0x02);
      }
      if (input.pressed(c.down)) {
        joy = static_cast<std::uint8_t>(joy & ~0x04);
      }
      if (input.pressed(c.left)) {
        joy = static_cast<std::uint8_t>(joy & ~0x08);
      }
      if (input.pressed(c.b1)) {
        joy = static_cast<std::uint8_t>(joy & ~0x40);
      }
      joy_[p] = joy;
      std::uint8_t keypad = 0x0F;
      for (std::size_t k = 0; k < 12; ++k) {
        if (input.pressed(c.keypad[k])) {
          keypad = static_cast<std::uint8_t>(keypad & kKeyCodes[k]);
        }
      }
      keypad_[p] = keypad;
      fire2_[p] = input.pressed(c.b2);
    }
  }

  void build_controller() {
    const auto keys = adam::keys();
    for (std::size_t i = 0; i < keys.size(); ++i) {
      key_buttons_[i] = controller_def_.add_button(keys[i].control, "Keyboard");
    }
    for (std::size_t p = 0; p < 2; ++p) {
      const std::string n = "P" + std::to_string(p + 1) + " ";
      pads_[p].up = controller_def_.add_button(n + "Up", "Joystick");
      pads_[p].down = controller_def_.add_button(n + "Down", "Joystick");
      pads_[p].left = controller_def_.add_button(n + "Left", "Joystick");
      pads_[p].right = controller_def_.add_button(n + "Right", "Joystick");
      pads_[p].b1 = controller_def_.add_button(n + "B1", "Joystick");
      pads_[p].b2 = controller_def_.add_button(n + "B2", "Joystick");
      for (int k = 0; k < 10; ++k) {
        pads_[p].keypad[static_cast<std::size_t>(k)] =
            controller_def_.add_button(n + "Keypad " + std::to_string(k), "Keypad");
      }
      pads_[p].keypad[10] = controller_def_.add_button(n + "Keypad *", "Keypad");
      pads_[p].keypad[11] = controller_def_.add_button(n + "Keypad #", "Keypad");
    }
    btn_reset_ = controller_def_.add_button("Reset", "Power");
    btn_cart_reset_ = controller_def_.add_button("Cartridge Reset", "Power");
    btn_power_ = controller_def_.add_button("Power", "Power");
  }

  // ---- the SN76489A ----

  void psg_write(std::uint8_t value, std::int64_t t) {
    sn_catch_up(t);
    sound_latch_ = value;
    sn_write_ = true;
  }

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

  // ---- the VDP's clock and interrupts ----

  void sync() {
    const auto t = now();
    vdp_.run_to(dot_of(t));
    cpu_.SetNonMaskableInterrupt(vdp_.interrupt());
    next_sync_ = std::max(cycle_of(vdp_.next_event()), t + 1);
  }

  // ---- power and reset (adam.cpp's mioc_reset and the reset lines) ----

  void power_on() {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    std::fill(xram_.begin(), xram_.end(), std::uint8_t{0});
    mioc_ = 0;
    game_ = false;
    joy_mode_ = 0;
    net_.set_control(0);
    cpu_.Reset();
    cpu_.TotalExecutedCycles = 0;
    cpu_.FlagI = false;
    cpu_.FlagW = false;
    cpu_.SetNonMaskableInterrupt(false);
    vdp_.power_on();
    sn_.reset(true);
    synth_.clear();
    sound_latch_ = 0;
    sn_write_ = false;
    sn_cycle_ = 0;
    net_.power_on();
    mount_all_media();
    frame_base_ = 0;
    vdp_frame_end_ = vdp_.frame_dots();
    z80_total_cycles_ = 0;
    net_frac_ = 0;
    net_target_cycles_ = 0;
    next_sync_ = 0;
    polled_ = false;
    power_held_ = false;
    reset_held_ = false;
    cart_reset_held_ = false;
    joy_ = {0x7F, 0x7F};
    keypad_ = {0x0F, 0x0F};
    fire2_ = {false, false};
  }

  void reset_computer() {
    mioc_ = 0;
    game_ = false;
    net_.set_control(0);
    cpu_.ResetLine();
    net_.reset_master();
    next_sync_ = now();
  }

  void reset_cartridge() {
    mioc_ = static_cast<std::uint8_t>((kHiCartridgeRom << 2) | kLoOs7InternalRam);
    game_ = true;
    net_.set_control(0);
    cpu_.ResetLine();
    net_.reset_master();
    next_sync_ = now();
  }

  // ---- MediaBay ----

  static constexpr std::size_t kCartSlot = 0, kDisk1Slot = 1, kDisk2Slot = 2, kDdp1Slot = 3, kDdp2Slot = 4;

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  void mount_all_media() {
    const auto* cart = cart_media_.current_entry();
    cart_rom_ = cart != nullptr ? cart->value.rom : std::vector<std::uint8_t>{};
    for (int i = 0; i < 2; ++i) {
      auto& dq = disks_[static_cast<std::size_t>(i)];
      const auto* de = dq.current_entry();
      net_.set_disk(i, de != nullptr ? de->value : nullptr);
      auto& ddpq = ddps_[static_cast<std::size_t>(i)];
      const auto* te = ddpq.current_entry();
      net_.set_ddp_image(i, te != nullptr ? te->value : nullptr);
    }
  }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    if (slot == kCartSlot) {
      Cartridge cart;
      cart.rom = std::move(image);
      cart.name = name;
      return cart_media_.add(std::move(name), hash, std::move(cart));
    }
    if (slot == kDisk1Slot || slot == kDisk2Slot) {
      std::shared_ptr<FluxDisk> disk;
      try {
        disk = std::make_shared<FluxDisk>(adam::load_dsk(image));
      } catch (const devices::DiskFormatError& e) {
        throw std::runtime_error(e.what());
      }
      return disks_[slot - kDisk1Slot].add(std::move(name), hash, std::move(disk));
    }
    if (slot == kDdp1Slot || slot == kDdp2Slot) {
      return ddps_[slot - kDdp1Slot].add(std::move(name), hash, std::make_shared<DdpImage>(image));
    }
    throw std::out_of_range("no such slot on this machine");
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot == kCartSlot) {
      const bool had = !cart_rom_.empty();
      cart_media_.set_current(index);
      mount_all_media();
      if (had || !cart_rom_.empty()) {
        power_on();
      }
      return;
    }
    if (slot == kDisk1Slot || slot == kDisk2Slot) {
      auto& q = disks_[slot - kDisk1Slot];
      q.set_current(index);
      const auto* e = q.current_entry();
      net_.set_disk(static_cast<int>(slot - kDisk1Slot), e != nullptr ? e->value : nullptr);
      return;
    }
    if (slot == kDdp1Slot || slot == kDdp2Slot) {
      auto& q = ddps_[slot - kDdp1Slot];
      q.set_current(index);
      const auto* e = q.current_entry();
      net_.set_ddp_image(static_cast<int>(slot - kDdp1Slot), e != nullptr ? e->value : nullptr);
      return;
    }
    throw std::out_of_range("no such slot on this machine");
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (slot == kCartSlot) {
      if (cart_media_.current() == index) {
        select(slot, std::nullopt);
      }
      cart_media_.remove(index);
      return;
    }
    if (slot == kDisk1Slot || slot == kDisk2Slot) {
      auto& q = disks_[slot - kDisk1Slot];
      if (q.current() == index) {
        select(slot, std::nullopt);
      }
      q.remove(index);
      return;
    }
    if (slot == kDdp1Slot || slot == kDdp2Slot) {
      auto& q = ddps_[slot - kDdp1Slot];
      if (q.current() == index) {
        select(slot, std::nullopt);
      }
      q.remove(index);
      return;
    }
    throw std::out_of_range("no such slot on this machine");
  }

  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    if (slot == kCartSlot) {
      return cart_media_.names();
    }
    if (slot == kDisk1Slot || slot == kDisk2Slot) {
      return disks_[slot - kDisk1Slot].names();
    }
    if (slot == kDdp1Slot || slot == kDdp2Slot) {
      return ddps_[slot - kDdp1Slot].names();
    }
    return {};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    if (slot == kCartSlot) {
      return cart_media_.current();
    }
    if (slot == kDisk1Slot || slot == kDisk2Slot) {
      return disks_[slot - kDisk1Slot].current();
    }
    if (slot == kDdp1Slot || slot == kDdp2Slot) {
      return ddps_[slot - kDdp1Slot].current();
    }
    return std::nullopt;
  }

  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    if (slot == kDisk1Slot || slot == kDisk2Slot) {
      const auto* e = disks_[slot - kDisk1Slot].current_entry();
      return e != nullptr ? std::optional<bool>(e->value->write_protected) : std::nullopt;
    }
    return std::nullopt;
  }
  bool set_write_protected(std::size_t slot, bool on) override {
    if (slot == kDisk1Slot || slot == kDisk2Slot) {
      const auto* e = disks_[slot - kDisk1Slot].current_entry();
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
    return slot == kDisk1Slot || slot == kDisk2Slot ? devices::merge_flux_streams(files) : std::nullopt;
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot == kDisk1Slot || slot == kDisk2Slot) {
      const auto& entries = disks_[slot - kDisk1Slot].entries();
      if (index >= entries.size() || !entries[index].value->has_writes()) {
        return std::nullopt;
      }
      const auto& disk = *entries[index].value;
      if (auto captured = devices::written_capture(disk, entries[index].name)) {
        return captured;
      }
      return devices::checked_disk(disk, adam::dsk_from_flux(disk), "dsk", adam::load_dsk);
    }
    return std::nullopt;
  }

  // ---- OnScreenKeyboard ----

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return adam::keyboard_rows(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"adam"}; }

  // ---- DriveLight ----

  [[nodiscard]] bool light_on() const override {
    for (int i = 0; i < 2; ++i) {
      const auto& unit = net_.fdc(i);
      if (unit.drive.motor_on || unit.fdc.active()) {
        return true;
      }
    }
    return false;
  }
  [[nodiscard]] std::string light_label() const override { return "Disk"; }

  // ---- DriveActivity and DiskInfo (the two WD2793 drives) ----

  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> out;
    for (int i = 0; i < 2; ++i) {
      const auto& unit = net_.fdc(i);
      DriveActivity::Drive a;
      const bool is35 = unit.drive.disk && unit.drive.disk->cylinders() >= 80 && unit.drive.disk->sides() >= 2;
      a.kind = is35 ? "3.5inch" : "5.25inch";
      a.motor = unit.drive.motor_on;
      a.disk = unit.drive.disk != nullptr;
      a.steps = unit.drive.steps_taken;
      a.step_ms = unit.drive.track_to_track_ms() > 0 ? unit.drive.track_to_track_ms() : 6;
      out.push_back(a);
    }
    return out;
  }
  [[nodiscard]] int disk_drives() const override { return 2; }
  [[nodiscard]] DiskInfo::Live disk_live(int drive) const override {
    const auto& d = net_.fdc(drive).drive;
    return {d.current_cylinder(), d.motor_on};
  }
  [[nodiscard]] std::string drive_slot_id(int drive) const override { return drive == 0 ? "disk1" : "disk2"; }
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int drive) const override {
    if (drive < 0 || drive > 1) {
      return std::nullopt;
    }
    const auto& unit = net_.fdc(drive);
    const FluxDisk* disk = unit.drive.disk.get();
    if (disk == nullptr) {
      return std::nullopt;
    }
    const auto i = static_cast<std::size_t>(drive);
    if (report_disk_[i] != disk || disk->changes() != report_changes_[i]) {
      report_disk_[i] = disk;
      report_changes_[i] = disk->changes();
      std::string name;
      if (const auto* c = disks_[i].current_entry(); c != nullptr) {
        name = c->name;
      }
      report_[i] = devices::disk_info_report(devices::analyse_disk(*disk), std::move(name));
    }
    return report_[i];
  }

  // ---- CartridgeInfo ----

  [[nodiscard]] std::optional<CartridgeInfo::Report> cartridge_report() const override {
    if (cart_rom_.empty()) {
      return std::nullopt;
    }
    CartridgeInfo::Report r;
    const auto* e = cart_media_.current_entry();
    r.name = e != nullptr ? e->name : std::string();
    r.type = "ColecoVision cartridge";
    r.rom = std::to_string(cart_rom_.size()) + " bytes";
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
            {"MIOC", mioc_, 8}};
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
    if (name == "MIOC") {
      mioc_ = static_cast<std::uint8_t>(v8);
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
    AdamCore* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      return m->peek_bus(static_cast<std::uint16_t>(a));
    }
    void poke(std::uint64_t a, std::uint8_t v) override { m->poke_bus(static_cast<std::uint16_t>(a), v); }
  };
  struct VdpRegsDomain final : MemoryDomain {
    const AdamCore* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "VDP Registers"; }
    [[nodiscard]] std::uint64_t size() const override { return 9; }
    [[nodiscard]] bool writable() const override { return false; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      return a < 8 ? m->vdp_.reg(static_cast<int>(a)) : m->vdp_.status();
    }
    void poke(std::uint64_t, std::uint8_t) override {}
  };
  struct CartRomDomain final : MemoryDomain {
    const AdamCore* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "Cartridge ROM"; }
    [[nodiscard]] std::uint64_t size() const override { return std::max<std::uint64_t>(1, m->cart_rom_.size()); }
    [[nodiscard]] bool writable() const override { return false; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      return a < m->cart_rom_.size() ? m->cart_rom_[static_cast<std::size_t>(a)] : 0xFF;
    }
    void poke(std::uint64_t, std::uint8_t) override {}
  };

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      ram_domain_.rebind(std::span(ram_));
      xram_domain_.rebind(std::span(xram_));
      vram_domain_.rebind(vdp_.vram());
      bus_domain_.m = this;
      vdp_regs_domain_.m = this;
      cart_rom_domain_.m = this;
      domain_ptrs_ = {&ram_domain_, &xram_domain_, &bus_domain_, &vram_domain_, &vdp_regs_domain_, &cart_rom_domain_};
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return domains()[0]; }

  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t address) const { return read_memory(address); }
  void poke_bus(std::uint16_t address, std::uint8_t value) { write_memory(address, value); }

protected:
  // ---- SoundChipLog ----

  [[nodiscard]] std::vector<SoundChipLog::Chip> sound_chips() const override {
    SoundChipLog::Chip c;
    c.kind = SoundChipLog::Kind::Sn76489;
    c.clock = static_cast<std::uint32_t>(kCpuHz);
    c.sn_feedback = 0x0009;
    c.sn_width = 16;
    c.sn_flags = 0;
    return {c};
  }
  [[nodiscard]] std::uint32_t log_hz() const override { return static_cast<std::uint32_t>(kCpuHz); }
  void set_chip_logging(bool on) override {
    chip_logging_ = on;
    chip_log_.clear();
    if (on) {
      chip_log_.reserve(1 << 14);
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
    case ServiceId::Debuggable:
      return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler:
      return static_cast<Disassembler*>(this);
    case ServiceId::Tracer:
      return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks:
      return static_cast<ExecHooks*>(this);
    case ServiceId::DriveActivity:
      return static_cast<DriveActivity*>(this);
    case ServiceId::DiskInfo:
      return static_cast<DiskInfo*>(this);
    case ServiceId::CartridgeInfo:
      return static_cast<CartridgeInfo*>(this);
    case ServiceId::SoundChipLog:
      return static_cast<SoundChipLog*>(this);
    default:
      return nullptr;
    }
  }

private:
  [[nodiscard]] std::int64_t now() const { return frame_base_ + cpu_.TotalExecutedCycles; }

  // ---- the machine ----
  ControllerDefinition controller_def_;
  std::vector<std::uint8_t> ram_, xram_;
  std::vector<std::uint8_t> boot_rom_, os7_rom_;
  std::vector<std::uint8_t> cart_rom_;
  AdamNet net_;
  Tms9918 vdp_;
  devices::Sn76489 sn_;
  devices::StereoSynth synth_;
  Cpu cpu_;
  std::uint8_t mioc_ = 0;
  bool game_ = false;
  bool expansion_ram_ = true;
  bool fdc35_ = false, a720dipi_ = false;
  int joy_mode_ = 0;
  FrameCounters counters_;
  std::int64_t frame_base_ = 0;
  std::int64_t vdp_frame_end_ = 0;
  std::int64_t next_sync_ = 0;
  std::int64_t z80_total_cycles_ = 0;
  std::int64_t net_frac_ = 0;
  std::int64_t net_target_cycles_ = 0;
  bool polled_ = false;
  bool power_held_ = false, reset_held_ = false, cart_reset_held_ = false;
  std::array<std::uint8_t, 2> joy_{0x7F, 0x7F};
  std::array<std::uint8_t, 2> keypad_{0x0F, 0x0F};
  std::array<bool, 2> fire2_{false, false};
  std::uint8_t sound_latch_ = 0;
  bool sn_write_ = false;
  bool chip_logging_ = false;
  std::vector<SoundChipLog::Write> chip_log_;
  std::uint32_t logged_cycles_ = 0;
  std::int64_t sn_cycle_ = 0;
  std::span<const std::int16_t> audio_;

  // ---- controllers ----
  struct PadButtons {
    std::size_t up = 0, down = 0, left = 0, right = 0, b1 = 0, b2 = 0;
    std::array<std::size_t, 12> keypad{};
  };
  std::array<PadButtons, 2> pads_{};
  std::array<std::size_t, 74> key_buttons_{};
  std::size_t btn_reset_ = 0, btn_cart_reset_ = 0, btn_power_ = 0;

  // ---- media ----
  MediaQueue<Cartridge> cart_media_;
  std::array<MediaQueue<std::shared_ptr<FluxDisk>>, 2> disks_;
  std::array<MediaQueue<std::shared_ptr<DdpImage>>, 2> ddps_;
  std::vector<MediaSlot> media_slots_;
  mutable std::array<const FluxDisk*, 2> report_disk_{nullptr, nullptr};
  mutable std::array<std::uint64_t, 2> report_changes_{0, 0};
  mutable std::array<std::optional<DiskInfo::Report>, 2> report_;

  // ---- debug hooks (not state) ----
  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool interrupt_taken_ = false;

  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain xram_domain_{"Expansion RAM", {}};
  ByteSpanDomain vram_domain_{"VRAM", {}};
  VdpRegsDomain vdp_regs_domain_;
  CartRomDomain cart_rom_domain_;
  SystemBusDomain bus_domain_;
  std::vector<MemoryDomain*> domain_ptrs_;
};

std::uint8_t Link::FetchMemory(std::uint16_t a) { return m->read_memory(a); }
std::uint8_t Link::ReadMemory(std::uint16_t a) {
  if (m->ram_access_hook_ && m->is_ram(a)) [[unlikely]] {
    m->ram_access_hook_(a, false);
  }
  return m->read_memory(a);
}
void Link::WriteMemory(std::uint16_t a, std::uint8_t v) {
  if (m->ram_access_hook_ && m->is_ram(a)) [[unlikely]] {
    m->ram_access_hook_(a, true);
  }
  m->write_memory(a, v);
}
std::uint8_t Link::ReadHardware(std::uint16_t p) { return m->in(p); }
void Link::WriteHardware(std::uint16_t p, std::uint8_t v) { m->out(p, v); }
void Link::OnExecFetch(std::uint16_t) {}

class AdamFactory final : public CoreFactory {
public:
  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"adam",
                                "Adam",
                                "Coleco Adam",
                                "Coleco Adam",
                                "Vitrine contributors",
                                "The Coleco Adam home computer: the Z80, TMS9928A video and SN76489 sound, the "
                                "6801-based ADAMnet with its keyboard, Digital Data Pack tape drives, disk drives "
                                "and printer, SmartWRITER and SmartBASIC, and ColecoVision cartridges.",
                                "Coleco", 1983};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 3.58 MHz", "Texas Instruments TMS9928A", "Texas Instruments SN76489A", "64K",
         "digital data pack, 5.25-inch disk, cartridge"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override { return adam::firmware(); }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<AdamCore>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    auto b = adam::default_bindings();
    b["Reset"] = "Ctrl+R";
    b["Cartridge Reset"] = "Ctrl+Shift+R";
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
    b["P1 Up"] = "Up, Pad1 Up, Pad1 LStickUp";
    b["P1 Down"] = "Down, Pad1 Down, Pad1 LStickDown";
    b["P1 Left"] = "Left, Pad1 Left, Pad1 LStickLeft";
    b["P1 Right"] = "Right, Pad1 Right, Pad1 LStickRight";
    b["P1 B1"] = "Z, Pad1 A";
    b["P1 B2"] = "X, Pad1 B";
    static constexpr const char* kPadKeys[12] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "*", "#"};
    for (int k = 0; k < 12; ++k) {
      b["P1 Keypad " + std::string(kPadKeys[k])] = "Keypad " + std::string(kPadKeys[k]);
    }
    return b;
  }
};

} // namespace

const emu::CoreFactory& adam_factory() {
  static const AdamFactory factory;
  return factory;
}

} // namespace vitrine::cores
