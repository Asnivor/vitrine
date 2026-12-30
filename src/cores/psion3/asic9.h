// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Nigel Barnes
// Derived from: MAME @ db241df3f0 src/devices/machine/psion_asic9.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/psion3/chip_set.h"

namespace vitrine::cores::psion3 {

// The later machines' one chip, ASIC9: the processor with both of the first machines' chips, memory in pages, a clock,
// and digital sound. Its registers are at ports 00 to 2F, and the clock's and the serial bus's at 80 to 8F.
class Asic9 {
public:
  // `faster`: the chip of the 3mx and the Workabout mx.
  Asic9(const Surroundings& around, bool faster);

  void reset();
  void clock() { serial_.clock(); }
  void beat();

  [[nodiscard]] std::uint16_t read(std::uint16_t port, std::uint16_t mask);
  void write(std::uint16_t port, std::uint16_t value, std::uint16_t mask);
  [[nodiscard]] const Pages& pages() const { return pages_; }
  [[nodiscard]] bool guarded(std::uint32_t address) const { return guard_.on && guard_.refuses(whole(address)); }
  void refuse() { status_ |= kGuardNmi; }

  // ---- lines in ----
  void set_wake_key(bool down) { wake_key_ = down; }
  void set_doors(bool open);
  void set_ports(std::uint16_t ab, std::uint16_t cd) { // what is on them besides the keys
    ports_in_ = {ab, cd};
  }

  // ---- lines out ----
  [[nodiscard]] bool interrupt() const { return (waiting() & mask_) != 0; }
  [[nodiscard]] std::uint8_t vector() const { return first_vector(static_cast<std::uint8_t>(waiting() & mask_)); }
  [[nodiscard]] bool take_nmi();
  [[nodiscard]] bool busy() const { return serial_.busy(); }
  [[nodiscard]] bool buzzer() const { return (extra_ & 0x20) != 0 ? timer_out_ : (extra_ & 0x10) != 0; }
  [[nodiscard]] std::uint16_t port_ab() const { return ports_out_[0]; }
  [[nodiscard]] std::uint16_t port_cd() const { return ports_out_[1]; }
  // The byte that the sound chip gets now, eight thousand times a second.
  [[nodiscard]] std::uint8_t sound() const { return sound_; }
  [[nodiscard]] bool take_keys_read() {
    const bool read = keys_read_;
    keys_read_ = false;
    return read;
  }

  // ---- the display ----
  [[nodiscard]] bool display_on() const { return (control_ & 0x0400) != 0; }
  [[nodiscard]] int line_bytes() const { return ((lcd_size_ >> 11) + 1) * 4; }
  [[nodiscard]] int plane_bytes() const { return ((lcd_size_ & 0x7FF) + 1) * 16; } // the grey's are after the black's
  [[nodiscard]] std::uint8_t display_byte(std::size_t at) const;

  void sync_state(emu::StateArchive& archive);

private:
  enum Line : std::uint8_t { kSound = 0x01, kTick = 0x02, kSlave = 0x04, kWake = 0x08, kTimer1 = 0x40, kTimer2 = 0x80 };
  static constexpr std::uint16_t kWatchdogNmi = 0x0001;
  static constexpr std::uint16_t kGuardNmi = 0x0002;
  static constexpr std::uint16_t kDoorNmi = 0x0004;
  static constexpr std::uint16_t kFull = 0x0800; // the sound's queue
  static constexpr std::uint16_t kReset = 0x2000;
  static constexpr std::size_t kQueue = 16;

  [[nodiscard]] std::uint8_t waiting() const { return static_cast<std::uint8_t>(latched_ | (wake_key_ ? kWake : 0)); }
  // An address with its page, as the memory has it.
  [[nodiscard]] std::uint32_t whole(std::uint32_t address) const;
  [[nodiscard]] std::uint8_t* ram_page(std::size_t page) const;
  void map();
  void beat_sound();

  std::vector<std::uint8_t>& ram_;
  const std::vector<std::uint8_t>& rom_;
  const Keyboard& keyboard_;
  SerialPort serial_;
  Pages pages_;
  const std::array<std::uint32_t, 4>& chip_sizes_;
  std::uint32_t chip_size_ = 0; // of the memory that is really there

  int beats_ = 0;
  std::uint16_t control_ = 0;
  std::uint16_t status_ = 0;
  std::uint16_t extra_ = 0;
  std::uint16_t lcd_size_ = 0;
  std::uint8_t latched_ = 0;
  std::uint8_t mask_ = 0;
  std::array<DownCounter, 2> timers_;
  bool timer_out_ = false;
  std::uint8_t watchdog_ = 0;
  Guard guard_;
  std::array<std::uint8_t, 4> page_{}; // at 60000, 70000, 80000 and 90000
  std::array<std::uint16_t, 2> ports_out_{};
  std::array<std::uint16_t, 2> directions_{};
  std::array<std::uint16_t, 2> ports_in_{};
  std::uint32_t seconds_ = 0;
  std::uint8_t selected_ = 0; // the serial channels, and how fast they are
  std::array<std::uint8_t, kQueue> queue_{};
  std::uint8_t queued_ = 0;
  std::uint8_t sound_ = 0;
  bool wake_key_ = false;
  bool nmi_level_ = false;
  bool keys_read_ = false;
};

} // namespace vitrine::cores::psion3
