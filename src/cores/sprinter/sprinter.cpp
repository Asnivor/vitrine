// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Andrei I. Holub
// Derived from: MAME @ db241df3f0
//               src/mame/sinclair/sprinter.cpp (the ports, the memory, the accelerator's accesses, interrupts) and
// src/devices/cpu/z80/z84c015.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The Peters Plus Sprinter Sp2000: a Z84C15 (a Z80 with a CTC, an SIO and a PIO) at 21 or 3.5 MHz, 4 MB of RAM, 64K of
// fast RAM, 256K of video RAM and 256K of flash ROM round an FPGA, whose configuration the ROM's loader sends at
// power-on.
//
// Ports: all but the processor's own go through a table in RAM page &40, which the BIOS fills. It has a number for each
// port in each of the modes (a Spectrum's, TR-DOS's, the Sprinter's own), and that number says what is there:
//
//   &10-&17  the floppy controller     &40      the Spectrum's keys       &C0-&CF  the machine's own registers
//   &1B      ISA address               &52      the AY                    &D0-&FF  which RAM page is where
//   &1C-&1E  the clock and its RAM     &58      a Kempston mouse
//   &20-&2B  the IDE cables            &88-&89  Covox and Covox Blaster
//   &2C-&2E  320 or 312 lines, reload  &90-&91  the AY
//
// Everything keeps time in clocks of 42 MHz. See docs/sprinter.md.

#include "cores/sprinter/sprinter.h"

#include "common/least.h"
#include "cores/ibmpc/at_keys.h"
#include "cores/ibmpc/keyboard.h"
#include "cores/ibmpc/keyboard_layouts.h"
#include "cores/ibmpc/serial_mouse.h"
#include "cores/ibmpc/time.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/flux_station.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "cores/sprinter/accelerator.h"
#include "cores/sprinter/clock_ram.h"
#include "cores/sprinter/covox_blaster.h"
#include "cores/sprinter/drives.h"
#include "cores/sprinter/input.h"
#include "cores/sprinter/video.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/i8042/at_keyboard.h"
#include "devices/io/z80ctc/z80ctc.h"
#include "devices/io/z80dart/z80dart.h"
#include "devices/io/z80pio/z80pio.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/ide/ide_channel.h"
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
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using namespace vitrine::cores::sprinter;

constexpr int kClockHz = 42'000'000;
constexpr int kFastState = 2;  // the processor's clock at 21 MHz
constexpr int kSlowState = 12; // and at 3.5 MHz, which the CTC always has
constexpr int kAyHz = kClockHz / 24;
constexpr int kCtcTrigger = 4; // of 3.5 MHz: 875 kHz on its first three inputs
constexpr int kMemorySlot = 12; // the RAM's turns, one in six clocks of 21 MHz
constexpr int kInterruptClocks = 32 * kSlowState;
constexpr int kMillisecond = kClockHz / 1000;
constexpr int kMotorSeconds = 3; // the controller lets the head go after 15 turns
constexpr std::int64_t kNever = INT64_MAX;
constexpr std::int64_t kMouseTicks = ibmpc::kTicksPerSecond / kClockHz;
constexpr int kDiscSampleRate = 44'100;

constexpr std::size_t kRomSize = 0x40000;
constexpr std::size_t kRamSize = 0x400000;
constexpr std::size_t kPageSize = 0x4000;
constexpr std::size_t kPlace = kPageSize - 1;
constexpr std::uint8_t kFloating = 0xFF;

constexpr std::uint8_t kPortTable = 0x40;    // the RAM page
constexpr std::uint8_t kPicturePages = 0x50; // to &5F, all of them the video RAM
constexpr std::uint8_t kSoundPage = 0xFD;
constexpr std::uint8_t kResetPage = 0xA0;
constexpr std::uint8_t kLoaderRom = 0x0C;
constexpr int kConfigurationWrites = 0x1000; // eight bits of configuration to each
constexpr std::uint32_t kGameConfiguration = 0x3861CFA4;
// BIOS 2.13, 2.17 and 3.00 have older configurations, which copy to the picture whatever the accelerator's switch says:
// these versions leave the switch on when they load their characters, and 3.03 is the first to turn it off for that.
constexpr std::array<std::uint32_t, 3> kCopyingConfigurations{0xE0B976FE, 0xCE9A3671, 0xD0953276};

// What asks for an interrupt outside the processor's own circuits.
constexpr std::uint8_t kPictureInterrupt = 0x01;
constexpr std::uint8_t kKeyInterrupt = 0x02;
constexpr std::uint8_t kSoundInterrupt = 0x04;

// The page registers at power-on, by their numbers less &C0.
constexpr std::array<std::uint8_t, 0x40> kFirstPages{
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F,
    0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x00, 0x05, 0x02, 0x41, 0xFF, 0x00, 0x00, 0x41,
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F};
constexpr std::size_t kSecondPage = 0x29; // which RAM page is at &4000
constexpr std::size_t kThirdPage = 0x2A;  // and at &8000
constexpr std::size_t kGamePage = 0x2E;

constexpr bool bit(int value, int number) { return (value >> number & 1) != 0; }

struct RomVersion {
  const char* value;
  const char* firmware;
  const char* name;
  const char* sha1;
};
constexpr const char* kFirstVersion = "3.04";
constexpr RomVersion kVersions[] = {
    {"2.13", "sprinter.v213", "BIOS 2.13 (23 January 2002)", "a9ca06b27e7c5b2b5b9ff8fc2d19ee24ed64c258"},
    {"2.17", "sprinter.v217", "BIOS 2.17 (3 March 2002)", "d5c3d10b3b67f9ef87d3ce8a52ae3c33b95b9171"},
    {"3.00", "sprinter.v300", "BIOS 3.00 (7 April 2002)", "428dcb1253a88e7b5aedcd68b5bf6d2487592e10"},
    {"3.03", "sprinter.v303", "BIOS 3.03 (13 May 2003)", "ef6d0fe4ec1bae7bda572a4fb3b9497a8910b885"},
    {"3.04", "sprinter.v304", "BIOS 3.04 (17 June 2003)", "fb4c9f80651aa87526f141839fb4d6cb86b654c7"},
    {"3.05", "sprinter.v305", "BIOS 3.05 (1 September 2022)", "10e4e29bdc058cd4380837fb8831ce4f5977f6b8"},
    {"3.06", "sprinter.v306", "BIOS 3.06 (25 June 2025)", "717ed28c59f9533a9b3f9d24098b536a0d3c1573"},
};

std::vector<devices::TapeBlock> read_tape(std::span<const std::uint8_t> image, std::string_view /*name*/) {
  return devices::read_tape(image);
}

class Sprinter;

struct Link {
  Sprinter* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t /*address*/) {}
  void IRQCallback();
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

class Sprinter final : public MachineBase, private DriveLight {
  friend struct Link;

public:
  explicit Sprinter(const CoreCreateParams& params)
      : MachineBase("Sprinter", kClockHz, Video::kLongLines * Video::kLineClocks), rom_(kRomSize), fast_(0x10000),
        ram_(kRamSize), cpu_(Link{this}), keys_(controller_, ibmpc::KeyboardKind::kEnhanced101), mouse_(controller_),
        spectrum_keys_(controller_), kempston_(controller_), pads_{Joypad(controller_, 1), Joypad(controller_, 2)},
        cassette_({"tap", "tzx", "pzx"}, read_tape, clock_, kClockHz), floppies_(floppy_setup(kClockHz)),
        first_disk_("hdd1", "Hard disk", cables_[0], 0), disc_(cables_[0], 1),
        second_disk_("hdd2", "Second hard disk", cables_[1], 0),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }),
        clock_ram_(params.sync_settings.get_string("bios") == kVersions[0].value) {
    load_rom(params);
    cassette_.add_buttons(controller_);
    add_power_buttons();

    floppies_.controller().set_1793(true);
    floppies_.attach(bay_);
    bay_.attach(first_disk_);
    bay_.attach(second_disk_);
    bay_.attach(disc_);
    cassette_.set_slot_number(bay_.attach(cassette_));

    for (int channel = 0; channel < 3; ++channel) {
      ctc_.set_trigger_clock(channel, kCtcTrigger, 0);
    }
    ctc_.set_zero_count_listener(
        [](void* context, int channel, std::int64_t cycle) {
          static_cast<Sprinter*>(context)->timer_ran_out(channel, cycle);
        },
        this);
    serial_.set_receive_fifo(true);
    pio_.in_pa = [this] { return static_cast<std::uint8_t>(~(pads_[1].read() | 0xC0)); };
    pio_.out_pb = [this](std::uint8_t value) { pads_[1].select(bit(value, 7)); };
    ay_.init_variable(kAyHz, kClockHz);
    ay_.set_variant(devices::Ay3891x::Variant::AY_3_8910);
    clock_ram_.set_start();

    add_domain(ram_domain_);
    add_domain(picture_domain_);
    add_domain(bus_);
    add_domain(fast_domain_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(keys_);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(*this);
    offer<DriveActivity>(floppies_);
    offer<DiskInfo>(floppies_);
    offer<SaveRam>(clock_ram_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  [[nodiscard]] Rational refresh_rate() const override {
    return {static_cast<std::uint64_t>(kClockHz), static_cast<std::uint64_t>(video_.frame_clocks())};
  }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    video_.set_lines(next_lines_);
    video_.begin_frame(counters().frame, flags.render_video);
    sample(input);
    const int length = video_.frame_clocks();
    plan_interrupt(-1);
    plan();
    while (frame_cycle_ < length) {
      if (stall_ != 0) {
        advance_clock(stall_);
        stall_ = 0;
      } else {
        cpu_.FlagI = interrupt_line_;
        cpu_.ExecuteOne();
        advance_clock(state_clocks_);
        if (reset_wanted_) {
          reset_line();
        }
      }
      if (clock_ >= next_event_) {
        run_events();
      }
    }
    video_.end_frame();
    ay_.end_frame(synth_, length);
    run_floppies();
    return end_frame(flags, length);
  }

  [[nodiscard]] VideoView video() const override { return video_.view(); }

  void put_settings(const SettingsValues& settings) override {
    using Pan = devices::Ay3891x::Pan;
    beeper_.set_volume(static_cast<int>(settings.get_int("beeper_volume")));
    ay_.set_volume(static_cast<int>(settings.get_int("ay_volume")));
    covox_.set_volume(static_cast<int>(settings.get_int("covox_volume")));
    const std::string pan = settings.get_string("ay_pan");
    ay_.set_pan(pan == "abc" ? Pan::ABC : pan == "acb" ? Pan::ACB : Pan::Mono);
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("sprinter", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("fast", std::span(fast_));
      archive.sync_array("pages", std::span(pages_));
      sync_registers(archive);
      cpu_.sync_state(archive);
      ctc_.sync_state(archive);
      serial_.sync_state(archive);
      pio_.sync_state(archive);
      accelerator_.sync_state(archive);
      video_.sync_state(archive);
      covox_.sync_state(archive);
      ay_.sync_state(archive);
      beeper_.sync_state(archive);
      clock_ram_.sync_state(archive);
      keyboard_.sync_state(archive);
      keys_.sync_state(archive);
      mouse_.sync_state(archive);
      kempston_.sync_state(archive);
      for (Joypad& pad : pads_) {
        pad.sync_state(archive);
      }
      cassette_.sync_state(archive);
      floppies_.sync_state(archive);
      first_disk_.sync_state(archive);
      second_disk_.sync_state(archive);
      disc_.sync_state(archive);
      for (devices::IdeChannel& cable : cables_) {
        cable.sync_state(archive);
      }
    });
    if (archive.is_reading()) {
      update_memory();
      update_speed();
    }
  }

private:
  enum class Kind : std::uint8_t { kRom, kFast, kRam, kReadOnlyRam, kIsa };
  struct Bank {
    Kind kind = Kind::kRom;
    std::uint8_t page = 0;
    [[nodiscard]] bool ram() const { return kind == Kind::kRam || kind == Kind::kReadOnlyRam; }
    [[nodiscard]] bool picture() const { return (page & 0xF0) == kPicturePages; }
  };

  void load_rom(const CoreCreateParams& params) {
    const std::string version = params.sync_settings.get_string("bios");
    for (const RomVersion& candidate : kVersions) {
      if (version == candidate.value) {
        const auto image = params.firmware ? params.firmware(candidate.firmware) : std::nullopt;
        if (!image || image->size() != kRomSize) {
          throw std::runtime_error("The Sprinter needs the ROM with its " + std::string(candidate.name) +
                                   ": see the firmware manager.");
        }
        std::ranges::copy(*image, rom_.begin());
      }
    }
  }

  void sync_registers(StateArchive& archive) {
    archive.sync("loading", loading_);
    archive.sync("starting", starting_);
    archive.sync("loaded", loaded_);
    archive.sync("checksum", checksum_);
    archive.sync("reset_wanted", reset_wanted_);
    archive.sync("z84_selected", z84_selected_);
    archive.sync_array("z84", std::span(z84_));
    archive.sync("trdos_off", trdos_off_);
    archive.sync("fast_on", fast_on_);
    archive.sync("ram_low", ram_low_);
    archive.sync("system", system_);
    archive.sync("system_rom", system_rom_);
    archive.sync("second_rom", second_rom_);
    archive.sync("rom_page", rom_page_);
    archive.sync("turbo", turbo_);
    archive.sync("mode", mode_);
    archive.sync("port_7ffd", port_7ffd_);
    archive.sync("port_1ffd", port_1ffd_);
    archive.sync("all_mode", all_mode_);
    archive.sync("always_copies", always_copies_);
    archive.sync("line", line_);
    archive.sync("isa_address", isa_address_);
    archive.sync("next_lines", next_lines_);
    archive.sync("port_opcode", port_opcode_);
    archive.sync("ed_opcode", ed_opcode_);
    archive.sync("beta_on", beta_on_);
    archive.sync("beta_control", beta_control_);
    archive.sync("motor_until", motor_until_);
    archive.sync("cable", cable_);
    archive.sync("ide_latch", ide_latch_);
    archive.sync("requests", requests_);
    archive.sync("vector", vector_);
    archive.sync("vector_given", vector_given_);
    archive.sync("interrupt_line", interrupt_line_);
    archive.sync("interrupt_at", interrupt_at_);
    archive.sync("interrupt_ends", interrupt_ends_);
    archive.sync("millisecond_at", millisecond_at_);
    archive.sync("disc_samples", disc_samples_);
    archive.sync("disc_started", disc_started_);
    archive.sync("disc_playing", disc_playing_);
    archive.sync_array("disc_output", std::span(disc_output_));
    archive.sync("next_event", next_event_);
    archive.sync("stall", stall_);
  }

  // ---- power and reset ----
  void power_on() override {
    std::ranges::fill(ram_, std::uint8_t{0});
    std::ranges::fill(fast_, std::uint8_t{0});
    pages_ = kFirstPages;
    video_.power_on();
    next_lines_ = Video::kLongLines;
    all_mode_ = 0;
    line_ = 0;
    turbo_ = false;
    z84_selected_ = 0;
    z84_ = {0x00, 0x00, 0xFF, 0x01};
    loading_ = true;
    keyboard_.power_on();
    millisecond_at_ = clock_ + kMillisecond;
    reset_line();
  }

  void reset_line() override {
    reset_wanted_ = false;
    stall_ = 0;
    cpu_.ResetLine();
    cpu_.FlagI = false;
    ctc_.reset();
    serial_.reset();
    pio_.reset();
    accelerator_.reset();
    covox_.reset();
    ay_.reset();
    starting_ = true;
    trdos_off_ = true;
    system_ = false;
    ram_low_ = false;
    system_rom_ = false;
    second_rom_ = false;
    mode_ = 0;
    port_7ffd_ = 0;
    port_1ffd_ = 0;
    rom_page_ = 0;
    fast_on_ = false;
    isa_address_ = 0;
    port_opcode_ = false;
    ed_opcode_ = false;
    for (Joypad& pad : pads_) {
      pad.restart();
    }
    cable_ = 0;
    for (devices::IdeChannel& cable : cables_) {
      cable.reset(clock_);
    }
    floppies_.catch_up(clock_);
    floppies_.controller().reset();
    beta_on_ = true;
    beta_control_ = 0;
    motor_until_ = 0;
    requests_ = 0;
    vector_given_ = false;
    interrupt_ends_ = kNever;
    if (loading_) {
      loaded_ = 0;
      checksum_ = 0;
    } else {
      next_lines_ = Video::kLongLines;
    }
    update_memory();
    update_speed();
    update_interrupts();
    plan();
  }

  void update_speed() { state_clocks_ = turbo_ ? kFastState : kSlowState; }

  // ---- memory ----
  void update_memory() {
    if (loading_) {
      banks_[0] = {Kind::kRom, kLoaderRom};
    } else if (!system_ && !fast_on_) {
      banks_[0] = {Kind::kRom, static_cast<std::uint8_t>((rom_page_ & 0x0F) ^ (system_rom_ ? 0 : 8))};
    } else if (fast_on_) {
      banks_[0] = {Kind::kFast, static_cast<std::uint8_t>(rom_page_ & 3)};
    } else {
      const bool writable = bit(port_1ffd_, 0) && ram_low_;
      const int rom = bit(port_1ffd_, 1) ? 0 : (trdos_off_ ? 2 : 0) | (bit(port_7ffd_, 4) || !trdos_off_ ? 1 : 0);
      const int which = 0x20 | (bit(port_1ffd_, 0) || !ram_low_ ? 8 : 0) | (second_rom_ && !writable ? 4 : 0) |
                        (!ram_low_ ? 3 : (writable ? 0 : rom));
      banks_[0] = {writable ? Kind::kRam : Kind::kReadOnlyRam, pages_[static_cast<std::size_t>(which)]};
    }
    banks_[1] = {Kind::kRam, pages_[kSecondPage]};
    banks_[2] = {Kind::kRam, pages_[kThirdPage]};

    const bool upper = bit(mode_, 7) ? bit(port_7ffd_, 6) : bit(port_1ffd_, 4);
    top_register_ = static_cast<std::uint8_t>((bit(port_7ffd_, 7) ? 0 : 0x20) | 0x10 | (upper ? 8 : 0) |
                                              (port_7ffd_ & 7));
    const std::uint8_t page = starting_ ? kPortTable : pages_[top_register_];
    const bool isa = bit(port_1ffd_, 4) && (page & 0xF9) == 0xD0;
    banks_[3] = {isa ? Kind::kIsa : Kind::kRam, page};
  }

  // At 21 MHz the processor waits for its turn at the RAM, and at the logic. `taken` are the clocks that it has already
  // given to the access.
  void wait_for_turn(int taken) {
    if (!turbo_ || replaying_) {
      return;
    }
    const auto past = static_cast<int>(clock_ % kMemorySlot);
    stall_ += (past != 0 ? kMemorySlot - past : 0) + kMemorySlot - taken * kFastState;
  }

  [[nodiscard]] std::size_t ram_place(Bank bank, std::uint16_t address) const {
    return bank.picture() ? kPicturePages * kPageSize + line_ * std::size_t{1024} + (address & 0x3FF)
                          : bank.page * kPageSize + (address & kPlace);
  }

  [[nodiscard]] std::uint8_t look(std::uint16_t address) const {
    const Bank bank = banks_[address >> 14];
    switch (bank.kind) {
    case Kind::kRom:
      return rom_[bank.page * kPageSize + (address & kPlace)];
    case Kind::kFast:
      return fast_[bank.page * kPageSize + (address & kPlace)];
    case Kind::kRam:
    case Kind::kReadOnlyRam:
      return ram_[ram_place(bank, address)];
    case Kind::kIsa:
      break;
    }
    return kFloating; // the slots are empty
  }
  [[nodiscard]] std::uint8_t load(std::uint16_t address) {
    const Kind kind = banks_[address >> 14].kind;
    if (kind != Kind::kRom && kind != Kind::kFast) {
      wait_for_turn(3);
    }
    return look(address);
  }

  void store(std::uint16_t address, std::uint8_t value) {
    const Bank bank = banks_[address >> 14];
    switch (bank.kind) {
    case Kind::kRom:
    case Kind::kReadOnlyRam:
      return;
    case Kind::kFast:
      fast_[bank.page * kPageSize + (address & kPlace)] = value;
      return;
    case Kind::kIsa:
      wait_for_turn(3);
      return;
    case Kind::kRam:
      break;
    }
    wait_for_turn(3);
    if (address >= 0xC000 && port_1ffd_ == 0x10 && bank.page == kResetPage) {
      reset_wanted_ = true;
    }
    if (bank.picture()) {
      constexpr int kSeeThrough = 3; // bits of the page: &FF isn't written
      constexpr int kPictureOnly = 2;
      if (bit(bank.page, kSeeThrough) && value == 0xFF) {
        return;
      }
      const std::uint32_t place = line_ * 1024U + (address & 0x3FFU);
      if (!bit(bank.page, kPictureOnly)) {
        ram_[kPicturePages * kPageSize + place] = value;
      }
      write_picture(place, value);
      return;
    }
    if (always_copies_ || !bit(all_mode_, 0)) {
      copy_to_picture(address, value);
    }
    ram_[bank.page * kPageSize + (address & kPlace)] = value;
  }

  void write_picture(std::uint32_t place, std::uint8_t value) {
    video_.run_until(frame_cycle_);
    video_.write(place, value);
    if (!video_.interrupts_known()) {
      plan_interrupt(frame_cycle_);
    }
  }

  // What is written to the Spectrum's two screens goes to the video RAM too, where characters are made of it.
  void copy_to_picture(std::uint16_t address, std::uint8_t value) {
    const bool top = bit(address, 15);
    const bool screen = bit(address, 14) && (!top || (top_register_ & 0x3D) == 0x35);
    if (!screen || (bit(address, 13) && !bit(line_, 7)) || bit(line_, 6)) {
      return;
    }
    const bool second = (top && bit(top_register_, 1)) != (bit(line_, 0) != bit(address, 13));
    write_picture((address & 0xFFU) << 10 | (line_ >> 1 & 0x0FU) << 6 | (second ? 0x20U : 0U) | (address >> 8 & 0x1FU),
                  value);
  }

  // The processor's first chip select, which the configuration's loader turns off to reach the fast RAM.
  [[nodiscard]] bool selects_board(std::uint16_t address) const {
    return bit(z84_[3], 0) && (z84_[2] & 0x0F) >= address >> 12;
  }

  void load_configuration(std::uint16_t address, std::uint8_t value) {
    fast_[address] = value;
    checksum_ += static_cast<std::uint32_t>(value) << (8 * (loaded_ % 4));
    ++loaded_;
    if (loaded_ == kConfigurationWrites) {
      loading_ = false;
      always_copies_ = std::ranges::find(kCopyingConfigurations, checksum_) != kCopyingConfigurations.end();
      const bool game = (z84_[2] & 0x0F) == 0 && checksum_ == kGameConfiguration;
      video_.run_until(frame_cycle_);
      video_.set_game_configuration(game);
      pages_[kGamePage] = game ? 0x41 : 0x00;
      reset_wanted_ = true;
    }
  }

  // ---- the processor's accesses ----
  [[nodiscard]] std::uint8_t fetch(std::uint16_t address) {
    if (address >= 0x4000) {
      if (!trdos_off_) {
        trdos_off_ = true;
        update_memory();
      }
    } else if ((address & 0xFF00) == 0x3D00 && trdos_off_ && bit(port_7ffd_, 4)) {
      trdos_off_ = false;
      update_memory();
    }
    const std::uint8_t opcode = load(address);
    const bool plain = !accelerator_.prefixed();
    port_opcode_ = plain && (opcode & 0xF7) == 0xD3;
    if (ed_opcode_ && opcode == 0x4D) {
      return_from_interrupt();
    }
    ed_opcode_ = plain && opcode == 0xED;
    accelerator_.fetched(opcode, bit(all_mode_, 0));
    return opcode;
  }

  [[nodiscard]] std::uint8_t read(std::uint16_t address) {
    if (loading_ && !selects_board(address)) {
      return fast_[address];
    }
    std::uint8_t value = load(address);
    if (port_opcode_) {
      // A Spectrum's program for the Beta interface's port &1F, which is one of the processor's own.
      if (value == 0x1F && banks_[address >> 14].ram()) {
        value = 0x0F;
      }
      port_opcode_ = false;
    }
    if (accelerator_.what() != 0 && bit(all_mode_, 0)) {
      if ((accelerator_.what() & Accelerator::kBlock) != 0) {
        value = read_block(address, value);
      } else if ((accelerator_.what() & Accelerator::kSize) != 0) {
        accelerator_.set_size(value);
      }
    }
    return value;
  }

  void write(std::uint16_t address, std::uint8_t value) {
    if (loading_ && !selects_board(address)) {
      load_configuration(address, value);
      return;
    }
    const std::uint8_t what = accelerator_.what();
    if (what != 0 && bit(all_mode_, 0)) {
      if ((what & Accelerator::kBlock) != 0) {
        write_block(address, value);
        return;
      }
      if ((what & Accelerator::kSize) != 0) {
        accelerator_.set_size(value);
      } else if ((what & Accelerator::kDouble) != 0) {
        const auto other = static_cast<std::uint16_t>(address ^ 1);
        if (banks_[other >> 14].ram()) {
          replaying_ = true;
          store(other, value);
          replaying_ = false;
        }
        stall_ += kMemorySlot / 2;
      }
    }
    store(address, value);
  }

  // The logic does these alone while the processor waits: a byte in each turn. (To the processor's clocks they last
  // from the access on; the picture sees them done at once.)
  static constexpr int kTurn = 6;

  [[nodiscard]] std::uint8_t read_block(std::uint16_t address, std::uint8_t value) {
    const std::uint8_t what = accelerator_.what();
    const int size = accelerator_.size() != 0 ? accelerator_.size() : 256;
    for (int left = size; left > 0; --left) {
      if (banks_[address >> 14].ram()) {
        value = look(address);
      }
      if ((what & Accelerator::kThroughBuffer) != 0) {
        accelerator_.store(static_cast<std::uint8_t>(left), value);
      }
      next_place(what, address);
    }
    stall_ += (size - 1) * kTurn;
    return value;
  }

  void write_block(std::uint16_t address, std::uint8_t value) {
    const std::uint8_t what = accelerator_.what();
    if (!banks_[address >> 14].ram()) {
      store(address, value);
    } else {
      wait_for_turn(3);
    }
    const int size = accelerator_.size() != 0 ? accelerator_.size() : 256;
    replaying_ = true;
    for (int left = size; left > 0; --left) {
      const Bank bank = banks_[address >> 14];
      if ((what & Accelerator::kThroughBuffer) != 0) {
        value = accelerator_.load(static_cast<std::uint8_t>(left));
        if (bank.page == kSoundPage && bank.ram()) {
          covox_.write_buffer(value);
        }
      }
      if (bank.ram()) {
        store(address, value);
      }
      next_place(what, address);
    }
    replaying_ = false;
    stall_ += (size - 1) * kTurn;
  }

  void next_place(std::uint8_t what, std::uint16_t& address) {
    if ((what & Accelerator::kColumn) != 0) {
      ++line_;
    } else {
      ++address;
    }
  }

  // For the debugger: no waits, and nothing that an access sets off.
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const { return look(address); }
  void poke(std::uint16_t address, std::uint8_t value) {
    const Bank bank = banks_[address >> 14];
    if (bank.ram()) {
      ram_[ram_place(bank, address)] = value;
    } else if (bank.kind == Kind::kFast) {
      fast_[bank.page * kPageSize + (address & kPlace)] = value;
    }
  }

  // ---- interrupts ----
  void update_interrupts() {
    interrupt_line_ =
        requests_ != 0 || ctc_.interrupt_request() ||
        (ctc_.ieo(true) && (serial_.interrupt_request() || (serial_.ieo(true) && pio_.interrupt_request())));
  }
  // The chain's own devices come first and give a vector; the logic gives none.
  [[nodiscard]] std::uint8_t acknowledge() {
    std::uint8_t vector = kFloating;
    if (ctc_.interrupt_request()) {
      vector = ctc_.acknowledge();
    } else if (ctc_.ieo(true)) {
      if (serial_.interrupt_request()) {
        vector = serial_.acknowledge();
      } else if (serial_.ieo(true) && pio_.interrupt_request()) {
        vector = pio_.acknowledge();
      }
    }
    requests_ = 0;
    update_interrupts();
    return vector;
  }
  [[nodiscard]] std::uint8_t vector_peek() const {
    if (ctc_.interrupt_request()) {
      return ctc_.vector_peek();
    }
    if (ctc_.ieo(true)) {
      if (serial_.interrupt_request()) {
        return serial_.vector_peek();
      }
      if (serial_.ieo(true) && pio_.interrupt_request()) {
        return pio_.vector_peek();
      }
    }
    return kFloating;
  }
  // Mode 0 looks at the bus before the interrupt is taken, and mode 2 after.
  [[nodiscard]] std::uint8_t interrupt_bus() {
    if (vector_given_) {
      vector_given_ = false;
      return vector_;
    }
    return vector_peek();
  }
  void interrupt_taken() {
    vector_ = acknowledge();
    vector_given_ = cpu_.InterruptMode() == 2;
  }
  void return_from_interrupt() {
    if (!ctc_.ieo(true)) {
      ctc_.reti();
    } else if (!serial_.ieo(true)) {
      serial_.reti();
    } else {
      pio_.reti();
    }
    update_interrupts();
  }

  // ---- time ----
  void plan_interrupt(int after) {
    const int next = video_.next_interrupt(after);
    interrupt_at_ = next == Video::kNoInterrupt ? kNever : clock_ - frame_cycle_ + next;
    next_event_ = std::min(next_event_, interrupt_at_);
  }

  void plan() {
    next_event_ = least(interrupt_at_, interrupt_ends_, millisecond_at_, covox_.next_event());
    if (const std::int64_t timer = ctc_.next_event(); timer != devices::Z80Ctc::kNever) {
      next_event_ = std::min(next_event_, timer * kSlowState);
    }
    if (const std::int64_t mouse = mouse_.next_event(); mouse != ibmpc::kNever) {
      next_event_ = std::min(next_event_, mouse / kMouseTicks + 1);
    }
    if (disc_playing_) {
      next_event_ = std::min(next_event_, disc_sample_time());
    }
  }

  void run_events() {
    if (interrupt_at_ <= clock_) {
      requests_ |= kPictureInterrupt;
      interrupt_ends_ = interrupt_at_ + kInterruptClocks;
      for (Joypad& pad : pads_) {
        pad.restart();
      }
      plan_interrupt(static_cast<int>(interrupt_at_ - (clock_ - frame_cycle_)));
    }
    if (interrupt_ends_ <= clock_) {
      requests_ &= kSoundInterrupt;
      interrupt_ends_ = kNever;
    }
    while (covox_.next_event() <= clock_) {
      if (covox_.play(synth_, sound_time_of(covox_.next_event()))) {
        requests_ |= kSoundInterrupt;
      }
    }
    if (millisecond_at_ <= clock_) {
      millisecond_at_ += kMillisecond;
      run_millisecond();
    }
    ctc_.run_to(ctc_time());
    while (mouse_.next_event() <= clock_ * kMouseTicks) {
      if (const int character = mouse_.send(clock_ * kMouseTicks); character >= 0) {
        serial_.receive(1, static_cast<std::uint8_t>(character));
      }
    }
    if (disc_playing_) {
      play_disc();
    }
    update_interrupts();
    plan();
  }

  void run_millisecond() {
    clock_ram_.advance(1000);
    keyboard_.advance(1000);
    if (keyboard_.has_byte()) {
      serial_.receive(0, keyboard_.take_byte());
      if ((all_mode_ & 0x09) == 0x09) {
        requests_ |= kKeyInterrupt;
        interrupt_ends_ = clock_ + kInterruptClocks;
      }
    }
  }

  [[nodiscard]] std::int64_t ctc_time() const { return clock_ / kSlowState; }
  void timer_ran_out(int channel, std::int64_t cycle) {
    if (channel == 0) {
      serial_.clock(1);
    } else if (channel == 2) {
      ctc_.pulse_trigger(3, cycle);
    }
  }

  [[nodiscard]] std::uint32_t sound_time_of(std::int64_t time) const {
    return static_cast<std::uint32_t>(
        std::clamp<std::int64_t>(time - (clock_ - frame_cycle_), 0, video_.frame_clocks() - 1));
  }

  // ---- the CD-ROM drive's sound ----
  [[nodiscard]] std::int64_t disc_sample_time() const {
    return disc_started_ + disc_samples_ * kClockHz / kDiscSampleRate;
  }
  void watch_disc() {
    if (cables_[0].cd(1).playing() && !disc_playing_) {
      disc_playing_ = true;
      disc_started_ = clock_;
      disc_samples_ = 0;
    }
  }
  void play_disc() {
    while (disc_playing_ && disc_sample_time() <= clock_) {
      const std::uint32_t time = sound_time_of(disc_sample_time());
      ++disc_samples_;
      disc_playing_ = cables_[0].cd(1).playing();
      const auto pair = disc_playing_ ? cables_[0].cd(1).next_sample() : std::array<std::int16_t, 2>{};
      const std::array<int, 2> levels{pair[0] / 2, pair[1] / 2};
      synth_.add_delta(time, levels[0] - disc_output_[0], levels[1] - disc_output_[1]);
      disc_output_ = levels;
    }
  }

  // ---- input ----
  void sample(const InputFrame& input) {
    keys_.update(input, keyboard_);
    mouse_.update(input);
    spectrum_keys_.sample(input);
    kempston_.sample(input);
    for (Joypad& pad : pads_) {
      pad.sample(input);
    }
    cassette_.sample(input);
  }

  [[nodiscard]] std::uint8_t read_keys(std::uint16_t port) {
    polled_ = true;
    int value = 0xA0 | spectrum_keys_.read(static_cast<std::uint8_t>(port >> 8)) | (cassette_.ear() ? 0x40 : 0);
    if (covox_.buffered()) {
      const int line = frame_cycle_ / Video::kLineClocks;
      value &= 0x5F;
      value |= (line >= Video::kBorderTop + Video::kPictureLines ? 0x20 : 0) | (covox_.half() ? 0x80 : 0);
    }
    return static_cast<std::uint8_t>(value);
  }

  // ---- the disks ----
  void run_floppies() {
    for (int index = 0; index < FluxStation::kDrives; ++index) {
      floppies_.drive(index).motor_on = clock_ < motor_until_ && (beta_control_ & 3) == index;
    }
    floppies_.catch_up(clock_);
  }
  [[nodiscard]] std::uint8_t read_floppy(int reg) {
    if (!beta_on_) {
      return kFloating;
    }
    run_floppies();
    return floppies_.controller().read(reg);
  }
  void write_floppy(int reg, std::uint8_t value) {
    if (!beta_on_) {
      return;
    }
    if (reg == 0) {
      motor_until_ = clock_ + std::int64_t{kClockHz} * kMotorSeconds;
    }
    run_floppies();
    floppies_.controller().write(reg, value);
  }
  [[nodiscard]] std::uint8_t floppy_state() {
    if (!beta_on_) {
      return kFloating;
    }
    run_floppies();
    const devices::Wd1772& controller = floppies_.controller();
    return static_cast<std::uint8_t>(0x3F | (controller.drq() ? 0x40 : 0) | (controller.intrq() ? 0x80 : 0));
  }
  void write_floppy_control(std::uint8_t value) {
    if (!beta_on_) {
      return;
    }
    beta_control_ = value;
    run_floppies();
    devices::Wd1772& controller = floppies_.controller();
    const int drive = value & 3;
    controller.select(drive < FluxStation::kDrives ? drive : -1, bit(value, 4) ? 0 : 1, !bit(value, 6));
    if (!bit(value, 2)) {
      controller.reset();
    }
  }
  void write_floppy_mode(bool high_density, std::uint8_t value) {
    if (beta_on_) {
      run_floppies();
      floppies_.controller().set_high_density(high_density);
    }
    beta_on_ = !bit(value, 1);
  }

  // A cable's 16 bits go through a latch, and address line 8 says which way.
  [[nodiscard]] std::uint8_t read_ide(int what, bool line8) {
    devices::IdeChannel& cable = cables_[cable_];
    cable.run_to(clock_);
    if (what == 0x20) {
      if (line8) {
        return ide_latch_;
      }
      const std::uint16_t word = cable.read_data(clock_);
      ide_latch_ = static_cast<std::uint8_t>(word >> 8);
      return static_cast<std::uint8_t>(word & 0xFF);
    }
    if (line8) {
      return kFloating;
    }
    return what == 0x28 ? cable.alternate_status() : cable.read(what & 7);
  }
  void write_ide(int what, bool line8, std::uint8_t value) {
    devices::IdeChannel& cable = cables_[cable_];
    cable.run_to(clock_);
    if (!line8) {
      if (what == 0x20) {
        ide_latch_ = value;
      }
      return;
    }
    if (what == 0x20) {
      cable.write_data(static_cast<std::uint16_t>(value << 8 | ide_latch_), clock_);
    } else if (what == 0x28) {
      cable.write_control(value, clock_);
    } else {
      cable.write(what & 7, value, clock_);
    }
    watch_disc();
    plan();
  }

  // ---- emu::DriveLight ----
  [[nodiscard]] bool light_on() const override {
    return floppies_.light_on() || cables_[0].active() || cables_[1].active() || cassette_.light_on();
  }
  [[nodiscard]] std::string light_label() const override {
    const bool disk = floppies_.light_on() || cables_[0].active() || cables_[1].active();
    return disk ? "Disk" : cassette_.light_label();
  }

  // ---- the processor's own ports ----
  [[nodiscard]] std::optional<std::uint8_t> read_inner_port(int port) {
    if (port >= 0x10 && port < 0x14) {
      return ctc_.read(port & 3, ctc_time());
    }
    if (port >= 0x18 && port < 0x1C) {
      polled_ = true;
      return serial_.read(port >> 1 & 1, bit(port, 0));
    }
    if (port >= 0x1C && port < 0x20) {
      polled_ = true;
      return pio_.read_alt(port & 3);
    }
    switch (port) {
    case 0xEE:
      return z84_selected_;
    case 0xEF:
      return z84_[z84_selected_ & 3];
    case 0xF0:
    case 0xF1: // the watchdog, which nothing here starts
    case 0xF4:
      return kFloating;
    default:
      return std::nullopt;
    }
  }
  void write_inner_port(int port, std::uint8_t value) {
    if (port >= 0x10 && port < 0x14) {
      ctc_.write(port & 3, value, ctc_time());
    } else if (port >= 0x18 && port < 0x1C) {
      serial_.write(port >> 1 & 1, bit(port, 0), value);
      constexpr int kDtr = 7;
      constexpr int kRts = 1;
      pads_[0].select(!bit(serial_.wr(1, 5), kDtr));
      mouse_.set_power(bit(serial_.wr(1, 5), kRts), clock_ * kMouseTicks);
    } else if (port >= 0x1C && port < 0x20) {
      pio_.write_alt(port & 3, value);
    } else if (port == 0xEE) {
      z84_selected_ = value & 3;
    } else if (port == 0xEF) {
      z84_[z84_selected_] = value;
    }
  }

  // ---- the ports ----
  [[nodiscard]] std::uint8_t port_function(std::uint16_t port, bool reading) const {
    const int place = (mode_ >> 3 & 3) << 12 | (bit(port_7ffd_, 5) ? 0x800 : 0) | (trdos_off_ ? 0x400 : 0) |
                      (reading ? 0x200 : 0) | (port >> 14) << 7 | (bit(port, 13) ? 0x10 : 0) |
                      (bit(port, 7) ? 0x08 : 0) | (port & 0x67);
    return ram_[kPortTable * kPageSize + static_cast<std::size_t>(place)];
  }

  [[nodiscard]] std::uint8_t read_port(std::uint16_t port) {
    if (const auto inner = read_inner_port(port & 0xFF)) {
      update_interrupts();
      plan();
      return *inner;
    }
    if (starting_) {
      starting_ = false;
      update_memory();
    }
    if ((port & 0x7F) == 0x7B) {
      fast_on_ = bit(port, 7);
      update_memory();
    }
    wait_for_turn(4);

    const std::uint8_t what = port_function(port, true);
    if (what >= 0xC0) {
      return pages_[what < 0xF0 ? static_cast<std::size_t>(what - 0xC0) : top_register_];
    }
    if (what >= 0x20 && what <= 0x28) {
      return read_ide(what, bit(port, 8));
    }
    switch (what) {
    case 0x10:
    case 0x11:
    case 0x12:
    case 0x13:
      return read_floppy(what & 3);
    case 0x15:
      polled_ = true;
      return static_cast<std::uint8_t>(floppy_state() & (pads_[0].read() | 0xC0));
    case 0x1C:
      return clock_ram_.read();
    case 0x40:
      return read_keys(port);
    case 0x52:
      return static_cast<std::uint8_t>(ay_.read() & 0xFF);
    case 0x58:
      polled_ = true;
      return kempston_.read(static_cast<std::uint8_t>(port >> 8));
    case 0x89:
      return covox_.control();
    default:
      return kFloating;
    }
  }

  void write_port(std::uint16_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    write_inner_port(port & 0xFF, value);
    update_interrupts();
    plan();
    if (starting_) {
      return;
    }
    if ((port & 0xBF) == 0x3C) {
      system_ = !bit(port, 6);
      if (!bit(value, 1)) {
        system_rom_ = bit(rom_page_, 4) || bit(value, 0);
      }
      update_memory();
    }
    if (!system_ && (port & 0xFF) == 0x5C) {
      rom_page_ = value;
      system_rom_ = system_rom_ || bit(rom_page_, 4);
      update_memory();
    }
    wait_for_turn(4);

    const std::uint8_t what = port_function(port, false);
    if (what >= 0xC0) {
      write_register(what, port, value);
    } else if (what >= 0x20 && what <= 0x28) {
      write_ide(what, bit(port, 8), value);
    } else {
      write_device(what, value);
    }
  }

  void write_device(std::uint8_t what, std::uint8_t value) {
    switch (what) {
    case 0x10:
    case 0x11:
    case 0x12:
    case 0x13:
      write_floppy(what & 3, value);
      break;
    case 0x14:
      write_floppy_control(value);
      break;
    case 0x16:
    case 0x17:
      write_floppy_mode(bit(what, 0), value);
      break;
    case 0x1B:
      isa_address_ = value & 0x3F;
      break;
    case 0x1D:
      clock_ram_.set_address(value);
      break;
    case 0x1E:
      clock_ram_.write(value);
      break;
    case 0x2A:
      cable_ = 1;
      break;
    case 0x2B:
      cable_ = 0;
      break;
    case 0x2C:
      next_lines_ = Video::kLongLines;
      break;
    case 0x2D:
      next_lines_ = Video::kShortLines;
      break;
    case 0x2E:
      loading_ = true;
      video_.run_until(frame_cycle_);
      video_.set_game_configuration(false);
      reset_wanted_ = true;
      break;
    case 0x88:
      covox_.write_data(value, synth_, sound_time_of(clock_));
      break;
    case 0x89:
      covox_.write_control(value, clock_);
      if (covox_.next_event() == kNever) {
        requests_ &= static_cast<std::uint8_t>(~kSoundInterrupt);
        update_interrupts();
      }
      plan();
      break;
    case 0x8F:
      rom_page_ = value;
      system_rom_ = bit(value, 4) || bit(value, 0);
      update_memory();
      break;
    case 0x90:
      ay_.select_register(value & 0x0F);
      break;
    case 0x91:
      ay_.update(synth_, static_cast<int>(sound_time_of(clock_)));
      ay_.write(value);
      break;
    default:
      break;
    }
  }

  // The mode can hold some of the Spectrum 128's bits at nothing.
  void clean_ports() {
    if (bit(mode_, 6)) {
      port_1ffd_ = 0;
    }
    if (!bit(mode_, 7)) {
      port_7ffd_ &= bit(mode_, 5) ? std::uint8_t{0x1F} : std::uint8_t{0x3F};
    }
    if (bit(mode_, 5)) {
      port_7ffd_ &= 0xE0;
    }
  }

  void write_register(std::uint8_t what, std::uint16_t port, std::uint8_t value) {
    if (what >= 0xF0) {
      pages_[top_register_] = value;
      update_memory();
      return;
    }
    pages_[static_cast<std::size_t>(what - 0xC0)] = value;
    if (what >= 0xD0) {
      update_memory();
      return;
    }
    switch (what & 0x0F) {
    case 0x0:
    case 0x8:
      port_1ffd_ = value;
      clean_ports();
      update_memory();
      break;
    case 0x1:
    case 0x9:
      port_7ffd_ = value;
      clean_ports();
      show_screen();
      update_memory();
      break;
    case 0x2:
      video_.run_until(frame_cycle_);
      video_.set_border(value & 7);
      beeper_.set_level(synth_, sound_time_of(clock_), bit(value, 4));
      cassette_.output(bit(value, 3));
      break;
    case 0x3:
      all_mode_ = value;
      break;
    case 0xB:
      video_.run_until(frame_cycle_);
      video_.set_position(value);
      break;
    case 0x4:
    case 0xC:
      line_ = value;
      break;
    case 0x5:
    case 0xD:
      video_.run_until(frame_cycle_);
      video_.set_screen(value);
      plan_interrupt(frame_cycle_);
      break;
    case 0x6:
    case 0xE:
      write_mode(port, value);
      break;
    case 0x7:
    case 0xF:
      accelerator_.set_steps(port, value);
      break;
    default:
      break;
    }
  }

  void write_mode(std::uint16_t port, std::uint8_t value) {
    ram_low_ = !bit(port, 6);
    if (bit(value, 1)) {
      turbo_ = bit(value, 0);
      update_speed();
    } else {
      second_rom_ = bit(value, 0);
    }
    if (bit(value, 2)) {
      mode_ = value;
      clean_ports();
      show_screen();
    }
    update_memory();
  }

  void show_screen() {
    video_.run_until(frame_cycle_);
    video_.set_second_characters(bit(port_7ffd_, 3));
  }

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> fast_;
  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, 0x40> pages_{}; // the registers &C0 to &FF
  std::array<Bank, 4> banks_{};
  std::uint8_t top_register_ = 0x30; // which of them has the page at &C000

  Cpu cpu_;
  devices::Z80Ctc ctc_;
  devices::Z80Dart serial_; // the SIO: the keyboard on A, the mouse on B
  devices::Z80Pio pio_;
  Accelerator accelerator_;
  Video video_;
  CovoxBlaster covox_;
  devices::Ay3891x ay_;
  devices::OneBitBeeper beeper_{"speaker"};
  ClockRam clock_ram_;
  devices::AtKeyboard keyboard_;
  ibmpc::AtKeys keys_;
  ibmpc::SerialMouse mouse_;
  SpectrumKeys spectrum_keys_;
  KempstonMouse kempston_;
  std::array<Joypad, 2> pads_;
  Cassette cassette_;
  FluxStation floppies_;
  std::array<devices::IdeChannel, 2> cables_{devices::IdeChannel(kClockHz), devices::IdeChannel(kClockHz)};
  HardDiskSlot first_disk_;
  DiscSlot disc_;
  HardDiskSlot second_disk_;
  SlotBay bay_;

  // Power-on: the configuration goes to the logic, then the port table to its page.
  bool loading_ = true;
  bool starting_ = true; // writes to ports do nothing until one has been read
  int loaded_ = 0;
  std::uint32_t checksum_ = 0;
  bool reset_wanted_ = false;
  std::uint8_t z84_selected_ = 0;
  std::array<std::uint8_t, 4> z84_{}; // wait states, memory waits, chip selects, control

  bool trdos_off_ = true;
  bool fast_on_ = false;
  bool ram_low_ = false;
  bool system_ = false; // RAM for the ROM at 0
  bool system_rom_ = false;
  bool second_rom_ = false;
  std::uint8_t rom_page_ = 0;
  bool turbo_ = false;
  std::uint8_t mode_ = 0;
  std::uint8_t port_7ffd_ = 0;
  std::uint8_t port_1ffd_ = 0;
  std::uint8_t all_mode_ = 0;
  bool always_copies_ = false; // the configuration's way
  std::uint8_t line_ = 0; // of the picture, in the pages that show it
  std::uint8_t isa_address_ = 0;
  int next_lines_ = Video::kLongLines;
  bool port_opcode_ = false; // the last opcode was IN A,(n) or OUT (n),A
  bool ed_opcode_ = false;
  bool replaying_ = false; // within an access of the accelerator's

  bool beta_on_ = true;
  std::uint8_t beta_control_ = 0;
  std::int64_t motor_until_ = 0;
  std::uint8_t cable_ = 0;
  std::uint8_t ide_latch_ = 0;

  std::uint8_t requests_ = 0;
  std::uint8_t vector_ = 0;
  bool vector_given_ = false;
  bool interrupt_line_ = false;
  std::int64_t interrupt_at_ = kNever;
  std::int64_t interrupt_ends_ = kNever;
  std::int64_t millisecond_at_ = 0;
  std::int64_t disc_samples_ = 0;
  std::int64_t disc_started_ = 0;
  bool disc_playing_ = false;
  std::array<int, 2> disc_output_{};
  std::int64_t next_event_ = 0;
  int stall_ = 0; // clocks that the processor still waits
  int state_clocks_ = kSlowState;

  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain picture_domain_{"Video RAM", std::span<std::uint8_t>(video_.memory())};
  ByteSpanDomain fast_domain_{"Fast RAM", std::span<std::uint8_t>(fast_)};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>(rom_), false};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->fetch(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->read(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->write(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) { machine_->write_port(port, value); }
std::uint8_t Link::FetchDB() { return machine_->interrupt_bus(); }
void Link::IRQCallback() { machine_->interrupt_taken(); }

class SprinterFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"sprinter",
                                "",
                                "Sprinter",
                                "Peters Plus Sprinter",
                                "Vitrine contributors, MAME team",
                                "The Russian computer of 2000 from Peters Plus: a 21 MHz Z80 with 4 MB, 256 colours, "
                                "an accelerator and a disk system of its own, and a Spectrum when its logic is one.",
                                "Peters Plus",
                                2000};
    return kInfo;
  }

  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    return {{"sprinter-306",
             "Sprinter with BIOS 3.06",
             "The Sprinter with its enthusiasts' BIOS of 2025, which Estex DSS 1.70 and later need.",
             {{"bios", std::string("3.06")}}}};
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"sp2000", "Zilog Z84C15 (Z80), 21 or 3.5 MHz, and an accelerator",
         "Altera FPGA, 320x256 in 256 colours or 640x256 in 16, 256K",
         "AY-3-8910, 16-bit Covox Blaster, beeper", "4 MB, 64K of fast RAM",
         "3.5-inch disk, IDE hard disk, CD-ROM, cassette"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "", "sp2000", {{"sp2000", "Sprinter Sp2000"}});
      std::vector<SettingOption> versions;
      for (const RomVersion& version : kVersions) {
        versions.push_back({version.value, version.name});
      }
      schema.add_enum("bios", "BIOS",
                      "What is in its flash ROM. Estex DSS 1.70 and later want 3.06, which its enthusiasts wrote.",
                      kFirstVersion, std::move(versions));
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("covox_volume", "Covox volume", "", 75, 0, 100);
      schema.add_int("ay_volume", "AY volume", "", 75, 0, 100);
      schema.add_int("beeper_volume", "Beeper volume", "", 50, 0, 100);
      schema.add_enum("ay_pan", "AY stereo", "", "abc", {{"abc", "ABC"}, {"acb", "ACB"}, {"mono", "Mono"}});
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> firmware;
      for (const RomVersion& version : kVersions) {
        firmware.push_back({version.firmware,
                            "Sprinter " + std::string(version.name),
                            std::string_view(version.value) == kFirstVersion,
                            {{version.sha1, kRomSize, version.name}}});
      }
      return firmware;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = ibmpc::Keyboard::bindings();
    bindings["Mouse Left"] = "Mouse Left";
    bindings["Mouse Right"] = "Mouse Right";
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Sprinter>(params);
  }
};

} // namespace

const emu::CoreFactory& sprinter_factory() {
  static const SprinterFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
