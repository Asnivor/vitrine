// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Sergey Svishchev
// Derived from: MAME @ db241df3f0
//               src/mame/pc/poisk1.cpp and mc1502.cpp, src/devices/bus/isa/p1_fdc.cpp and mc1502_fdc.cpp (the
//   chips, how they are wired and clocked)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/poisk/keyboard.h"
#include "cores/shared/cassette.h"
#include "cores/shared/i8086_unit.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/pc_drives.h"
#include "cores/shared/slot_bay.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/i8259/i8259.h"
#include "devices/storage/floppy/controllers/wd1793/wd1793.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace vitrine::cores::poisk {

// What a machine is made of, besides what its class knows.
struct Hardware {
  const char* name;
  int clock_hz;
  int frame_clocks;
  std::vector<MatrixRow> keys;
  std::size_t ram_bytes;
  bool forty_tracks; // drives of 360 KB, not 720
};

// A tape is a recording, whatever the machine puts on it.
std::vector<devices::TapeBlock> no_other_tape(std::span<const std::uint8_t> image, std::string_view name);

// What the Poisk and the MS 1502 have in common: an 8088 with a PC's interrupt controller and timers, a WD1793 that
// holds the processor's READY line instead of a DMA controller, a loudspeaker and a cassette recorder.
//
// Machine is the class derived from it, and the board of the I8086Unit. It has:
//
//   std::uint8_t read_byte(std::uint32_t address);
//   void write_byte(std::uint32_t address, std::uint8_t value);
//   std::uint8_t peek(std::uint32_t address) const;
//   void poke(std::uint32_t address, std::uint8_t value);
//   int read_port(int port);
//   void write_port(int port, std::uint8_t value);
//   void timer_edge(int channel, bool high);     // an output has changed; clock_ has the time
//   void run_video();
//   void run_board();                            // anything else that goes with the time
//   static constexpr int kFloppyWaitPorts[];     // reading one waits for the disk controller
template <class Machine>
class SovietPc : public MachineBase, protected emu::OnScreenKeyboard {
public:
  // ---- emu::Core ----
  emu::FrameResult run_frame(const emu::InputFrame& input, emu::RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    tape_.sample(input);
    unit_.run(clock_ - frame_cycle_ + frame_cycles_);
    run_to(unit_.now());
    return end_frame(flags);
  }

  void put_settings(const emu::SettingsValues& settings) override {
    volume_ = static_cast<int>(settings.get_int("volume"));
  }

  // ---- the 8088's board (see I8086Unit) ----
  std::uint16_t read_memory(std::uint32_t address, bool /*word*/) { return machine().read_byte(address); }
  void write_memory(std::uint32_t address, std::uint16_t value, bool /*word*/) {
    machine().write_byte(address, static_cast<std::uint8_t>(value & 0xFF));
  }
  [[nodiscard]] static int memory_wait(std::uint32_t) { return 0; }
  int io_wait(std::uint16_t port, bool write) {
    const auto& waits = Machine::kFloppyWaitPorts;
    waiting_ = !write && std::ranges::find(waits, port) != std::end(waits);
    wait_until_ = clock_ + clock_hz_;
    return 0;
  }
  // The controller's two request lines let the processor go on; so does a second, where the real one would hang.
  [[nodiscard]] bool bus_ready() {
    if (!waiting_) {
      return true;
    }
    const bool ready = floppy_.data_request() || floppy_.int_request() || clock_ >= wait_until_;
    waiting_ = !ready;
    return ready;
  }

  std::uint16_t read_io(std::uint16_t port, bool /*word*/) {
    const int value = machine().read_port(port);
    update_lines();
    return static_cast<std::uint16_t>(value);
  }
  void write_io(std::uint16_t port, std::uint16_t value, bool /*word*/) {
    machine().write_port(port, static_cast<std::uint8_t>(value & 0xFF));
    update_lines();
  }
  std::uint8_t acknowledge_interrupt() {
    const std::uint8_t vector = interrupts_.inta();
    update_lines();
    return vector;
  }

  void run_to(std::int64_t now) {
    if (now <= clock_) {
      return;
    }
    run_timers(now);
    advance_clock(static_cast<int>(now - clock_));
    machine().run_video();
    for (PcDriveSlot& drive : drives_) {
      drive.run_to(now);
    }
    floppy_.clock(static_cast<int>(now - floppy_time_));
    floppy_time_ = now;
    machine().run_board();
    update_lines();
  }

  [[nodiscard]] std::int64_t next_event() const {
    constexpr std::int64_t kSlice = 32; // clocks: 6 us
    constexpr std::int64_t kWaitingSlice = 4;
    return clock_ + (waiting_ ? kWaitingSlice : kSlice);
  }

protected:
  explicit SovietPc(Hardware hardware)
      : MachineBase(hardware.name, hardware.clock_hz, hardware.frame_clocks), ram_(hardware.ram_bytes),
        keyboard_(controller_, std::move(hardware.keys)), tape_({}, no_other_tape, clock_, hardware.clock_hz),
        drives_{make_drive("drive_a", "Drive A", hardware), make_drive("drive_b", "Drive B", hardware)},
        unit_(machine()) {
    tape_.add_buttons(controller_);
    add_power_buttons();
    for (std::size_t index = 0; index < drives_.size(); ++index) {
      floppy_.drives[index] = &drives_[index].drive();
      reports_.attach(drives_[index]);
      media_.attach(drives_[index]);
    }
    tape_.set_slot_number(media_.attach(tape_));
    floppy_.paced_reads = true;
    floppy_.configure_timing(hardware.clock_hz);
    ram_domain_.rebind(ram_);
    add_domain(ram_domain_);
    add_domain(unit_.bus_domain());
    offer_debugger(unit_);
    offer<emu::MediaBay>(media_);
    offer<emu::DriveActivity>(reports_);
    offer<emu::DiskInfo>(reports_);
    offer<emu::DriveLight>(reports_);
    offer<emu::TapeDeckStatus>(tape_);
    offer<emu::OnScreenKeyboard>(*this);
  }

  void clear_memory() { std::ranges::fill(ram_, std::uint8_t{0}); }
  void reset_common() {
    waiting_ = false;
    timer_outputs_ = {};
    speaker_on_ = false;
    interrupts_.reset();
    timers_.reset();
    timers_.gate(0, true);
    timers_.gate(1, true);
    floppy_.reset();
    set_motors(false, false);
    update_speaker(clock_);
    unit_.cpu().set_nmi(false);
    update_lines();
    unit_.reset();
  }

  void sync_common(emu::StateArchive& archive) {
    sync_base(archive);
    archive.section("soviet_pc", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("timer_time", timer_time_);
      archive.sync("floppy_time", floppy_time_);
      archive.sync_array("timer_outputs", std::span(timer_outputs_));
      archive.sync("speaker_on", speaker_on_);
      archive.sync("sound_level", sound_level_);
      archive.sync("waiting", waiting_);
      archive.sync("wait_until", wait_until_);
      timers_.sync_state(archive);
      interrupts_.sync_state(archive);
      tape_.sync_state(archive);
      for (PcDriveSlot& drive : drives_) {
        drive.sync_state(archive);
      }
      floppy_.sync_state(archive);
      unit_.sync_state(archive);
    });
  }

  void update_lines() { unit_.cpu().set_intr(interrupts_.interrupt()); }

  // ---- the disks ----
  [[nodiscard]] int read_floppy(int port) {
    switch (port & 3) {
    case 0:
      return floppy_.read_status();
    case 1:
      return floppy_.read_track();
    case 2:
      return floppy_.read_sector();
    default:
      return floppy_.read_data();
    }
  }
  void write_floppy(int port, std::uint8_t value) {
    switch (port & 3) {
    case 0:
      floppy_.write_command(value);
      break;
    case 1:
      floppy_.write_track(value);
      break;
    case 2:
      floppy_.write_sector(value);
      break;
    default:
      floppy_.write_data(value);
      break;
    }
  }
  void set_motors(bool first, bool second) {
    drives_[0].drive().motor_on = first && drives_[0].drive().disk != nullptr;
    drives_[1].drive().motor_on = second && drives_[1].drive().disk != nullptr;
  }

  // ---- the loudspeaker: the third timer's output, let through by a bit ----
  void set_speaker(bool on) {
    speaker_on_ = on;
    update_speaker(clock_);
  }

  [[nodiscard]] bool timer_output(int channel) const { return timer_outputs_[static_cast<std::size_t>(channel)] != 0; }

  std::vector<std::uint8_t> ram_;
  MatrixKeyboard keyboard_;
  devices::I8253 timers_;
  devices::I8259 interrupts_;
  SlotBay media_;
  Cassette tape_;
  std::array<PcDriveSlot, 2> drives_;
  PcDriveReports reports_;
  devices::Wd1793 floppy_;
  I8086Unit<Machine, false> unit_;

private:
  static constexpr int kClocksPerTimerClock = 4;

  [[nodiscard]] Machine& machine() { return static_cast<Machine&>(*this); }

  static PcDriveSlot make_drive(const char* id, const char* label, const Hardware& hardware) {
    return PcDriveSlot({id, label, PcDriveSlot::extensions()},
                       hardware.forty_tracks ? devices::FloppyDriveProfile::kFloppy525Pc360
                                             : devices::FloppyDriveProfile::kFloppy525,
                       "5.25inch", hardware.clock_hz);
  }

  // The timers go from one change of an output to the next, so that each has its time.
  void run_timers(std::int64_t now) {
    std::int64_t left = now / kClocksPerTimerClock - timer_time_;
    while (left > 0) {
      int step = static_cast<int>(std::min<std::int64_t>(left, 1024));
      for (int channel = 0; channel < 3; ++channel) {
        step = std::min(step, std::max(1, timers_.clocks_to_change(channel)));
      }
      timer_time_ += step;
      left -= step;
      for (int channel = 0; channel < 3; ++channel) {
        timers_.clock(channel, step);
      }
      note_outputs(timer_time_ * kClocksPerTimerClock);
    }
  }

public:
  // Also after a write to a timer or its gate, which can move an output at once.
  void note_outputs(std::int64_t time) {
    for (int channel = 0; channel < 3; ++channel) {
      auto& last = timer_outputs_[static_cast<std::size_t>(channel)];
      const bool high = timers_.output(channel);
      if (high != (last != 0)) {
        last = high ? 1 : 0;
        machine().timer_edge(channel, high);
        if (channel == 2) {
          update_speaker(time);
        }
      }
    }
  }

private:
  void update_speaker(std::int64_t time) {
    constexpr int kLoudest = 7000;
    const int level = speaker_on_ && timer_output(2) ? kLoudest * volume_ / 100 : 0;
    if (level != sound_level_) {
      const auto at =
          static_cast<std::uint32_t>(std::clamp<std::int64_t>(frame_cycle_ - (clock_ - time), 0, frame_cycles_ - 1));
      synth_.add_delta(at, level - sound_level_, level - sound_level_);
      sound_level_ = level;
    }
  }

  [[nodiscard]] std::vector<emu::KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] emu::KeyboardStyle keyboard_style() const override { return {"ibmpc"}; }

  std::array<std::uint8_t, 3> timer_outputs_{};
  std::int64_t timer_time_ = 0; // in the timers' clocks
  std::int64_t floppy_time_ = 0;
  bool speaker_on_ = false;
  int sound_level_ = 0;
  int volume_ = 75;
  bool waiting_ = false; // for the disk controller
  std::int64_t wait_until_ = 0;

  emu::ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
};

} // namespace vitrine::cores::poisk
