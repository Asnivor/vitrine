// SPDX-License-Identifier: MIT
// Copyright (c) 2008-2016 David Etherton, Eric Anderton, Alec Bourque (Uze), Filipe Rinaldi,
// Sandor Zsuga (Jubatian), Matt Pandina (Artcfox)
// Derived from: uzem @ ec485800f8 tools/uzem/avr8.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// Atmel ATmega644, the enhanced AVR used by the Uzebox. The linked kernel counts
// oscillator clocks between port writes. A timer match must remain visible even
// when the instruction spanning it takes several clocks.

#pragma once

#include "devices/cpu/avr8/avr8_disassembler.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>

namespace vitrine::devices {

namespace avr8 {

// ATmega644 data sheet, AVR Memories and Register Summary. I/O addresses here
// include the 32 registers which precede I/O in the data address space.
constexpr int kRegisterCount = 32;
constexpr int kIoBase = kRegisterCount;
constexpr int kSramBase = 0x100;
constexpr int kRamEnd = 0x10ff;
constexpr int kFlashBytes = 65536;
constexpr int kEepromBytes = 2048;
constexpr int kFlashPageBytes = 256;
constexpr int kErased = 0xff;
constexpr int kPcMask = 0x7fff;
constexpr int kByteMask = 0xff;
constexpr int kWordMask = 0xffff;
constexpr int kByteSign = 0x80;
constexpr int kWordSign = 0x8000;

// The four GPIO banks each contain PINx, DDRx and PORTx in that order.
constexpr int kPinA = 0x20;
constexpr int kPortA = 0x22;
constexpr int kPortB = 0x25;
constexpr int kDdrC = 0x27;
constexpr int kPortC = 0x28;
constexpr int kPortD = 0x2b;
constexpr int kPortStride = 3;
constexpr int kDirectionOffset = 1;
constexpr int kOutputOffset = 2;

// Timer/Counter register summary. A Timer 1 address denotes the low byte.
constexpr int kTifr0 = 0x35;
constexpr int kTifr1 = 0x36;
constexpr int kTifr2 = 0x37;
constexpr int kTccr0a = 0x44;
constexpr int kTccr0b = 0x45;
constexpr int kTcnt0 = 0x46;
constexpr int kOcr0a = 0x47;
constexpr int kOcr0b = 0x48;
constexpr int kTimsk0 = 0x6e;
constexpr int kTimsk1 = 0x6f;
constexpr int kTimsk2 = 0x70;
constexpr int kTccr1a = 0x80;
constexpr int kTccr1b = 0x81;
constexpr int kTcnt1 = 0x84;
constexpr int kTcnt1h = 0x85;
constexpr int kOcr1a = 0x88;
constexpr int kOcr1b = 0x8a;
constexpr int kOcr1bh = 0x8b;
constexpr int kTccr2a = 0xb0;
constexpr int kTccr2b = 0xb1;
constexpr int kTcnt2 = 0xb2;
constexpr int kOcr2a = 0xb3;
constexpr int kOcr2b = 0xb4;

// TIFRn and TIMSKn use matching bit positions on all three counters.
constexpr int kTov = 0x01;
constexpr int kOcfA = 0x02;
constexpr int kOcfB = 0x04;
constexpr int kToie = kTov;
constexpr int kOcieA = kOcfA;
constexpr int kOcieB = kOcfB;
constexpr int kCsDirect = 1;
constexpr int kCsDiv8 = 2;
constexpr int kWgm12 = 0x08;
constexpr int kWgm01 = 0x02;
constexpr int kCom0a0 = 0x40;
constexpr int kCom2a1 = 0x80;
constexpr int kWgm20 = 0x01;
constexpr int kWgm21 = 0x02;

// EEPROM Control Register. EEMPE opens a four-clock window for EEPE.
constexpr int kEecr = 0x3f;
constexpr int kEedr = 0x40;
constexpr int kEear = 0x41;
constexpr int kEere = 0x01;
constexpr int kEepe = 0x02;
constexpr int kEempe = 0x04;
constexpr int kEerie = 0x08;
constexpr int kEepmErase = 0x10;
constexpr int kEepmWrite = 0x20;

// SPI Control and Status Registers. SPIF and SPIE occupy bit 7 in different registers.
constexpr int kSpcr = 0x4c;
constexpr int kSpsr = 0x4d;
constexpr int kSpdr = 0x4e;
constexpr int kSprMask = 0x03;
constexpr int kMstr = 0x10;
constexpr int kSpe = 0x40;
constexpr int kSpie = 0x80;
constexpr int kSpi2x = 0x01;
constexpr int kWcol = 0x40;
constexpr int kSpif = 0x80;

// Sleep, reset cause and watchdog. uzem's DELAY16MS and WDR use ten bits
// of phase to represent the independent RC oscillator.
constexpr int kSmcr = 0x53;
constexpr int kSe = 0x01;
constexpr int kMcusr = 0x54;
constexpr int kWdrf = 0x08;
constexpr int kWdtcsr = 0x60;
constexpr int kWde = 0x08;
constexpr int kWdie = 0x40;
constexpr int kWdif = 0x80;
constexpr int kWatchdogClocks = 457142;
constexpr int kWatchdogPhaseBits = 10;

// SPMCSR, Boot Loader Support. Set SPMEN with PGERS or PGWRT for a page operation.
constexpr int kSpmcsr = 0x57;
constexpr int kSpmen = 0x01;
constexpr int kPgers = 0x02;
constexpr int kPgwrt = 0x04;

// AVR CPU Core, Stack Pointer and Status Register. S is N xor V.
constexpr int kSp = 0x5d;
constexpr int kSreg = 0x5f;
constexpr int kCarry = 0x01;
constexpr int kZero = 0x02;
constexpr int kNegative = 0x04;
constexpr int kOverflow = 0x08;
constexpr int kSign = 0x10;
constexpr int kHalf = 0x20;
constexpr int kTransfer = 0x40;
constexpr int kInterrupt = 0x80;
constexpr int kResultFlags = kNegative | kZero | kOverflow | kSign;

// Interrupt Vectors in ATmega644, in flash words. Each vector occupies two words.
constexpr int kNoInterrupt = 0;
constexpr int kVectorWatchdog = 0x10;
constexpr int kVectorTimer2CompA = 0x12;
constexpr int kVectorTimer2CompB = 0x14;
constexpr int kVectorTimer2Overflow = 0x16;
constexpr int kVectorTimer1CompA = 0x1a;
constexpr int kVectorTimer1CompB = 0x1c;
constexpr int kVectorTimer1Overflow = 0x1e;
constexpr int kVectorTimer0CompA = 0x20;
constexpr int kVectorTimer0CompB = 0x22;
constexpr int kVectorTimer0Overflow = 0x24;
constexpr int kVectorSpi = 0x26;
constexpr int kVectorEeprom = 0x32;
constexpr int kInterruptClocks = 4; // Interrupt Response Time, two-byte return address
constexpr int kWakeClocks = 4;      // extra start-up clocks from idle

} // namespace avr8

// The on-chip memories and peripherals. Only the instruction engine needs direct
// access to the backing arrays. The board exposes their spans to the debugger.
// update_timers() brings the counters to the current clock on access or flag expiry.
class AvrChip {
public:
  using Flash = std::array<std::uint8_t, avr8::kFlashBytes>;

  void reset();
  void sync_state(emu::StateArchive& archive);
  void update_timers();

  [[nodiscard]] std::uint16_t pc() const { return pc_; }

  void set_pc(std::uint16_t address) { pc_ = address; }

  [[nodiscard]] std::int64_t clocks() const { return time_; }

  [[nodiscard]] bool sleeping() const { return sleeping_; }

  [[nodiscard]] bool entered_interrupt() const { return entered_interrupt_; }

  // These views bypass I/O side effects, just like the debugger's register display.
  [[nodiscard]] std::span<std::uint8_t> flash() { return flash_; }

  [[nodiscard]] std::span<std::uint8_t> eeprom() { return eeprom_; }

  [[nodiscard]] std::span<std::uint8_t> data_bus() { return data_; }

  [[nodiscard]] std::span<std::uint8_t> ram() { return data_bus().subspan(avr8::kSramBase); }

  [[nodiscard]] std::span<std::uint8_t> io_registers() {
    return data_bus().subspan(avr8::kIoBase, avr8::kSramBase - avr8::kIoBase);
  }

  [[nodiscard]] std::uint8_t peek(int address) const { return data_[address]; }

  void set_flash(const Flash& image) { flash_ = image; }

  void erase_flash() { flash_.fill(avr8::kErased); }

  void erase_eeprom() { eeprom_.fill(avr8::kErased); }

  void clear_data() { data_.fill(0); }

  [[nodiscard]] int word_register(int low) const { return data_[low] | data_[low + 1] << 8; }

  void set_word_register(int low, int value) {
    data_[low] = static_cast<std::uint8_t>(value);
    data_[low + 1] = static_cast<std::uint8_t>(value >> 8);
  }

  [[nodiscard]] std::uint16_t flash_word(int address) const {
    // The word mask bounds both bytes. Fetch through one view so a debug
    // build does not call the array subscript operator twice per opcode.
    const int offset = (address & avr8::kPcMask) * avr8::kWordBytes;
    const auto* bytes = flash_.data();
    return static_cast<std::uint16_t>(bytes[offset] | bytes[offset + 1] << 8);
  }

private:
  template <class Link>
  friend class Avr8;

  void sync_registers(emu::StateArchive& archive);
  void io_write(int port, std::uint8_t value);
  std::uint8_t io_read(int port);
  void update_interrupts();
  void acknowledge_interrupt(int vector);
  void restart_watchdog();
  void program_flash();
  void schedule_compare(int timer, int target, int flag, int count, int top, int limit, int divider,
                        std::int64_t ticks);
  std::uint8_t eeprom_control(std::uint8_t value);

  Flash flash_{};
  std::array<std::uint8_t, avr8::kRamEnd + 1> data_{};
  std::array<std::uint8_t, avr8::kEepromBytes> eeprom_{};
  std::array<std::uint8_t, avr8::kFlashPageBytes> flash_page_{};
  std::uint16_t pc_ = 0; // word address
  std::int64_t time_ = 0;
  bool sleeping_ = false;
  bool entered_interrupt_ = false;
  bool interrupt_deferred_ = false;
  int pending_vector_ = avr8::kNoInterrupt;

  static constexpr std::int64_t kNever = 1LL << 60; // no event scheduled
  std::int64_t next_timer_event_ = kNever;
  std::int64_t timers_at_ = 0;
  std::uint8_t tcnt1_high_latch_ = 0;
  std::int64_t spi_complete_at_ = kNever;
  std::uint8_t spi_transmit_ = 0;
  bool spi_status_read_ = false;
  std::int64_t eeprom_write_until_ = -1;
  std::int64_t watchdog_deadline_ = kNever;
  std::uint32_t watchdog_phase_seed_ = 1;
};

// The Uzebox calls step() once per instruction or interrupt entry and advances by
// the clocks returned. Link supplies pins() and spi(), observes SRAM with ram() and
// receives output() before the port latch changes, at the final instruction clock.
template <class Link>
class Avr8 final : public AvrChip {
public:
  explicit Avr8(Link& bus) : bus_(bus) {
    erase_eeprom();
    reset();
  }

  int step();
  [[nodiscard]] bool fetching() const {
    return !sleeping_ && (pending_vector_ == avr8::kNoInterrupt || interrupt_deferred_ ||
                          (data_[avr8::kSreg] & avr8::kInterrupt) == 0);
  }

  std::uint8_t read(int address);
  void write(int address, std::uint8_t value);

private:
  void advance(int clocks);
  void push(int value);
  int pop();
  void execute(const AvrInstruction& instruction);
  void replace_flags(int affected, int flags);
  void set_result_flags(int result, bool overflow, bool cumulative = false);
  void skip_instruction();

  Link& bus_;
  const AvrInstruction* instructions_ = avr_instructions().data();
};

} // namespace vitrine::devices

#include "devices/cpu/avr8/avr8.inl"
