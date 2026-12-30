// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/bondwell/bw2.cpp (BSD-3-Clause, copyright-holders Curt Coder)

// The Bondwell 2, a laptop for CP/M with an LCD of 640 by 200 dots and a 3.5-inch drive. docs/bondwell.md has the
// details.
//
// One board: the Z80 with 64K, an MSM6255 that shows 16K of its own, a WD2797 whose requests wake the halted CPU, an
// 8255 for the keyboard, the printer and the banks, a timer that turns the disk's motor off, and an 8251. It has no
// loudspeaker.

#include "cores/bondwell/bondwell2.h"

#include "cores/bondwell/keyboard2.h"
#include "cores/bondwell/roms.h"
#include "cores/cpm/cpm_machine.h"
#include "cores/cpm/floppy_board.h"
#include "devices/io/i8251/i8251.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/storage/floppy/formats/cpm/cpm_disks.h"
#include "devices/video/msm6255/msm6255.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::cores::bondwell {

namespace {

using namespace vitrine::emu;

constexpr std::int64_t kCpuHz = 4'000'000;
constexpr std::int64_t kFrameRate = 60; // the LCD controller's own isn't known
constexpr std::int64_t kFrameCycles = kCpuHz / kFrameRate;
constexpr std::int64_t kMotorTimerHz = 11'000;
constexpr std::size_t kLowerHalf = 0x8000;
constexpr std::size_t kRomSize = 0x1000;
constexpr std::size_t kScreenSize = 0x4000;
constexpr int kWidth = 640;
constexpr int kHeight = 200;
constexpr std::uint32_t kClear = 0xFFA5ADA5; // the LCD's
constexpr std::uint32_t kDark = 0xFF313910;

class Bondwell2 final : public cpm::CpmMachine<Bondwell2> {
  using Base = cpm::CpmMachine<Bondwell2>;
  friend class devices::Ppi8255<Bondwell2>;

public:
  explicit Bondwell2(const CoreCreateParams& params)
      : Base("Bondwell 2 Controller", static_cast<double>(kCpuHz), {80, 1, 300, 1000, 3, 15}),
        rom_(required_rom(params,
                          params.sync_settings.get_string("rom") == "1.2" ? "bondwell.2.rom12" : "bondwell.2.rom")),
        keyboard_(controller_def_, keyboard2_rows()), ports_(*this), floppy_(drives_, kCpuHz, {.chip = Chip::kWd1797}),
        pixels_(static_cast<std::size_t>(kWidth) * kHeight, kClear) {
    add_power_buttons();
    add_floppy_slots(2, {"imd", "cqm", "td0", "dsk", "img", "hfe", "scp", "mfi", "com"});
    has_printer_ = params.sync_settings.get_string("printer") == "parallel";
    put_settings(params.settings);
    power_on();
  }

  // ---- Core ----
  [[nodiscard]] VideoView video() const override {
    constexpr int kVirtualHeight = 250; // the LCD's dots are a little taller than wide
    return {pixels_.data(), kWidth, kHeight, kWidth, kWidth, kVirtualHeight, 1};
  }
  [[nodiscard]] Rational refresh_rate() const override { return Rational{static_cast<std::uint64_t>(kFrameRate), 1}; }
  void put_settings(const SettingsValues& /*settings*/) override {}
  void sync_state(StateArchive& ar) override {
    ar.section("bondwell2", 1, [&] {
      sync_common(ar);
      ar.section("machine", 1, [&] {
        ar.sync("bank", bank_);
        ar.sync("line", line_);
        ar.sync("strobe", strobe_);
        ar.sync("printer_data", printer_data_);
        ar.sync("printer_ready_at", printer_ready_at_);
        ar.sync("frame_at", frame_at_);
        ar.sync("timer_at", timer_at_);
        ar.sync("motor_phase", motor_phase_);
        ar.sync("serial_clocks", serial_clocks_);
        ar.sync_array("ram", std::span(ram_));
        ar.sync_array("screen", std::span(screen_));
      });
      display_.sync_state(ar);
      timer_.sync_state(ar);
      ports_.sync_state(ar);
      serial_.sync_state(ar);
      floppy_.sync_state(ar);
      sync_disks(ar);
    });
  }

  // ---- the bus ----
  std::uint8_t fetch(std::uint16_t address) { return peek_bus(address); }
  std::uint8_t read(std::uint16_t address) { return peek_bus(address); }
  void write(std::uint16_t address, std::uint8_t value) {
    if (address >= kLowerHalf || bank_ == kRamBank) {
      ram_[address] = value;
    } else if (bank_ == kScreenBank) {
      screen_[address % kScreenSize] = value;
    }
  }
  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t address) const {
    if (address >= kLowerHalf || bank_ == kRamBank) {
      return ram_[address];
    }
    if (bank_ == kScreenBank) {
      return screen_[address % kScreenSize];
    }
    return bank_ == kRomBank ? rom_[address % kRomSize] : 0xFF; // the others are for a card
  }
  void poke_bus(std::uint16_t address, std::uint8_t value) { write(address, value); }

  std::uint8_t in(std::uint16_t port) {
    next_sync_ = now();
    switch ((port & 0xFF) >> 4) {
    case 0x0:
      run_timer();
      return static_cast<std::uint8_t>(ports_.read(port & 3));
    case 0x1:
      run_timer();
      return timer_.read(port & 3);
    case 0x2:
      return (port & 1) == 0 ? display_.read_data() : display_.read_index();
    case 0x4:
      return (port & 1) == 0 ? serial_.read_data() : serial_.status();
    case 0x6:
      return floppy_.read(port & 3, now());
    default:
      return 0xFF;
    }
  }
  void out(std::uint16_t port, std::uint8_t value) {
    next_sync_ = now();
    switch ((port & 0xFF) >> 4) {
    case 0x0:
      ports_.write(port & 3, value);
      break;
    case 0x1:
      run_timer();
      timer_.write(port & 3, value);
      update_motor();
      break;
    case 0x2:
      if ((port & 1) == 0) {
        display_.write_data(value);
      } else {
        display_.write_index(value);
      }
      break;
    case 0x4:
      if ((port & 1) == 0) {
        serial_.write_data(value);
      } else {
        serial_.write_control(value);
      }
      break;
    case 0x5:
      printer_data_ = value;
      break;
    case 0x6:
      floppy_.write(port & 3, value, now());
      break;
    default:
      break;
    }
  }
  std::uint8_t acknowledge() {
    next_sync_ = now();
    return 0xFF;
  }

  void catch_up_disks() { floppy_.catch_up(now()); }

  // Everything beside the CPU up to now.
  void sync() {
    const auto time = now();
    if (time >= frame_at_ + kFrameCycles) {
      frame_at_ += kFrameCycles;
      frame_done_ = true;
      draw();
    }
    run_timer();
    serial_.run_to(serial_clocks_);
    static_cast<void>(serial_.take_sent()); // nothing is on the serial port
    floppy_.catch_up(time);
    // The disk's data request is an NMI, but only while the CPU waits for one.
    cpu_.SetNonMaskableInterrupt(cpu_.halted && floppy_.drq());
    cpu_.FlagI = floppy_.intrq();
    next_sync_ = time + (cpu_.halted ? kHaltCycles : kSliceCycles);
  }

private:
  using Chip = cpm::FloppyBoard::Chip;

  static constexpr int kRamBank = 0;
  static constexpr int kScreenBank = 1;
  static constexpr int kRomBank = 7;

  // The 8255's port A, besides the keyboard's line.
  static constexpr int kDriveA = 0x10;
  static constexpr int kDriveB = 0x20;
  static constexpr int kStrobe = 0x80;
  // And its port C, as it is read.
  static constexpr int kPrinterReady = 0x10; // the BIOS waits until this is high
  static constexpr int kMotorOn = 0x20;
  static constexpr int kWritable = 0x80;

  static constexpr std::int64_t kSliceCycles = 32;
  static constexpr std::int64_t kPrinterStartCycles = 3 * kCpuHz;
  static constexpr std::int64_t kHaltCycles = 4; // of the NOPs that a halted CPU runs

  void power_on() override {
    for (std::size_t i = 0; i < ram_.size(); ++i) {
      ram_[i] = (i & 0x80) == 0 ? 0x00 : 0xFF;
    }
    screen_.fill(0);
    display_.reset();
    timer_.reset();
    for (int channel = 0; channel < 3; ++channel) {
      timer_.gate(channel, true);
    }
    reset_machine();
  }
  void reset_button(bool down) override {
    if (down) {
      reset_machine();
    }
  }
  void reset_machine() {
    ports_.reset();
    bank_ = kRomBank; // the ports are inputs, and their lines pulled up
    line_ = 0x0F;
    strobe_ = true;
    printer_ready_at_ = now() + kPrinterStartCycles;
    serial_.reset();
    floppy_.reset(now());
    floppy_.select(-1, 0, true, now());
    update_motor();
    cpu_.Reset();
    next_sync_ = now();
  }

  // ---- the timer: the serial port's clock, and how long the disk turns ----
  void run_timer() {
    const auto cycles = now() - timer_at_;
    timer_at_ = now();
    serial_clocks_ += timer_.clock(0, static_cast<int>(cycles));
    motor_phase_ += cycles * kMotorTimerHz;
    const auto clocks = static_cast<int>(motor_phase_ / kCpuHz);
    motor_phase_ %= kCpuHz;
    if (clocks > 0) {
      const int pulses = timer_.clock(1, clocks);
      if (pulses > 0) {
        timer_.clock(2, pulses);
        update_motor();
      }
    }
  }
  [[nodiscard]] bool motor_on() const { return !timer_.output(2); }
  void update_motor() {
    for (int drive = 0; drive < 2; ++drive) {
      floppy_.set_motor(drive, motor_on(), now());
    }
  }

  // ---- the 8255 ----
  void ppi_port_a_output(int value) {
    line_ = value & 0x0F;
    floppy_.select((value & kDriveA) != 0 ? 0 : (value & kDriveB) != 0 ? 1 : -1, 0, true, now());
    const bool strobe = (value & kStrobe) != 0;
    if (strobe_ && !strobe && printer_ready()) {
      print(printer_data_);
    }
    strobe_ = strobe;
  }
  // The ROM tries the port as it starts, when a printer that is switched on with the computer is still busy.
  [[nodiscard]] bool printer_ready() const { return has_printer_ && now() >= printer_ready_at_; }
  [[nodiscard]] int ppi_port_a_input() const { return 0xFF; }
  [[nodiscard]] int ppi_port_b_input() {
    constexpr int kLines = 10;
    polled_ = true;
    return line_ < kLines ? ~keyboard_.line(static_cast<std::size_t>(line_)) & 0xFF : 0xFF;
  }
  void ppi_port_c_output(int latch, bool lower_out, bool /*upper_out*/) { bank_ = lower_out ? latch & 7 : kRomBank; }
  [[nodiscard]] int ppi_port_c_pins() const {
    constexpr int kPulledUp = 0x0F;
    const int drive = floppy_.drive();
    const auto* disk = drive >= 0 && drive < 2 ? drives_[static_cast<std::size_t>(drive)].disk.get() : nullptr;
    return kPulledUp | (printer_ready() ? kPrinterReady : 0) | (motor_on() ? kMotorOn : 0) |
           (disk != nullptr && !disk->write_protected ? kWritable : 0);
  }
  void read_controls(const InputFrame& input) override { keyboard_.sample(input); }

  // ---- the picture ----
  void draw() {
    std::array<std::uint8_t, kWidth> dots;
    for (int y = 0; y < kHeight; ++y) {
      display_.draw_line(y, screen_, dots);
      for (std::size_t x = 0; x < dots.size(); ++x) {
        pixels_[static_cast<std::size_t>(y) * kWidth + x] = dots[x] != 0 ? kDark : kClear;
      }
    }
    display_.end_frame();
  }

  // ---- what the host sees ----
  [[nodiscard]] devices::FluxDisk load_floppy(std::span<const std::uint8_t> image,
                                              const std::string& name) const override {
    return devices::load_cpm_disk(image, name, kDisks, "bondwell-2");
  }
  [[nodiscard]] std::optional<Written> write_floppy(const devices::FluxDisk& disk,
                                                    const std::string& name) const override {
    auto file = devices::write_cpm_disk(disk, name, kDisks, "dsk img");
    if (!file) {
      return std::nullopt;
    }
    return Written{std::move(file->image), std::move(file->extension), file->converted, std::move(file->note)};
  }
  void more_registers(std::vector<RegisterValue>& out) const override {
    out.push_back({"Bank", static_cast<std::uint64_t>(bank_), 3});
  }
  void list_domains(std::vector<MemoryDomain*>& out) override {
    out.insert(out.end(), {&ram_domain_, &screen_domain_, &rom_domain_});
  }
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"bondwell2"}; }

  static constexpr const char* kDisks = "bondwell2";

  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, 0x10000> ram_{};
  std::array<std::uint8_t, kScreenSize> screen_{};
  MatrixKeyboard keyboard_;
  devices::Msm6255 display_;
  devices::I8253 timer_;
  devices::Ppi8255<Bondwell2> ports_;
  devices::I8251 serial_;
  cpm::FloppyBoard floppy_;
  std::vector<std::uint32_t> pixels_;

  std::int32_t bank_ = kRomBank;
  std::int32_t line_ = 0; // of the keyboard, that is being read
  bool strobe_ = true;
  std::uint8_t printer_data_ = 0;
  std::int64_t printer_ready_at_ = 0;
  std::int64_t frame_at_ = 0;
  std::int64_t timer_at_ = 0;
  std::int64_t motor_phase_ = 0;
  std::int64_t serial_clocks_ = 0;

  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain screen_domain_{"Screen", screen_};
  ByteSpanDomain rom_domain_{"ROM", rom_, false};
};

} // namespace

std::unique_ptr<Core> make_bondwell_2(const CoreCreateParams& params) { return std::make_unique<Bondwell2>(params); }

} // namespace vitrine::cores::bondwell
