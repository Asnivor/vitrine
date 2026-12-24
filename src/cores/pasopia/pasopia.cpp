// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Toshiba's Pasopia (PA7010, 1982) and Pasopia 7 (PA7007, 1983): a Z80A at 3.99 MHz, a 6845, and a CTC and a PIO that
// interrupt for the keyboard, the clock and the cassette. The first has 16K of video memory behind an 8255 and a beeper.
// The 7 has three planes of 16K in the CPU's memory, a palette and two SN76489s, and BIOS and BASIC in 48K of ROM. Both
// take PACs, cartridges of ROM or battery-backed RAM behind four ports.
//
// The Pasopia 7 is from its circuit diagrams and ROMs; the first Pasopia from MAME's driver
// (src/mame/toshiba/pasopia.cpp, BSD-3-Clause, Angelo Salese and AJR) and its ROM. See docs/pasopia.md.

#include "cores/pasopia/pasopia.h"

#include "cores/pasopia/disk_unit.h"
#include "cores/pasopia/display.h"
#include "cores/pasopia/keyboard.h"
#include "cores/pasopia/pac.h"
#include "cores/pasopia/video.h"
#include "cores/pasopia/video7.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/io/z80ctc/z80ctc.h"
#include "devices/io/z80pio/z80pio.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/sn76489/sn76489.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using pasopia::Display;
using pasopia::PacSlot;

constexpr const char* kPasopia = "pasopia";
constexpr const char* kPasopia7 = "pasopia7";

// The CPU's clock is a quarter of a 15.9744 MHz crystal's, the picture's comes from one of 14.31818 MHz. A frame is
// the picture's, to the nearest CPU cycle.
constexpr int kClockHz = 3'993'600;
constexpr int kFrameCycles = 66'647;

constexpr std::size_t kRamSize = 0x10000;
constexpr std::size_t kPageSize = 0x4000;
constexpr std::size_t kPages = 4;
constexpr std::size_t kBiosSize = 0x4000;
constexpr std::size_t kBasicSize = 0x8000;

// The port &3C, which places the memory. Of the first Pasopia only bit 1 is known.
constexpr std::uint8_t kBankMask = 0x03;
constexpr std::uint8_t kBiosIn = 0x01;
constexpr std::uint8_t kAllRam = 0x02;
constexpr std::uint8_t kVideoWindow = 0x04;
constexpr std::uint8_t kPortsToMemory = 0x08;

// The I/O control 8255 at &20: port A out,
constexpr std::uint8_t kSoundMuted = 0x02;
constexpr std::uint8_t kTapeOut = 0x10;
constexpr std::uint8_t kMotorOff = 0x20;
// port B in,
constexpr std::uint8_t kTapeIn = 0x20;
// and port C both ways.
constexpr std::uint8_t kNmiOff = 0x80;
constexpr std::uint8_t kRamInOldModel = 0x04;

constexpr std::uint8_t kSpeakerOn = 0x80; // the PIO's port A

// The SN76489s run at half the CPU's clock, and count every 16 of theirs. They hold the CPU for 32 while they take
// a byte.
constexpr int kPsgCycles = 32;
constexpr int kPsgWait = 64;

constexpr std::uint8_t kFloating = 0xFF;

// The ROMs' waits for the tape's next edge, which they time with the CTC's channel 0, a timer of 16 clocks a count.
// The BIOS's (at &6932): IN A,(&31); AND 8; RET Z; IN A,(&28); CP 4; DI; JR NC; EI; IN A,(&21); AND &20; CP H; JR Z.
constexpr std::array<std::uint8_t, 20> kBiosEdgeWait = {0xDB, 0x31, 0xE6, 0x08, 0xC8, 0xDB, 0x28, 0xFE, 0x04, 0xF3,
                                                        0x30, 0x01, 0xFB, 0xDB, 0x21, 0xE6, 0x20, 0xBC, 0x28, 0xEC};
// T-BASIC's (at &14E5): CALL &068B; IN A,(&28); CP &10; DI; JR NC; EI; IN A,(&21); XOR C; AND &20; JR Z. The routine
// looks for the STOP key: LD A,(nn); CP 3; RET NZ.
constexpr std::array<std::uint8_t, 18> kBasicEdgeWait = {0xCD, 0x8B, 0x06, 0xDB, 0x28, 0xFE, 0x10, 0xF3, 0x30,
                                                         0x01, 0xFB, 0xDB, 0x21, 0xA9, 0xE6, 0x20, 0x28, 0xEE};
struct EdgeWait {
  std::span<const std::uint8_t> code;
  int cycles;  // a pass
  int fetches; // and the opcodes it fetches
  int counts;  // of the CTC, from which on it takes another way
};
constexpr std::array<EdgeWait, 2> kEdgeWaits = {{
    {kBiosEdgeWait, 91, 11, 4},
    {kBasicEdgeWait, 116, 12, 16},
}};
constexpr int kCtcPrescale = 16;

std::vector<std::uint8_t> load_rom(const CoreCreateParams& params, const char* id, std::size_t size) {
  auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (!data || data->size() != size) {
    throw std::runtime_error(std::string("The Pasopia needs its firmware (") + id + "): see the firmware manager.");
  }
  return std::move(*data);
}

class Pasopia;

struct Link {
  Pasopia* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t address);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback();
};
using Cpu = devices::Z80<Link>;

class Pasopia final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit Pasopia(const CoreCreateParams& params)
      : MachineBase("Toshiba Pasopia", kClockHz, kFrameCycles),
        seven_(params.sync_settings.get_string("model") == kPasopia7), cpu_(Link{this}),
        keyboard_(controller_, seven_),
        cassette_({},
                  [](std::span<const std::uint8_t> image, std::string_view) { return devices::read_tape(image); },
                  clock_, kClockHz),
        pac_slots_{PacSlot({"pac1", "PAC socket 1", {"bin", "pac"}, true}),
                   PacSlot({"pac2", "PAC socket 2", {"bin", "pac"}, true})},
        disks_(kClockHz), lights_(cassette_, disks_.station()),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    accelerate_ = sync.get_bool("accelerate");
    disks_fitted_ = sync.get_bool("disk_unit");
    load_firmware(params);
    fit_pac(params, 0, sync.get_string("pac1"));
    fit_pac(params, 1, sync.get_string("pac2"));

    cassette_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));
    for (std::size_t socket = 0; socket < pac_sockets(); ++socket) {
      bay_.attach(pac_slots_[socket]);
    }
    if (disks_fitted_) {
      disks_.attach(bay_);
    }
    connect_chips();

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(basic_domain_);
    if (seven_) {
      add_domain(bios_domain_);
      add_domain(planes_domain_);
    }
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(lights_);
    if (disks_fitted_) {
      offer<DriveActivity>(disks_.station());
      offer<DiskInfo>(disks_.station());
    }
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    if (!reset_held_) {
      cpu_.SetNonMaskableInterrupt(false);
      stopped_ = false;
    }
    keyboard_.sample(input);
    cassette_.sample(input);
    pio_.port_b_write(keys());
    render_ = flags.render_video;

    while (frame_cycle_ < kFrameCycles) {
      if (clock_ >= next_sync_) {
        run_timers();
      }
      if (stall_ > 0) {
        --stall_;
      } else if (!stopped_) {
        cpu_.ExecuteOne();
      }
      advance_clock(1);
    }

    draw_until(Display::kFrameTicks);
    display_.end_frame();
    run_psgs(kFrameCycles);
    psg_cycle_ -= kFrameCycles;
    if (disks_fitted_) {
      disks_.catch_up(clock_);
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return display_.view(); }

  void put_settings(const SettingsValues& settings) override {
    beeper_.set_volume(static_cast<int>(settings.get_int("volume")));
    psg_volume_ = static_cast<int>(settings.get_int("psg_volume"));
    set_psg_volume();
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("pasopia", 1, [&] {
      cpu_.sync_state(archive);
      ctc_.sync_state(archive);
      pio_.sync_state(archive);
      video_ppi_.sync_state(archive);
      crt_ppi_.sync_state(archive);
      control_ppi_.sync_state(archive);
      display_.sync_state(archive);
      if (seven_) {
        video7_.sync_state(archive);
        for (devices::Sn76489& psg : psgs_) {
          psg.sync_state(archive);
        }
      } else {
        video_.sync_state(archive);
      }
      beeper_.sync_state(archive);
      cassette_.sync_state(archive);
      for (std::size_t socket = 0; socket < pac_sockets(); ++socket) {
        pac_slots_[socket].sync_state(archive);
      }
      if (disks_fitted_) {
        disks_.sync_state(archive);
      }
      archive.sync_array("ram", std::span(ram_));
      archive.sync("memory_control", memory_control_);
      archive.sync("starting", starting_);
      archive.sync("stopped", stopped_);
      archive.sync("ports_to_memory", ports_to_memory_);
      archive.sync("last_fetch", last_fetch_);
      archive.sync("interrupt_vector", interrupt_vector_);
      archive.sync("stall", stall_);
      archive.sync("next_sync", next_sync_);
      archive.sync("timer_ahead", timer_ahead_);
      archive.sync("psg_cycle", psg_cycle_);
      archive.sync("tape_seen", tape_seen_);
      archive.sync("previous_instruction", previous_instruction_);
    });
    if (archive.is_reading()) {
      place_memory();
      set_psg_volume();
    }
  }

private:
  enum class Chip : std::uint8_t { kVideo, kCrt, kControl };

  // The three 8255s' wiring.
  struct Lines {
    Pasopia& machine;
    Chip chip;
    void ppi_port_a_output(int /*value*/) {}
    void ppi_port_c_output(int /*latch*/, bool /*lower_out*/, bool /*upper_out*/) {}
    [[nodiscard]] int ppi_port_a_input() { return kFloating; }
    [[nodiscard]] int ppi_port_b_input() { return machine.port_b_pins(chip); }
    [[nodiscard]] int ppi_port_c_pins() { return machine.port_c_pins(chip); }
  };
  using Ppi = devices::Ppi8255<Lines>;

  // What an 8255 puts on its pins: a port that is an input floats high.
  static std::uint8_t pins_a(const Ppi& ppi) { return static_cast<std::uint8_t>(ppi.port_a_bus()); }
  static std::uint8_t pins_b(const Ppi& ppi) { return ppi.dir_b_input() ? kFloating : ppi.port_b_latch(); }
  static std::uint8_t pins_c(const Ppi& ppi) {
    const int inputs = (ppi.dir_cl_input() ? 0x0F : 0) | (ppi.dir_cu_input() ? 0xF0 : 0);
    return static_cast<std::uint8_t>(ppi.port_c_latch() | inputs);
  }

  // ---- fitting out ----
  void load_firmware(const CoreCreateParams& params) {
    if (seven_) {
      bios_ = load_rom(params, "pasopia.bios7", kBiosSize);
      basic_ = load_rom(params, "pasopia.basic7", kBasicSize);
      video7_.set_font(load_rom(params, "pasopia.font7", pasopia::Video7::kFontSize));
    } else {
      basic_ = load_rom(params, "pasopia.tbasic", kBasicSize);
      video_.set_font(load_rom(params, "pasopia.font", pasopia::Video::kFontSize));
    }
    bios_domain_.rebind(std::span<std::uint8_t>(bios_));
    basic_domain_.rebind(std::span<std::uint8_t>(basic_));
  }

  void fit_pac(const CoreCreateParams& params, std::size_t socket, const std::string& kind) {
    if (socket >= pac_sockets()) {
      return;
    }
    if (kind == "ram16") {
      pac_slots_[socket].fit_ram(0x4000);
    } else if (kind == "ram32") {
      pac_slots_[socket].fit_ram(0x8000);
    } else if (kind == "ram64") {
      pac_slots_[socket].fit_ram(0x10000);
    } else if (kind == "kanji") {
      pac_slots_[socket].fit_kanji(load_rom(params, "pasopia.kanji", PacSlot::kKanjiSize));
    }
  }

  [[nodiscard]] std::size_t pac_sockets() const { return seven_ ? 1 : 2; }

  void connect_chips() {
    pio_.int_callback = [this](bool) { update_interrupt(); };
    pio_.in_pa = [this] { return pio_.output_a(); };
    pio_.in_pb = [this] {
      polled_ = true;
      return keys();
    };
    pio_.out_pa = [this](std::uint8_t value) { port_a_changed(value); };
    pio_.out_pb = [](std::uint8_t) {};
    // Channels 0 and 2 count the CPU's clock, and 1 and 3 what they put out.
    ctc_.set_trigger_clock(0, 1, 0);
    ctc_.set_trigger_clock(2, 1, 0);
    ctc_.set_zero_count_listener(
        [](void* machine, int channel, std::int64_t cycle) {
          static_cast<Pasopia*>(machine)->zero_count(channel, cycle);
        },
        this);
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    video_.power_on();
    video7_.power_on();
    display_.power_on();
    for (devices::Sn76489& psg : psgs_) {
      psg.reset(true);
    }
    reset_everything();
  }

  // The Pasopia 7's reset switch is a non-maskable interrupt, whose routine starts BASIC again with the program kept.
  void reset_line() override {
    if (seven_ && (pins_c(control_ppi_) & kNmiOff) == 0) {
      cpu_.SetNonMaskableInterrupt(true);
    } else {
      reset_everything();
      stopped_ = true;
    }
  }

  void reset_everything() {
    video_ppi_.reset();
    crt_ppi_.reset();
    control_ppi_.reset();
    ctc_.reset();
    pio_.reset();
    display_.reset();
    video_.reset();
    video7_.reset();
    for (PacSlot& slot : pac_slots_) {
      slot.reset();
    }
    disks_.reset(clock_);
    memory_control_ = 0;
    starting_ = true;
    ports_to_memory_ = false;
    last_fetch_ = 0;
    stall_ = 0;
    place_memory();
    control_changed();
    cpu_.ResetLine();
    cpu_.SetNonMaskableInterrupt(false);
    update_interrupt();
    next_sync_ = clock_;
  }

  // ---- memory ----
  // Where the CPU reads each 16K from; writing always goes to the RAM, or to the picture's window.
  void place_memory() {
    for (std::size_t page = 0; page < kPages; ++page) {
      pages_[page] = ram_.data() + page * kPageSize;
    }
    const int bank = memory_control_ & kBankMask;
    if (seven_ && starting_) {
      pages_[0] = bios_.data();
      pages_[1] = bios_.data();
    } else if (seven_ ? bank != kAllRam : (bank & kAllRam) == 0) {
      pages_[0] = basic_.data();
      pages_[1] = seven_ && bank == kBiosIn ? bios_.data() : basic_.data() + kPageSize;
    }
    video_window_ = seven_ && (memory_control_ & kVideoWindow) != 0;
  }
  [[nodiscard]] bool in_picture(std::uint16_t address) const { return video_window_ && (address >> 14) == 2; }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    const int offset = address & (kPageSize - 1);
    return in_picture(address) ? video7_.peek(offset) : pages_[address >> 14][offset];
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (in_picture(address)) {
      video7_.write(address & (kPageSize - 1), value);
    } else {
      ram_[address] = value;
    }
  }
  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) {
    if (in_picture(address)) {
      wait_for_picture();
      return video7_.read(address & (kPageSize - 1));
    }
    return peek(address);
  }
  void write_memory(std::uint16_t address, std::uint8_t value) {
    if (in_picture(address)) {
      draw_until(tick());
      wait_for_picture();
    }
    poke(address, value);
  }

  // ---- the picture ----
  // The place in the frame, in periods of the video clock.
  [[nodiscard]] int tick() const {
    return static_cast<int>(static_cast<std::int64_t>(frame_cycle_) * Display::kFrameTicks / kFrameCycles);
  }
  void draw_until(int until) {
    if (seven_) {
      video7_.run_until(until, render_);
    } else {
      video_.run_until(until, render_);
    }
  }
  // The video memory serves the CPU once in each character of 8 periods: it waits for the next.
  void wait_for_picture() {
    const int periods = Display::kNarrowTicks - tick() % Display::kNarrowTicks;
    stall_ += (periods * kFrameCycles + Display::kFrameTicks - 1) / Display::kFrameTicks;
  }

  // ---- ports ----
  [[nodiscard]] std::uint8_t read_port(std::uint16_t address) {
    if (ports_to_memory_) {
      ports_to_memory_ = false;
      return read_memory(address);
    }
    const auto port = static_cast<std::uint8_t>(address & 0xFF);
    const int reg = port & 3;
    switch (port >> 2) {
    case 0x00 >> 2:
      return seven_ ? kFloating : static_cast<std::uint8_t>(video_ppi_.read(reg));
    case 0x08 >> 2:
      draw_until(tick());
      return static_cast<std::uint8_t>(crt_ppi_.read(reg));
    case 0x0C >> 2:
      return seven_ ? static_cast<std::uint8_t>(video_ppi_.read(reg)) : kFloating;
    case 0x10 >> 2:
    case 0x14 >> 2:
      draw_until(tick());
      return (port & 1) != 0 ? display_.read_data() : kFloating;
    case 0x18 >> 2:
      return pac_slots_[0].read();
    case 0x1C >> 2:
      return seven_ ? kFloating : pac_slots_[1].read();
    case 0x20 >> 2:
      return static_cast<std::uint8_t>(control_ppi_.read(reg));
    case 0x28 >> 2:
      return ctc_.read(reg, timer_now());
    case 0x30 >> 2:
      return pio_.read(reg);
    case 0xE0 >> 2:
    case 0xE4 >> 2:
      return disks_fitted_ ? disks_.read(port & 7, clock_) : kFloating;
    default:
      return kFloating;
    }
  }

  void write_port(std::uint16_t address, std::uint8_t value) {
    if (ports_to_memory_) {
      ports_to_memory_ = false;
      write_memory(address, value);
      return;
    }
    const auto port = static_cast<std::uint8_t>(address & 0xFF);
    debug_.port_write(port, value);
    const int reg = port & 3;
    switch (port >> 2) {
    case 0x00 >> 2:
      if (!seven_) {
        write_video_ppi(reg, value);
      }
      break;
    case 0x08 >> 2:
      draw_until(tick());
      crt_ppi_.write(reg, value);
      crt_changed();
      break;
    case 0x0C >> 2:
      if (seven_) {
        write_video_ppi(reg, value);
      }
      break;
    case 0x10 >> 2:
    case 0x14 >> 2:
      draw_until(tick());
      if ((port & 1) != 0) {
        display_.write_data(value);
      } else {
        display_.write_index(value);
      }
      break;
    case 0x18 >> 2:
      pac_slots_[0].write(reg, value);
      break;
    case 0x1C >> 2:
      if (!seven_) {
        pac_slots_[1].write(reg, value);
      }
      break;
    case 0x20 >> 2:
      control_ppi_.write(reg, value);
      control_changed();
      break;
    case 0x28 >> 2:
      ctc_.write(reg, value, timer_now());
      next_sync_ = clock_;
      break;
    case 0x30 >> 2:
      pio_.write(reg, value);
      break;
    case 0x38 >> 2:
      if (seven_ && reg >= 2) {
        write_psg(static_cast<std::size_t>(reg - 2), value);
      }
      break;
    case 0x3C >> 2:
      memory_control_ = value;
      starting_ = false;
      ports_to_memory_ = seven_ && (value & kPortsToMemory) != 0;
      place_memory();
      break;
    case 0xE0 >> 2:
    case 0xE4 >> 2:
      if (disks_fitted_) {
        disks_.write(port & 7, value, clock_);
      }
      break;
    default:
      break;
    }
  }

  // ---- the 8255s ----
  void write_video_ppi(int reg, std::uint8_t value) {
    draw_until(tick());
    video_ppi_.write(reg, value);
    if (seven_) {
      video7_.write_planes(pins_a(video_ppi_));
      video7_.write_attribute(pins_b(video_ppi_));
      video7_.write_control(pins_c(video_ppi_));
    } else {
      video_.write_address(pins_a(video_ppi_));
      video_.write_data(pins_b(video_ppi_));
    }
  }
  void crt_changed() {
    if (seven_) {
      video7_.write_mode(pins_a(crt_ppi_));
    } else {
      video_.write_mode(pins_a(crt_ppi_));
      video_.write_control(pins_c(crt_ppi_));
    }
  }
  void control_changed() {
    const std::uint8_t out = pins_a(control_ppi_);
    cassette_.output((out & kTapeOut) != 0);
    cassette_.motor((out & kMotorOff) == 0);
    run_psgs(frame_cycle_);
    set_psg_volume();
  }

  [[nodiscard]] int port_b_pins(Chip chip) {
    if (chip == Chip::kCrt) {
      return seven_ ? video7_.status() : video_.status();
    }
    if (chip == Chip::kControl) {
      // the printer's lines are high with none there: busy, and out of order
      tape_seen_ = cassette_.playing() && cassette_.ear();
      return tape_seen_ ? kFloating : kFloating & ~kTapeIn;
    }
    return kFloating;
  }
  [[nodiscard]] int port_c_pins(Chip chip) const {
    if (chip == Chip::kVideo) {
      return seven_ ? kFloating : video_.read_data();
    }
    if (chip == Chip::kControl) {
      if (seven_) {
        return memory_control_ & (kBiosIn | kAllRam);
      }
      return (memory_control_ & kAllRam) != 0 ? kRamInOldModel : 0;
    }
    return kFloating;
  }

  // ---- the keyboard and the speaker, on the PIO ----
  [[nodiscard]] std::uint8_t keys() const { return keyboard_.rows(pio_.output_a()); }
  void port_a_changed(std::uint8_t value) {
    if ((value & kSpeakerOn) == 0) {
      set_speaker(false, frame_cycle_); // the flip-flop is held clear
    }
    pio_.port_b_write(keyboard_.rows(value));
  }
  void set_speaker(bool level, std::int64_t cycle) {
    const std::int64_t last = kFrameCycles - 1;
    beeper_.set_level(synth_, static_cast<std::uint32_t>(std::clamp<std::int64_t>(cycle, 0, last)), level);
  }

  // ---- the CTC ----
  // Its time runs ahead of the machine's by the waits for the tape that were cut short.
  [[nodiscard]] std::int64_t timer_now() const { return clock_ + timer_ahead_; }
  void run_timers() {
    ctc_.run_to(timer_now());
    const std::int64_t next = ctc_.next_event();
    next_sync_ = next == devices::Z80Ctc::kNever ? next : std::max(next - timer_ahead_, clock_ + 1);
    update_interrupt();
  }
  void zero_count(int channel, std::int64_t cycle) {
    if (channel == 0) {
      ctc_.pulse_trigger(1, cycle);
    } else if (channel == 1) {
      if ((pio_.output_a() & kSpeakerOn) != 0) {
        set_speaker(!beeper_.level(), cycle - timer_ahead_ - clock_ + frame_cycle_);
      }
    } else {
      ctc_.pulse_trigger(3, cycle);
    }
  }

  // ---- interrupts: the CTC is first in the chain, then the PIO ----
  void update_interrupt() {
    cpu_.FlagI = ctc_.interrupt_request() || (ctc_.ieo(true) && pio_.interrupt_request());
  }
  void acknowledge_interrupt() {
    ctc_.run_to(timer_now());
    if (ctc_.interrupt_request()) {
      interrupt_vector_ = ctc_.acknowledge();
    } else if (ctc_.ieo(true) && pio_.interrupt_request()) {
      interrupt_vector_ = pio_.acknowledge();
    } else {
      interrupt_vector_ = kFloating;
    }
    update_interrupt();
  }
  void return_from_interrupt() {
    if (ctc_.ieo(true)) {
      pio_.reti();
    } else {
      ctc_.reti();
    }
    update_interrupt();
  }

  // ---- the SN76489s ----
  void run_psgs(int until) {
    if (!seven_) {
      psg_cycle_ = std::max(psg_cycle_, until);
      return;
    }
    while (psg_cycle_ + kPsgCycles <= until) {
      psg_cycle_ += kPsgCycles;
      const auto time = static_cast<std::uint32_t>(std::clamp(psg_cycle_, 0, kFrameCycles - 1));
      for (devices::Sn76489& psg : psgs_) {
        psg.tick(false, 0, synth_, time);
      }
    }
  }
  void write_psg(std::size_t chip, std::uint8_t value) {
    run_psgs(frame_cycle_);
    psgs_[chip].write_byte(value);
    stall_ += kPsgWait;
  }
  void set_psg_volume() {
    const bool muted = (pins_a(control_ppi_) & kSoundMuted) != 0;
    for (devices::Sn76489& psg : psgs_) {
      psg.set_volume(muted ? 0 : psg_volume_);
    }
  }

  // ---- the loaders' waits, cut short ----
  [[nodiscard]] bool matches(const EdgeWait& wait, std::uint16_t pc) const {
    for (std::size_t index = 0; index < wait.code.size(); ++index) {
      if (peek(static_cast<std::uint16_t>(pc + index)) != wait.code[index]) {
        return false;
      }
    }
    return true;
  }
  // When the CTC next does something that a wait can notice: its count runs out, or a channel interrupts. (The beeper's
  // channel runs all the time, with a period of a few loops.)
  [[nodiscard]] std::int64_t next_timer_event() const {
    std::int64_t next = ctc_.next_event(0);
    for (int channel = 1; channel < 4; ++channel) {
      if ((ctc_.control(channel) & devices::Z80Ctc::kInterrupt) != 0) {
        next = std::min(next, ctc_.next_event(channel));
      }
    }
    return next;
  }
  // At the start of an instruction. A loop that has just come round, and has seen the tape's level as it still is,
  // would go on so until the edge, or until the CTC's count is low: the tape and the CTC move on that far at once.
  void skip_edge_wait(std::uint16_t pc) {
    const std::uint16_t previous = previous_instruction_;
    previous_instruction_ = pc;
    for (const EdgeWait& wait : kEdgeWaits) {
      if (previous != static_cast<std::uint16_t>(pc + wait.code.size() - 2) || !matches(wait, pc)) {
        continue;
      }
      if (cassette_.ear() != tape_seen_) {
        return;
      }
      const std::int64_t edge = cassette_.deck().cycles_to_next_edge(clock_);
      const std::int64_t timer = next_timer_event();
      std::int64_t passes = (edge - 1) / wait.cycles;
      if (timer != devices::Z80Ctc::kNever) {
        passes = std::min(passes, (timer - timer_now()) / wait.cycles - 1 - wait.counts * kCtcPrescale / wait.cycles);
      }
      if (passes > 0) {
        cassette_.deck().advance(clock_, passes * wait.cycles);
        timer_ahead_ += passes * wait.cycles;
        next_sync_ = clock_;
        auto& refresh = cpu_.Regs[Cpu::R];
        refresh = static_cast<std::uint8_t>((refresh & 0x80) | ((refresh + passes * wait.fetches) & 0x7F));
      }
      return;
    }
  }

  // ---- OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"pasopia"}; }

  const bool seven_;
  Cpu cpu_;
  devices::Z80Ctc ctc_;
  devices::Z80Pio pio_;
  Lines video_lines_{*this, Chip::kVideo};
  Lines crt_lines_{*this, Chip::kCrt};
  Lines control_lines_{*this, Chip::kControl};
  Ppi video_ppi_{video_lines_}; // at &00 in the first Pasopia, at &0C in the 7
  Ppi crt_ppi_{crt_lines_};
  Ppi control_ppi_{control_lines_};
  Display display_{seven_ ? Display::Chip::kHd46505s : Display::Chip::kMc6845};
  pasopia::Video video_{display_};
  pasopia::Video7 video7_{display_};
  std::array<devices::Sn76489, 2> psgs_;
  devices::OneBitBeeper beeper_{"speaker"};
  pasopia::Keyboard keyboard_;
  Cassette cassette_;
  std::array<PacSlot, 2> pac_slots_;
  pasopia::DiskUnit disks_;
  TapeAndDiskLight lights_;
  SlotBay bay_;
  bool disks_fitted_ = false;
  bool accelerate_ = true;

  std::array<std::uint8_t, kRamSize> ram_{};
  std::vector<std::uint8_t> bios_;
  std::vector<std::uint8_t> basic_;
  std::array<const std::uint8_t*, kPages> pages_{};
  bool video_window_ = false;
  std::uint8_t memory_control_ = 0;
  bool starting_ = true;         // the memory hasn't been placed since the reset
  bool ports_to_memory_ = false; // the next IN or OUT goes to memory

  bool stopped_ = false; // the reset line is held
  bool render_ = true;
  std::uint8_t last_fetch_ = 0;
  std::uint8_t interrupt_vector_ = kFloating;
  int stall_ = 0;                 // cycles that the CPU still waits
  std::int64_t next_sync_ = 0;    // when the CTC has something to do
  std::int64_t timer_ahead_ = 0;  // see timer_now()
  int psg_cycle_ = 0;             // of the frame, to which the SN76489s have run
  int psg_volume_ = 0;
  bool tape_seen_ = false;        // the level that the CPU last read
  std::uint16_t previous_instruction_ = 0;

  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain bios_domain_{"BIOS ROM", std::span<std::uint8_t>{}, false};
  ByteSpanDomain basic_domain_{"BASIC ROM", std::span<std::uint8_t>{}, false};
  ByteSpanDomain planes_domain_{"Video RAM", video7_.planes()};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) {
  const std::uint8_t value = machine_->read_memory(address);
  if (value == 0x4D && machine_->last_fetch_ == 0xED) {
    machine_->return_from_interrupt();
  }
  machine_->last_fetch_ = value;
  return value;
}
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->read_memory(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->write_memory(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) { machine_->write_port(port, value); }
std::uint8_t Link::FetchDB() { return machine_->interrupt_vector_; }
void Link::OnExecFetch(std::uint16_t address) {
  if (machine_->accelerate_ && machine_->cassette_.playing()) {
    machine_->skip_edge_wait(address);
  }
}
void Link::IRQACKCallback() { machine_->acknowledge_interrupt(); }

class PasopiaFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"pasopia",
                                "",
                                "Pasopia",
                                "Toshiba Pasopia",
                                "Vitrine contributors",
                                "Toshiba's home computers: the Pasopia of 1982 and the Pasopia 7 of 1983, with eight "
                                "colours, six voices and cartridges of battery-backed memory.",
                                "Toshiba",
                                1982};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 3.99 MHz", "Hitachi HD46505S (6845), 640x200 in 8 colours", "two SN76489s, beeper",
         "64K, 48K of video RAM", "cassette, PAC cartridges, 5.25\" disk (NEC uPD765)"},
        {"pasopia", "", "6845, 640x200 in 2 colours, 160x100 in 8", "beeper",
         "64K, 16K of video RAM", ""},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model",
                      "The Pasopia 7 has more colours and sound than the first Pasopia and another BASIC, which loads "
                      "the first one's BASIC programs but not all of its games.",
                      kPasopia7, {{kPasopia7, "Pasopia 7"}, {kPasopia, "Pasopia"}});
      const std::vector<SettingOption> pacs = {{"none", "Empty"},
                                               {"ram16", "16K RAM PAC"},
                                               {"ram32", "32K RAM PAC"},
                                               {"ram64", "64K RAM PAC"},
                                               {"kanji", "Kanji ROM PAC"}};
      schema.add_enum("pac1", "PAC socket 1",
                      "What is in the socket when no PAC's image is. BASIC keeps files on a RAM PAC, which starts "
                      "blank.",
                      "none", pacs);
      schema.add_enum("pac2", "PAC socket 2", "The same for the first Pasopia's other socket.", "none", pacs);
      schema.add_bool("disk_unit", "Disk unit",
                      "The PA7200, two 5.25\" drives. With it BASIC asks at the start how many drives there are.",
                      false);
      schema.add_bool("accelerate", "Accelerate cassette loading",
                      "The ROM's waits for the tape are cut short while it plays; the memory loaded is identical. Off, "
                      "a tape loads in real time.",
                      true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Beeper volume", "The CTC's square wave.", 50, 0, 100);
      schema.add_int("psg_volume", "SN76489 volume", "The Pasopia 7's two sound chips.", 75, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      struct File {
        const char* id;
        const char* label;
        bool required; // by the default model
        std::uint64_t size;
        const char* sha1;
      };
      constexpr std::array<File, 6> kFiles = {{
          {"pasopia.bios7", "Pasopia 7 BIOS", true, kBiosSize, "ac93ae62db4c67de815f45de98c79cfa1313857d"},
          {"pasopia.basic7", "Pasopia 7 T-BASIC7", true, kBasicSize, "5e1a91dfb293bca5cf145b0a0c63217f04003ed1"},
          {"pasopia.font7", "Pasopia 7 character ROM", true, 0x1000, "1ff5c2c35f07d7481c4c22a453192d9458590eb0"},
          {"pasopia.tbasic", "Pasopia T-BASIC", false, kBasicSize, "bbec45a3bad8d184505cc6fe1f6e2e60a7fb53f2"},
          {"pasopia.font", "Pasopia character ROM", false, 0x800, "d25327dfaa40b0f4144698e3bad43125fd8e46d0"},
          {"pasopia.kanji", "Kanji ROM PAC (PA7246)", false, PacSlot::kKanjiSize,
           "5c21cf1f241ef1fa0b41009ea41e81771729785f"},
      }};
      std::vector<FirmwareRequirement> list;
      for (const File& file : kFiles) {
        list.push_back({file.id, file.label, file.required, {{file.sha1, file.size, file.label}}});
      }
      // TOSEC's dump, whose bytes are in another order than MAME's or are another edition's
      list.back().known_dumps.push_back({"f5d849a55abf64a360a6277f47ebfe3f16d257ad", PacSlot::kKanjiSize,
                                         "Kanji ROM PAC, TOSEC's dump", KnownDump::Status::Acceptable});
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return pasopia::Keyboard::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Pasopia>(params);
  }
};

} // namespace

const emu::CoreFactory& pasopia_factory() {
  static const PasopiaFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
