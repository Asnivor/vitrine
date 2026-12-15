// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>

namespace vitrine::cores::mz {

// The MZ-800 graphics display generator. The CPU sees a window on four 8 KiB planes.
// Mz samples the registers once per scanline and asks for pixels at the 640-dot rate.
// The monitor copies its font into a separate writable character generator in text mode.
class Gdg {
public:
  void reset(bool power);
  void output(int port, std::uint8_t value);
  bool text() const { return (mode_ & 8) != 0; }
  bool wide() const { return (mode_ & 4) != 0; }
  int size() const { return wide() ? 0x4000 : 0x2000; }
  std::uint8_t read(int offset) const;
  void write(int offset, std::uint8_t value);
  std::uint32_t pixel(int x, int y) const;
  std::uint32_t border() const;
  void sync_state(emu::StateArchive& archive);

private:
  int planes(int format) const;
  int address(int plane, int offset) const;
  std::array<std::uint8_t, 32768> memory_{};
  std::array<std::uint8_t, 4> palette_{};
  std::array<std::uint8_t, 7> scroll_{};
  int mode_ = 8, write_format_ = 1, read_format_ = 1, bank_ = 0;
};

} // namespace vitrine::cores::mz
