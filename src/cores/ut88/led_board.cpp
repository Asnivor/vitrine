// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The first module of the UT-88 (ЮТ-88), a computer by itself, as "ЮТ" для умелых рук published it in February 1989: an
// 8080, 1K of ROM, 1K of RAM, six digits, a keypad of seventeen keys, a tape recorder and a clock that interrupts every
// second.
//
//   &0000  ROM: Monitor 0
//   &0800  ROM: the calculator's routines, an addition of the next issue
//   &9000  the digits, two in each of three bytes, the lowest address at the right (write only)
//   &C000  RAM, seen again through the 4K
//
// The decoding follows the published circuit; the keypad's codes are also as MAME's driver has them
// (src/mame/ussr/ut88.cpp, BSD-3-Clause, Miodrag Milanovic). See docs/ut88.md.

#include "cores/ut88/led_board.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/i8080_debug.h"
#include "cores/shared/i8080_tape_skip.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/ut88/keyboard.h"
#include "cores/ut88/models.h"
#include "cores/ut88/tape.h"
#include "devices/cpu/i8080/i8080.h"
#include "devices/sound/beeper/one_bit_beeper.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace vitrine::cores::ut88 {
namespace {

using namespace vitrine::emu;

constexpr int kClockHz = 16'000'000;
constexpr int kCpuDivider = 9;
constexpr int kFrameClocks = kClockHz / 50;
constexpr std::int64_t kLoaderWindow = kClockHz / 25;

constexpr std::size_t kMonitorSize = 0x400;
constexpr std::size_t kCalculatorSize = 0x800;
constexpr std::uint16_t kCalculatorBase = 0x0800;
constexpr std::uint16_t kCalculatorEnd = 0x1000;
constexpr std::uint16_t kRamBase = 0xC000;
constexpr std::size_t kRamSize = 0x400;
constexpr int kDigitsPage = 0x9;
constexpr int kRamPage = 0xC;
constexpr std::uint8_t kKeypadPort = 0xA0;
constexpr std::uint8_t kTapePort = 0xA1;
constexpr std::uint8_t kTapeBit = 0x01;

// The drawing: the six digits in their window on a strip of the board.
constexpr int kWidth = 320;
constexpr int kHeight = 120;
constexpr int kDigits = 6;
constexpr int kWindowLeft = 28;
constexpr int kWindowTop = 22;
constexpr int kDigitPitch = 44;
constexpr int kDigitLeft = 10;
constexpr int kDigitTop = 14;
constexpr int kDigitWidth = 24;
constexpr int kDigitHeight = 48;
constexpr int kSegment = 5;
constexpr std::uint32_t kBoard = 0xFF1E3B2Bu;
constexpr std::uint32_t kWindow = 0xFF140606u;
constexpr std::uint32_t kLit = 0xFFFF3A22u;
constexpr std::uint32_t kUnlit = 0xFF2A0C0Au;

// The decoder ROM's segments for each value: a is bit 0, then clockwise from the top, and g the middle.
constexpr std::array<std::uint8_t, 16> kSegments = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07,
                                                    0x7F, 0x6F, 0x77, 0x7C, 0x39, 0x5E, 0x79, 0x71};

class LedBoard;

struct Link {
  LedBoard* machine_;
  std::uint8_t fetch(std::uint16_t address);
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t input(std::uint8_t port);
  void output(std::uint8_t port, std::uint8_t value);
  void instruction_start(std::uint16_t pc, bool interrupt);
};
using Cpu = devices::I8080<Link>;

class LedBoard final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit LedBoard(const CoreCreateParams& params)
      : MachineBase("UT-88 first module", kClockHz, kFrameClocks), link_{this}, cpu_(link_), keypad_(controller_),
        cassette_(
            tape_extensions(),
            [](std::span<const std::uint8_t> image, std::string_view name) {
              return read_tape(image, name, TapeKind::Ut88Board);
            },
            clock_, kClockHz),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    const Monitor& monitor = find_monitor(sync.get_string("model"), {});
    const auto rom = load_firmware(params, monitor.firmware, kMonitorSize);
    std::copy(rom.begin(), rom.end(), monitor_.begin());
    calculator_fitted_ = sync.get_bool("calculator");
    if (calculator_fitted_) {
      const auto routines = load_firmware(params, kCalculator, kCalculatorSize);
      std::copy(routines.begin(), routines.end(), calculator_.begin());
    }
    accelerate_ = sync.get_bool("accelerate");

    cassette_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(digits_domain_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(cassette_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keypad_.sample(input);
    cassette_.sample(input);
    while (frame_cycle_ < kFrameClocks) {
      constexpr int kIdleStates = 4;
      const int states = reset_held_ ? kIdleStates : static_cast<int>(cpu_.step());
      advance_clock(states * kCpuDivider);
      if (clock_ >= next_second_) {
        next_second_ += kClockHz;
        cpu_.set_interrupt(true); // RST 7: nothing drives the bus, and its lines are pulled up
      }
    }
    draw();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {framebuffer_.data(), kWidth, kHeight, kWidth, kWidth, kHeight, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    tape_sound_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("ut88_board", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("digits", std::span(digits_));
      archive.sync("next_second", next_second_);
      cpu_.sync_state(archive);
      tape_sound_.sync_state(archive);
      cassette_.sync_state(archive);
      tape_skip_.sync_state(archive);
    });
  }

private:
  void power_on() override {
    ram_.fill(0);
    digits_.fill(0);
    next_second_ = clock_ + kClockHz;
    reset_line();
  }
  void reset_line() override { cpu_.reset(); } // the memory keeps the program being typed in

  // ---- memory ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < kMonitorSize) {
      return monitor_[address];
    }
    if (calculator_fitted_ && address >= kCalculatorBase && address < kCalculatorEnd) {
      return calculator_[address - kCalculatorBase];
    }
    return (address >> 12) == kRamPage ? ram_[address % kRamSize] : 0xFF;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    const int page = address >> 12;
    if (page == kRamPage) {
      ram_[address % kRamSize] = value;
    } else if (page == kDigitsPage) {
      digits_[address % digits_.size()] = value;
    }
  }

  // ---- ports ----
  [[nodiscard]] std::uint8_t read_port(std::uint8_t port) {
    if (port == kKeypadPort) {
      polled_ = true;
      return keypad_.code();
    }
    if (port == kTapePort) {
      if (accelerate_ && cassette_.playing()) {
        tape_skip_.at_read(cpu_, cassette_.deck(), clock_);
      }
      const bool level = cassette_.playing() && cassette_.ear();
      return static_cast<std::uint8_t>(~kTapeBit | (level ? kTapeBit : 0));
    }
    return 0xFF;
  }
  void write_port(std::uint8_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    if (port == kTapePort) {
      const bool level = (value & kTapeBit) != 0;
      cassette_.output(level);
      tape_sound_.set_level(synth_, sound_time(), level);
    }
  }

  // ---- the picture ----
  void fill(int left, int top, int width, int height, std::uint32_t colour) {
    for (int y = top; y < top + height; ++y) {
      std::fill_n(framebuffer_.begin() + static_cast<std::ptrdiff_t>(y) * kWidth + left, width, colour);
    }
  }
  void draw() {
    fill(0, 0, kWidth, kHeight, kBoard);
    fill(kWindowLeft, kWindowTop, kDigits * kDigitPitch, kDigitHeight + 2 * kDigitTop, kWindow);
    for (int digit = 0; digit < kDigits; ++digit) {
      const std::uint8_t pair = digits_[static_cast<std::size_t>(2 - digit / 2)];
      const int value = digit % 2 == 0 ? pair >> 4 : pair & 0x0F;
      draw_digit(kWindowLeft + kDigitLeft + digit * kDigitPitch, kWindowTop + kDigitTop,
                 kSegments[static_cast<std::size_t>(value)]);
    }
  }
  void draw_digit(int left, int top, std::uint8_t segments) {
    constexpr int kHalf = kDigitHeight / 2;
    constexpr int kAcross = kDigitWidth - 2 * kSegment;
    constexpr int kDown = kHalf - kSegment - kSegment / 2;
    constexpr int kRight = kDigitWidth - kSegment;
    constexpr int kLower = kHalf + kSegment / 2 + 1;
    const auto segment = [&](int bit, int x, int y, int width, int height) {
      fill(left + x, top + y, width, height, ((segments >> bit) & 1) != 0 ? kLit : kUnlit);
    };
    segment(0, kSegment, 0, kAcross, kSegment);
    segment(1, kRight, kSegment, kSegment, kDown);
    segment(2, kRight, kLower, kSegment, kDown);
    segment(3, kSegment, kDigitHeight - kSegment, kAcross, kSegment);
    segment(4, 0, kLower, kSegment, kDown);
    segment(5, 0, kSegment, kSegment, kDown);
    segment(6, kSegment, kHalf - kSegment / 2, kAcross, kSegment);
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keypad_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"ut88"}; }

  Link link_;
  Cpu cpu_;
  HexKeypad keypad_;
  Cassette cassette_;
  SlotBay bay_;
  devices::OneBitBeeper tape_sound_{"tape_out"};

  std::array<std::uint8_t, kMonitorSize> monitor_{};
  std::array<std::uint8_t, kCalculatorSize> calculator_{};
  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint8_t, 4> digits_{}; // the registers have a fourth pair, which no digit shows
  std::array<std::uint32_t, static_cast<std::size_t>(kWidth) * kHeight> framebuffer_{};

  bool calculator_fitted_ = false;
  bool accelerate_ = true;
  std::int64_t next_second_ = 0;

  I8080TapeSkip tape_skip_{kLoaderWindow, kCpuDivider};
  I8080Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain digits_domain_{"Digits", std::span(digits_)};
  ByteSpanDomain rom_domain_{"ROM", std::span(monitor_), false};
};

std::uint8_t Link::fetch(std::uint16_t address) { return machine_->peek(address); }
std::uint8_t Link::read(std::uint16_t address) {
  if (address >= kRamBase) {
    machine_->debug_.ram_access(address, false);
  }
  return machine_->peek(address);
}
void Link::write(std::uint16_t address, std::uint8_t value) {
  if (address >= kRamBase) {
    machine_->debug_.ram_access(address, true);
  }
  machine_->tape_skip_.wrote(address, value);
  machine_->poke(address, value);
}
std::uint8_t Link::input(std::uint8_t port) { return machine_->read_port(port); }
void Link::output(std::uint8_t port, std::uint8_t value) {
  machine_->tape_skip_.wrote(port, value);
  machine_->write_port(port, value);
}
void Link::instruction_start(std::uint16_t pc, bool interrupt) {
  if (machine_->accelerate_ && machine_->cassette_.playing()) {
    machine_->tape_skip_.at_instruction(machine_->cpu_, machine_->cassette_.deck(), machine_->clock_, pc,
                                        [this](std::uint16_t at) { return machine_->peek(at); });
  }
  machine_->debug_.instruction(pc, interrupt);
}

} // namespace

std::unique_ptr<emu::Core> make_led_board(const emu::CoreCreateParams& params) {
  return std::make_unique<LedBoard>(params);
}

} // namespace vitrine::cores::ut88
