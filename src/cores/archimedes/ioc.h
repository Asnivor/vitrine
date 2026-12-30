// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::cores::archimedes {

// VL86C410, VLSI 1990 chapter 6. Each call advances a number of 8 MHz RCLK
// periods. Interrupt outputs combine the latched events with live input pins.
class Ioc {
public:
  enum Register : unsigned {
    Control = 0,
    Serial = 4,
    StatusA = 0x10,
    RequestA = 0x14,
    MaskA = 0x18,
    StatusB = 0x20,
    RequestB = 0x24,
    MaskB = 0x28,
    StatusF = 0x30,
    RequestF = 0x34,
    MaskF = 0x38,
    Timer0 = 0x40,
    Timer1 = 0x50,
    Timer2 = 0x60,
    Timer3 = 0x70,
    // Offsets within each timer bank
    Low = 0,
    High = 4,
    Go = 8,
    Latch = 12
  };
  enum InterruptA : unsigned { PrinterAck = 4, Flyback = 8, Power = 16, Timeout0 = 32, Timeout1 = 64, Force = 128 };
  enum InterruptB : unsigned {
    Sound = 2,
    SerialPort = 4,
    HardDisk = 8,
    SuperIoFloppy = 16,
    TxEmpty = 64,
    RxFull = 128
  };
  enum InterruptF : unsigned { FloppyData = 1, FloppyInterrupt = 2 };

  void advance(unsigned clocks);
  std::uint8_t read(unsigned offset);
  void write(unsigned offset, std::uint8_t value);
  bool irq() const { return ((status_a_ & mask_a_) | (status_b_ & mask_b_)) != 0; }
  bool fiq() const { return (status_f_ & mask_f_) != 0; }
  void flyback(bool active);
  // the IF input: the A5000's floppy /INDEX (MAME aa310.cpp, the 82C711 machines); a falling edge sets IRQ A bit 2
  void index(bool high);
  void sound(bool active);
  void floppy(bool data, bool interrupt, bool super_io = false);
  void hard_disk(bool interrupt); // IL3: the IDE disk's interrupt (MAME aa310.cpp, aa5000)
  void receive(std::uint8_t value);
  int transmitted();
  std::uint8_t outputs() const { return outputs_; }
  void pins(std::uint8_t value);
  void sync_state(emu::StateArchive& archive);

private:
  std::array<unsigned, 4> reload_{};
  std::array<unsigned, 4> counter_{};
  std::array<unsigned, 4> latched_{};
  unsigned phase_ = 0;
  std::uint8_t status_a_ = Force | Power;
  std::uint8_t status_b_ = TxEmpty;
  std::uint8_t status_f_ = Force;
  std::uint8_t mask_a_ = 0;
  std::uint8_t mask_b_ = 0;
  std::uint8_t mask_f_ = 0;
  std::uint8_t outputs_ = 0x3f;
  std::uint8_t inputs_ = 0x3f;
  bool flyback_ = false;
  bool if_line_ = true;
  std::uint8_t rx_ = 0;
  std::uint8_t tx_ = 0;
  unsigned tx_ticks_ = 0;
  bool sent_ = false;
};

} // namespace vitrine::cores::archimedes
