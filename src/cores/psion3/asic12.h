// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Nigel Barnes
// Derived from: MAME @ db241df3f0 src/devices/machine/psion_asic1.cpp and psion_asic2.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/psion3/chip_set.h"

namespace vitrine::cores::psion3 {

// The first machines' two chips: ASIC1, with the memory's guard, the timers, the interrupts and the display's
// controller, at ports 00 to 1F, and ASIC2, with the keys, the buzzer and the serial bus, at 80 to 8F.
class Asic12 {
public:
  // `laptop`: the MC, whose display has memory of its own at B8000, and 1 or 2 in `size` for its height.
  Asic12(const Surroundings& around, bool laptop, std::uint8_t size);

  void reset();
  // A clock of the processor, and one of the timers.
  void clock() { serial_.clock(); }
  void beat();

  [[nodiscard]] std::uint16_t read(std::uint16_t port, std::uint16_t mask);
  void write(std::uint16_t port, std::uint16_t value, std::uint16_t mask);
  [[nodiscard]] const Pages& pages() const { return pages_; }
  [[nodiscard]] bool guarded(std::uint32_t address) const { return guard_.refuses(address); }
  void refuse() { refused_ = true; } // the processor wrote where it may not

  // ---- lines in ----
  void set_on_key(bool down);
  void set_doors(bool open) { doors_open_ = open; } // of the disks' drives

  // ---- lines out ----
  [[nodiscard]] bool interrupt() const { return (waiting() & mask_) != 0; }
  [[nodiscard]] std::uint8_t vector() const { return first_vector(static_cast<std::uint8_t>(waiting() & mask_)); }
  [[nodiscard]] bool take_nmi();
  [[nodiscard]] bool busy() const { return serial_.busy(); }
  [[nodiscard]] bool buzzer() const { return buzzer_from_timer() ? timer_out_ : (control2_ & 0x04) != 0; }
  [[nodiscard]] bool loud() const { return (control2_ & 0x08) != 0; }
  [[nodiscard]] bool touch_across() const { return (control2_ & 0x02) == 0; } // which way the touchpad is read
  [[nodiscard]] bool take_keys_read() {
    const bool read = keys_read_;
    keys_read_ = false;
    return read;
  }

  // ---- the display ----
  [[nodiscard]] bool display_on() const { return (control_ & kDisplayOn) != 0; }
  [[nodiscard]] int line_bytes() const { return (((lcd_size_ >> 10) & 0x1F) + 1) * 4; }
  [[nodiscard]] const std::vector<std::uint8_t>& display_memory() const { return display_; }

  void sync_state(emu::StateArchive& archive);

private:
  // ASIC1's interrupts, by their bits.
  static constexpr std::uint8_t kDisplayOn = 0x20;
  enum Line : std::uint8_t { kTick = 0x01, kAsic2 = 0x10, kTimer = 0x20 };

  [[nodiscard]] std::uint8_t waiting() const { return static_cast<std::uint8_t>(latched_ | (on_key_ ? kAsic2 : 0)); }
  [[nodiscard]] bool standby() const;
  [[nodiscard]] bool buzzer_from_timer() const { return (control2_ & 0x10) != 0; }
  [[nodiscard]] std::uint16_t read1(int reg);
  void write1(int reg, std::uint16_t value);
  [[nodiscard]] std::uint8_t read2(int reg);
  void write2(int reg, std::uint8_t value);
  [[nodiscard]] std::uint8_t keys() const;

  const Keyboard& keyboard_;
  SerialPort serial_;
  Pages pages_;
  std::vector<std::uint8_t> display_; // the MC's own
  std::uint8_t lcd_kind_;

  int beats_ = 0;
  std::uint8_t control_ = 0;
  std::uint16_t lcd_size_ = 0;
  std::uint8_t latched_ = 0;
  std::uint8_t mask_ = 0;
  DownCounter timer_;
  bool timer_out_ = false;
  std::uint8_t watchdog_ = 0;
  bool watchdog_bit_ = false;
  bool refused_ = false;
  bool doors_open_ = false;
  bool nmi_level_ = false;
  Guard guard_;

  std::uint8_t index_ = 0;
  std::array<std::uint8_t, 4> indexed_{};
  std::uint8_t scan_ = 0;
  std::uint8_t control2_ = 0;
  std::uint8_t control3_ = 0;
  bool on_key_ = false;
  bool keys_read_ = false;
};

} // namespace vitrine::cores::psion3
