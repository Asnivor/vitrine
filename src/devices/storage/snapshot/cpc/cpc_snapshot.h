// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// A CPC .sna snapshot (versions 1-3; v3's MEMn chunks unpacked).
struct CpcSnapshot {
  int version = 0;
  std::uint8_t a = 0, f = 0, b = 0, c = 0, d = 0, e = 0, h = 0, l = 0, r = 0, i = 0;
  bool iff1 = false, iff2 = false;
  std::uint16_t ix = 0, iy = 0, sp = 0, pc = 0;
  int interrupt_mode = 0;
  std::uint16_t af2 = 0, bc2 = 0, de2 = 0, hl2 = 0;
  std::uint8_t selected_pen = 0;
  std::array<std::uint8_t, 17> inks{};
  std::uint8_t rmr = 0, ram_config = 0, rom_select = 0;
  std::uint8_t crtc_selected = 0;
  std::array<std::uint8_t, 18> crtc_registers{};
  std::uint8_t ppi_a = 0, ppi_b = 0, ppi_c = 0, ppi_control = 0;
  std::uint8_t psg_selected = 0;
  std::array<std::uint8_t, 16> psg_registers{};
  std::vector<std::vector<std::uint8_t>> pages;  // 64K each
};

[[nodiscard]] bool is_cpc_snapshot(std::span<const std::uint8_t> data);
// Throws std::runtime_error on a malformed file.
[[nodiscard]] CpcSnapshot read_cpc_snapshot(std::span<const std::uint8_t> data);

} // namespace vitrine::devices
