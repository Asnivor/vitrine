// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/osi/osi_v.cpp (the character display modes, colour RAM and palette)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/osi/firmware.h"
#include "devices/video/crt_monitor/crt_monitor.h"
#include "emu/state_archive.h"
#include "emu/types.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::cores::osi {

// The OSI character display: a 512 x 256 active picture (32 x 32 wide characters on the Superboard
// II, 32 x 32 or 64 x 16 on the Challenger 1P, 64 x 16 on the UK101) rendered from the 1K video
// RAM, the character ROM and (1P) the colour RAM, then shown through the shared CRT monitor in a
// TV-style 4:3 raster with a blank border all round.
class Video {
public:
  static constexpr int kActiveWidth = 512;
  static constexpr int kActiveHeight = 256;
  static constexpr int kLineDots = 576;
  static constexpr int kFieldLines = 288;
  static constexpr int kActiveLeft = 32;
  static constexpr int kActiveTop = 16;
  // in the right border: the beam is off during the pulse, so it must not begin before the 64th column ends
  static constexpr int kSyncStart = kLineDots - 28;
  static constexpr int kSyncEnd = kLineDots - 4;

  explicit Video(int refresh_hz);

  void reset();
  void render(Model model, bool mode_64, bool colour_enable, std::span<const std::uint8_t> video_ram,
              std::span<const std::uint8_t> colour_ram, std::span<const std::uint8_t> font, bool draw);
  void present(bool draw);
  [[nodiscard]] emu::VideoView view() const;
  void sync_state(emu::StateArchive& archive);

private:
  devices::CrtMonitor monitor_;
  std::array<std::uint32_t, kActiveWidth * kActiveHeight> active_{};
};

} // namespace vitrine::cores::osi
