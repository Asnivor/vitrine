// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: libevmu @ d6f31e4ebc lib/source/hw/evmu_timers.c, evmu_ram.c, evmu_clock.c, evmu_flash.c, evmu_lcd.c
// (the timers, what the registers read as, the clocks, the flash's unlocking), Copyright (c) 2023 Falco Girgis, MIT

#pragma once

#include "devices/cpu/lc86k/lc86k.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

namespace vitrine::devices {

// The chip of Sega's Visual Memory, of Sanyo's LC8670 series: an LC86K with a ROM of 64K, 128K of flash memory, 512
// bytes of RAM and 512 more behind a port, timers, two serial ports, keys and a display of 48 by 32 dots. Its cycles
// come from one of three clocks, so time is in ticks of 1/5898240 s, of which the crystal's 32768 Hz take 180 each.
//
// `Board` has:
//   std::uint8_t lc8670_keys();                                // the levels at port 3; a key pulls its line low
//   void lc8670_keys_read();                                   // the program looks at them
//   std::uint8_t lc8670_port7();                               // the levels at port 7
//   void lc8670_elapsed(int ticks);                            // a cycle
//   void lc8670_sound(bool level);                             // port 1's bit 7, after that cycle
//   void lc8670_instruction(std::uint16_t pc, bool entered);   // before every instruction, for a debugger
template <typename Board>
class Lc8670 {
public:
  using Cpu = Lc86k<Lc8670>;

  static constexpr int kTicksPerSecond = 5'898'240;
  static constexpr std::size_t kRomSize = 0x10000, kFlashSize = 0x20000;
  static constexpr int kDotsAcross = 48, kDotsDown = 32;
  static constexpr std::size_t kPictureBytes = static_cast<std::size_t>(kDotsAcross) / 8 * kDotsDown;

  Lc8670(Board& board, std::span<const std::uint8_t, kRomSize> rom, std::span<std::uint8_t, kFlashSize> flash)
      : board_(board), rom_(rom), flash_(flash) {}

  void power_on() {
    display_.fill(0);
    work_.fill(0);
    reset_registers();
    cpu_.power_on();
  }
  void reset() {
    reset_registers();
    cpu_.reset();
  }

  // One instruction, a cycle of waiting, or a moment with all clocks stopped.
  void step() {
    if (cpu_.held()) {
      board_.lc8670_elapsed(kMoment);
      look_at_keys();
      return;
    }
    board_.lc8670_instruction(cpu_.pc(), cpu_.take_entered());
    cpu_.step();
  }

  [[nodiscard]] Cpu& cpu() { return cpu_; }
  [[nodiscard]] const Cpu& cpu() const { return cpu_; }
  // The program's space as it is switched now.
  [[nodiscard]] std::uint8_t program(std::uint16_t address) const {
    return in_flash_ ? flash_[address] : rom_[address];
  }
  [[nodiscard]] bool runs_flash() const { return in_flash_; }
  [[nodiscard]] std::span<std::uint8_t> work_ram() { return work_; }
  // Two banks of dots, and one with the signs.
  [[nodiscard]] std::span<std::uint8_t> display_ram() { return display_; }

  [[nodiscard]] bool display_on() const {
    constexpr std::uint8_t kRefresh = 0x08, kOn = 0x80;
    return !cpu_.held() && (at(kDisplayMode) & kRefresh) != 0 && (at(kContrast) & kOn) != 0;
  }
  // Six bytes a line, the leftmost dot in the top bit.
  [[nodiscard]] std::array<std::uint8_t, kPictureBytes> picture() const {
    constexpr unsigned kStarts = 0x83, kUsed = 12, kGroup = 16;
    std::array<std::uint8_t, kPictureBytes> bytes{};
    unsigned place = at(kStartAddress) % kStarts * 2;
    for (std::uint8_t& byte : bytes) {
      byte = display_[place & (2 * kDisplayBankSize - 1)];
      ++place;
      place += place % kGroup >= kUsed ? kGroup - kUsed : 0U; // two lines, and four places without a dot
    }
    return bytes;
  }
  // The four signs below the dots, from the left: file, game, clock, flash. Bit 0 is the first.
  [[nodiscard]] unsigned icons() const {
    constexpr std::array<std::pair<std::size_t, unsigned>, 4> kIcons = {{{1, 6}, {2, 4}, {3, 2}, {4, 0}}};
    unsigned shown = 0;
    for (std::size_t index = 0; index < kIcons.size(); ++index) {
      shown |= (display_[2 * kDisplayBankSize + kIcons[index].first] >> kIcons[index].second & 1U) << index;
    }
    return shown;
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("lc8670", 1, [&] {
      cpu_.sync_state(archive);
      archive.sync_array("display", std::span(display_));
      archive.sync_array("work", std::span(work_));
      archive.sync_array("registers", std::span(registers_));
      archive.sync("in_flash", in_flash_);
      archive.sync("switch_pending", switch_pending_);
      archive.sync("switch_to_flash", switch_to_flash_);
      archive.sync("switch_from", switch_from_);
      archive.sync("cycle_rest", cycle_rest_);
      archive.sync("base_rest", base_rest_);
      archive.sync("base_count", base_count_);
      archive.sync("base_count_before", base_count_before_);
      archive.sync("base_flags", base_flags_);
      archive.sync("prescaler", prescaler_);
      archive.sync_array("timer0", std::span(timer0_));
      archive.sync_array("timer1", std::span(timer1_));
      archive.sync("compare", compare_);
      archive.sync("unlocked", unlocked_);
      archive.sync("page_left", page_left_);
      for (int& left : serial_left_) {
        archive.sync("serial_left", left);
      }
    });
  }

  // ---- the processor's side (Lc86k) ----
  std::uint8_t lc86k_fetch(std::uint16_t address) { return program(address); }
  std::uint8_t lc86k_table(std::uint16_t address) { return program(address); }
  std::uint8_t lc86k_flash_read(std::uint16_t address) { return flash_[flash_place(address)]; }
  void lc86k_flash_write(std::uint16_t address, std::uint8_t value) {
    if ((at(kProgramBank) & 1) != 0) { // only the ROM's programs get at it
      return;
    }
    constexpr std::array<std::pair<std::uint16_t, std::uint8_t>, 3> kKeys = {
        {{std::uint16_t{0x5555}, std::uint8_t{0xAA}},
         {std::uint16_t{0x2AAA}, std::uint8_t{0x55}},
         {std::uint16_t{0x5555}, std::uint8_t{0xA0}}}};
    constexpr std::uint8_t kUnlocking = 2, kPageSize = 128;
    if ((at(kFlashControl) & kUnlocking) != 0) {
      const bool fits = unlocked_ < kKeys.size() && kKeys[unlocked_] == std::pair{address, value};
      unlocked_ = static_cast<std::uint8_t>(fits ? unlocked_ + 1 : 0);
      page_left_ = unlocked_ == kKeys.size() ? kPageSize : std::uint8_t{0};
    } else if (page_left_ > 0) {
      flash_[flash_place(address)] = value;
      --page_left_;
      unlocked_ = 0;
    } else {
      unlocked_ = 0;
    }
  }
  std::uint8_t lc86k_read(std::uint16_t address) {
    const std::uint8_t value = lc86k_look(address);
    if (address == kPort3) {
      board_.lc8670_keys_read();
    } else if (address == kWorkData) {
      next_work();
    }
    return value;
  }
  [[nodiscard]] std::uint8_t lc86k_look(std::uint16_t address) const {
    constexpr std::uint8_t kNothing = 0xFF;
    if (address >= kDisplay) {
      return has_dots(address) ? display_[display_place(address)] : kNothing;
    }
    switch (address) {
    case kTimer0Low:
      return timer0_[0];
    case kTimer0High:
      return timer0_[1];
    case kTimer1Low:
      return timer1_[0];
    case kTimer1High:
      return timer1_[1];
    case kWorkData:
      return work_[work_place()];
    case kPort1: // outside, nothing holds the lines up
      return static_cast<std::uint8_t>(at(kPort1) & at(kPort1Direction));
    case kPort3:
      return board_.lc8670_keys();
    case kPort7:
      return board_.lc8670_port7();
    case kPort1Direction: // these can only be written
    case kPort1Function:
    case kPort3Direction:
    case kDisplayMode:
    case kContrast:
    case 0x116: // and here is nothing
    case 0x117:
    case 0x119:
    case 0x11E:
    case 0x11F:
      return kNothing;
    default:
      return static_cast<std::uint8_t>(at(address) | missing_bits(address));
    }
  }
  [[nodiscard]] std::uint8_t lc86k_latch(std::uint16_t address) const {
    switch (address) {
    case kTimer1Low: // the reload values
    case kTimer1High:
    case kPort1:
    case kPort3:
    case kPort7:
    case kProgramBank:
      return at(address);
    default:
      return lc86k_look(address);
    }
  }
  void lc86k_write(std::uint16_t address, std::uint8_t value) {
    if (address >= kDisplay) {
      if (has_dots(address)) {
        display_[display_place(address)] = value;
      }
      return;
    }
    if (address == kWorkData) {
      work_[work_place()] = value;
      next_work();
      return;
    }
    value = static_cast<std::uint8_t>(value & ~missing_bits(address));
    switch (address) {
    case kProgramBank:
      switch_program((value & 1) != 0);
      break;
    case kTimer0Prescaler:
      prescaler_ = 0;
      break;
    case kBaseControl:
      value = base_control(value);
      break;
    case kClock:
    case kSources:
      base_rest_ = 0;
      break;
    case kSerial0:
    case kSerial1:
      start_serial(address, value);
      break;
    default:
      break;
    }
    registers_[address & 0x7F] = value;
    if (address >= kTimer0Control && address <= kTimer0HighReload) {
      load_timer0();
    } else if (address >= kTimer1Control && address <= kTimer1High) {
      load_timer1();
    }
    send_sound();
  }
  bool lc86k_test_and_clear(std::uint16_t address, std::uint8_t mask) {
    if (address == kWorkData) { // the port goes on after the test, and the change lands in the next place
      const bool set = (lc86k_read(address) & mask) != 0;
      if (set) {
        lc86k_write(address, static_cast<std::uint8_t>(lc86k_look(address) & ~mask));
      } else {
        next_work();
      }
      return set;
    }
    const bool counter = address == kTimer1Low || address == kTimer1High; // tests the count and writes the reload value
    const std::uint8_t value = counter ? lc86k_look(address) : lc86k_latch(address);
    if ((value & mask) == 0) {
      return false;
    }
    lc86k_write(address, static_cast<std::uint8_t>(value & ~mask));
    return true;
  }
  [[nodiscard]] Lc86kSample lc86k_sample(std::uint16_t address, bool branch) const {
    if (address == kBaseControl) {
      return Lc86kSample::First;
    }
    const bool timer = address == kTimer0Control || address == kTimer0Low || address == kTimer1Control ||
                       address == kTimer1Low || address == kTimer1High;
    return branch && timer ? Lc86kSample::BeforeLastCycle : Lc86kSample::Late;
  }
  void lc86k_cycle() {
    const int ticks = cycle_ticks();
    board_.lc8670_elapsed(ticks);
    const bool scaled = ++prescaler_ >= 256 - at(kTimer0Prescaler);
    if (scaled) {
      prescaler_ = 0;
    }
    count_base(ticks, scaled);
    if (scaled) {
      count_timer0();
    }
    count_timer1();
    count_serial();
    look_at_keys();
    send_sound();
  }
  void lc86k_far_jump(std::uint16_t from) {
    if (switch_pending_ && from == switch_from_) {
      switch_pending_ = false;
      in_flash_ = switch_to_flash_;
    }
  }
  [[nodiscard]] std::uint16_t lc86k_requests() const {
    const auto both = [this](std::uint16_t address, std::uint8_t mask) { return (at(address) & mask) == mask; };
    unsigned requests = 0;
    requests |= both(kOutside01, 0x03) ? 0x001U : 0U;
    requests |= both(kOutside01, 0x30) ? 0x002U : 0U;
    requests |= both(kOutside23, 0x03) || both(kTimer0Control, 0x03) ? 0x004U : 0U;
    requests |= both(kOutside23, 0x30) || both(kBaseControl, 0x03) || both(kBaseControl, 0x0C) ? 0x008U : 0U;
    requests |= both(kTimer0Control, 0x0C) ? 0x010U : 0U;
    requests |= both(kTimer1Control, 0x03) || both(kTimer1Control, 0x0C) ? 0x020U : 0U;
    requests |= both(kSerial0, 0x03) ? 0x040U : 0U;
    requests |= both(kSerial1, 0x03) ? 0x080U : 0U;
    requests |= both(kPort3Interrupt, 0x03) ? 0x200U : 0U;
    return static_cast<std::uint16_t>(requests);
  }

private:
  static constexpr std::size_t kDisplayBankSize = 0x80;
  static constexpr int kMoment = 1080; // a cycle at the crystal's speed
  static constexpr std::uint16_t kProgramBank = 0x10D, kClock = 0x10E, kTimer0Control = 0x110, kTimer0Prescaler = 0x111,
                                 kTimer0Low = 0x112, kTimer0LowReload = 0x113, kTimer0High = 0x114,
                                 kTimer0HighReload = 0x115, kTimer1Control = 0x118, kTimer1Compare = 0x11A,
                                 kTimer1Low = 0x11B, kTimer1High = 0x11D, kDisplayMode = 0x120, kStartAddress = 0x122,
                                 kDisplayBank = 0x125, kContrast = 0x127, kSerial0 = 0x130, kSerialRate = 0x132,
                                 kSerial1 = 0x134, kPort1 = 0x144, kPort1Direction = 0x145, kPort1Function = 0x146,
                                 kPort3 = 0x14C, kPort3Direction = 0x14D, kPort3Interrupt = 0x14E,
                                 kFlashControl = 0x154, kPort7 = 0x15C, kOutside01 = 0x15D, kOutside23 = 0x15E,
                                 kSources = 0x15F, kWorkControl = 0x163, kWorkLow = 0x164, kWorkHigh = 0x165,
                                 kWorkData = 0x166, kBaseControl = 0x17F, kDisplay = 0x180;
  // Of both timers' control registers.
  static constexpr std::uint8_t kLowOver = 0x02, kHighOver = 0x08, kFourth = 0x10, kLong = 0x20, kLowRuns = 0x40,
                                kHighRuns = 0x80;

  void reset_registers() {
    registers_.fill(0);
    registers_[kPort1Function & 0x7F] = 0xBF;
    registers_[kPort3Interrupt & 0x7F] = 0xFD;
    registers_[kSources & 0x7F] = 0xC0;
    registers_[kWorkControl & 0x7F] = 0xFC;
    registers_[kBaseControl & 0x7F] = 0x41;
    in_flash_ = switch_pending_ = switch_to_flash_ = false;
    switch_from_ = 0;
    cycle_rest_ = base_rest_ = 0;
    base_count_ = base_count_before_ = 0;
    base_flags_ = 0;
    prescaler_ = 0;
    timer0_.fill(0);
    timer1_.fill(0);
    compare_ = 0;
    unlocked_ = page_left_ = 0;
    serial_left_.fill(0);
  }

  [[nodiscard]] std::uint8_t at(std::uint16_t address) const { return registers_[address & 0x7F]; }
  // Bits that aren't there read as ones.
  [[nodiscard]] static std::uint8_t missing_bits(std::uint16_t address) {
    switch (address) {
    case kProgramBank:
      return 0xF0;
    case kClock:
      return 0x4C;
    case kDisplayBank:
      return 0xFC;
    case kWorkHigh:
      return 0xFE;
    default:
      return 0;
    }
  }

  // ---- memory ----
  [[nodiscard]] std::size_t flash_place(std::uint16_t address) const {
    return static_cast<std::size_t>(at(kFlashControl) & 1) << 16 | address;
  }
  // The ROM and the flash change places at once, but a JMPF that comes next is still read from the old one.
  void switch_program(bool to_flash) {
    constexpr std::uint8_t kFarJump = 0x21;
    if (program(cpu_.pc()) == kFarJump) {
      switch_pending_ = true;
      switch_to_flash_ = to_flash;
      switch_from_ = cpu_.pc();
    } else {
      switch_pending_ = false;
      in_flash_ = to_flash;
    }
  }
  [[nodiscard]] std::size_t work_place() const { return static_cast<std::size_t>(at(kWorkHigh)) << 8 | at(kWorkLow); }
  void next_work() {
    constexpr std::uint8_t kCounts = 0x10;
    if ((at(kWorkControl) & kCounts) != 0) {
      const std::size_t next = work_place() + 1;
      registers_[kWorkLow & 0x7F] = static_cast<std::uint8_t>(next & 0xFF);
      registers_[kWorkHigh & 0x7F] = static_cast<std::uint8_t>(next >> 8 & 1);
    }
  }
  [[nodiscard]] std::size_t display_place(std::uint16_t address) const {
    return at(kDisplayBank) * kDisplayBankSize + (address - kDisplay);
  }
  [[nodiscard]] bool has_dots(std::uint16_t address) const {
    constexpr std::uint8_t kShut = 0x40;
    const unsigned place = address - kDisplay, column = place & 15, row = place >> 4;
    if ((at(kContrast) & kShut) != 0) {
      return false;
    }
    switch (at(kDisplayBank)) {
    case 0:
    case 1:
      return column < 12;
    case 2: // the signs, and some RAM that shows nowhere
      return row < 2 ? column < 12 : row < 4 && column < 4;
    default:
      return false;
    }
  }

  // ---- time ----
  int cycle_ticks() {
    constexpr int kCrystal = 32'768, kResistor = 879'236, kResonator = 6'000'000;
    constexpr std::uint8_t kBySix = 0x80, kFromCrystal = 0x20, kFromResonator = 0x10;
    const std::uint8_t clock = at(kClock);
    const int source =
        (clock & kFromCrystal) != 0 ? kCrystal : ((clock & kFromResonator) != 0 ? kResonator : kResistor);
    const std::int64_t whole =
        cycle_rest_ + static_cast<std::int64_t>((clock & kBySix) != 0 ? 6 : 12) * kTicksPerSecond;
    cycle_rest_ = static_cast<std::int32_t>(whole % source);
    return static_cast<int>(whole / source);
  }

  // The base timer: 14 bits that count the crystal, or something else, and two taps.
  [[nodiscard]] static unsigned first_period(std::uint8_t control) { return (control & 0x80) != 0 ? 0x40 : 0x4000; }
  [[nodiscard]] static unsigned second_period(std::uint8_t control) {
    constexpr std::array<unsigned, 4> kSlow = {0x20, 0x80, 0x200, 0x800}, kFast = {0x20, 0x80, 0x02, 0x08};
    return ((control & 0x80) != 0 ? kFast : kSlow)[control >> 4 & 3];
  }
  void count_base(int ticks, bool scaled) {
    constexpr std::uint8_t kRuns = 0x40;
    constexpr int kCrystalTicks = 180;
    int count = 0;
    switch (at(kSources) >> 4 & 3) {
    case 1:
      count = 1;
      break;
    case 3:
      count = scaled ? 1 : 0;
      break;
    default:
      base_rest_ += ticks;
      count = base_rest_ / kCrystalTicks;
      base_rest_ %= kCrystalTicks;
      break;
    }
    base_count_before_ = base_count_;
    base_flags_ = 0;
    const std::uint8_t control = at(kBaseControl);
    if ((control & kRuns) == 0) {
      return;
    }
    for (; count > 0; --count) {
      ++base_count_;
      base_flags_ |= base_count_ % second_period(control) == 0 ? kHighOver : std::uint8_t{0};
      base_flags_ |= base_count_ % first_period(control) == 0 ? kLowOver : std::uint8_t{0};
      base_count_ &= 0x3FFF;
    }
    registers_[kBaseControl & 0x7F] |= base_flags_;
  }
  // What a program writes there, with what the timer does at the same moment.
  std::uint8_t base_control(std::uint8_t value) {
    constexpr std::uint8_t kRuns = 0x40;
    const std::uint8_t before = at(kBaseControl);
    if ((value & kRuns) == 0) {
      base_count_ = 0;
      return value;
    }
    if ((before & kRuns) == 0) {
      return value;
    }
    // The tap counts when it falls, and it may fall because another one is chosen.
    const bool falls =
        (base_count_before_ & second_period(before) / 2) != 0 && (base_count_before_ & second_period(value) / 2) == 0;
    return static_cast<std::uint8_t>(value | base_flags_ | (falls ? kHighOver : 0));
  }

  // A half that stands still holds its reload value.
  void load_timer0() {
    const std::uint8_t control = at(kTimer0Control);
    if ((control & kLowRuns) == 0) {
      timer0_[0] = at(kTimer0LowReload);
    }
    if ((control & kHighRuns) == 0) {
      timer0_[1] = at(kTimer0HighReload);
    }
  }
  void count_timer0() {
    const std::uint8_t control = at(kTimer0Control);
    const bool low = (control & kLowRuns) != 0 && (control & kFourth) == 0; // else it counts a pin, which rests
    const bool high = (control & kHighRuns) != 0;
    if ((control & kLong) != 0 && !low) {
      return;
    }
    if ((control & kLong) != 0 && high) {
      if (++timer0_[0] == 0 && ++timer0_[1] == 0) {
        timer0_ = {at(kTimer0LowReload), at(kTimer0HighReload)};
        registers_[kTimer0Control & 0x7F] |= kLowOver | kHighOver;
      }
      return;
    }
    if ((control & kLong) != 0 && timer0_[1] != 0xFF) { // the upper half stands, so the pair can't run over
      ++timer0_[0];
      return;
    }
    if (low && ++timer0_[0] == 0) {
      timer0_[0] = at(kTimer0LowReload);
      registers_[kTimer0Control & 0x7F] |= kLowOver;
    }
    if (high && ++timer0_[1] == 0) {
      timer0_[1] = at(kTimer0HighReload);
      registers_[kTimer0Control & 0x7F] |= kHighOver;
    }
  }

  void load_timer1() {
    const std::uint8_t control = at(kTimer1Control);
    const bool low = (control & kLowRuns) != 0;
    if (!low) {
      timer1_[0] = at(kTimer1Low);
      compare_ = at(kTimer1Compare);
    }
    if (!((control & kLong) != 0 ? low : (control & kHighRuns) != 0)) {
      timer1_[1] = at(kTimer1High);
    }
  }
  void count_timer1() {
    const std::uint8_t control = at(kTimer1Control);
    const bool low = (control & kLowRuns) != 0, high = (control & kHighRuns) != 0;
    if ((control & kLong) != 0) { // the upper half's switch chooses the speed
      for (int count = low ? (high ? 1 : 2) : 0; count > 0; --count) {
        if (count_timer1_low()) {
          count_timer1_high();
        }
      }
      return;
    }
    if (low && count_timer1_low() && (control & kFourth) != 0) {
      compare_ = at(kTimer1Compare);
    }
    if (high) {
      count_timer1_high();
    }
  }
  bool count_timer1_low() {
    if (++timer1_[0] != 0) {
      return false;
    }
    timer1_[0] = at(kTimer1Low);
    registers_[kTimer1Control & 0x7F] |= kLowOver;
    return true;
  }
  void count_timer1_high() {
    if (++timer1_[1] == 0) {
      timer1_[1] = at(kTimer1High);
      registers_[kTimer1Control & 0x7F] |= kHighOver;
    }
  }

  // Port 1's bit 7 carries timer 1's pulse: low until the count comes to the compared value.
  void send_sound() {
    constexpr std::uint8_t kSoundPin = 0x80;
    const bool pulse = (at(kTimer1Control) & kLong) != 0 || timer1_[0] >= compare_;
    const bool function = (at(kPort1Function) & kSoundPin) != 0, latch = (at(kPort1) & kSoundPin) != 0;
    board_.lc8670_sound((at(kPort1Direction) & kSoundPin) != 0 && (latch || (function && pulse)));
  }

  // ---- keys and serial ports ----
  void look_at_keys() {
    constexpr std::uint8_t kFlag = 0x02, kWakes = 0x04;
    if ((at(kPort3Interrupt) & kWakes) != 0 && board_.lc8670_keys() != 0xFF) {
      registers_[kPort3Interrupt & 0x7F] |= kFlag;
      cpu_.wake();
    }
  }
  // Nobody is at the other end: what goes out is lost, and ones come in. A port that waits for the other's clock waits.
  void start_serial(std::uint16_t address, std::uint8_t value) {
    constexpr std::uint8_t kStart = 0x08;
    constexpr int kBits = 8;
    const std::size_t port = address == kSerial0 ? 0 : 1;
    const std::uint8_t clock_pin = port == 0 ? 0x04 : 0x20;
    const bool own_clock = (at(kPort1Direction) & at(kPort1Function) & clock_pin) != 0;
    if ((value & kStart) == 0 || !own_clock) {
      serial_left_[port] = 0;
    } else if ((at(address) & kStart) == 0) {
      serial_left_[port] = kBits * 2 * (256 - at(kSerialRate));
    }
  }
  void count_serial() {
    constexpr std::uint8_t kStart = 0x08, kEnd = 0x02;
    for (std::size_t port = 0; port < serial_left_.size(); ++port) {
      if (serial_left_[port] > 0 && --serial_left_[port] == 0) {
        const auto control = static_cast<std::size_t>((port == 0 ? kSerial0 : kSerial1) & 0x7F);
        registers_[control] = static_cast<std::uint8_t>((registers_[control] & ~kStart) | kEnd);
        registers_[control + 1] = 0xFF;
      }
    }
  }

  Board& board_;
  std::span<const std::uint8_t, kRomSize> rom_;
  std::span<std::uint8_t, kFlashSize> flash_;
  Cpu cpu_{*this};
  std::array<std::uint8_t, 3 * kDisplayBankSize> display_{};
  std::array<std::uint8_t, 512> work_{};
  std::array<std::uint8_t, 0x80> registers_{};
  bool in_flash_ = false;
  bool switch_pending_ = false;
  bool switch_to_flash_ = false;
  std::uint16_t switch_from_ = 0;
  std::int32_t cycle_rest_ = 0;
  int base_rest_ = 0;
  std::uint16_t base_count_ = 0;
  std::uint16_t base_count_before_ = 0;
  std::uint8_t base_flags_ = 0;
  int prescaler_ = 0;
  std::array<std::uint8_t, 2> timer0_{};
  std::array<std::uint8_t, 2> timer1_{};
  std::uint8_t compare_ = 0;
  std::uint8_t unlocked_ = 0;
  std::uint8_t page_left_ = 0;
  std::array<int, 2> serial_left_{};
};

} // namespace vitrine::devices
