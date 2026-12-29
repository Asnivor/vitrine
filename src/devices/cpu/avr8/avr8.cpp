// SPDX-License-Identifier: MIT
// Copyright (c) 2008-2016 David Etherton, Eric Anderton, Alec Bourque (Uze), Filipe Rinaldi,
// Sandor Zsuga (Jubatian), Matt Pandina (Artcfox)
// Derived from: uzem @ ec485800f8 tools/uzem/avr8.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// ATmega644 peripherals. As in uzem's update_hardware(), the CPU sees the
// timer value at the instruction's I/O clock. Time between events is counted
// in bulk, including clocks spent entering an interrupt.

#include "devices/cpu/avr8/avr8.h"

namespace vitrine::devices {

using namespace avr8;

namespace {

// Timer/Counter Clock Select tables. Zero represents a stopped or external
// clock. The Uzebox drives all three counters from the CPU clock.
constexpr int kTimer0 = 0;
constexpr int kTimer1 = 1;
constexpr int kTimer2 = 2;
constexpr int kTimerCount = 3;
constexpr int kControlA[] = {kTccr0a, kTccr1a, kTccr2a};
constexpr int kControlB[] = {kTccr0b, kTccr1b, kTccr2b};
constexpr int kCounters[] = {kTcnt0, kTcnt1, kTcnt2};
constexpr int kCompareA[] = {kOcr0a, kOcr1a, kOcr2a};
constexpr int kCompareB[] = {kOcr0b, kOcr1b, kOcr2b};
constexpr int kClockSelect = 0x07; // CSn2:0
constexpr int kPrescaler[] = {0, 1, 8, 64, 256, 1024, 0, 0};
constexpr int kTimer2Prescaler[] = {0, 1, 8, 32, 64, 128, 256, 1024};

// Waveform Generation Mode tables. WGMn1:0 live in TCCRnA and the higher
// bits start at bit 3 in TCCRnB. Only Timer 1 has WGMn3.
constexpr int kWgmLow = 0x03;
constexpr int kWgmHigh = 0x08;
constexpr int kWgm1High = 0x18;
constexpr int kCtc = 2;
constexpr int kCtc1 = 4;
constexpr int kFastPwm = 3;
constexpr int kFastPwmOcr = 7;
constexpr int kFastPwm1Ocr = 15;
constexpr int kTimerFlags = kOcfA | kOcfB | kTov;
constexpr int kCompareAVectors[] = {kVectorTimer0CompA, kVectorTimer1CompA, kVectorTimer2CompA};
constexpr int kCompareBVectors[] = {kVectorTimer0CompB, kVectorTimer1CompB, kVectorTimer2CompB};
constexpr int kOverflowVectors[] = {kVectorTimer0Overflow, kVectorTimer1Overflow, kVectorTimer2Overflow};

bool timer_register(int address) {
  return (address >= kTccr0a && address <= kOcr0b) || (address >= kTccr1a && address <= kOcr1bh) ||
         (address >= kTccr2a && address <= kOcr2b) || (address >= kTifr0 && address <= kTifr2) ||
         (address >= kTimsk0 && address <= kTimsk2);
}

} // namespace

// Reset the register file and I/O latches. SRAM, flash and EEPROM survive a reset.
void AvrChip::reset() {
  std::fill_n(data_.begin(), kSramBase, std::uint8_t{0});
  set_word_register(kSp, kRamEnd);
  pc_ = 0;
  time_ = 0;
  timers_at_ = 0;
  next_timer_event_ = kNever;
  spi_complete_at_ = kNever;
  watchdog_deadline_ = kNever;
  eeprom_write_until_ = -1;
  pending_vector_ = kNoInterrupt;
  sleeping_ = false;
  entered_interrupt_ = false;
  interrupt_deferred_ = false;
  spi_status_read_ = false;
  tcnt1_high_latch_ = 0;
  spi_transmit_ = 0;
  watchdog_phase_seed_ = 1;
  flash_page_.fill(kErased);
}

// The comparator samples the old count before increment. A sticky flag needs
// no more events until acknowledged. A match behind TCNT belongs to the next
// period and must still be reachable after the counter rolls over.
void AvrChip::schedule_compare(int timer, int target, int flag, int count, int top, int limit, int divider,
                               std::int64_t ticks) {
  auto& flags = data_[kTifr0 + timer];
  if ((flags & flag) != 0 || target > limit || (target < count && target > top)) {
    return;
  }

  const int distance = target >= count ? target - count + 1 : limit - count + 2 + target;
  if (ticks >= distance) {
    flags |= static_cast<std::uint8_t>(flag);
  } else {
    const auto match_clock = (timers_at_ / divider + distance) * divider;
    next_timer_event_ = std::min(next_timer_event_, match_clock);
  }
}

void AvrChip::update_timers() {
  next_timer_event_ = kNever;
  for (int timer = 0; timer < kTimerCount; ++timer) {
    const int control_a = data_[kControlA[timer]];
    const int control_b = data_[kControlB[timer]];
    const int clock_select = control_b & kClockSelect;
    const int divider = timer == kTimer2 ? kTimer2Prescaler[clock_select] : kPrescaler[clock_select];
    if (divider == 0) {
      continue;
    }

    const bool wide = timer == kTimer1;
    const int upper_mode = control_b & (wide ? kWgm1High : kWgmHigh);
    const int mode = (control_a & kWgmLow) | (upper_mode >> 1);
    const int maximum = wide ? kWordMask : kByteMask;
    const int count = wide ? word_register(kTcnt1) : data_[kCounters[timer]];
    const int compare_a = wide ? word_register(kOcr1a) : data_[kCompareA[timer]];
    const int compare_b = wide ? word_register(kOcr1b) : data_[kCompareB[timer]];
    const bool clear_on_match = mode == (wide ? kCtc1 : kCtc);
    const bool variable_pwm = mode == (wide ? kFastPwm1Ocr : kFastPwmOcr);
    const int top = clear_on_match || variable_pwm ? compare_a : maximum;

    // CTC Mode in the data sheet: lowering OCRnA below TCNTn misses the
    // match. Count to MAX once, then use the shorter period from zero.
    const auto ticks = time_ / divider - timers_at_ / divider;
    const int limit = count > top ? maximum : top;
    schedule_compare(timer, compare_a, kOcfA, count, top, limit, divider, ticks);
    schedule_compare(timer, compare_b, kOcfB, count, top, limit, divider, ticks);

    // In Timer 2 fast PWM, TOV2 is raised upon reaching MAX. The other
    // counters raise overflow on the following tick, when MAX wraps to zero.
    const int overflow_count = timer == kTimer2 && mode == kFastPwm ? maximum - 1 : maximum;
    schedule_compare(timer, overflow_count, kTov, count, top, limit, divider, ticks);

    const int until_wrap = limit - count + 1;
    const int result = static_cast<int>(ticks < until_wrap ? count + ticks : (ticks - until_wrap) % (top + 1));
    if (wide) {
      set_word_register(kTcnt1, result);
    } else {
      data_[kCounters[timer]] = static_cast<std::uint8_t>(result);
    }
  }
  timers_at_ = time_;
  update_interrupts();
}

// Lower vector addresses have priority. The I bit gates entry in step(),
// so an enabled source can still wake a sleeping CPU while I is clear.
void AvrChip::update_interrupts() {
  pending_vector_ = kNoInterrupt;
  constexpr int kWatchdogRequest = kWdif | kWdie;
  if ((data_[kWdtcsr] & kWatchdogRequest) == kWatchdogRequest) {
    pending_vector_ = kVectorWatchdog;
    return;
  }

  for (int timer = kTimer2; timer >= kTimer0; --timer) {
    const int requests = data_[kTifr0 + timer] & data_[kTimsk0 + timer] & kTimerFlags;
    if ((requests & kOcfA) != 0) {
      pending_vector_ = kCompareAVectors[timer];
      return;
    }
    if ((requests & kOcfB) != 0) {
      pending_vector_ = kCompareBVectors[timer];
      return;
    }
    if ((requests & kTov) != 0) {
      pending_vector_ = kOverflowVectors[timer];
      return;
    }
  }

  if ((data_[kSpcr] & kSpie) != 0 && (data_[kSpsr] & kSpif) != 0) {
    pending_vector_ = kVectorSpi;
  } else if ((data_[kEecr] & kEerie) != 0) {
    pending_vector_ = kVectorEeprom;
  }
}

// Vector entry clears the corresponding flag. EEPROM Ready is level-sensitive
// and remains pending while EERIE is set in this instantaneous write model.
void AvrChip::acknowledge_interrupt(int vector) {
  if (vector == kVectorWatchdog) {
    data_[kWdtcsr] &= static_cast<std::uint8_t>(~kWdif);
  } else if (vector == kVectorSpi) {
    data_[kSpsr] &= static_cast<std::uint8_t>(~kSpif);
  } else if (vector < kVectorSpi) {
    int timer = kTimer2;
    if (vector >= kVectorTimer0CompA) {
      timer = kTimer0;
    } else if (vector >= kVectorTimer1CompA) {
      timer = kTimer1;
    }

    int flag = kTov;
    if (vector == kCompareAVectors[timer]) {
      flag = kOcfA;
    } else if (vector == kCompareBVectors[timer]) {
      flag = kOcfB;
    }
    data_[kTifr0 + timer] &= static_cast<std::uint8_t>(~flag);
    update_timers();
  }
  update_interrupts();
}

void AvrChip::restart_watchdog() {
  // WDP3 is separate from WDP2:0. The data sheet's longest timeout is
  // prescaler index 9. uzem's WDR adds a variable phase for game seeds.
  constexpr int kWdpLow = 0x07;
  constexpr int kWdp3 = 0x20;
  constexpr int kLongestPeriod = 9;
  constexpr int kWatchdogEnabled = kWdie | kWde;
  const int prescaler = (data_[kWdtcsr] & kWdpLow) | ((data_[kWdtcsr] & kWdp3) >> 2);

  // Use the high bits of a saved linear congruential generator for that phase.
  constexpr std::uint32_t kMultiplier = 1664525u;
  constexpr std::uint32_t kIncrement = 1013904223u;
  watchdog_phase_seed_ = watchdog_phase_seed_ * kMultiplier + kIncrement;
  const auto phase = watchdog_phase_seed_ >> (32 - kWatchdogPhaseBits);
  const auto period = static_cast<std::int64_t>(kWatchdogClocks) << std::min(prescaler, kLongestPeriod);
  watchdog_deadline_ = (data_[kWdtcsr] & kWatchdogEnabled) != 0 ? time_ + period - phase : kNever;
}

std::uint8_t AvrChip::io_read(int port) {
  if (timer_register(port)) {
    update_timers();
  }

  // Accessing 16-bit Registers: TCNT1L captures the high byte. The kernel
  // can read TCNT1H later even if an increment has carried into it.
  if (port == kTcnt1) {
    tcnt1_high_latch_ = data_[kTcnt1h];
  }
  if (port == kTcnt1h) {
    return tcnt1_high_latch_;
  }
  if (port == kEecr && time_ > eeprom_write_until_) {
    data_[port] &= static_cast<std::uint8_t>(~kEempe);
  }

  // SPI Status Register: read SPSR with SPIF set, then access SPDR to
  // clear the completion and collision flags.
  if (port == kSpsr) {
    spi_status_read_ = (data_[port] & kSpif) != 0;
  }
  if (port == kSpdr && spi_status_read_) {
    data_[kSpsr] &= static_cast<std::uint8_t>(~(kSpif | kWcol));
    spi_status_read_ = false;
    update_interrupts();
  }
  return data_[port];
}

std::uint8_t AvrChip::eeprom_control(std::uint8_t value) {
  constexpr int kMasterWindow = 4; // EECR, EEMPE lifetime
  constexpr int kAccessClocks = 4; // uzem's EEPROM handling charges both reads and writes
  constexpr int kProgrammingMode = kEepmErase | kEepmWrite;
  auto& cell = eeprom_[word_register(kEear) & (kEepromBytes - 1)];

  if ((value & kEepe) != 0 && time_ <= eeprom_write_until_) {
    if ((value & kProgrammingMode) == kEepmErase) {
      cell = kErased;
    } else if ((value & kProgrammingMode) == kEepmWrite) {
      cell &= data_[kEedr];
    } else {
      cell = data_[kEedr];
    }
    eeprom_write_until_ = -1;
    value &= static_cast<std::uint8_t>(~kEempe);
    time_ += kAccessClocks;
  } else if ((value & kEere) != 0) {
    data_[kEedr] = cell;
    time_ += kAccessClocks;
  } else if ((value & kEempe) != 0) {
    eeprom_write_until_ = time_ + kMasterWindow;
  }
  return static_cast<std::uint8_t>(value & ~(kEepe | kEere));
}

void AvrChip::io_write(int port, std::uint8_t value) {
  // Settle the old count before changing a divider or TOP, then schedule
  // the new matches. TIFRn clears on writing ones. TCNT1H waits for TCNT1L.
  if (timer_register(port)) {
    update_timers();
    if (port >= kTifr0 && port <= kTifr2) {
      data_[port] &= static_cast<std::uint8_t>(~value);
    } else if (port == kTcnt1h) {
      tcnt1_high_latch_ = value;
    } else {
      if (port == kTcnt1) {
        data_[kTcnt1h] = tcnt1_high_latch_;
      }
      data_[port] = value;
    }
    update_timers();
    return;
  }

  switch (port) {
  case kSreg:
    // uzem write_io_x: avr-gcc restores SREG just before writing SPL.
    interrupt_deferred_ = (value & kInterrupt) != 0 && (data_[port] & kInterrupt) == 0;
    break;
  case kEecr:
    value = eeprom_control(value);
    break;
  case kSpdr: {
    // SPI Clock Rate Select. A second write during a transfer sets WCOL
    // and leaves the byte on the wire unchanged.
    constexpr int kSpiDividers[] = {4, 16, 64, 128};
    constexpr int kBitsPerTransfer = 8;
    if ((data_[kSpcr] & kSpe) != 0) {
      if (spi_complete_at_ != kNever) {
        data_[kSpsr] |= kWcol;
        return;
      }
      spi_transmit_ = value;
      data_[kSpsr] &= static_cast<std::uint8_t>(~(kSpif | kWcol));
      spi_status_read_ = false;
      const int divider = kSpiDividers[data_[kSpcr] & kSprMask];
      const int speed = (data_[kSpsr] & kSpi2x) != 0 ? 2 : 1;
      spi_complete_at_ = time_ + kBitsPerTransfer * divider / speed;
      update_interrupts();
      return;
    }
    break;
  }
  case kSpsr: // SPI2X is the only writable status bit
    value = static_cast<std::uint8_t>((value & kSpi2x) | (data_[port] & (kSpif | kWcol)));
    break;
  case kWdtcsr:
    value &= static_cast<std::uint8_t>(~kWdif);
    break;
  default:
    break;
  }

  data_[port] = value;
  if (port == kWdtcsr) {
    restart_watchdog();
  }
  if (port == kWdtcsr || port == kSpcr || port == kEecr) {
    update_interrupts();
  }
}

// Boot Loader Support: Z selects an aligned word. SPM stages R1:R0,
// erases a whole page or programs its zero bits from the temporary buffer.
void AvrChip::program_flash() {
  constexpr int kPageOffset = kFlashPageBytes - 1;
  constexpr int kPageBase = kWordMask & ~kPageOffset;
  constexpr int kWordAddress = kWordMask & ~1;
  constexpr int kSpmCommand = kSpmen | kPgers | kPgwrt;
  constexpr int kSpmStatus = 0xc0; // SPMIE and RWWSB survive the command
  const int address = word_register(kZ) & kWordAddress;
  const int base = address & kPageBase;
  switch (data_[kSpmcsr] & kSpmCommand) {
  case kSpmen:
    flash_page_[address & kPageOffset] = data_[0];
    flash_page_[(address & kPageOffset) + 1] = data_[1];
    break;
  case kSpmen | kPgers:
    std::fill_n(flash_.begin() + base, kFlashPageBytes, static_cast<std::uint8_t>(kErased));
    break;
  case kSpmen | kPgwrt:
    for (int offset = 0; offset < kFlashPageBytes; ++offset) {
      flash_[base + offset] &= flash_page_[offset];
    }
    flash_page_.fill(kErased);
    break;
  default:
    break;
  }
  data_[kSpmcsr] &= kSpmStatus;
}

void AvrChip::sync_state(emu::StateArchive& archive) {
  archive.section("avr8", 1, [&] { sync_registers(archive); });
}

// Save the prescaler origin and absolute deadlines as well as the visible registers.
void AvrChip::sync_registers(emu::StateArchive& archive) {
  archive.sync_array("flash", std::span(flash_));
  archive.sync_array("data", std::span(data_));
  archive.sync_array("eeprom", std::span(eeprom_));
  archive.sync_array("page", std::span(flash_page_));
  archive.sync("pc", pc_);
  archive.sync("time", time_);
  archive.sync("sleeping", sleeping_);
  archive.sync("entered", entered_interrupt_);
  archive.sync("defer", interrupt_deferred_);
  archive.sync("spi_read", spi_status_read_);
  archive.sync("timer_event", next_timer_event_);
  archive.sync("spi_event", spi_complete_at_);
  archive.sync("watchdog", watchdog_deadline_);
  archive.sync("master_until", eeprom_write_until_);
  archive.sync("last_timer", timers_at_);
  archive.sync("latch", tcnt1_high_latch_);
  archive.sync("transmit", spi_transmit_);
  archive.sync("vector", pending_vector_);
  archive.sync("seed", watchdog_phase_seed_);
}

} // namespace vitrine::devices
