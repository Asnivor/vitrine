// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Epoch's Cassette Vision of 1981: a case with levers, dials, buttons and a television's modulator. The processor,
// which makes the picture and the sound as well, comes with each cartridge: a uPD777, uPD778 or uPD774 with the game in
// its own ROM. See docs/cassvisn.md.

#include "cores/cassvisn/cassvisn.h"

#include "cores/cassvisn/games.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/paddle.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/upd777_debug.h"
#include "devices/cpu/upd777/upd777.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using cassvisn::Row;
using devices::Upd777;

constexpr int kClockHz = 7'159'090; // twice the colour's
constexpr int kStepClocks = 5;
constexpr int kFrameClocks = Upd777::kFrameSteps * kStepClocks;
constexpr std::size_t kProgramBytes = 2 * Upd777::kWords;
constexpr std::size_t kImageSize = kProgramBytes + Upd777::kPatternBytes;
constexpr std::int32_t kAimMost = 1023;
constexpr std::size_t kPushes = 4;
constexpr std::size_t kDials = 4;
constexpr int kCourses = 5;

// A cartridge's two ROMs in either order, by their sizes.
std::optional<std::vector<std::uint8_t>> join_roms(std::span<const NamedFile> files) {
  std::span<const std::uint8_t> program;
  std::span<const std::uint8_t> patterns;
  for (const NamedFile& file : files) {
    if (file.data.size() == kProgramBytes && program.empty()) {
      program = file.data;
    } else if (file.data.size() == Upd777::kPatternBytes && patterns.empty()) {
      patterns = file.data;
    } else {
      return std::nullopt;
    }
  }
  if (program.empty() || patterns.empty()) {
    return std::nullopt;
  }
  std::vector<std::uint8_t> image(program.begin(), program.end());
  image.insert(image.end(), patterns.begin(), patterns.end());
  return image;
}

class Console final : public MachineBase {
public:
  explicit Console(const CoreCreateParams& params)
      : MachineBase("Cassette Vision", kClockHz, kFrameClocks),
        dials_{Paddle(controller_, {"P1 Dial Up", "P1 Dial Down", "P1 Dial 1", "Player 1"}),
               Paddle(controller_, {"P1 Dial Left", "P1 Dial Right", "P1 Dial 2", "Player 1"}),
               Paddle(controller_, {"P2 Dial Left", "P2 Dial Right", "P2 Dial 3", "Player 2"}),
               Paddle(controller_, {"P2 Dial Up", "P2 Dial Down", "P2 Dial 4", "Player 2"})},
        cartridge_slot_(
            {"cartridge", "Cartridge", {"bin"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) {
              if (image.size() != kImageSize) {
                throw std::runtime_error("a Cassette Vision cartridge has 3840 bytes of program and then 1232 of "
                                         "characters, in one file or a zip with both");
              }
            },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              plug_in(image);
              if (!restored) {
                power_on(); // it goes in with the power off
              }
            },
            join_roms),
        debug_(chip_, clock_),
        program_domain_([this](std::uint16_t address) { return chip_.word(in_order(address)); }) {
    constexpr std::array<const char*, 4> kDirections{"Left", "Right", "Up", "Down"};
    for (std::size_t index = 0; index < kDirections.size(); ++index) {
      first_lever_[index] = controller_.add_button(std::string("P1 ") + kDirections[index], "Player 1");
    }
    trigger_ = controller_.add_button("P1 Trigger", "Player 1");
    gun_x_ = controller_.add_axis("P1 Gun X", {0, kAimMost, kAimMost / 2}, "Player 1");
    gun_y_ = controller_.add_axis("P1 Gun Y", {0, kAimMost, kAimMost / 2}, "Player 1");
    for (std::size_t index = 0; index < second_lever_.size(); ++index) {
      second_lever_[index] = controller_.add_button(std::string("P2 ") + kDirections[index], "Player 2");
    }
    for (std::size_t index = 0; index < kPushes; ++index) {
      pushes_[index] = controller_.add_button("Push " + std::to_string(index + 1), "Console");
    }
    start_ = controller_.add_button("Start", "Console");
    select_ = controller_.add_button("Select", "Console");
    aux_ = controller_.add_button("Aux", "Console");
    course_left_ = controller_.add_button("Course Left", "Console");
    course_right_ = controller_.add_button("Course Right", "Console");
    add_power_buttons();

    bay_.attach(cartridge_slot_);
    add_domain(ram_domain_);
    add_domain(program_domain_);
    add_domain(pattern_domain_);
    offer<MediaBay>(bay_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    sample(input);
    if (!plugged_) { // there is no chip in the console
      std::ranges::fill(picture_, 0xFF000000);
      advance_clock(kFrameClocks);
      return end_frame(flags);
    }
    for (int step = 0; step < Upd777::kFrameSteps; ++step) {
      debug_.instruction(debug_.order().order(chip_.pc()), false);
      chip_.step();
      const int level = chip_.sound() * loudness_ / Upd777::kLoudest;
      if (level != level_) {
        synth_.add_delta(sound_time(), level - level_, level - level_);
        level_ = level;
      }
      advance_clock(kStepClocks);
    }
    polled_ = chip_.take_polled();
    if (flags.render_video) {
      std::ranges::transform(chip_.pixels().first(picture_.size()), picture_.begin(),
                             [this](std::uint8_t pixel) { return colours_[pixel % colours_.size()]; });
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    // A pixel is half a period of the colour, six sevenths of a square one.
    return {picture_.data(), Upd777::kWidth,          Upd777::kHeight,
            Upd777::kWidth,  Upd777::kWidth * 12 / 7, Upd777::kHeight * 2};
  }

  void put_settings(const SettingsValues& settings) override {
    constexpr int kLoudest = 16'000;
    loudness_ = static_cast<int>(settings.get_int("volume")) * kLoudest / 100;
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("cassvisn", 1, [&] {
      cartridge_slot_.sync_state(archive); // first, as it puts the cartridge's words in
      chip_.sync_state(archive);
      for (Paddle& dial : dials_) {
        dial.sync_state(archive);
      }
      archive.sync("course", course_);
      archive.sync("course_held", course_held_);
      archive.sync("level", level_);
    });
    course_ = std::clamp(course_, 0, kCourses - 1);
  }

private:
  // The program's words in the order that they run in.
  class ProgramDomain final : public MemoryDomain {
  public:
    using Peek = std::function<std::uint16_t(std::uint16_t)>;
    explicit ProgramDomain(Peek peek) : peek_(std::move(peek)) {}
    [[nodiscard]] std::string_view name() const override { return "Program"; }
    [[nodiscard]] std::uint64_t size() const override { return kProgramBytes; }
    [[nodiscard]] Endian endian() const override { return Endian::Big; }
    [[nodiscard]] int word_size() const override { return 2; }
    [[nodiscard]] bool writable() const override { return false; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      const std::uint16_t word = peek_(static_cast<std::uint16_t>(address >> 1));
      return static_cast<std::uint8_t>((address & 1) != 0 ? word & 0xFF : word >> 8);
    }
    void poke(std::uint64_t /*address*/, std::uint8_t /*value*/) override {}

  private:
    Peek peek_;
  };

  // ---- power and reset ----
  void power_on() override { chip_.power_on(); }
  void reset_line() override { chip_.power_on(); } // the power's switch is the only way to start again

  void plug_in(std::span<const std::uint8_t> image) {
    const auto words = chip_.program();
    const auto patterns = chip_.patterns();
    std::ranges::fill(words, std::uint16_t{0});
    std::ranges::fill(patterns, std::uint8_t{0});
    game_ = &cassvisn::find_game({});
    plugged_ = !image.empty();
    if (plugged_) {
      for (std::size_t index = 0; index < words.size(); ++index) {
        words[index] = static_cast<std::uint16_t>((image[2 * index] << 8 | image[2 * index + 1]) & 0xFFF);
      }
      // The counter begins with this place, and the chip does nothing there whatever a reading of its ROM says.
      words[0] = 0;
      std::ranges::copy(image.subspan(kProgramBytes, patterns.size()), patterns.begin());
      game_ = &cassvisn::find_game(patterns);
    }
    chip_.set_slanted(game_->slanted);
  }

  [[nodiscard]] std::uint16_t in_order(std::uint16_t address) const {
    return static_cast<std::uint16_t>(debug_.order().address(address));
  }

  // ---- the controls ----
  void sample(const InputFrame& input) {
    move_course(input);
    std::array<bool, 4> lever{};
    std::ranges::transform(first_lever_, lever.begin(), [&](std::size_t button) { return input.pressed(button); });
    const cassvisn::Directions& directions = game_->directions;
    unsigned pushed = (lever[0] ? directions.left : 0U) | (lever[1] ? directions.right : 0U) |
                      (lever[2] ? directions.up : 0U) | (lever[3] ? directions.down : 0U);
    for (std::size_t index = 0; index < kPushes; ++index) {
      pushed |= input.pressed(pushes_[index]) ? 1U << index : 0U;
    }
    const auto bit = [](bool down, int column) { return down ? 1U << (column - 1) : 0U; };
    std::array<unsigned, cassvisn::kRows> rows{};
    rows[static_cast<std::size_t>(Row::Main)] = bit(input.pressed(start_), 1) | bit(lever[0], 2) | bit(lever[1], 3) |
                                                bit(input.pressed(select_), 4) | bit(input.pressed(aux_), 5);
    rows[static_cast<std::size_t>(Row::Second)] =
        bit(input.pressed(second_lever_[0]), 2) | bit(input.pressed(second_lever_[1]), 3);
    rows[static_cast<std::size_t>(Row::Upper)] = bit((pushed & 8) != 0, 6) | bit((pushed & 4) != 0, 7);
    rows[static_cast<std::size_t>(Row::Lower)] = bit((pushed & 2) != 0, 6) | bit((pushed & 1) != 0, 7);
    rows[static_cast<std::size_t>(Row::Course)] = 1U << course_;
    chip_.set_keys(through_wires(rows));

    for (std::size_t index = 0; index < kDials; ++index) {
      dials_[index].sample(input);
      chip_.set_dial(index, dials_[index].position() * Upd777::kRows / (Paddle::kMost + 1));
    }
    chip_.aim(input.axis(gun_x_) * Upd777::kWidth / (kAimMost + 1),
              input.axis(gun_y_) * Upd777::kHeight / (kAimMost + 1), input.pressed(trigger_));
  }

  // The switch stays where it is put; each press moves it by one.
  void move_course(const InputFrame& input) {
    const bool left = input.pressed(course_left_);
    const bool right = input.pressed(course_right_);
    if (!course_held_) {
      course_ = std::clamp(course_ + (right ? 1 : 0) - (left ? 1 : 0), 0, kCourses - 1);
    }
    course_held_ = left || right;
  }

  // What the chip reads for each value of its strobes, of which a low one asks.
  [[nodiscard]] std::array<std::uint8_t, 16> through_wires(const std::array<unsigned, cassvisn::kRows>& rows) const {
    std::array<std::uint8_t, 16> keys{};
    for (std::size_t strobes = 0; strobes < keys.size(); ++strobes) {
      unsigned value = 0;
      for (std::size_t row = 0; row < rows.size(); ++row) {
        const unsigned strobe = game_->strobes[row];
        if (strobe == 0 || (strobes >> (strobe - 1) & 1) != 0) {
          continue;
        }
        for (std::size_t column = 0; column < cassvisn::kColumns; ++column) {
          value |= (rows[row] >> column & 1) != 0 ? game_->inputs[column] : 0U;
        }
      }
      keys[strobes] = static_cast<std::uint8_t>(value);
    }
    return keys;
  }

  static std::array<std::uint32_t, Upd777::kColours> all_colours() {
    std::array<std::uint32_t, Upd777::kColours> all{};
    for (std::size_t index = 0; index < all.size(); ++index) {
      all[index] = Upd777::colour(index);
    }
    return all;
  }

  Upd777 chip_;
  const cassvisn::Game* game_ = &cassvisn::find_game({});
  std::array<std::size_t, 4> first_lever_{};
  std::array<std::size_t, 2> second_lever_{};
  std::array<std::size_t, kPushes> pushes_{};
  std::size_t trigger_ = 0;
  std::size_t gun_x_ = 0;
  std::size_t gun_y_ = 0;
  std::size_t start_ = 0;
  std::size_t select_ = 0;
  std::size_t aux_ = 0;
  std::size_t course_left_ = 0;
  std::size_t course_right_ = 0;
  std::array<Paddle, kDials> dials_;
  std::int32_t course_ = kCourses / 2;
  bool course_held_ = false;
  int loudness_ = 0;
  std::int32_t level_ = 0;
  bool plugged_ = false;

  std::array<std::uint32_t, Upd777::kColours> colours_ = all_colours();
  std::vector<std::uint32_t> picture_ =
      std::vector<std::uint32_t>(static_cast<std::size_t>(Upd777::kWidth) * Upd777::kHeight, 0xFF000000);
  ImageSlot cartridge_slot_;
  SlotBay bay_;

  Upd777Debug debug_;
  ByteSpanDomain ram_domain_{"RAM", chip_.ram()};
  ProgramDomain program_domain_;
  ByteSpanDomain pattern_domain_{"Patterns", chip_.patterns(), false};
};

class CassetteVisionFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"cassvisn",
                                "",
                                "Cassette Vision",
                                "Epoch Cassette Vision",
                                "Vitrine contributors",
                                "Japan's most popular console before the Famicom, of 1981, whose processor comes with "
                                "each cartridge: woodcutters, ladders, baseball and big blocks of colour.",
                                "Epoch",
                                1981};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {{"", "NEC uPD777 in the cartridge, 3.58 MHz", "the same uPD777",
                                             "the same uPD777, two tones", "128 bytes in the uPD777", "cartridge"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync;
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Volume", "", 75, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override { return {}; }

  std::map<std::string, std::string> default_bindings() const override {
    return {{"P1 Left", "Left, Pad1 Left, Pad1 LStickLeft"},
            {"P1 Right", "Right, Pad1 Right, Pad1 LStickRight"},
            {"P1 Up", "Up, Pad1 Up, Pad1 LStickUp"},
            {"P1 Down", "Down, Pad1 Down, Pad1 LStickDown"},
            {"P1 Trigger", "Mouse Left, Pad1 RT"},
            {"P1 Dial Up", "I, Pad1 RStickUp"},
            {"P1 Dial Down", "K, Pad1 RStickDown"},
            {"P1 Dial Left", "J, Pad1 RStickLeft"},
            {"P1 Dial Right", "L, Pad1 RStickRight"},
            {"P2 Left", "A, Pad2 Left, Pad2 LStickLeft"},
            {"P2 Right", "D, Pad2 Right, Pad2 LStickRight"},
            {"P2 Dial Up", "T, Pad2 RStickUp"},
            {"P2 Dial Down", "G, Pad2 RStickDown"},
            {"P2 Dial Left", "F, Pad2 RStickLeft"},
            {"P2 Dial Right", "H, Pad2 RStickRight"},
            {"Push 1", "Space, Pad1 A, Pad2 A"},
            {"Push 2", "Left Ctrl, Pad1 B, Pad2 B"},
            {"Push 3", "Z, Pad1 X, Pad2 X"},
            {"Push 4", "X, Pad1 Y, Pad2 Y"},
            {"Start", "Return, Pad1 Start"},
            {"Select", "Tab, Pad1 Back"},
            {"Aux", "Backspace, Pad2 Start"},
            {"Course Left", "Q, Pad1 LB"},
            {"Course Right", "E, Pad1 RB"}};
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Console>(params);
  }
};

} // namespace

const emu::CoreFactory& cassvisn_factory() {
  static const CassetteVisionFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
