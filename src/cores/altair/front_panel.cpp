// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/altair/front_panel.h"

#include <cmath>
#include <utility>

namespace vitrine::cores::altair {
namespace {

constexpr std::size_t kSwitchLine = 0;
constexpr std::size_t kActionLine = 1;

enum Action : int { kRun, kStop, kStep, kExamine, kExamineNext, kDeposit, kDepositNext, kReset };

// The controls' names, which must live as long as the program.
constexpr std::array<const char*, 16> kSwitchControls = {
    "Switch 0", "Switch 1", "Switch 2",  "Switch 3",  "Switch 4",  "Switch 5",  "Switch 6",  "Switch 7",
    "Switch 8", "Switch 9", "Switch 10", "Switch 11", "Switch 12", "Switch 13", "Switch 14", "Switch 15"};
constexpr std::array<const char*, 16> kSwitchLegends = {"0", "1", "2",  "3",  "4",  "5",  "6",  "7",
                                                        "8", "9", "10", "11", "12", "13", "14", "15"};

std::vector<MatrixRow> rows() {
  MatrixRow switches;
  for (int bit = 15; bit >= 0; --bit) {
    const auto index = static_cast<std::size_t>(bit);
    // coloured in threes, as the panels group them for octal digits
    const std::uint8_t look = bit / 3 % 2 == 0 ? MatrixKey::kPlain : MatrixKey::kModifier;
    switches.keys.push_back(
        {kSwitchControls[index], kSwitchLegends[index], "", "", static_cast<int>(kSwitchLine), bit, "", 1.0f, look});
  }
  const auto action = [](const char* control, const char* label, Action which) {
    return MatrixKey{control, label, "", "", static_cast<int>(kActionLine), which, "", 2.0f, MatrixKey::kAccent};
  };
  MatrixRow actions{
      {action("Panel Stop", "STOP", kStop), action("Panel Run", "RUN", kRun),
       action("Panel Single Step", "SINGLE STEP", kStep), action("Panel Examine", "EXAMINE", kExamine),
       action("Panel Examine Next", "EXAMINE NEXT", kExamineNext), action("Panel Deposit", "DEPOSIT", kDeposit),
       action("Panel Deposit Next", "DEPOSIT NEXT", kDepositNext), action("Panel Reset", "RESET", kReset)},
      0.0f};
  return {std::move(switches), std::move(actions)};
}

constexpr std::uint32_t kSwitchUp = 0xFFE8E8E8u;
constexpr std::uint32_t kSwitchDown = 0xFF606468u;

constexpr int kColumns = 18;
constexpr int kColumnWidth = FrontPanel::kWidth / kColumns;
constexpr int kRowHeight = 17;
constexpr int kFirstAddressColumn = 2;

} // namespace

FrontPanel::FrontPanel(emu::ControllerDefinition& controller, Model model, std::vector<std::uint8_t> font)
    : model_(model), keys_(controller, rows()), strip_(std::move(font)) {}

void FrontPanel::power_on(std::uint16_t switches) { switches_ = switches; }

FrontPanel::Actions FrontPanel::sample(const emu::InputFrame& input) {
  keys_.sample(input);
  const std::uint32_t switches = keys_.line(kSwitchLine);
  switches_ = static_cast<std::uint16_t>(switches_ ^ (switches & ~switches_held_));
  switches_held_ = switches;
  const std::uint32_t actions = keys_.line(kActionLine);
  const std::uint32_t pressed = actions & ~actions_held_;
  actions_held_ = actions;
  const auto is = [pressed](Action action) { return ((pressed >> action) & 1) != 0; };
  return {is(kRun), is(kStop), is(kStep), is(kExamine), is(kExamineNext), is(kDeposit), is(kDepositNext), is(kReset)};
}

std::vector<std::string> FrontPanel::lit() const {
  std::vector<std::string> controls;
  for (std::size_t bit = 0; bit < kSwitchControls.size(); ++bit) {
    if (((switches_ >> bit) & 1) != 0) {
      controls.emplace_back(kSwitchControls[bit]);
    }
  }
  return controls;
}

// How bright a line's lamp looks, from the part of the frame it was on.
double FrontPanel::glow(int line) const {
  if (cycles_ == 0) {
    return 0;
  }
  int count = 0;
  for (std::size_t bit = 0; bit < counters_.size(); ++bit) {
    count |= static_cast<int>((counters_[bit] >> line) & 1) << bit;
  }
  return std::sqrt(static_cast<double>(count) / cycles_);
}

void FrontPanel::draw_lamp(int row, int column, std::string_view legend, double level,
                           std::span<std::uint32_t> out) const {
  strip_.lamp(column * kColumnWidth + kColumnWidth / 2, row * kRowHeight + 1, legend, level, out);
}

void FrontPanel::draw(const Lamps& lamps, std::span<std::uint32_t> out) const {
  PanelStrip::clear(out);
  const auto on = [](bool lit) { return lit ? 1.0 : 0.0; };
  // from the status byte's top bit down, as both panels have them
  constexpr std::array<const char*, 8> kStatusLegends = {"MEMR", "INP", "M1", "OUT", "HLTA", "STACK", "WO", "INT"};
  constexpr int kStatusColumn = 2; // the Altair's
  constexpr int kDataColumn = 10;
  const bool imsai = model_ == Model::Imsai8080;
  for (int place = 0; place < 8; ++place) {
    const int bit = 7 - place;
    const std::string_view legend = kStatusLegends[static_cast<std::size_t>(place)];
    draw_lamp(0, (imsai ? kDataColumn : kStatusColumn) + place, legend, glow(kStatusShift + bit), out);
    draw_lamp(imsai ? 2 : 0, kDataColumn + place, "D" + std::to_string(bit), glow(kDataShift + bit), out);
    if (imsai) {
      draw_lamp(0, place, "P" + std::to_string(bit), on(((lamps.output >> bit) & 1) != 0), out);
    }
  }
  constexpr int kAddressRow = 1;
  for (int bit = 0; bit < kSwitches; ++bit) {
    const int column = kFirstAddressColumn + kSwitches - 1 - bit;
    draw_lamp(kAddressRow, column, "A" + std::to_string(bit), glow(bit), out);
  }
  if (imsai) {
    draw_lamp(0, 8, "INTE", on(lamps.interrupts_on), out);
    draw_lamp(1, 0, "RUN", on(lamps.running), out);
    draw_lamp(1, 1, "WAIT", on(!lamps.running), out);
  } else {
    draw_lamp(0, 0, "INTE", on(lamps.interrupts_on), out);
    draw_lamp(0, 1, "PROT", 0, out);
    draw_lamp(1, 0, "WAIT", on(!lamps.running), out);
    draw_lamp(1, 1, "HLDA", 0, out);
  }

  // the switches, under their address lines
  constexpr int kSwitchWidth = 6;
  constexpr int kSwitchHeight = 5;
  constexpr int kSwitchTop = kHeight - 2 * kSwitchHeight - 2;
  for (int bit = 0; bit < kSwitches; ++bit) {
    const int column = kFirstAddressColumn + kSwitches - 1 - bit;
    const int left = column * kColumnWidth + (kColumnWidth - kSwitchWidth) / 2;
    const bool up = ((switches_ >> bit) & 1) != 0;
    PanelStrip::fill(left, kSwitchTop + (up ? 0 : kSwitchHeight), kSwitchWidth, kSwitchHeight,
                     up ? kSwitchUp : kSwitchDown, out);
  }
}

void FrontPanel::sync_state(emu::StateArchive& archive) {
  archive.section("front_panel", 1, [&] {
    archive.sync("switches", switches_);
    archive.sync("switches_held", switches_held_);
    archive.sync("actions_held", actions_held_);
  });
}

} // namespace vitrine::cores::altair
