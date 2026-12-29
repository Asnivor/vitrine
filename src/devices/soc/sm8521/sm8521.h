// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (c) Wilbert Pol, Robbbert
// Derived from: MAME @ db241df3f0 src/mame/tiger/gamecom_m.cpp, gamecom_v.cpp (the transfers, the greys)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/cpu/sm8500/sm8500.h"
#include "devices/soc/sm8521/sm8521_sound.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

namespace vitrine::devices {

// Sharp's SM8521: an SM85CPU with 1K of RAM and 4K of ROM, interrupts, four ports, timers, an MMU, a controller for a
// liquid crystal display that also moves rectangles about, sound and a serial port. The 16K of video RAM are chips of
// their own on a board; as the controller alone uses them, they are in here.
//
// `Board` has:
//   std::uint8_t sm8521_rom(std::uint32_t address);       // the outside's 2 MB
//   std::uint8_t sm8521_pins(unsigned port);              // what a port's pins have where the chip doesn't drive them
//   void sm8521_port(unsigned port);                      // the chip drives one otherwise than before
//   void sm8521_elapsed(int clocks);                      // time passes, of the main crystal
//   void sm8521_level(int level, int ago);                // the converter's output changed, so many clocks before
//   void sm8521_picture();                                // the display has got its last line
//   void sm8521_instruction(std::uint16_t pc, bool entered); // one begins; an interrupt has just been entered
template <typename Board>
class Sm8521 {
public:
  using Cpu = Sm8500<Sm8521>;

  static constexpr int kColumns = 160; // dots of a line
  static constexpr int kLines = 200;
  static constexpr std::size_t kInternalRom = 0x1000;
  static constexpr std::size_t kInternalRam = 0x400;
  static constexpr std::size_t kVideoRam = 0x4000;
  static constexpr std::size_t kExtendedRam = 0x2000;
  static constexpr std::uint8_t kBlack = 0, kWhite = 4; // with three greys between

  // `rom` is the chip's own, `extended` the RAM at E000h. Both stay the caller's.
  Sm8521(Board& board, std::span<const std::uint8_t, kInternalRom> rom, std::span<std::uint8_t, kExtendedRam> extended,
         int main_clock)
      : board_(board), rom_(rom), extended_(extended), main_clock_(main_clock), cpu_(*this) {}

  void power_on() {
    ram_ = {};
    video_ = {};
    picture_.fill(kWhite);
    reset();
  }
  void reset() {
    cpu_.reset();
    sound_.power_on();
    registers_ = {};
    registers_[kSendStatus] = kSendEmpty;
    registers_[kWatchControl] = 0x38;
    enabled_ = asked_ = {};
    timers_ = {};
    second_ = watch_ = 0;
    seconds_ = watched_ = 0;
    rom_inside_ = true;
    stopped_ = false;
    warming_ = moving_ = sending_ = 0;
    line_ = 0;
    line_clock_ = 0;
    divider_ = kSlowestDivider;
    pins_ = 0xFF;
    watch_asks_ = entered_ = false;
    put_level(0);
    for (unsigned port = 0; port < kPorts; ++port) {
      board_.sm8521_port(port);
    }
  }

  // An instruction, an interrupt, or a while of waiting.
  void step() {
    constexpr int kWait = 32;
    if (stopped_) {
      advance(kWait);
      if ((asked_[1] & enabled_[1] & (kClockBit | kPinBit)) != 0 || (asked_[0] & enabled_[0] & kOutsideBit) != 0) {
        stopped_ = false;
        warming_ = 1 << (18 - (registers_[kClockControl] & 3));
        cpu_.wake();
      }
      return;
    }
    if (warming_ > 0) {
      const int part = std::min(warming_, kWait);
      warming_ -= part;
      advance(part);
      return;
    }
    if (moving_ > 0) { // the transfer has the memory
      const int part = std::min(moving_, kWait);
      moving_ -= part;
      advance(part);
      if (moving_ == 0) {
        registers_[kMoveControl] &= 0x7F;
        ask(0, kMoveBit);
      }
      return;
    }
    if (watch_asks_) {
      watch_asks_ = false;
      entered_ = true;
      advance(cpu_.interrupt(kWatchVector) * divider_);
      return;
    }
    if (const auto waiting = static_cast<unsigned>((asked_[0] & enabled_[0]) << 8 | (asked_[1] & enabled_[1]));
        waiting != 0) {
      cpu_.wake();
      if (cpu_.enabled() && serve(waiting)) {
        return;
      }
    }
    if (cpu_.halted()) {
      advance(4 * divider_);
      return;
    }
    board_.sm8521_instruction(cpu_.pc(), std::exchange(entered_, false));
    const int cycles = cpu_.step();
    if (cpu_.halted() && (registers_[kMoveControl] & 0x80) != 0) {
      move();
    }
    advance(cycles * divider_);
  }

  // Something at the first port's pins may have changed: one that falls asks for an interrupt.
  void look_at_pins() {
    const std::uint8_t now = read_port(0);
    if ((pins_ & ~now) != 0) {
      ask(1, kPinBit);
    }
    pins_ = now;
  }

  // What the chip puts on a port's pins: ones where it only listens.
  [[nodiscard]] std::uint8_t driven(unsigned port) const {
    return static_cast<std::uint8_t>(registers_[kFirstPort + port] | ~outputs(port));
  }

  [[nodiscard]] Cpu& cpu() { return cpu_; }
  // Line by line, a depth of kBlack to kWhite for each dot.
  [[nodiscard]] std::span<const std::uint8_t> picture() const { return picture_; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  [[nodiscard]] std::span<std::uint8_t> video_ram() { return video_; }

  // Memory without what reading does.
  [[nodiscard]] std::uint8_t look(std::uint16_t address) { return sm8500_read(address); }

  // ---- the processor's side (Sm8500) ----
  std::uint8_t sm8500_read(std::uint16_t address) {
    if (address >= kExtendedStart) {
      return extended_[address - kExtendedStart];
    }
    if (address >= kVideoStart) { // the processor can't read it
      return 0;
    }
    if (address >= kFirstRom) {
      return address < kFirstBank && rom_inside_ ? rom_[address - kFirstRom] : board_.sm8521_rom(outside(address));
    }
    return address < kInternalRam ? ram_[address] : std::uint8_t{0xFF};
  }
  void sm8500_write(std::uint16_t address, std::uint8_t value) {
    if (address >= kExtendedStart) {
      extended_[address - kExtendedStart] = value;
    } else if (address >= kVideoStart) {
      video_[address - kVideoStart] = value;
    } else if (address < kInternalRam) {
      ram_[address] = value;
    }
  }
  std::uint8_t sm8500_read_file(std::uint8_t index) {
    if ((index >= kSoundFirst && index <= kSoundLast) || index >= kWaves) {
      return sound_.read(index);
    }
    switch (index) {
    case kEnabled:
    case kEnabled + 1:
      return enabled_[index - kEnabled];
    case kAsked:
    case kAsked + 1:
      return asked_[index - kAsked];
    case kFirstPort:
    case kFirstPort + 1:
    case kFirstPort + 2:
    case kFirstPort + 3:
      return read_port(index - kFirstPort);
    case kReceived:
      registers_[kSendStatus] &= 0xFE;
      return registers_[index];
    case kLineControl:
      return static_cast<std::uint8_t>((registers_[index] & 0x3F) | (blank() ? 0x80 : 0));
    case kTimer0 + 1:
    case kTimer1 + 1:
      return timers_[(index - kTimer0) >> 1].count;
    case kClockTimer:
      return static_cast<std::uint8_t>((registers_[index] & 0xC0) | seconds_);
    case kWatchCount:
      return watched_;
    case kSendData:
      return 0;
    default:
      return registers_[index];
    }
  }
  void sm8500_write_file(std::uint8_t index, std::uint8_t value) {
    if ((index >= kSoundFirst && index <= kSoundLast) || index >= kWaves) {
      sound_.write(index, value);
      put_level(0);
      return;
    }
    switch (index) {
    case kEnabled:
    case kEnabled + 1:
      enabled_[index - kEnabled] = value;
      return;
    case kAsked:
    case kAsked + 1:
      asked_[index - kAsked] = value;
      return;
    case kWatchCount:
    case kReceived:
    case kSendStatus: // only to be read
      return;
    default:
      break;
    }
    registers_[index] = value;
    switch (index) {
    case kFirstPort:
    case kFirstPort + 1:
    case kFirstPort + 2:
    case kFirstPort + 3:
      return board_.sm8521_port(index - kFirstPort);
    case kPortControl:
    case kPortControl + 1:
    case kPortControl + 2:
    case kPortControl + 3:
      return board_.sm8521_port(index - kPortControl);
    case kBanks:
      rom_inside_ = false;
      break;
    case kSendData:
      if ((registers_[kSendControl] & kSends) != 0) {
        registers_[kSendStatus] &= static_cast<std::uint8_t>(~kSendEmpty);
        sending_ = kBitTicks * (10 + ((registers_[kSendControl] & 4) == 0 ? 1 : 0) + (registers_[kSendControl] & 1));
      }
      break;
    case kTimer0:
    case kTimer1:
      timers_[(index - kTimer0) >> 1] = {};
      break;
    case kTimer0 + 1:
    case kTimer1 + 1:
      timers_[(index - kTimer0) >> 1].count = 0;
      break;
    case kClockTimer:
      if ((value & 0x80) == 0) {
        second_ = 0;
        seconds_ = 0;
      }
      break;
    case kWatchControl:
      if ((value & 0x80) == 0 || (value & 0x08) != 0) {
        watched_ = 0;
        watch_ = 0;
      }
      break;
    default:
      break;
    }
  }
  // It either changes the processor's clock or stops everything.
  void sm8500_stop() {
    const std::uint8_t control = registers_[kClockControl];
    if ((control & 0x80) == 0) {
      stopped_ = true;
      picture_.fill(kWhite);
      return;
    }
    constexpr unsigned kSlowClock = 7, kFastest = 4;
    const unsigned wanted = control >> 3 & 7;
    if (wanted == kSlowClock) {
      divider_ = 2 * main_clock_ / kSlowHz;
    } else if (wanted <= kFastest) {
      divider_ = kSlowestDivider >> wanted;
    }
    registers_[kClockControl] &= 0x7F;
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("sm8521", 1, [&] {
      cpu_.sync_state(archive);
      sound_.sync_state(archive);
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("video", std::span(video_));
      archive.sync_array("registers", std::span(registers_));
      archive.sync_array("enabled", std::span(enabled_));
      archive.sync_array("asked", std::span(asked_));
      for (Timer& timer : timers_) {
        archive.sync("timer_clock", timer.clock);
        archive.sync("timer_count", timer.count);
      }
      archive.sync("second", second_);
      archive.sync("seconds", seconds_);
      archive.sync("watch", watch_);
      archive.sync("watched", watched_);
      archive.sync("watch_asks", watch_asks_);
      archive.sync("entered", entered_);
      archive.sync("rom_inside", rom_inside_);
      archive.sync("stopped", stopped_);
      archive.sync("warming", warming_);
      archive.sync("moving", moving_);
      archive.sync("sending", sending_);
      archive.sync("line", line_);
      archive.sync("line_clock", line_clock_);
      archive.sync("divider", divider_);
      archive.sync("pins", pins_);
      archive.sync("level", level_);
      archive.sync_array("picture", std::span(picture_));
    });
    divider_ = std::max(divider_, 2); // a damaged state must not stop the time
  }

private:
  static constexpr unsigned kPorts = 4;
  static constexpr int kSlowHz = 32'768;
  static constexpr int kSlowestDivider = 32;
  static constexpr int kBitTicks = 32; // of the first timer, for a bit of the serial port
  static constexpr std::uint16_t kFirstRom = 0x1000, kFirstBank = 0x2000, kVideoStart = 0xA000, kExtendedStart = 0xE000;
  static constexpr std::uint16_t kWatchVector = 0x101C;

  enum Register : std::uint8_t {
    kEnabled = 0x10,
    kAsked = 0x12,
    kFirstPort = 0x14,
    kClockControl = 0x1A,
    kPortControl = 0x20,
    kBanks = 0x24,
    kSendData = 0x2B,
    kReceived = 0x2C,
    kSendStatus = 0x2D,
    kSendControl = 0x2E,
    kDisplay = 0x30,
    kDotControl = 0x31,
    kLineControl = 0x32,
    kMoveControl = 0x34,
    kFromX = 0x35,
    kFromY = 0x36,
    kWidth = 0x37,
    kHeight = 0x38,
    kToX = 0x39,
    kToY = 0x3A,
    kColours = 0x3B,
    kMoveBank = 0x3C,
    kMovePages = 0x3D,
    kSoundFirst = 0x40,
    kSoundLast = 0x4E,
    kTimer0 = 0x50,
    kTimer1 = 0x52,
    kClockTimer = 0x54,
    kWatchCount = 0x5E,
    kWatchControl = 0x5F,
    kWaves = 0x60
  };
  // In the registers of interrupts.
  static constexpr std::uint8_t kMoveBit = 0x80, kTimer0Bit = 0x40, kOutsideBit = 0x10, kSerialBit = 0x08,
                                kDisplayBit = 0x01;
  static constexpr std::uint8_t kTimer1Bit = 0x40, kClockBit = 0x10, kPinBit = 0x04;
  static constexpr std::uint8_t kSendEmpty = 0x02, kSends = 0x10;

  struct Timer {
    std::int32_t clock = 0;
    std::uint8_t count = 0;
  };

  // ---- interrupts ----
  void ask(std::size_t which, std::uint8_t bit) { asked_[which] |= bit; }
  bool serve(unsigned waiting) {
    struct Source {
      std::uint16_t bit;
      std::uint16_t vector;
    };
    constexpr std::array<Source, 8> kSources = {{{0x8000, 0x1000},
                                                 {0x4000, 0x1002},
                                                 {0x1000, 0x1006},
                                                 {0x0800, 0x1008},
                                                 {0x0100, 0x100E},
                                                 {0x0040, 0x1012},
                                                 {0x0010, 0x1016},
                                                 {0x0004, 0x101A}}};
    // The mask leaves the first eight, seven and so on.
    const std::size_t allowed = kSources.size() - (std::max(cpu_.mask(), 1U) - 1);
    for (std::size_t index = 0; index < allowed; ++index) {
      const Source& source = kSources[index];
      if ((waiting & source.bit) != 0) {
        std::uint8_t& asked = asked_[source.bit >= 0x100 ? 0 : 1];
        asked = static_cast<std::uint8_t>(asked & ~(source.bit >= 0x100 ? source.bit >> 8 : source.bit));
        entered_ = true;
        advance(cpu_.interrupt(source.vector) * divider_);
        return true;
      }
    }
    return false;
  }

  // ---- ports and memory ----
  // The bits that the chip drives; two share a setting.
  [[nodiscard]] unsigned outputs(unsigned port) const {
    const unsigned halves = registers_[kPortControl + port] & 0xAAU;
    return halves | halves >> 1;
  }
  [[nodiscard]] std::uint8_t read_port(unsigned port) {
    const unsigned out = outputs(port);
    return static_cast<std::uint8_t>((registers_[kFirstPort + port] & out) | (board_.sm8521_pins(port) & ~out));
  }
  [[nodiscard]] std::uint32_t outside(std::uint16_t address) const {
    constexpr unsigned kBankShift = 13;
    return static_cast<std::uint32_t>(registers_[kBanks + (address >> kBankShift)]) << kBankShift | (address & 0x1FFFU);
  }

  // ---- time ----
  void advance(int clocks) {
    board_.sm8521_elapsed(clocks);
    count_seconds(clocks);
    if (stopped_) {
      return;
    }
    for (std::size_t index = 0; index < timers_.size(); ++index) {
      if ((registers_[kTimer0 + index * 2] & 0x80) != 0) {
        run_timer(index, clocks);
      }
    }
    if ((registers_[kWatchControl] & 0x80) != 0) {
      run_watch(clocks);
    }
    run_display(clocks);
    for (int left = clocks; left > 0;) {
      const int part = std::min(left, sound_.until_change());
      sound_.advance(part);
      left -= part;
      put_level(left);
    }
  }
  void run_timer(std::size_t index, int clocks) {
    const unsigned rate = registers_[kTimer0 + index * 2] & 7U;
    const int period = rate == 0 ? 2 : 512 << rate;
    const std::uint8_t last = registers_[kTimer0 + 1 + index * 2];
    Timer& timer = timers_[index];
    timer.clock += clocks;
    while (timer.clock >= period) {
      timer.clock -= period;
      if (++timer.count != last) {
        continue;
      }
      timer.count = 0;
      if (index != 0) {
        ask(1, kTimer1Bit);
        continue;
      }
      ask(0, kTimer0Bit);
      if (sending_ > 0 && --sending_ == 0) { // to nobody
        registers_[kSendStatus] |= kSendEmpty;
        ask(0, kSerialBit);
      }
    }
  }
  void count_seconds(int clocks) {
    constexpr std::uint8_t kMinute = 60;
    if ((registers_[kClockTimer] & 0x80) == 0) {
      return;
    }
    second_ += clocks;
    if (second_ < main_clock_) {
      return;
    }
    second_ -= main_clock_;
    seconds_ = static_cast<std::uint8_t>((seconds_ + 1) % kMinute);
    if ((registers_[kClockTimer] & 0x40) == 0 || seconds_ == 0) {
      ask(1, kClockBit);
    }
  }
  void run_watch(int clocks) {
    const unsigned rate = registers_[kWatchControl] & 7U;
    const int period = rate < 4 ? 8192 << rate : main_clock_ / (1024 >> (rate - 4));
    watch_ += clocks;
    if (watch_ < period) {
      return;
    }
    watch_ -= period;
    if (++watched_ == 0) {
      if ((registers_[kWatchControl] & 0x40) != 0) {
        watch_asks_ = true;
      } else {
        reset();
      }
    }
  }
  void put_level(int ago) {
    if (const int level = sound_.level(); level != level_) {
      level_ = level;
      board_.sm8521_level(level, ago);
    }
  }

  // ---- the display ----
  [[nodiscard]] int display_lines() const {
    constexpr std::array<int, 4> kChoices = {100, 160, 200, 200};
    return kChoices[registers_[kLineControl] >> 4 & 3];
  }
  [[nodiscard]] bool blank() const { return line_ >= display_lines(); }
  [[nodiscard]] std::size_t line_bytes() const { return (registers_[kDotControl] & 0x20) != 0 ? 50 : 40; }
  void run_display(int clocks) {
    const int unit = ((registers_[kDisplay] >> 1 & 7) + 1) * 2;
    const int length = static_cast<int>(line_bytes()) * unit * ((registers_[kDotControl] & 0x1F) + 1);
    line_clock_ += clocks;
    while (line_clock_ >= length) {
      line_clock_ -= length;
      if (line_ < std::min(display_lines(), kLines)) {
        draw_line();
      }
      ++line_;
      const int width_of_blank = registers_[kLineControl] & 15;
      if (line_ == display_lines()) {
        std::ranges::fill(std::span(picture_).subspan(static_cast<std::size_t>(line_) * kColumns), kWhite);
        board_.sm8521_picture();
        if (width_of_blank != 0) {
          ask(0, kDisplayBit);
        }
      }
      if (line_ >= display_lines() + width_of_blank) {
        line_ = 0;
      }
    }
  }
  void draw_line() {
    // The greys of the four values by the data sheet, for a display that is black without a voltage.
    constexpr std::array<std::array<std::uint8_t, 4>, 4> kGreys = {
        {{kBlack, 1, 2, kWhite}, {kBlack, 1, 3, kWhite}, {kBlack, 1, 3, kWhite}, {kBlack, 2, 3, kWhite}}};
    const std::uint8_t control = registers_[kDisplay];
    const auto row = std::span(picture_).subspan(static_cast<std::size_t>(line_) * kColumns, kColumns);
    if ((control & 0x80) == 0) {
      std::ranges::fill(row, kWhite);
      return;
    }
    const auto& greys = kGreys[control >> 4 & 3];
    const bool white = (control & 1) == 0;
    const std::size_t start = ((control & 0x40) != 0 ? kPage : 0) + static_cast<std::size_t>(line_) * line_bytes();
    for (std::size_t dot = 0; dot < row.size(); ++dot) {
      const std::uint8_t four = video_[(start + dot / 4) % kVideoRam];
      const std::uint8_t grey = greys[four >> (6 - dot % 4 * 2) & 3];
      row[dot] = static_cast<std::uint8_t>(white ? kWhite - grey : grey);
    }
  }

  // ---- the transfers ----
  static constexpr std::size_t kPage = 0x2000;

  // A rectangle, dot by dot. It is moved at once, and the time goes by after it.
  void move() {
    enum Way : std::uint8_t { kWithinVideo, kFromRom, kFromExtended, kToExtended };
    constexpr std::size_t kWideRow = 64; // bytes of a row of 256 dots
    constexpr int kAccess = 4;           // clocks
    const std::uint8_t control = registers_[kMoveControl];
    const auto way = static_cast<Way>(control >> 1 & 3);
    const bool all = (control & 1) != 0;
    const bool leftwards = (control & 8) != 0, upwards = (control & 16) != 0;
    const std::size_t from_row = way == kFromRom || way == kFromExtended ? kWideRow : line_bytes();
    const std::size_t to_row = way == kToExtended ? kWideRow : line_bytes();
    const std::size_t from_page = (registers_[kMovePages] & 1) != 0 ? kPage : 0;
    const std::size_t to_page = (registers_[kMovePages] & 2) != 0 ? kPage : 0;
    const std::uint32_t rom = static_cast<std::uint32_t>(registers_[kMoveBank] & 0x7FU) << 14;
    const auto fetch = [&](std::size_t at) -> std::uint8_t {
      switch (way) {
      case kFromRom:
        return board_.sm8521_rom(rom | static_cast<std::uint32_t>(at & 0x3FFF));
      case kFromExtended:
        return extended_[at % kExtendedRam];
      default:
        return video_[from_page + at % kPage];
      }
    };
    const int width = registers_[kWidth] + 1, height = registers_[kHeight] + 1;
    // Places counted in dots from the memory's beginning.
    std::size_t from_line = registers_[kFromY] * from_row * 4 + registers_[kFromX];
    std::size_t to_line = registers_[kToY] * to_row * 4 + registers_[kToX];
    for (int y = 0; y < height; ++y) {
      std::size_t from = from_line;
      for (int x = 0; x < width; ++x) {
        const unsigned value = fetch(from / 4) >> (6 - from % 4 * 2) & 3U;
        if (all || value != 0) {
          const std::size_t to = to_line + static_cast<std::size_t>(x);
          std::uint8_t& four = way == kToExtended ? extended_[to / 4 % kExtendedRam] : video_[to_page + to / 4 % kPage];
          const auto shift = static_cast<unsigned>(6 - to % 4 * 2);
          const unsigned colour = registers_[kColours] >> (value * 2) & 3U;
          four = static_cast<std::uint8_t>((four & ~(3U << shift)) | colour << shift);
        }
        from = leftwards ? from - 1 : from + 1;
      }
      from_line = upwards ? from_line - from_row * 4 : from_line + from_row * 4;
      to_line += to_row * 4;
    }
    // Sharp doesn't say how long it takes: a read and a write for each four dots, as quick as the processor's.
    moving_ = (width / 4 + 1) * height * 2 * kAccess;
  }

  Board& board_;
  std::span<const std::uint8_t, kInternalRom> rom_;
  std::span<std::uint8_t, kExtendedRam> extended_;
  int main_clock_;
  Cpu cpu_;
  Sm8521Sound sound_;
  std::array<std::uint8_t, kInternalRam> ram_{};
  std::array<std::uint8_t, kVideoRam> video_{};
  std::array<std::uint8_t, 0x80> registers_{}; // as they were written
  std::array<std::uint8_t, 2> enabled_{};
  std::array<std::uint8_t, 2> asked_{};
  std::array<Timer, 2> timers_{};
  std::int32_t second_ = 0;
  std::uint8_t seconds_ = 0;
  std::int32_t watch_ = 0;
  std::uint8_t watched_ = 0;
  bool watch_asks_ = false;
  bool entered_ = false; // an interrupt, for the debugger
  bool rom_inside_ = true;
  bool stopped_ = false;
  std::int32_t warming_ = 0; // clocks until the processor goes on
  std::int32_t moving_ = 0;
  std::int32_t sending_ = 0;
  std::int32_t line_ = 0;
  std::int32_t line_clock_ = 0;
  std::int32_t divider_ = kSlowestDivider;
  std::uint8_t pins_ = 0xFF;
  std::int32_t level_ = 0;
  std::array<std::uint8_t, static_cast<std::size_t>(kColumns) * kLines> picture_{};
};

} // namespace vitrine::devices
