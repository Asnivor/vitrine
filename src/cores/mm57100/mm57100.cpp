// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// National Semiconductor's Adversary (Model 370) of 1976, a television game on National's own MM57100. The chip
// (src/devices/games/mm57100) plays; around it are two potentiometers, two buttons and the LM1889 that makes colour of
// its chroma pins. See docs/mm57100.md.

#include "cores/mm57100/mm57100.h"

#include "cores/shared/machine_base.h"
#include "cores/shared/paddle.h"
#include "devices/games/mm57100/mm57100.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using Chip = devices::Mm57100;

constexpr int kClockHz = 1'022'727; // 3.579545 MHz divided by 3.5
constexpr int kFrameCycles = Chip::kLineClocks * Chip::kFrameLines;
constexpr int kDotsPerClock = 4; // so that a filter doesn't blur the chip's wide clocks into each other
constexpr int kWidth = Chip::kWidth * kDotsPerClock;
constexpr int kVirtualWidth = 327; // a set shows 53.75 clocks of a line, and 240 lines, at 4:3

// The data sheet's levels, from its networks: white is 100 units above blanking, sync 40 below. "Light" is at 67 and
// "dark" at 33. A chroma pin's outer levels are 55 units either side of its middle, where the burst has 20. With the
// set-up taken off, and through the usual matrix, that gives these colours.
constexpr double kLight = (66.7 - 7.5) / 92.5;
constexpr double kDark = (32.8 - 7.5) / 92.5;
constexpr double kBlueLess = 55.0 / 92.5 / 0.492; // B-Y of pin A's outer levels
constexpr double kRedLess = 55.0 / 92.5 / 0.877;  // R-Y of pin B's

constexpr std::uint32_t channel(double value) {
  return static_cast<std::uint32_t>(std::clamp(value, 0.0, 1.0) * 255.0 + 0.5);
}
constexpr std::uint32_t colour(double luma, int a, int b) {
  const double blue = a * kBlueLess;
  const double red = b * kRedLess;
  return 0xFF000000u | channel(luma + red) << 16 | channel(luma - 0.194 * blue - 0.509 * red) << 8 |
         channel(luma + blue);
}
// By Chip::Colour. The sheet names A1B0 blue, A0B3 cyan, A3B0 yellow and A3B1 orange.
constexpr std::array<std::uint32_t, Chip::kColours> kPalette = {
    colour(kLight, 1, 0),  colour(kDark, 1, 0),  colour(kLight, 0, -1), colour(kDark, 0, -1),
    colour(kLight, -1, 0), colour(kDark, -1, 0), colour(kLight, -1, 1)};

class Adversary final : public MachineBase {
public:
  explicit Adversary(const CoreCreateParams& params)
      : MachineBase("Adversary", kClockHz, kFrameCycles), message_(params.message),
        practice_(params.sync_settings.get_bool("practice")),
        paddles_{Paddle(controller_, 1, true), Paddle(controller_, 2, false)} {
    select_button_ = controller_.add_button("Game Select", "Console");
    add_power_buttons();
    registers_domain_.rebind(std::span<std::uint8_t>(registers_));
    add_domain(registers_domain_);
    put_settings(params.settings);
    power_on();
    paint();
    copy_registers();
  }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    for (Paddle& paddle : paddles_) {
      paddle.sample(input);
    }
    const Chip::Game before = chip_.game();
    chip_.run_frame({.left = paddles_[0].position(),
                     .right = paddles_[practice_ ? 0 : 1].position(),
                     .select = input.pressed(select_button_),
                     .reset = reset_held_});
    polled_ = true; // the chip looks at its pins in every field
    if (chip_.game() != before) {
      tell_game();
    }
    tone_.play(chip_.sound(), Chip::kLineClocks, synth_);
    paint();
    copy_registers();
    advance_clock(frame_cycles_);
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {pixels_.data(), kWidth, Chip::kHeight, kWidth, kVirtualWidth, Chip::kHeight, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    tone_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("adversary", 1, [&] {
      for (Paddle& paddle : paddles_) {
        paddle.sync_state(archive);
      }
      chip_.sync_state(archive);
      tone_.sync_state(archive);
    });
    copy_registers();
  }

private:
  void power_on() override { chip_.power_on(); }
  void reset_line() override {} // Game Reset is a pin of the chip, read in run_frame()

  void tell_game() const {
    if (!message_) {
      return;
    }
    switch (chip_.game()) {
    case Chip::Game::Hockey:
      message_("Hockey");
      break;
    case Chip::Game::Handball:
      message_("Handball");
      break;
    case Chip::Game::Tennis:
    case Chip::Game::Count:
      message_("Tennis");
      break;
    }
  }

  void paint() {
    auto dot = pixels_.begin();
    for (const std::uint8_t seen : chip_.picture()) {
      dot = std::fill_n(dot, kDotsPerClock, kPalette[seen]);
    }
  }

  void copy_registers() {
    for (std::size_t index = 0; index < registers_.size(); ++index) {
      registers_[index] = chip_.peek(index);
    }
  }

  Chip chip_;
  MessageSink message_;
  const bool practice_;
  std::array<Paddle, 2> paddles_;
  LineTone tone_;
  std::size_t select_button_ = 0;

  std::vector<std::uint32_t> pixels_ = std::vector<std::uint32_t>(static_cast<std::size_t>(kWidth) * Chip::kHeight);
  std::array<std::uint8_t, Chip::kRegisters> registers_{};
  ByteSpanDomain registers_domain_{"Registers", {}, false};
};

class AdversaryFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"mm57100",
                                "",
                                "National Adversary",
                                "National Semiconductor Adversary",
                                "Vitrine contributors",
                                "A television game with tennis, hockey and handball in colour, on National's MM57100.",
                                "National Semiconductor",
                                1976};
    return kInfo;
  }

  std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {{"", "none: the game is in the chip", "National MM57100 and LM1889, colour",
                                             "in the chip, 1 bit", "none beside the chip", "built in"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_bool("practice", "Practice for one", "Player 1's control moves both bats.", false);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The television's.", 40, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override { return {}; }

  std::map<std::string, std::string> default_bindings() const override {
    return {{"P1 Up", "Up, Pad1 Up, Pad1 LStickUp"}, {"P1 Down", "Down, Pad1 Down, Pad1 LStickDown"},
            {"P2 Up", "W, Pad2 Up, Pad2 LStickUp"},  {"P2 Down", "S, Pad2 Down, Pad2 LStickDown"},
            {"Game Select", "1, Pad1 Back"},         {"Reset", "Return, Pad1 Start"}};
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Adversary>(params);
  }
};

} // namespace

const emu::CoreFactory& mm57100_factory() {
  static const AdversaryFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
