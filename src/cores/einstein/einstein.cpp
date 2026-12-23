// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Tatung Einstein TC-01, Vitrine's own. Written from the Einstein's hardware and MAME's einstein driver
// (GPL-2.0-or-later; the port's notices are in THIRD-PARTY-NOTICES.md). See docs/einstein.md.
//
// The machine: a Z80A at 4 MHz; 64K of RAM, with the MOS ROM at &0000-&3FFF (an 8K ROM mirrored twice) switched
// out by port &24 to give the full 64K to a program; a TMS9929A (PAL, 50 Hz) on a 10.738635 MHz crystal (its dot
// clock is half that) with 16K of VRAM; an AY-3-8910 at 2 MHz whose port A drives the keyboard's eight scan lines
// and whose port B reads the keys; a Z80 CTC (channels 0-2 clocked at 2 MHz, channel 2's zero count triggering
// channel 3) for the serial baud clocks and timekeeping; a Z80 PIO for the parallel port; an 8251 USART; an ADC0844
// for the two analogue joysticks; and a WD1770 floppy controller with one or two 3" single-sided drives. Interrupts
// are a Z80 daisy chain: the keyboard, the CTC, the ADC, the PIO and the joysticks' fire buttons.

#include "cores/einstein/einstein.h"

#include "common/hash.h"
#include "cores/einstein/disk.h"
#include "cores/einstein/keyboard.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/io/adc0844/adc0844.h"
#include "devices/io/z80ctc/z80ctc.h"
#include "devices/io/z80pio/z80pio.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/video/tms9918/tms9918.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;
using devices::Tms9918;

// The 10.738635 MHz crystal: the VDP's dot clock is half of it (5.3693175 MHz), the CPU's 8 MHz / 2 (4 MHz).
constexpr std::int64_t kCpuHz = 4'000'000;
constexpr double kCpuHzExact = 4'000'000.0;
constexpr std::int64_t kPsgHz = 2'000'000; // the AY's clock: the 8 MHz crystal / 4
// The VDP's dot clock against the CPU's: 5,369,317.5 / 4,000,000 = 10,738,635 / 8,000,000 = 2,147,727 / 1,600,000.
constexpr std::int64_t kDotNum = 2'147'727, kDotDen = 1'600'000;
constexpr std::int64_t dot_of(std::int64_t cycle) { return cycle * kDotNum / kDotDen; }
constexpr std::int64_t cycle_of(std::int64_t dot) { return (dot * kDotDen + kDotNum - 1) / kDotNum; }
constexpr std::int64_t kNever = Tms9918::kNever;
// The keyboard is scanned fifty times a second (MAME's timer; the real interrupt is clocked from the 4 MHz clock).
constexpr std::int64_t kKeyboardPeriod = kCpuHz / 50;

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model", "The machine: the Tatung Einstein TC-01 with its built-in 3-inch drive.",
               "TC-01", {{"TC-01", "Einstein TC-01"}});
    s.add_enum("mos", "MOS version",
               "The MOS ROM in socket i023: 1.2 or 1.21 (their differences are small; both boot the same disks).",
               "1.2", {{"1.2", "MOS 1.2"}, {"1.21", "MOS 1.21"}});
    s.add_enum("disk_drives", "Disk drives",
               "The 3-inch drives: one (the TC-01's own) or two (the second is plugged into the expansion connector).",
               "1", {{"1", "One"}, {"2", "Two"}});
    s.add_enum("vdp_timing", "VDP access timing",
               "How the TMS9929A serves the CPU's VRAM reads and writes: Real, at its own access slots (so a program "
               "that writes faster than the chip allows loses bytes, as on the machine), or Ideal, every access at "
               "once.",
               "Real", {{"Real", "Real (the chip's access slots)"}, {"Ideal", "Ideal (at once)"}});
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("palette", "Palette",
               "The TMS9929A's colours: from TI's data manual, MEMU's, or black and white (the luminance).",
               "Datasheet",
               {{"Datasheet", "TMS9918A data manual"}, {"Memu", "MEMU"}, {"Monochrome", "Black and white"}});
    s.add_int("psg_volume", "PSG volume", "The AY-3-8910's volume.", 75, 0, 100);
    return s;
  }();
  return schema;
}

// The firmware the machine's MOS comes from.
struct Setup {
  bool mos121 = false;
  std::vector<std::uint8_t> mos; // the 8K MOS ROM (i023)
};

const char* mos_id(bool mos121) { return mos121 ? "einstein.mos121" : "einstein.mos12"; }

Setup make_setup(const CoreCreateParams& params) {
  Setup s;
  s.mos121 = params.sync_settings.get_string("mos") == "1.21";
  const auto get = [&](const char* id) { return params.firmware ? params.firmware(id) : std::nullopt; };
  if (auto rom = get(mos_id(s.mos121)); rom && rom->size() == 0x2000) {
    s.mos = std::move(*rom);
    return s;
  }
  // the other MOS version, if only that one is there
  const bool other = !s.mos121;
  if (auto rom = get(mos_id(other)); rom && rom->size() == 0x2000) {
    s.mos = std::move(*rom);
    s.mos121 = other;
    if (params.message) {
      params.message(std::string("The Einstein's MOS ") + (s.mos121 ? "1.21" : "1.2") +
                     " isn't there: the other version instead");
    }
    return s;
  }
  throw std::runtime_error(std::string("The Einstein needs its MOS ROM (") + mos_id(s.mos121) +
                           "): see the firmware manager (firmware/einstein)");
}

class Einstein;

struct Link {
  Einstein* m;
  std::uint8_t FetchMemory(std::uint16_t a);
  std::uint8_t ReadMemory(std::uint16_t a);
  void WriteMemory(std::uint16_t a, std::uint8_t v);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t v);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t a);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback();
};
using Cpu = devices::Z80<Link>;

// The Intel 8251 USART, only as far as the Einstein's MOS needs it: the control register's mode/command pair and a
// status register that reports the transmitter ready and empty, so polling for the serial port ends. Modelled after
// MAME's i8251 (BSD-3-Clause; smf, Robbbert).
class I8251 {
public:
  void reset() {
    mode_ = 0;
    command_ = 0;
    mode_written_ = false;
    status_ = kTxEmpty | kTxReady;
    received_ = 0;
    transmitted_ = 0;
  }
  void write_data(std::uint8_t value) {
    transmitted_ = value;
    status_ = static_cast<std::uint8_t>(status_ | kTxReady); // sent at once
  }
  [[nodiscard]] std::uint8_t read_data() {
    status_ = static_cast<std::uint8_t>(status_ & ~kRxReady);
    return received_;
  }
  void write_control(std::uint8_t value) {
    if (!mode_written_) {
      mode_ = value;
      mode_written_ = true;
      return;
    }
    if ((value & 0x40) != 0) { // internal reset
      reset();
      return;
    }
    command_ = value;
  }
  [[nodiscard]] std::uint8_t read_status() const {
    return static_cast<std::uint8_t>(status_ | 0x80); // DSR: no modem, the pin pulled high
  }
  void sync_state(StateArchive& ar) {
    ar.section("i8251", 1, [&] {
      ar.sync("mode", mode_);
      ar.sync("command", command_);
      ar.sync("mode_written", mode_written_);
      ar.sync("status", status_);
      ar.sync("received", received_);
      ar.sync("transmitted", transmitted_);
    });
  }

private:
  static constexpr std::uint8_t kTxReady = 0x01, kRxReady = 0x02, kTxEmpty = 0x04;
  std::uint8_t mode_ = 0, command_ = 0, status_ = 0, received_ = 0, transmitted_ = 0;
  bool mode_written_ = false;
};

// One of the daisy chain's plain devices (the keyboard, the ADC, the fire buttons): a request line, a mask, a
// vector. After MAME's z80daisy_generic.
struct GenericDaisy {
  std::uint8_t vector = 0xFF;
  bool state = false; // the peripheral's request line
  bool mask = true;   // disabled (the MOS masks them at reset)

  [[nodiscard]] bool request() const { return state && !mask; }
  [[nodiscard]] bool ieo(bool iei) const { return iei; }
  [[nodiscard]] std::uint8_t acknowledge() {
    state = false;
    return vector;
  }
  void reti() {}
  void sync_state(StateArchive& ar, const char* section) {
    ar.section(section, 1, [&] {
      ar.sync("state", state);
      ar.sync("mask", mask);
    });
  }
};

constexpr const char* kAxis[] = {"X", "Y"};
constexpr std::size_t kJoysticks = 2;

class Einstein final : public Core,
                       private MemoryDomains,
                       private MediaBay,
                       private OnScreenKeyboard,
                       private DriveLight,
                       private DriveActivity,
                       private DiskInfo,
                       private Debuggable,
                       private Disassembler,
                       private Tracer,
                       private ExecHooks {
  friend struct Link;

public:
  explicit Einstein(const CoreCreateParams& params)
      : setup_(make_setup(params)), cpu_(Link{this}), vdp_(Tms9918::Model::Tms9929A, 16384),
        controller_def_("Tatung Einstein Controller") {
    const auto& sync = params.sync_settings;
    ram_.assign(0x10000, 0);
    std::copy(setup_.mos.begin(), setup_.mos.end(), mos_);
    vdp_.set_ideal_timing(sync.get_string("vdp_timing") == "Ideal");

    disk_ = std::make_unique<einstein::Disk>(kCpuHz);
    const int drives = sync.get_string("disk_drives") == "2" ? 2 : 1;
    disk_->set_drive_count(drives);
    media_slots_.push_back({"disk1", "Drive A", {"dsk"}});
    if (drives == 2) {
      media_slots_.push_back({"disk2", "Drive B", {"dsk"}});
    }

    for (std::size_t row = 0; row < einstein::kMatrix.size(); ++row) {
      for (std::size_t bit = 0; bit < 8; ++bit) {
        const char* name = einstein::kMatrix[row][bit];
        key_index_[row][bit] = name != nullptr ? static_cast<std::int16_t>(controller_def_.add_button(name, "Keyboard")) : -1;
      }
    }
    btn_graph_ = controller_def_.add_button("Key Graph", "Keyboard");
    btn_ctrl_ = controller_def_.add_button("Key Ctrl", "Keyboard");
    btn_shift_ = controller_def_.add_button("Key Shift", "Keyboard");
    for (std::size_t p = 0; p < kJoysticks; ++p) {
      const auto n = std::string("P") + std::to_string(p + 1) + " ";
      for (std::size_t a = 0; a < 2; ++a) {
        stick_axis_[p][a] = controller_def_.add_axis(n + kAxis[a], {0, 255, 128},
                                                    "Joystick (port " + std::to_string(p + 1) + ")");
      }
      stick_button_[p] =
          controller_def_.add_button(n + "Button 1", "Joystick (port " + std::to_string(p + 1) + ")");
    }
    btn_reset_ = controller_def_.add_button("Reset", "Power");
    btn_power_ = controller_def_.add_button("Power", "Power");

    keyboard_daisy_.vector = 0xF7;
    adc_daisy_.vector = 0xFB;
    fire_daisy_.vector = 0xFD;

    ctc_.set_zero_count_listener(&Einstein::ctc_zero_count, this);
    for (int ch = 0; ch < 3; ++ch) {
      ctc_.set_trigger_clock(ch, static_cast<int>(kCpuHz / kPsgHz), 0); // the 2 MHz clock on CLK/TRG
    }

    // the PIO's ports: A is the parallel port's data (the Centronics latch), B the user port
    pio_.out_pa = [this](std::uint8_t v) { centronics_data_ = v; };
    pio_.in_pb = [] { return static_cast<std::uint8_t>(0xFF); };
    pio_.out_ardy = [this](bool v) { pio_ardy_ = v; };
    pio_.out_brdy = [this](bool v) { user_brdy_ = v; };

    psg_.init_variable(kPsgHz, kCpuHz);
    psg_.set_variant(devices::Ay3891x::Variant::AY_3_8910);
    psg_.set_pan(devices::Ay3891x::Pan::Mono);
    psg_.port_a_input = [] { return static_cast<std::uint8_t>(0xFF); };
    psg_.port_b_input = [this] { return keyboard_data(); };
    synth_.set_rates(kCpuHzExact, kAudioSampleRate);

    vdp_frame_end_ = vdp_.frame_dots();
    put_settings(params.settings);
    power_on();
  }

  // ---- Core ----

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    const bool power = input.pressed(btn_power_), reset = input.pressed(btn_reset_);
    if (power && !power_held_) {
      power_on();
    } else if (!reset && reset_held_) {
      reset_machine();
    }
    power_held_ = power;
    reset_held_ = reset;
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
    const auto cycles = static_cast<std::uint32_t>(frame_end);
    vdp_.run_to(vdp_frame_end_);
    disk_->catch_up(now());
    psg_.end_frame(synth_, static_cast<int>(cycles));
    cpu_.TotalExecutedCycles -= frame_end;
    frame_base_ += frame_end;
    vdp_frame_end_ += vdp_.frame_dots();
    audio_ = synth_.end_frame(cycles);
    if (!flags.render_audio) {
      audio_ = {};
    }
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, static_cast<std::uint64_t>(cycles)};
  }

  [[nodiscard]] VideoView video() const override {
    const int w = Tms9918::kVisibleWidth, h = vdp_.visible_lines();
    // PAL, 50 Hz: a dot is 5.369 MHz, square pixels 14.75 MHz at 576 lines
    return {vdp_.pixels(), w, h, w, w * 206 / 75, h * 2};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{10'738'635, 2 * static_cast<std::uint64_t>(vdp_.frame_dots())};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void put_settings(const SettingsValues& s) override {
    const auto& p = s.get_string("palette");
    vdp_.set_palette(p == "Memu"         ? Tms9918::Palette::Memu
                     : p == "Monochrome" ? Tms9918::Palette::Monochrome
                                         : Tms9918::Palette::Datasheet);
    psg_.set_volume(static_cast<int>(s.get_int("psg_volume")));
  }

  void sync_state(StateArchive& ar) override {
    ar.section("einstein", 1, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.section("machine", 1, [&] {
        ar.sync("frame_base", frame_base_);
        ar.sync("vdp_frame_end", vdp_frame_end_);
        ar.sync("next_sync", next_sync_);
        ar.sync("next_keyboard", next_keyboard_);
        ar.sync("rom_enabled", rom_enabled_);
        ar.sync("keyboard_line", keyboard_line_);
        ar.sync("keyboard_data", keyboard_data_);
        ar.sync_array("matrix", std::span(matrix_));
        ar.sync("graph", graph_);
        ar.sync("ctrl", ctrl_);
        ar.sync("shift", shift_);
        ar.sync_array("fire", std::span(fire_));
        ar.sync("fire_prev", fire_prev_);
        ar.sync_array("stick_x", std::span(stick_x_));
        ar.sync_array("stick_y", std::span(stick_y_));
        ar.sync("power_held", power_held_);
        ar.sync("reset_held", reset_held_);
        ar.sync("polled", polled_);
        ar.sync("centronics_data", centronics_data_);
        ar.sync("pio_ardy", pio_ardy_);
        ar.sync("user_brdy", user_brdy_);
        ar.sync("adc_end", adc_end_);
        ar.sync("last_fetch", last_fetch_);
        ar.sync_array("ram", std::span(ram_));
      });
      keyboard_daisy_.sync_state(ar, "keyboard_daisy");
      adc_daisy_.sync_state(ar, "adc_daisy");
      fire_daisy_.sync_state(ar, "fire_daisy");
      ctc_.sync_state(ar);
      pio_.sync_state(ar);
      adc_.sync_state(ar);
      usart_.sync_state(ar);
      cpu_.sync_state(ar);
      vdp_.sync_state(ar);
      psg_.sync_state(ar);
      synth_.sync_state(ar);
      ar.section("disks", 1, [&] {
        disk_->sync_state(ar);
        for (std::size_t d = 0; d < 2; ++d) {
          disks_[d].sync_state(ar, "einstein/disk" + std::to_string(d + 1));
          if (ar.is_reading() && disks_[d].current() != in_drive_[d]) {
            load_drive(d);
          }
          for (auto& e : disks_[d].entries()) {
            e.value->sync_writes(ar);
          }
        }
      });
    });
  }

  // ---- the bus ----

  [[nodiscard]] std::uint8_t read(std::uint16_t a) const {
    if (a < 0x8000) {
      if (rom_enabled_) {
        return a < 0x4000 ? mos_[static_cast<std::size_t>(a & 0x1FFF)] : static_cast<std::uint8_t>(0xFF);
      }
      return ram_[a];
    }
    return ram_[a];
  }
  void write(std::uint16_t a, std::uint8_t v) {
    if (ram_access_hook_) [[unlikely]] {
      ram_access_hook_(a, true);
    }
    ram_[a] = v;
  }
  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t a) const { return read(a); }

  // The I/O map: eight blocks at A3-A7 (the upper address byte is ignored), as MAME's
  // einstein_io has them; the other A2-A0 bits mirror as its masks say (so &00/&01, &04/&05 are
  // the reset ports and &08-&0F all reach the VDP). Anything else is unmapped.
  static int io_block(std::uint8_t p, int& low) {
    if ((p & 0xFA) == 0x00) {
      low = 0;
      return 0;
    }
    if ((p & 0xFB) == 0x02) {
      low = 2;
      return 0;
    }
    if ((p & 0xFB) == 0x03) {
      low = 3;
      return 0;
    }
    if ((p & 0xF8) == 0x08) {
      low = p & 1;
      return 1;
    }
    if ((p & 0xF8) == 0x10) {
      low = p & 1;
      return 2;
    }
    if ((p & 0xF8) == 0x18) {
      low = p & 3;
      return 3;
    }
    if (p >= 0x20 && p <= 0x27) {
      low = p & 7;
      return 4;
    }
    if ((p & 0xF8) == 0x28) {
      low = p & 3;
      return 5;
    }
    if ((p & 0xF8) == 0x30) {
      low = p & 3;
      return 6;
    }
    if ((p & 0xF8) == 0x38) {
      low = 0;
      return 7;
    }
    low = 0;
    return -1;
  }

  std::uint8_t in(std::uint16_t port) {
    const auto t = now();
    const auto p = static_cast<std::uint8_t>(port);
    int low = 0;
    const int block = io_block(p, low);
    switch (block) {
    case 0:
      if (low == 0) {
        reset_psg_fdc();
        return 0xFF;
      }
      if (low == 2) {
        psg_time_ = t;
        if (psg_.selected_register() == 15) {
          polled_ = true;
        }
        return static_cast<std::uint8_t>(psg_.read());
      }
      return 0xFF;
    case 1:
      if (low == 0) {
        const auto v = vdp_.read_data(dot_of(t));
        next_sync_ = t;
        return v;
      }
      if (low == 1) {
        const auto v = vdp_.read_status(dot_of(t));
        next_sync_ = t;
        return v;
      }
      return 0xFF;
    case 2:
      if (low == 0) {
        return usart_.read_data();
      }
      if (low == 1) {
        return usart_.read_status();
      }
      return 0xFF;
    case 3: {
      std::uint8_t v = 0xFF;
      if (low < 4 && disk_->read(0x18 + low, t, v)) {
        return v;
      }
      return 0xFF;
    }
    case 4:
      if (low == 0) {
        return keyboard_status();
      }
      if (low == 4) {
        return rom_toggle();
      }
      return 0xFF;
    case 5:
      return low < 4 ? ctc_.read(low, t) : static_cast<std::uint8_t>(0xFF);
    case 6:
      return low < 4 ? pio_.read_alt(low) : static_cast<std::uint8_t>(0xFF);
    case 7:
      return low == 0 ? adc_read(t) : static_cast<std::uint8_t>(0xFF);
    default:
      return 0xFF;
    }
  }

  void out(std::uint16_t port, std::uint8_t v) {
    if (port_write_hook_) [[unlikely]] {
      port_write_hook_(port, v);
    }
    const auto t = now();
    const auto p = static_cast<std::uint8_t>(port);
    int low = 0;
    const int block = io_block(p, low);
    switch (block) {
    case 0:
      if (low == 0) {
        reset_psg_fdc();
      } else if (low == 2) {
        psg_.select_register(v & 0x0F);
      } else if (low == 3) {
        psg_.update(synth_, static_cast<int>(std::max<std::int64_t>(cpu_.TotalExecutedCycles, 0)));
        psg_.write(v);
        if (psg_.selected_register() == 14) {
          keyboard_line_ = static_cast<std::uint8_t>(psg_.registers()[14]);
          scan_keyboard();
        }
      }
      return;
    case 1:
      if (low == 0) {
        vdp_.write_data(v, dot_of(t));
        next_sync_ = t;
      } else if (low == 1) {
        vdp_.write_control(v, dot_of(t));
        next_sync_ = t;
      }
      return;
    case 2:
      if (low == 0) {
        usart_.write_data(v);
      } else if (low == 1) {
        usart_.write_control(v);
      }
      return;
    case 3:
      if (low < 4) {
        disk_->write(0x18 + low, v, t);
      }
      return;
    case 4:
      switch (low) {
      case 0: keyboard_daisy_.mask = (v & 1) != 0; break;
      case 1: adc_daisy_.mask = (v & 1) != 0; break;
      case 3: disk_->select_drives(v, t); break;
      case 4: rom_toggle(); break;
      case 5: fire_daisy_.mask = (v & 1) != 0; break;
      default: break;
      }
      return;
    case 5:
      if (low < 4) {
        ctc_.write(low, v, t);
      }
      return;
    case 6:
      if (low < 4) {
        pio_.write_alt(low, v);
      }
      return;
    case 7:
      if (low == 0) {
        adc_write(v, t);
      }
      return;
    default:
      return;
    }
  }

protected:
  [[nodiscard]] void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains: return static_cast<MemoryDomains*>(this);
    case ServiceId::MediaBay: return static_cast<MediaBay*>(this);
    case ServiceId::OnScreenKeyboard: return static_cast<OnScreenKeyboard*>(this);
    case ServiceId::DriveLight: return static_cast<DriveLight*>(this);
    case ServiceId::DriveActivity: return static_cast<DriveActivity*>(this);
    case ServiceId::DiskInfo: return static_cast<DiskInfo*>(this);
    case ServiceId::Debuggable: return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler: return static_cast<Disassembler*>(this);
    case ServiceId::Tracer: return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks: return static_cast<ExecHooks*>(this);
    default: return nullptr;
    }
  }

private:
  [[nodiscard]] std::int64_t now() const { return frame_base_ + cpu_.TotalExecutedCycles; }

  // ---- everything beside the CPU, up to now ----
  void sync() {
    const auto t = now();
    ctc_.run_to(t);
    vdp_.run_to(dot_of(t));

    if (adc_end_ != kNever && t >= adc_end_) {
      for (int i = 0; i < devices::Adc0844::kConversionUs; ++i) {
        adc_.tick();
      }
      adc_end_ = kNever;
      adc_daisy_.state = adc_.ready();
    }
    while (t >= next_keyboard_) {
      scan_keyboard();
      if (keyboard_data_ != 0xFF) {
        keyboard_daisy_.state = true;
      }
      next_keyboard_ += kKeyboardPeriod;
    }

    cpu_.FlagI = interrupt_line();
    std::int64_t next = std::min(ctc_.next_event(), cycle_of(vdp_.next_event()));
    next = std::min(next, next_keyboard_);
    if (adc_end_ != kNever) {
      next = std::min(next, adc_end_);
    }
    next_sync_ = std::max(t + 1, next);
  }

  // ---- the daisy chain: the keyboard, the CTC, the ADC, the PIO, the fire buttons ----
  [[nodiscard]] bool interrupt_line() const {
    if (keyboard_daisy_.request()) {
      return true;
    }
    if (!keyboard_daisy_.ieo(true)) {
      return false;
    }
    if (ctc_.interrupt_request()) {
      return true;
    }
    if (!ctc_.ieo(true)) {
      return false;
    }
    if (adc_daisy_.request()) {
      return true;
    }
    if (!adc_daisy_.ieo(true)) {
      return false;
    }
    if (pio_.interrupt_request()) {
      return true;
    }
    if (!pio_.ieo(true)) {
      return false;
    }
    return fire_daisy_.request();
  }

  void acknowledge() {
    ctc_.run_to(now());
    if (keyboard_daisy_.request()) {
      ack_vector_ = keyboard_daisy_.acknowledge();
    } else if (!keyboard_daisy_.ieo(true)) {
      ack_vector_ = 0xFF;
    } else if (ctc_.interrupt_request()) {
      ack_vector_ = ctc_.acknowledge();
    } else if (!ctc_.ieo(true)) {
      ack_vector_ = 0xFF;
    } else if (adc_daisy_.request()) {
      ack_vector_ = adc_daisy_.acknowledge();
    } else if (!adc_daisy_.ieo(true)) {
      ack_vector_ = 0xFF;
    } else if (pio_.interrupt_request()) {
      ack_vector_ = pio_.acknowledge();
    } else if (!pio_.ieo(true)) {
      ack_vector_ = 0xFF;
    } else if (fire_daisy_.request()) {
      ack_vector_ = fire_daisy_.acknowledge();
    } else {
      ack_vector_ = 0xFF;
    }
    cpu_.FlagI = interrupt_line();
  }

  void reti() {
    if (!ctc_.ieo(true)) {
      ctc_.reti();
    } else if (!pio_.ieo(true)) {
      pio_.reti();
    }
  }

  // ---- the keyboard ----
  void scan_keyboard() {
    std::uint8_t data = 0xFF;
    for (std::size_t row = 0; row < matrix_.size(); ++row) {
      if ((keyboard_line_ & (1u << row)) == 0) {
        data = static_cast<std::uint8_t>(data & matrix_[row]);
      }
    }
    keyboard_data_ = data;
  }
  [[nodiscard]] std::uint8_t keyboard_data() {
    polled_ = true;
    scan_keyboard();
    return keyboard_data_;
  }
  [[nodiscard]] std::uint8_t keyboard_status() {
    polled_ = true;
    keyboard_daisy_.state = false; // reading the port clears the keyboard interrupt
    std::uint8_t data = 0;
    data |= static_cast<std::uint8_t>(fire_[0] ? 0 : 0x01);
    data |= static_cast<std::uint8_t>(fire_[1] ? 0 : 0x02);
    // bits 2-4: the printer's status (no printer: ready, no error)
    return static_cast<std::uint8_t>(data | (graph_ ? 0 : 0x20) | (ctrl_ ? 0 : 0x40) | (shift_ ? 0 : 0x80));
  }

  void read_controls(const InputFrame& input) {
    for (std::size_t row = 0; row < matrix_.size(); ++row) {
      std::uint8_t bits = 0xFF;
      for (std::size_t bit = 0; bit < 8; ++bit) {
        const int index = key_index_[row][bit];
        if (index >= 0 && input.pressed(static_cast<std::size_t>(index))) {
          bits = static_cast<std::uint8_t>(bits & ~(1u << bit));
        }
      }
      matrix_[row] = bits;
    }
    graph_ = input.pressed(btn_graph_);
    ctrl_ = input.pressed(btn_ctrl_);
    shift_ = input.pressed(btn_shift_);
    for (std::size_t p = 0; p < kJoysticks; ++p) {
      stick_x_[p] = static_cast<std::uint8_t>(input.axis(stick_axis_[p][0]));
      stick_y_[p] = static_cast<std::uint8_t>(input.axis(stick_axis_[p][1]));
      fire_[p] = input.pressed(stick_button_[p]);
    }
    adc_.inputs = {stick_x_[0], stick_y_[0], stick_x_[1], stick_y_[1]};
    const bool fire = fire_[0] || fire_[1];
    if (fire != fire_prev_) {
      fire_daisy_.state = fire;
      fire_prev_ = fire;
      next_sync_ = now();
    }
  }

  // ---- the ADC0844 ----
  static void ctc_zero_count(void* context, int channel, std::int64_t cycle) {
    auto* self = static_cast<Einstein*>(context);
    if (channel == 2) {
      self->ctc_.pulse_trigger(3, cycle);
    }
  }
  void adc_write(std::uint8_t value, std::int64_t t) {
    adc_.write(value);
    adc_end_ = t + static_cast<std::int64_t>(devices::Adc0844::kConversionUs) * (kCpuHz / 1'000'000);
    adc_daisy_.state = adc_.ready();
  }
  std::uint8_t adc_read(std::int64_t t) {
    polled_ = true;
    if (adc_end_ != kNever && t >= adc_end_) {
      for (int i = 0; i < devices::Adc0844::kConversionUs; ++i) {
        adc_.tick();
      }
      adc_end_ = kNever;
    }
    const auto v = adc_.read();
    adc_daisy_.state = adc_.ready();
    return v;
  }

  // ---- the ROM switch and the reset ports ----
  std::uint8_t rom_toggle() {
    rom_enabled_ = !rom_enabled_;
    return 0xFF;
  }
  void reset_psg_fdc() {
    psg_.update(synth_, static_cast<int>(std::max<std::int64_t>(cpu_.TotalExecutedCycles, 0)));
    psg_.reset();
    disk_->reset(now());
    keyboard_line_ = 0;
  }

  // ---- power and reset ----
  void power_on() {
    for (std::size_t i = 0; i < ram_.size(); ++i) {
      ram_[i] = (i & 0x80) == 0 ? 0x00 : 0xFF;
    }
    const auto cycles = cpu_.TotalExecutedCycles;
    cpu_.Reset();
    cpu_.TotalExecutedCycles = cycles;
    vdp_.power_on();
    psg_.reset();
    ctc_.reset();
    pio_.reset();
    adc_.reset();
    usart_.reset();
    reset_machine();
  }

  void reset_machine() {
    cpu_.ResetLine();
    vdp_.reset();
    psg_.update(synth_, static_cast<int>(std::max<std::int64_t>(cpu_.TotalExecutedCycles, 0)));
    psg_.reset();
    ctc_.reset();
    pio_.reset();
    adc_.reset();
    usart_.reset();
    disk_->reset(now());
    rom_enabled_ = true;
    keyboard_line_ = 0;
    keyboard_data_ = 0xFF;
    matrix_.fill(0xFF);
    graph_ = ctrl_ = shift_ = false;
    fire_.fill(false);
    fire_prev_ = false;
    keyboard_daisy_.state = false;
    keyboard_daisy_.mask = true;
    adc_daisy_.state = false;
    adc_daisy_.mask = true;
    fire_daisy_.state = false;
    fire_daisy_.mask = true;
    adc_end_ = kNever;
    ack_vector_ = 0xFF;
    last_fetch_ = 0;
    next_keyboard_ = now();
    next_sync_ = now();
  }

  // ---- MediaBay ----
  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  [[nodiscard]] bool disk_slot(std::size_t slot) const {
    return slot < media_slots_.size() && static_cast<int>(slot) < disk_->drive_count();
  }

  void load_drive(std::size_t d) {
    in_drive_[d] = disks_[d].current();
    const auto* e = disks_[d].current_entry();
    disk_->drive(static_cast<int>(d)).disk = e != nullptr ? e->value : nullptr;
  }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (!disk_slot(slot)) {
      throw std::out_of_range("no such slot on this Einstein");
    }
    devices::FluxDisk flux;
    try {
      flux = einstein::load_einstein_disk(image, name);
    } catch (const devices::DiskFormatError& e) {
      throw std::runtime_error(e.what());
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    const auto index = disks_[slot].add(std::move(name), hash, std::make_shared<devices::FluxDisk>(std::move(flux)));
    if (!disks_[slot].current()) {
      select(slot, index);
    }
    return index;
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (!disk_slot(slot)) {
      return;
    }
    disk_->catch_up(now());
    disks_[slot].set_current(index);
    load_drive(slot);
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (!disk_slot(slot)) {
      return;
    }
    auto& q = disks_[slot];
    if (q.current() == index) {
      select(slot, std::nullopt);
    }
    q.remove(index);
    in_drive_[slot] = q.current();
  }
  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    return disk_slot(slot) ? disks_[slot].names() : std::vector<std::string>{};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    return disk_slot(slot) ? disks_[slot].current() : std::nullopt;
  }
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    const auto* e = disk_slot(slot) ? disks_[slot].current_entry() : nullptr;
    return e != nullptr ? std::optional<bool>(e->value->write_protected) : std::nullopt;
  }
  bool set_write_protected(std::size_t slot, bool on) override {
    const auto* e = disk_slot(slot) ? disks_[slot].current_entry() : nullptr;
    if (e == nullptr) {
      return false;
    }
    e->value->write_protected = on;
    return true;
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (!disk_slot(slot)) {
      return std::nullopt;
    }
    const auto& q = disks_[slot];
    if (index >= q.entries().size() || !q.entries()[index].value->has_writes()) {
      return std::nullopt;
    }
    return Written{einstein::dsk_from_flux(*q.entries()[index].value), "dsk"};
  }

  // ---- DriveLight, DriveActivity and DiskInfo ----
  [[nodiscard]] bool light_on() const override { return disk_->busy(); }
  [[nodiscard]] std::string light_label() const override { return "Disk"; }

  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> out;
    for (int d = 0; d < disk_->drive_count(); ++d) {
      const auto& drive = disk_->drive(d);
      DriveActivity::Drive a;
      a.kind = "3inch";
      a.motor = drive.motor_on;
      a.disk = drive.disk != nullptr;
      a.steps = drive.steps_taken;
      a.step_ms = drive.track_to_track_ms();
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
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return einstein::keyboard_rows(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"einstein"}; }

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
            {"ROM enabled", rom_enabled_ ? 1u : 0u, 1}};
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
      std::uint16_t reg;
    };
    static constexpr Single kSingles[] = {{"A", C::A}, {"F", C::F}, {"I", C::I}, {"R", C::R}};
    for (const auto& s : kSingles) {
      if (name == s.name) {
        c.Regs[s.reg] = v8;
        return true;
      }
    }
    if (name == "ROM enabled") {
      rom_enabled_ = value != 0;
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
  struct VdpRegsDomain final : MemoryDomain {
    const Einstein* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "VDP Registers"; }
    [[nodiscard]] std::uint64_t size() const override { return 9; } // (R0-R7, then the status)
    [[nodiscard]] bool writable() const override { return false; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      return a < 8 ? m->vdp_.reg(static_cast<int>(a)) : m->vdp_.status();
    }
    void poke(std::uint64_t, std::uint8_t) override {}
  };
  struct SystemBusDomain final : MemoryDomain {
    Einstein* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      return m->peek_bus(static_cast<std::uint16_t>(a));
    }
    void poke(std::uint64_t a, std::uint8_t v) override { m->ram_[a & 0xFFFF] = v; }
  };

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      ram_domain_.rebind(ram_);
      mos_domain_.rebind(mos_);
      vram_domain_.rebind(vdp_.vram());
      bus_domain_.m = this;
      vdp_regs_domain_.m = this;
      domain_ptrs_ = {&ram_domain_, &bus_domain_, &vram_domain_, &mos_domain_, &vdp_regs_domain_};
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return domains()[0]; }

  // ---- the machine ----
  Setup setup_;
  Cpu cpu_;
  Tms9918 vdp_;
  devices::Ay3891x psg_;
  devices::StereoSynth synth_;
  devices::Z80Ctc ctc_;
  devices::Z80Pio pio_;
  devices::Adc0844 adc_;
  I8251 usart_;
  std::unique_ptr<einstein::Disk> disk_;
  std::vector<std::uint8_t> ram_;
  std::uint8_t mos_[0x2000]{}; // the 8K MOS, copied into a plain array for the memory domain

  // the interrupt daisy chain's plain devices
  GenericDaisy keyboard_daisy_, adc_daisy_, fire_daisy_;

  // the keyboard and joysticks
  std::array<std::array<std::int16_t, 8>, 8> key_index_{};
  std::array<std::uint8_t, 8> matrix_{0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  std::uint8_t keyboard_line_ = 0, keyboard_data_ = 0xFF;
  bool graph_ = false, ctrl_ = false, shift_ = false;
  std::array<bool, kJoysticks> fire_{};
  bool fire_prev_ = false;
  std::array<std::uint8_t, kJoysticks> stick_x_{128, 128}, stick_y_{128, 128};
  std::int64_t psg_time_ = 0;
  std::int64_t adc_end_ = kNever;

  // the PIO's other lines (not state the machine reads, kept for the state's sake)
  std::uint8_t centronics_data_ = 0;
  bool pio_ardy_ = false, user_brdy_ = false;

  // the disks
  std::array<MediaQueue<std::shared_ptr<devices::FluxDisk>>, 2> disks_;
  std::array<std::optional<std::size_t>, 2> in_drive_;
  mutable std::array<const devices::FluxDisk*, 2> report_disk_{};
  mutable std::array<std::uint64_t, 2> report_changes_{};
  mutable std::array<std::optional<DiskInfo::Report>, 2> report_{};
  std::vector<MediaSlot> media_slots_;

  // the machine's timing
  std::int64_t frame_base_ = 0;
  std::int64_t vdp_frame_end_ = 0;
  std::int64_t next_sync_ = 0;
  std::int64_t next_keyboard_ = 0;
  bool rom_enabled_ = true;
  bool power_held_ = false, reset_held_ = false, polled_ = false;
  std::uint8_t ack_vector_ = 0xFF;
  std::uint8_t last_fetch_ = 0;
  FrameCounters counters_;
  std::span<const std::int16_t> audio_;

  // the controls
  ControllerDefinition controller_def_;
  std::array<std::array<std::size_t, 2>, kJoysticks> stick_axis_{};
  std::array<std::size_t, kJoysticks> stick_button_{};
  std::size_t btn_graph_ = 0, btn_ctrl_ = 0, btn_shift_ = 0, btn_reset_ = 0, btn_power_ = 0;

  // the debug hooks (not state)
  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool interrupt_taken_ = false;

  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain vram_domain_{"VRAM", {}};
  ByteSpanDomain mos_domain_{"MOS ROM", {}};
  VdpRegsDomain vdp_regs_domain_;
  SystemBusDomain bus_domain_;
  std::vector<MemoryDomain*> domain_ptrs_;
};

std::uint8_t Link::FetchMemory(std::uint16_t a) {
  const auto v = m->read(a);
  // RETI (ED 4D), seen on the bus by the daisy chain as the CPU fetches it
  if (v == 0x4D && m->last_fetch_ == 0xED) {
    m->reti();
  }
  m->last_fetch_ = v;
  return v;
}
std::uint8_t Link::ReadMemory(std::uint16_t a) {
  if (m->ram_access_hook_) [[unlikely]] {
    m->ram_access_hook_(a, false);
  }
  return m->read(a);
}
void Link::WriteMemory(std::uint16_t a, std::uint8_t v) { m->write(a, v); }
std::uint8_t Link::ReadHardware(std::uint16_t port) { return m->in(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t v) { m->out(port, v); }
std::uint8_t Link::FetchDB() { return m->ack_vector_; }
void Link::IRQACKCallback() { m->acknowledge(); }
void Link::OnExecFetch(std::uint16_t) {}

class EinsteinFactory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    std::vector<emu::MachinePreset> presets;
    presets.push_back({"einstein",
                       "Tatung Einstein",
                       "The Einstein with its one 3-inch drive.",
                       {{"disk_drives", emu::SettingValue(std::string("1"))}}});
    presets.push_back({"einstein-2",
                       "Tatung Einstein with two drives",
                       "The Einstein with a second 3-inch drive.",
                       {{"disk_drives", emu::SettingValue(std::string("2"))}}});
    return presets;
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"einstein",
                                "TatungEinstein",
                                "Tatung Einstein",
                                "Tatung Einstein",
                                "Vitrine contributors",
                                "The Tatung Einstein TC-01: a Z80 with a TMS9929A, an AY-3-8910 and 3-inch disks, "
                                "running MOS 1.2 or 1.21.",
                                "Tatung", 1984};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 4 MHz", "Texas Instruments TMS9129", "General Instrument AY-3-8910", "64K",
         "3-inch disk (WD1770)"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"einstein.mos12",
         "MOS 1.2 (the i023 ROM, 8K)",
         false,
         {{"a02125d8ebcda48aa784adbb42a8b2d7ef3a4b77", 8192, "MOS 1.2 (mos12.i023)", S::Ideal}}},
        {"einstein.mos121",
         "MOS 1.21 (the i023 ROM, 8K)",
         false,
         {{"f75aaaa777d0fd92225acba291f6bf428b341d3e", 8192, "MOS 1.21 (mos121.i023)", S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Einstein>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> b{
        {"Key Esc", "Escape"},
        {"Key Tab", "Tab"},
        {"Key Caps Lock", "CapsLock"},
        {"Key Ctrl", "Left Ctrl, Right Ctrl"},
        {"Key Shift", "Left Shift, Right Shift"},
        {"Key Graph", "Left Alt"},
        {"Key Break", "Pause"},
        {"Key Enter", "Return"},
        {"Key Space", "Space"},
        {"Key Delete", "Backspace"},
        {"Key Minus", "-"},
        {"Key Equals", "="},
        {"Key Backslash", "\\"},
        {"Key Semicolon", ";"},
        {"Key Colon", "'"},
        {"Key Comma", ","},
        {"Key Period", "."},
        {"Key Slash", "/"},
        {"Key Left", "Left"},
        {"Key Right", "Right"},
        {"Key Up", "Up"},
        {"Key Down", "Down"},
        // (F0-F7: the host's hotkeys are on the PC's F-keys; left for the on-screen keyboard and remapping)
    };
    for (char c = '0'; c <= '9'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
    }
    for (char c = 'A'; c <= 'Z'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
    }
    for (int p = 1; p <= 2; ++p) {
      const auto pad = "Pad" + std::to_string(p) + " ";
      const auto n = "P" + std::to_string(p) + " ";
      b[n + "X"] = pad + "LStickLeft, " + pad + "LStickRight";
      b[n + "Y"] = pad + "LStickUp, " + pad + "LStickDown";
      b[n + "Button 1"] = pad + "A";
    }
    return b;
  }
};

} // namespace

const emu::CoreFactory& einstein_factory() {
  static const EinsteinFactory factory;
  return factory;
}

} // namespace vitrine::cores
