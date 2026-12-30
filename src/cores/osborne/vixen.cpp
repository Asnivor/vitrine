// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/osborne/vixen.cpp (BSD-3-Clause, copyright-holders Curt Coder and Robbbert)

// The Osborne 4 Vixen (1984): the company's last, smaller and lighter, for CP/M 2.2. A Z80A at 3.99 MHz with 64K, a
// 7-inch screen of 80 columns by 26, and two half-height drives of 400K. docs/osborne.md has the details.
//
// The last 4K of the addresses are the screen's memory for whatever writes. An opcode fetched there comes from the ROM,
// and the CPU's reads of data follow the last fetch: a program in the ROM reads the ROM, and one in RAM the screen.

#include "cores/osborne/vixen.h"

#include "cores/cpm/cpm_machine.h"
#include "cores/cpm/floppy_board.h"
#include "cores/osborne/keyboard.h"
#include "cores/osborne/phosphor.h"
#include "devices/io/i8155/i8155.h"
#include "devices/io/i8251/i8251.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/floppy/formats/cpm/cpm_disks.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores::osborne {

namespace {

using namespace vitrine::emu;

// One crystal of 23.9616 MHz: a sixth for the CPU, half for the dots.
constexpr std::int64_t kCpuHz = 23'961'600 / 6;
constexpr int kLineCycles = 256; // 768 dots
constexpr int kLines = 270;
constexpr int kPictureLines = 260;
constexpr int kRowLines = 10; // a character's
constexpr int kColumns = 80;
constexpr std::size_t kRowBytes = 128; // a row of the screen's memory

// The picture shown: 640 dots by 260, with some of the black round it.
constexpr int kBorderX = 24;
constexpr int kBorderY = 8;
constexpr int kPictureWidth = kColumns * 8;
constexpr int kViewWidth = kPictureWidth + 2 * kBorderX;
constexpr int kViewHeight = kPictureLines + 2 * kBorderY;

constexpr std::size_t kRamSize = 0x10000;
constexpr std::size_t kRomSize = 0x1000;
constexpr std::size_t kFontSize = 0x1000;
constexpr std::size_t kSecondFont = 0x800;
constexpr std::uint16_t kTop = 0xF000; // the ROM and the screen

// The command port, and the same bits of the status.
constexpr std::uint8_t kFrameInterrupt = 0x01;
constexpr std::uint8_t kFloppyInterrupt = 0x02;
constexpr std::uint8_t kFrameFlag = 0x04;

// The first 8155's port C: all but the last count when low.
constexpr std::uint8_t kSelectA = 0x01;
constexpr std::uint8_t kSelectB = 0x02;
constexpr std::uint8_t kDoubleDensity = 0x04;
constexpr std::uint8_t kInverse = 0x08; // the whole screen, with 256 characters
constexpr std::uint8_t kAllCharacters = 0x10;
constexpr std::uint8_t kBeep = 0x20;

// The second's.
constexpr std::uint8_t kOwnClock = 0x01; // the serial port's, from the 8155's timer
constexpr std::uint8_t kNoReceiveInterrupt = 0x04;
constexpr std::uint8_t kNoSendInterrupt = 0x08;

// An 8155 on two ports: one takes the address, whose own lowest bit says whether it is for the chip's memory or its
// registers, and the other the data.
struct ParallelChip {
  devices::I8155 chip;
  std::array<std::uint8_t, 256> memory{};
  std::uint8_t address = 0;
  bool registers = false;

  void latch(bool for_registers, std::uint8_t value) {
    registers = for_registers;
    address = value;
  }
  std::uint8_t read(std::int64_t now, const devices::I8155::Inputs& inputs) {
    return registers ? chip.read(address & 7, now, inputs) : memory[address];
  }
  void write(std::uint8_t value, std::int64_t now) {
    if (registers) {
      chip.write(address & 7, value, now);
    } else {
      memory[address] = value;
    }
  }
  void sync_state(StateArchive& ar, const char* name) {
    ar.section(name, 1, [&] {
      chip.sync_state(ar);
      ar.sync_array("memory", std::span(memory));
      ar.sync("address", address);
      ar.sync("registers", registers);
    });
  }
};

class Vixen final : public cpm::CpmMachine<Vixen> {
  using Base = cpm::CpmMachine<Vixen>;

public:
  explicit Vixen(const CoreCreateParams& params)
      // half-height drives: two sides, 40 tracks
      : Base("Osborne Vixen Controller", static_cast<double>(kCpuHz), {40, 2, 300, 400, 6, 15}),
        floppy_(drives_, kCpuHz, {cpm::FloppyBoard::Chip::kWd1797}) {
    const auto get = [&](const char* id, std::span<std::uint8_t> out) {
      const auto rom = params.firmware ? params.firmware(id) : std::nullopt;
      if (!rom || rom->size() != out.size()) {
        throw std::runtime_error("The Osborne Vixen needs its ROM \"" + std::string(id) +
                                 "\": see the firmware manager");
      }
      std::ranges::copy(*rom, out.begin());
    };
    get("osborne.vixen", rom_);
    get("osborne.vixen.font", font_);
    pixels_.assign(static_cast<std::size_t>(kViewWidth) * kViewHeight, kBlack);

    keyboard_.add_buttons(controller_def_);
    add_power_buttons();
    add_floppy_slots(2, {"imd", "td0", "dsk", "cpm", "img", "hfe", "scp", "mfi", "com"});
    has_printer_ = true;
    put_settings(params.settings);
    power_on();
    next_line_at_ = kLineCycles;
    next_sync_ = 0;
  }

  // ---- Core ----
  [[nodiscard]] VideoView video() const override {
    // 640 by 260 dots fill a 4:3 screen
    constexpr int kScreenHeight = kPictureWidth * 3 / 4;
    return VideoView{pixels_.data(), kViewWidth, kViewHeight,
                     kViewWidth,     kViewWidth, kViewHeight * kScreenHeight / kPictureLines};
  }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{static_cast<std::uint64_t>(kCpuHz), static_cast<std::uint64_t>(kLineCycles) * kLines};
  }
  void put_settings(const SettingsValues& settings) override {
    ink_ = inks(settings.get_string("phosphor"), kAmberPhosphor);
    beeper_.set_volume(static_cast<int>(settings.get_int("beeper_volume")));
  }
  void sync_state(StateArchive& ar) override {
    ar.section("vixen", 1, [&] {
      sync_common(ar);
      ar.section("machine", 1, [&] {
        ar.sync("next_line_at", next_line_at_);
        ar.sync("line", line_);
        ar.sync("rom_in", rom_in_);
        ar.sync("command", command_);
        ar.sync("frame_flag", frame_flag_);
        ar.sync("selected_drive", selected_drive_);
        ar.sync("double_density", double_density_);
        ar.sync("beep_lines", beep_lines_);
        ar.sync("serial_time", serial_time_);
        ar.sync("serial_phase", serial_phase_);
        ar.sync("serial_clock", serial_clock_);
        ar.sync_array("ram", std::span(ram_));
      });
      keyboard_.sync_state(ar);
      system_.sync_state(ar, "system_8155");
      ports_.sync_state(ar, "ports_8155");
      serial_.sync_state(ar);
      beeper_.sync_state(ar);
      floppy_.sync_state(ar);
      sync_disks(ar);
    });
  }

  // ---- the bus ----
  std::uint8_t fetch(std::uint16_t address) {
    rom_in_ = address >= kTop;
    return peek_bus(address);
  }
  std::uint8_t read(std::uint16_t address) { return peek_bus(address); }
  void write(std::uint16_t address, std::uint8_t value) { ram_[address] = value; }
  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t address) const {
    return address >= kTop && rom_in_ ? rom_[address - kTop] : ram_[address];
  }
  void poke_bus(std::uint16_t address, std::uint8_t value) { ram_[address] = value; }

  std::uint8_t in(std::uint16_t port) {
    const auto time = now();
    next_sync_ = time;
    switch ((port >> 2) & 0x3F) {
    case 0:
      return floppy_.read(port & 3, time);
    case 1: // status
      return static_cast<std::uint8_t>(0xF8 | (command_ & (kFrameInterrupt | kFloppyInterrupt)) |
                                       (frame_flag_ ? kFrameFlag : 0));
    case 2:
      polled_ = true;
      return system_.read(time, {keyboard_.read(0xFF & ~system_.chip.port_b()), 0xFF, 0xFF});
    case 4:
    case 5:
      return ports_.chip.port_a(); // the IEEE-488 bus, with nothing on it but this machine
    case 6:
    case 7:
      return ports_.chip.port_b();
    case 10:
    case 11:
      return ports_.read(time, {});
    case 12:
    case 13:
      run_serial(time);
      return (port & 1) != 0 ? serial_.status() : serial_.read_data();
    default:
      return 0xFF; // the modem's lines too, at rest
    }
  }
  void out(std::uint16_t port, std::uint8_t value) {
    const auto time = now();
    next_sync_ = time;
    switch ((port >> 2) & 0x3F) {
    case 0:
      floppy_.write(port & 3, value, time);
      break;
    case 1:
      command_ = value;
      if ((command_ & kFrameInterrupt) == 0) {
        frame_flag_ = false;
      }
      break;
    case 2:
      system_.write(value, time);
      system_latches();
      break;
    case 3:
      system_.latch((port & 1) != 0, value);
      break;
    case 8:
    case 9:
      ports_.latch((port & 1) != 0, value);
      break;
    case 10:
    case 11:
      run_serial(time);
      ports_.write(value, time);
      break;
    case 12:
    case 13:
      run_serial(time);
      if ((port & 1) != 0) {
        serial_.write_control(value);
      } else {
        serial_.write_data(value);
      }
      break;
    default:
      break;
    }
  }

  std::uint8_t acknowledge() { return 0xFE; } // a gate pulls the lowest bit of an idle bus down

  void catch_up_disks() { floppy_.catch_up(now()); }

  // Everything beside the CPU up to now.
  void sync() {
    const auto time = now();
    while (time >= next_line_at_) {
      line_ = line_ + 1 == kLines ? 0 : line_ + 1;
      start_line();
      next_line_at_ += kLineCycles;
    }
    run_serial(time);
    floppy_.catch_up(time);
    const auto ports = ports_.chip.port_c();
    cpu_.FlagI = ((command_ & kFloppyInterrupt) != 0 && floppy_.intrq()) || frame_flag_ ||
                 ((ports & kNoSendInterrupt) == 0 && serial_.transmit_ready()) ||
                 ((ports & kNoReceiveInterrupt) == 0 && serial_.receive_ready());
    next_sync_ = std::max(time + 1, next_line_at_);
  }

private:
  void system_latches() {
    const auto time = now();
    const auto port_c = system_.chip.port_c();
    const int drive = (port_c & kSelectB) == 0 ? 1 : (port_c & kSelectA) == 0 ? 0 : -1;
    const bool density = (port_c & kDoubleDensity) == 0;
    if (drive != selected_drive_ || density != double_density_) {
      selected_drive_ = drive;
      double_density_ = density;
      floppy_.select(drive, 0, density, time); // the FD1797 chooses the side
      floppy_.set_motor(0, drive == 0, time);  // a drive turns while it is selected
      floppy_.set_motor(1, drive == 1, time);
    }
    update_beeper();
  }
  void update_beeper() { beeper_.set_level(synth_, audio_time(), beep_lines_ && (system_.chip.port_c() & kBeep) == 0); }

  // The serial port, with a printer on it. Its clock is the second 8155's timer, or the modem's own, which isn't there.
  void run_serial(std::int64_t time) {
    const auto elapsed = time - serial_time_;
    serial_time_ = time;
    const int period = ports_.chip.timer_period();
    if ((ports_.chip.port_c(0) & kOwnClock) == 0 || !ports_.chip.timer_running() || period <= 0) {
      return;
    }
    serial_phase_ += elapsed;
    serial_clock_ += serial_phase_ / period;
    serial_phase_ %= period;
    serial_.run_to(serial_clock_);
    if (const int sent = serial_.take_sent(); sent >= 0) {
      print(static_cast<std::uint8_t>(sent));
    }
  }

  // ---- the picture ----
  void start_line() {
    // 1560 Hz, a pulse for each row of characters
    const bool beep = line_ % kRowLines < kRowLines / 2;
    if (beep != beep_lines_) {
      beep_lines_ = beep;
      update_beeper();
    }
    if (line_ < kPictureLines) {
      draw_line(line_);
    } else if (line_ == kPictureLines) {
      frame_flag_ = frame_flag_ || (command_ & kFrameInterrupt) != 0;
      frame_done_ = true;
    }
  }
  // A character's eighth bit makes it inverse, or with all 256 characters chooses the second half of the font.
  void draw_line(int line) {
    const auto port_c = system_.chip.port_c();
    const bool all = (port_c & kAllCharacters) == 0;
    const auto screen = (port_c & kInverse) == 0 ? 0xFF : 0x00;
    const auto* row = ram_.data() + kTop + static_cast<std::size_t>(line / kRowLines) * kRowBytes;
    const auto* glyphs = font_.data() + static_cast<std::size_t>(line % kRowLines) * 128;
    auto* out = pixels_.data() + static_cast<std::ptrdiff_t>(line + kBorderY) * kViewWidth + kBorderX;
    for (int column = 0; column < kColumns; ++column) {
      const int character = row[column];
      const bool eighth = (character & 0x80) != 0;
      const int glyph = glyphs[(character & 0x7F) + (all && eighth ? kSecondFont : 0)];
      const int dots = glyph ^ (all ? screen : eighth ? 0xFF : 0x00);
      for (int mask = 0x80; mask != 0; mask >>= 1) {
        *out++ = ink_[(dots & mask) != 0 ? 2 : 0];
      }
    }
  }

  // ---- CpmMachine's ----
  void power_on() override {
    for (std::size_t i = 0; i < ram_.size(); ++i) {
      ram_[i] = (i & 0x80) == 0 ? 0x00 : 0xFF;
    }
    system_.memory.fill(0);
    ports_.memory.fill(0);
    reset_machine();
  }
  void reset_button(bool down) override {
    if (down) {
      reset_machine();
    }
  }
  void reset_machine() {
    const auto cycles = cpu_.TotalExecutedCycles;
    cpu_.Reset();
    cpu_.TotalExecutedCycles = cycles;
    cpu_.RegPC = kTop; // the board turns the CPU's first fetches to the ROM
    rom_in_ = true;
    command_ = 0;
    frame_flag_ = false;
    system_.chip.reset(now());
    ports_.chip.reset(now());
    serial_.reset();
    serial_.set_data_set_ready(true); // the printer is
    serial_time_ = now();
    floppy_.reset(now());
    system_latches();
    next_sync_ = now();
  }
  void read_controls(const InputFrame& input) override { keyboard_.press(input); }

  [[nodiscard]] devices::FluxDisk load_floppy(std::span<const std::uint8_t> image,
                                              const std::string& name) const override {
    return devices::load_cpm_disk(image, name, "osborne", "osborne-vixen");
  }
  [[nodiscard]] std::optional<Written> write_floppy(const devices::FluxDisk& disk,
                                                    const std::string& name) const override {
    auto file = devices::write_cpm_disk(disk, name, "osborne", "img cpm");
    if (!file) {
      return std::nullopt;
    }
    return Written{std::move(file->image), std::move(file->extension), file->converted, std::move(file->note)};
  }

  void more_registers(std::vector<RegisterValue>& out) const override {
    out.push_back({"ROM in", rom_in_ ? 1u : 0u, 1});
    out.push_back({"Command", command_, 8});
  }
  void list_domains(std::vector<MemoryDomain*>& out) override {
    ram_domain_.rebind(ram_);
    rom_domain_.rebind(rom_);
    font_domain_.rebind(font_);
    out.insert(out.end(), {&ram_domain_, &rom_domain_, &font_domain_});
  }

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return vixen_keyboard_rows(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"osborne"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override { return keyboard_.lit(); }

  cpm::FloppyBoard floppy_;
  ParallelChip system_; // the keyboard, the drives, the character set, the beeper
  ParallelChip ports_;  // the IEEE-488 port, and the serial port's clock and interrupts
  devices::I8251 serial_;
  devices::OneBitBeeper beeper_{"speaker"};
  Keyboard keyboard_{kVixenMatrix};

  std::array<std::uint8_t, kRamSize> ram_{}; // the last 4K are the screen
  std::array<std::uint8_t, kRomSize> rom_{};
  std::array<std::uint8_t, kFontSize> font_{};

  bool rom_in_ = true;
  std::uint8_t command_ = 0;
  bool frame_flag_ = false;

  std::int64_t next_line_at_ = 0;
  int line_ = kPictureLines; // a frame ends as the picture does
  bool beep_lines_ = false;
  std::int64_t serial_time_ = 0;
  std::int64_t serial_phase_ = 0;
  std::int64_t serial_clock_ = 0;
  int selected_drive_ = -1;
  bool double_density_ = false;

  std::vector<std::uint32_t> pixels_;
  std::array<std::uint32_t, 3> ink_{};

  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain rom_domain_{"ROM", {}, false};
  ByteSpanDomain font_domain_{"Character ROM", {}, false};
};

} // namespace

std::unique_ptr<Core> make_vixen(const CoreCreateParams& params) { return std::make_unique<Vixen>(params); }

} // namespace vitrine::cores::osborne
