// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/megadrive/light_gun.h"

#include "cores/megadrive/controllers.h"

#include <span>
#include <string>

namespace vitrine::cores::megadrive {

// ---- a hand ----
GunHand::GunHand(emu::ControllerDefinition& controller, int number) {
  const std::string start = "Gun " + std::to_string(number) + " ";
  const std::string group = "Light gun " + std::to_string(number);
  constexpr std::array<const char*, 4> kNames = {"B", "Trigger", "C", "Start"};
  for (std::size_t index = 0; index < kNames.size(); ++index) {
    buttons_[index] = controller.add_button(start + kNames[index], group);
  }
  axes_[0] = controller.add_axis(start + "X", {0, kAimMost, kAimMost / 2}, group);
  axes_[1] = controller.add_axis(start + "Y", {0, kAimMost, kAimMost / 2}, group);
}

void GunHand::sample(const emu::InputFrame& input) {
  held_ = 0;
  for (std::size_t index = 0; index < buttons_.size(); ++index) {
    if (input.pressed(buttons_[index])) {
      held_ = static_cast<std::uint8_t>(held_ | 1U << index);
    }
  }
  aim_ = {input.axis(axes_[0]), input.axis(axes_[1])};
}

void GunHand::sync_state(emu::StateArchive& archive) {
  archive.sync("held", held_);
  archive.sync_array("aim", std::span(aim_));
}

// ---- the Menacer ----
std::uint8_t Menacer::lines() const {
  const bool seen = count_ >= kEnough && !tl_;
  return static_cast<std::uint8_t>((seen ? 0 : kTh) | kTr | kTl | count_);
}

void Menacer::set_lines(bool tr, bool tl, unsigned held) {
  if (tr) {
    count_ = 0;
  } else if (tr_ && tl) {
    count_ = static_cast<std::uint8_t>(held & 0xF);
  }
  tr_ = tr;
  tl_ = tl;
}

void Menacer::light() {
  if (!tr_ && !tl_ && count_ < kEnough) {
    ++count_;
  }
}

void Menacer::sync_state(emu::StateArchive& archive) {
  archive.sync("tr", tr_);
  archive.sync("tl", tl_);
  archive.sync("count", count_);
}

// ---- the Justifiers ----
std::uint8_t Justifiers::lines(unsigned first_held, unsigned second_held, std::int64_t clock) const {
  constexpr std::uint8_t kBoth = 3;
  constexpr std::uint8_t kSwitches = kTr | kTl;
  if (tl_) {
    return static_cast<std::uint8_t>(kTh | kSwitches | (th_ ? 0 : kBoth));
  }
  const unsigned held = tr_ ? second_held : first_held;
  const unsigned pressed = ((held & GunHand::kTrigger) != 0 ? 1U : 0U) | ((held & GunHand::kStart) != 0 ? 2U : 0U);
  return static_cast<std::uint8_t>((clock < dark_at_ ? 0 : kTh) | kSwitches | (kBoth & ~pressed));
}

void Justifiers::set_lines(bool th, bool tr, bool tl) {
  th_ = th;
  tr_ = tr;
  tl_ = tl;
}

void Justifiers::light(int gun, std::int64_t clock) {
  if (!tl_ && tr_ == (gun != 0)) {
    dark_at_ = clock + kPulse;
  }
}

void Justifiers::sync_state(emu::StateArchive& archive) {
  archive.sync("th", th_);
  archive.sync("tr", tr_);
  archive.sync("tl", tl_);
  archive.sync("dark_at", dark_at_);
}

} // namespace vitrine::cores::megadrive
