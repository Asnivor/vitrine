// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/io/mc6846/mc6846.h"

#include <array>

namespace vitrine::cores::thomson {
// The 6804 keyboard as seen at CP1 (TO8) or the ACIA (TO9 and TO9+).
// tick advances one microsecond. Pulse widths and packet gaps follow MAME to_kbd.cpp.
class KeyLink {
public:
  using Matrix = std::array<std::uint8_t, 10>;
  void tick(const Matrix& keys, devices::Mc6846& timer, bool serial);
  void acknowledge(bool level);
  bool irq() const;
  std::uint8_t read(bool data, bool effects);
  void write(bool data, std::uint8_t value);
  void sync_state(emu::StateArchive& archive);
  bool caps_ = true;
  int mouse_x_ = 192, mouse_y_ = 120, buttons_ = 0;
  static int contact(const Matrix& keys);

private:
  int scan(const Matrix& keys, bool serial);
  void receive(int value, bool odd);
  int last_ = -1, held_ = 0, delay_ = 1, word_ = 0, bit_ = -1, duration_ = 0;
  bool ack_ = true, high_ = false;
  int previous_x_ = 192, previous_y_ = 120, packet_ = 0;
  bool peripheral_ = false, pad_ = false, overrun_ = false;
  std::uint8_t control_ = 0, status_ = 2, data_ = 0;
};
} // namespace vitrine::cores::thomson
