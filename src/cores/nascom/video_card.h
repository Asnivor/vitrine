// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Dirk Best
// Derived from: MAME @ db241df3f0 src/devices/bus/nasbus/avc.cpp (the ports, and which plane gives which dots)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "common/rational.h"
#include "devices/video/crt_monitor/crt_monitor.h"
#include "devices/video/crtc6845/crtc6845.h"
#include "emu/state_archive.h"
#include "emu/types.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::cores::nascom {

// Lucas Logic's Advanced Video Card (AVC, model B): three planes of 16K, red, green and blue, for 392 x 256 dots in
// eight colours, or red and green together for 784 in one. A 6845 scans them. The Nascom's own video runs through the
// card to the monitor, and the control register says which of the two is seen. Facts from its hardware manual, 2.1.
class VideoCard {
public:
  VideoCard();
  VideoCard(const VideoCard&) = delete;
  VideoCard& operator=(const VideoCard&) = delete;

  static constexpr bool decodes(int port) { return port >= kIndexPort && port <= kControlPort; }
  [[nodiscard]] std::uint8_t read(int port);
  void write(int port, std::uint8_t value);

  // The planes lie over the processor's memory from 8000 to BFFF while any is selected. All of the selected ones are
  // written at once; one of them is read.
  [[nodiscard]] bool pages(std::uint16_t address) const { return (control_ & kPages) != 0 && (address >> 14) == 2; }
  [[nodiscard]] std::uint8_t read_plane(std::uint16_t address) const;
  void write_plane(std::uint16_t address, std::uint8_t value);

  // Runs the picture on by some of the processor's cycles, at 4 MHz.
  void run(std::int64_t cycles, bool render);
  // Whether the card's own picture is on the monitor, not the Nascom's.
  [[nodiscard]] bool shown() const { return (control_ & kExternal) == 0; }
  // Whether a field has ended since this was last asked.
  [[nodiscard]] bool take_field();
  [[nodiscard]] Rational refresh_rate() const;
  [[nodiscard]] emu::VideoView view() const;

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kIndexPort = 0xB0, kDataPort = 0xB1, kControlPort = 0xB2;
  static constexpr std::uint8_t kPages = 0x07, kDoubleDensity = 0x08, kExternal = 0x80;
  static constexpr std::size_t kPlaneSize = 0x4000;
  // The CRTC counts 2,031,250 characters of eight dots a second: 65 for every 128 of the processor's cycles.
  static constexpr int kCharacterHz = 2'031'250;
  static constexpr int kUsualField = 130 * 311;

  struct Listener {
    VideoCard* card = nullptr;
    void crtc_hsync_on() {}
    void crtc_hsync_off() {}
    void crtc_vsync_on() { card->end_field(); }
    void crtc_vsync_off() {}
    void crtc_hsync_final_character() {}
    int crtc_split_address(int /*c4*/, int /*c9*/) { return -1; }
    [[nodiscard]] bool crtc_has_split() const { return false; }
  };

  static devices::CrtMonitor::Profile monitor_profile();
  void end_field();
  void draw_character(bool render);

  std::array<std::array<std::uint8_t, kPlaneSize>, 3> planes_{}; // red, green, blue
  Listener listener_;
  devices::Crtc6845<Listener> crtc_;
  devices::CrtMonitor monitor_;
  std::uint8_t control_ = kExternal;
  std::int64_t owed_ = 0; // in 128ths of a character
  int characters_ = 0;    // since the field began
  int field_ = kUsualField;
  bool field_ended_ = false;
};

} // namespace vitrine::cores::nascom
