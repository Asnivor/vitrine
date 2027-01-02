// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/controller.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>

namespace vitrine::cores::nes {

// From HyperShot on, things for the Famicom's expansion port alone.
enum class Plugged : std::uint8_t {
  Pads,
  Four,
  Zapper,
  Paddle,
  PowerPad,
  BarcodeBattler,
  HyperShot,
  BandaiGun,
  PartyTap,
  Mahjong,
  Pachinko,
  PunchingBag,
  Tablet
};

// What is at the two ports, or on a Famicom's own leads and its expansion port. All of it is read a bit at a time after
// the program has written a 1 and a 0 to 4016h.
class Controllers {
public:
  static constexpr std::int32_t kAcross = 255;
  static constexpr std::int32_t kDown = 239;

  // A Famicom has a microphone in the second controller, which then has neither Start nor Select, and the rest is at
  // its expansion port.
  Controllers(emu::ControllerDefinition& definition, bool famicom);

  void plug(Plugged what) { plugged_ = what; }
  [[nodiscard]] Plugged plugged() const { return plugged_; }
  [[nodiscard]] bool has_gun() const { return plugged_ == Plugged::Zapper || plugged_ == Plugged::BandaiGun; }
  void power_on();
  void sample(const emu::InputFrame& input);

  void strobe(std::uint8_t value); // a write to 4016h
  // A read of 4016h or 4017h: `clocks` is false for one that goes on from the cycle before. Only the lower five bits
  // are anybody's. `light` is what the Zapper sees.
  std::uint8_t read(std::size_t port, bool clocks, bool light);

  // Where the Zapper points.
  [[nodiscard]] int aim_x() const { return aim_x_; }
  [[nodiscard]] int aim_y() const { return aim_y_; }

  void sync_state(emu::StateArchive& archive);
  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  static constexpr std::size_t kPads = 4;
  static constexpr std::size_t kPadButtons = 8;
  static constexpr std::size_t kMatButtons = 12;
  static constexpr std::size_t kHyperShotButtons = 4;
  static constexpr std::size_t kPartyTaps = 6;
  static constexpr std::size_t kMahjongButtons = 21;
  static constexpr std::size_t kSensors = 8;

  void latch();
  [[nodiscard]] unsigned read_expansion(std::size_t port, bool light);
  void clock_tablet(std::uint8_t value);

  bool famicom_;
  Plugged plugged_ = Plugged::Pads;
  std::array<std::array<std::size_t, kPadButtons>, kPads> pad_buttons_{};
  std::array<std::size_t, kMatButtons> mat_buttons_{};
  std::array<std::size_t, kHyperShotButtons> hyper_shot_buttons_{};
  std::array<std::size_t, kPartyTaps> party_buttons_{};
  std::array<std::size_t, kMahjongButtons> mahjong_buttons_{};
  std::array<std::size_t, kSensors> bag_buttons_{};
  std::size_t dial_axis_ = 0;
  std::array<std::size_t, 2> pen_axes_{};
  std::size_t pen_button_ = 0;
  std::size_t tablet_button_ = 0;
  std::size_t microphone_ = 0;
  std::size_t trigger_ = 0;
  std::size_t aim_axis_x_ = 0;
  std::size_t aim_axis_y_ = 0;
  std::size_t paddle_axis_ = 0;
  std::size_t paddle_button_ = 0;

  std::array<std::uint8_t, kPads> held_{};
  std::uint16_t mat_ = 0;
  bool speaks_ = false;
  bool pulled_ = false;
  bool fires_ = false;
  std::int32_t aim_x_ = kAcross / 2;
  std::int32_t aim_y_ = kDown / 2;
  std::uint8_t paddle_ = 0;

  std::uint32_t pressed_ = 0; // of what is at the expansion port
  std::uint8_t dial_ = 0;
  std::uint32_t drawn_ = 0; // what the tablet reports
  std::uint8_t lines_ = 0;  // the three that a program sets

  bool strobe_ = false;
  std::array<std::uint32_t, 2> main_{};  // what is shifted out on the first line of each port
  std::array<std::uint32_t, 2> extra_{}; // and on a second line
  std::array<std::uint8_t, 2> last_{};
};

} // namespace vitrine::cores::nes
