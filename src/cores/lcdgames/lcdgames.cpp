// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (c) hap
// Derived from: MAME @ db241df3f0 src/mame/handheld/rzone.cpp (the R-Zone's shift register, lamp and outputs)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/lcdgames/lcdgames.h"

#include "cores/lcdgames/games.h"
#include "cores/lcdgames/sm510_debug.h"
#include "cores/shared/machine_base.h"
#include "devices/cpu/sm510/sm510.h"
#include "devices/video/lcd_glass/lcd_glass.h"
#include "devices/video/screen_artwork/screen_artwork.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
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

using namespace emu;
using devices::Sm510Model;
using lcdgames::Game;
using lcdgames::Key;
using lcdgames::Pane;
using lcdgames::Socket;

// ---- the firmware ----

// The part of a firmware's name after the core's and the game's.
constexpr std::string_view kProgram = "";
constexpr std::string_view kMelody = ".melody";
constexpr std::array<std::string_view, 3> kDrawings = {".lcd", ".lcd2", ".lcd3"};

[[nodiscard]] std::string firmware_name(const std::string& core, const Game& game, std::string_view part) {
  return core + "." + std::string(game.id) + std::string(part);
}

[[nodiscard]] std::vector<std::uint8_t> load(const CoreCreateParams& params, const std::string& core, const Game& game,
                                             std::string_view part, const lcdgames::File& file) {
  auto bytes = params.firmware ? params.firmware(firmware_name(core, game, part)) : std::nullopt;
  if (!bytes) {
    throw std::runtime_error(std::string(game.name) + " needs its firmware: " + std::string(file.label));
  }
  return std::move(*bytes);
}

// ---- the picture ----

constexpr int kMargin = 16; // round the panes
constexpr int kHinge = 24;  // between two of them
constexpr devices::LcdGlass::Colour kFrame{38, 40, 44};
constexpr devices::LcdGlass::Colour kPaper{200, 207, 190};

// Where the panes are in the picture. One is as large as fits in 1280 by 720; two have the same width, one above the
// other, or the same height, side by side.
struct Layout {
  struct Place {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
  };
  std::vector<Place> places;
  int width = 0;
  int height = 0;
};
[[nodiscard]] Layout layout_of(const Game& game) {
  constexpr int kWidth = 1280;
  constexpr int kHeight = 720;
  constexpr int kFoldedWidth = 720;
  constexpr int kFoldedHeight = 480;
  Layout layout;
  int x = kMargin;
  int y = kMargin;
  for (const Pane& pane : game.panes) {
    Layout::Place place{x, y, 0, 0};
    const bool one = game.panes.size() == 1;
    if (one ? pane.width * kHeight > pane.height * kWidth : !game.side_by_side) {
      place.width = one ? kWidth : kFoldedWidth;
      place.height = place.width * pane.height / pane.width;
    } else {
      place.height = one ? kHeight : kFoldedHeight;
      place.width = place.height * pane.width / pane.height;
    }
    layout.places.push_back(place);
    layout.width = std::max(layout.width, place.x + place.width + kMargin);
    layout.height = std::max(layout.height, place.y + place.height + kMargin);
    x += game.side_by_side ? place.width + kHinge : 0;
    y += game.side_by_side ? 0 : place.height + kHinge;
  }
  return layout;
}

// The number of a segment whose shapes have the title "group.segment.backplane", or -1.
constexpr std::size_t kSegments = 0x240;
[[nodiscard]] constexpr std::size_t segment_number(std::size_t group, std::size_t segment, std::size_t backplane) {
  return group << 6 | segment << 2 | backplane;
}
[[nodiscard]] int segment_of(std::string_view title) {
  std::array<std::size_t, 3> parts{};
  std::size_t part = 0;
  bool digit = false;
  for (const char c : title) {
    if (c >= '0' && c <= '9') {
      parts[part] = parts[part] * 10 + static_cast<std::size_t>(c - '0');
      digit = parts[part] < 100;
    } else if (c == '.' && digit && part + 1 < parts.size()) {
      ++part;
      digit = false;
    } else {
      return -1;
    }
    if (parts[part] >= 100) {
      return -1;
    }
  }
  if (part != 2 || !digit || parts[0] > 8 || parts[1] > 15 || parts[2] > 3) {
    return -1;
  }
  return static_cast<int>(segment_number(parts[0], parts[1], parts[2]));
}

// ---- the controls ----

struct Binding {
  std::string_view control;
  std::string_view host;
};
constexpr Binding kBindings[] = {
    {"P1 Left", "Left, Pad1 Left, Pad1 LStickLeft"},
    {"P1 Right", "Right, Pad1 Right, Pad1 LStickRight"},
    {"P1 Up", "Up, Pad1 Up, Pad1 LStickUp"},
    {"P1 Down", "Down, Pad1 Down, Pad1 LStickDown"},
    {"P1 Button", "Space, Pad1 A"},
    // two buttons at each side of the case, for four directions
    {"P1 Left Up", "Q, Pad1 Up, Pad1 LStickUp"},
    {"P1 Left Down", "A, Pad1 Down, Pad1 LStickDown"},
    {"P1 Right Up", "P, Pad1 Y, Pad1 RStickUp"},
    {"P1 Right Down", "L, Pad1 A, Pad1 RStickDown"},
    // or a cross at each side
    {"P1 Left Left", "Left, Pad1 Left, Pad1 LStickLeft"},
    {"P1 Left Right", "Right, Pad1 Right, Pad1 LStickRight"},
    {"P1 Right Left", "K, Pad1 X, Pad1 RStickLeft"},
    {"P1 Right Right", "O, Pad1 B, Pad1 RStickRight"},
    {"P1 Button 1", "Space, Z, Pad1 A"},
    {"P1 Button 2", "X, Pad1 B"},
    {"P1 Button 3", "C, Pad1 X"},
    {"P1 Button 4", "V, Pad1 Y"},
    {"P2 Left", "Pad2 Left, Pad2 LStickLeft, F"},
    {"P2 Right", "Pad2 Right, Pad2 LStickRight, H"},
    {"P2 Up", "Pad2 Up, Pad2 LStickUp, T"},
    {"P2 Down", "Pad2 Down, Pad2 LStickDown, G"},
    {"P2 Button", "Pad2 A, R"},
    {"P1 Hit", "Q, Pad1 A"},
    {"P1 Dodge", "A, Pad1 B"},
    {"P2 Hit", "P, Pad2 A"},
    {"P2 Dodge", "L, Pad2 B"},
    {"Double Down", "D, Pad1 X"},
    {"Hit", "H, Pad1 A"},
    {"Stand", "S, Pad1 B"},
    {"Enter", "Return, Pad1 Y"},
    {"Game A", "1, Pad1 Start"},
    {"Game B", "2, Pad1 Back"},
    {"Game", "G, Pad1 Start"},
    {"Continue", "2, Pad1 Back"},
    {"Time", "3, Pad1 RB"},
    {"Alarm", "4, Pad1 LB"},
    // the Bassmate Computer
    {"Season", "Z"},
    {"Water Temperature", "X"},
    {"Water Depth", "C"},
    {"Time of Day", "V"},
    {"Structure", "B"},
    {"Cover", "N"},
    {"Water Clarity", "M"},
    {"Wind", "W"},
    {"Compute", "Return, Pad1 A"},
    // the other makers' games
    {"Start", "Return, Pad1 Start"},
    {"Start Race", "Return, Pad1 B"},
    {"Select", "Tab, Pad1 Back"},
    {"Pause", "Pause, Pad1 LB"},
    {"Sound", "M, Pad1 RB"},
    {"Power On", "Insert"},
    {"Power Off", "Delete"},
    // those with a calculator
    {"Key 0", "0, Keypad 0"},
    {"Key 1", "1, Keypad 1"},
    {"Key 2", "2, Keypad 2"},
    {"Key 3", "3, Keypad 3"},
    {"Key 4", "4, Keypad 4"},
    {"Key 5", "5, Keypad 5"},
    {"Key 6", "6, Keypad 6"},
    {"Key 7", "7, Keypad 7"},
    {"Key 8", "8, Keypad 8"},
    {"Key 9", "9, Keypad 9"},
    {"Key Point", "., Keypad ."},
    {"Key Plus", "Keypad +"},
    {"Key Minus", "-, Keypad -"},
    {"Key Times", "Keypad *"},
    {"Key Divide", "/, Keypad /"},
    {"Key Percent", "P"},
    {"Key Equals", "=, Keypad Enter"},
    {"Clear", "C"},
    {"Mode", "Tab, Pad1 Back"},
    {"Set Alarm", "F"},
    {"Hour", "H"},
    {"Minute", "J"},
    {"Start Exam", "Return, Pad1 Start"},
    {"Exam Level", "V"},
    {"Check Division", "E"},
    {"Check", "Space, Pad1 A"},
    {"Choose Plus", "R, Pad1 A"},
    {"Choose Minus", "T, Pad1 B"},
    {"Choose Times", "Y, Pad1 X"},
    {"Choose Divide", "U, Pad1 Y"},
    {"Quiz", "Q, Pad1 Back"},
    {"Count", "W"},
};

SettingsSchema common_settings() {
  SettingsSchema schema;
  schema.add_int("volume", "Sound volume", "The game's loudspeaker.", 40, 0, 100);
  schema.add_int("ghost", "Unlit segments",
                 "How much the figures that are off can be seen, in percent. A real display shows them faintly.", 3, 0,
                 40);
  return schema;
}

const SettingsSchema& machine_settings() {
  static const SettingsSchema kSettings = [] {
    SettingsSchema schema = common_settings();
    schema.add_bool("scenery", "Printed background",
                    "The scenery behind the figures, if the game's artwork is in the screen artwork folder.", true);
    return schema;
  }();
  return kSettings;
}

// The R-Zone's consoles take the same cartridges, and only what is seen of them differs.
constexpr std::string_view kInverted = "inverted";
const SettingsSchema& rzone_settings() {
  static const SettingsSchema kSettings = [] {
    SettingsSchema schema = common_settings();
    schema.add_enum("console", "Console", "They play the same cartridges, and show them each in its way.", "mirror",
                    {{"mirror", "HeadGear or X.P.G.: red figures in the dark"},
                     {std::string(kInverted), "SuperScreen: dark figures"}});
    return schema;
  }();
  return kSettings;
}

// The R-Zone's side of a cartridge: a 74165 with fourteen buttons in it, and a lamp that goes out slowly.
class RzoneConsole {
public:
  void power_on() { *this = RzoneConsole{}; }
  void set_buttons(std::uint16_t buttons) {
    buttons_ = buttons;
    load(loaded_);
  }
  // It follows the buttons while its load input is low.
  void load(bool level) {
    if (!level || !loaded_) {
      shift_ = buttons_;
    }
    loaded_ = level;
  }
  void clock(bool level) {
    if (loaded_ && level && !clock_) {
      shift_ = static_cast<std::uint16_t>(shift_ >> 1);
    }
    clock_ = level;
  }
  [[nodiscard]] std::uint8_t data() const { return shift_ & 1; }

  void set_lamp(bool on) {
    constexpr int kAfterglow = devices::Sm510<RzoneConsole>::kClockHz * 3 / 100;
    if (on) {
      glow_ = kAfterglow;
    }
    lamp_ = on;
  }
  void tick() { glow_ -= !lamp_ && glow_ > 0 ? 1 : 0; }
  [[nodiscard]] bool lit() const { return glow_ > 0; }

  void sync_state(StateArchive& archive) {
    archive.section("rzone", 1, [&] {
      archive.sync("buttons", buttons_);
      archive.sync("shift", shift_);
      archive.sync("loaded", loaded_);
      archive.sync("clock", clock_);
      archive.sync("lamp", lamp_);
      archive.sync("glow", glow_);
    });
  }

private:
  std::uint16_t buttons_ = 0;
  std::uint16_t shift_ = 0;
  bool loaded_ = false;
  bool clock_ = false;
  bool lamp_ = false;
  std::int32_t glow_ = 0;
};

// ---- the machine ----

class LcdMachine final : public MachineBase, private OnScreenKeyboard {
public:
  LcdMachine(const std::string& core, const Game& game, const CoreCreateParams& params)
      : LcdMachine(core, game, params, layout_of(game)) {}

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    sample(input);
    begin_frame(input);
    while (frame_cycle_ < frame_cycles_) {
      cpu_.step();
    }
    if (flags.render_video) {
      glass_.draw(response_.darkness());
      light();
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    VideoView view{lit_shown_ ? lit_.data() : glass_.picture().data(),
                   glass_.width(),
                   glass_.height(),
                   glass_.width(),
                   glass_.width(),
                   glass_.height()};
    if (game_.socket == Socket::None) { // the case covers the rest
      view.used = view.unframed = scenery_shown_ && seen_.w > 0 ? seen_ : panes_;
      view.fixed = true;
    }
    return view;
  }
  void put_settings(const SettingsValues& settings) override {
    volume_ = static_cast<int>(settings.get_int("volume"));
    glass_.set_ghost(static_cast<std::uint8_t>(settings.get_int("ghost") * 255 / 100));
    if (game_.socket == Socket::None) {
      scenery_shown_ = settings.get_bool("scenery");
      glass_.show_scenery(scenery_shown_);
    }
    inverted_ = game_.socket != Socket::None && settings.get_string("console") == kInverted;
    play();
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    cpu_.sync_state(archive);
    archive.section("lcd game", 1, [&] {
      archive.sync("periods", periods_);
      archive.sync("strobes", strobes_);
      archive.sync_array("lines", std::span(lines_));
      archive.sync("speaker", speaker_);
      archive.sync("lamp", lamp_on_);
      archive.sync("heard", heard_);
      archive.sync_array("driven", std::span(driven_));
      response_.sync_state(archive);
    });
    if (game_.socket != Socket::None) {
      archive.section("rzone cartridge", 1, [&] { archive.sync("outputs", outputs_); });
      console_.sync_state(archive);
    }
  }

  // ---- the chip's pins ----
  void instruction_start(std::uint16_t address) { debug_.instruction(debug_.order().order(address), false); }
  [[nodiscard]] std::uint8_t read_k() {
    if (game_.socket != Socket::None) {
      return console_.data();
    }
    polled_ = polled_ || strobes_ != 0 || game_.always_read;
    std::uint8_t inputs = game_.always_read ? lines_[last_line_] : std::uint8_t{0};
    for (std::size_t line = 0; line < kStrobes; ++line) {
      inputs = static_cast<std::uint8_t>(inputs | ((strobes_ >> line & 1) != 0 ? lines_[line] : 0));
    }
    return inputs;
  }
  // The pins that nothing is on are high. (In the factory, pulling them low made testing easier: lives without end.)
  [[nodiscard]] bool read_ba() { return read_pin(Key::kBa); }
  [[nodiscard]] bool read_b() { return read_pin(Key::kB); }
  void write_s(std::uint8_t lines) {
    strobes_ = lines;
    if (game_.socket != Socket::None) {
      drive_console();
      return;
    }
    if (game_.two_sounds) {
      speaker_ = (speaker_ & 1) | (lines & 1) << 1;
      strobes_ = static_cast<std::uint8_t>(lines >> 1);
      play();
    }
  }
  void write_r(std::uint8_t lines) {
    if (game_.socket != Socket::None) {
      outputs_ = lines;
      drive_console();
      return;
    }
    speaker_ = (speaker_ & 2) | (lines >> game_.speaker & 1);
    lamp_on_ = game_.lamp && (lines & 2) != 0;
    play();
    if (game_.chip == Sm510Model::Sm5a) { // which has no S: its other three outputs R are the strobes
      strobes_ = static_cast<std::uint8_t>(lines >> 1);
    }
  }
  void tick() {
    advance_clock(kCycles);
    console_.tick();
    if (++periods_ == kLcdPeriods) {
      periods_ = 0;
      drive_segments();
    }
  }

private:
  // The smallest area with both in it.
  [[nodiscard]] static VideoView::Area both(const VideoView::Area& one, const VideoView::Area& other) {
    const int x = std::min(one.x, other.x);
    const int y = std::min(one.y, other.y);
    return {x, y, std::max(one.x + one.w, other.x + other.w) - x, std::max(one.y + one.h, other.y + other.h) - y};
  }
  // What was printed behind the glass, where the user has a picture of it.
  void hang_scenery(const CoreCreateParams& params, const Game& game, const Layout& layout) {
    const auto file = params.firmware ? params.firmware(std::string(kArtworkFile) + lcdgames::artwork_name(game))
                                      : std::nullopt;
    if (!file) {
      return;
    }
    try {
      const devices::ScreenArtwork artwork(*file);
      bool any = false;
      const std::uint32_t paper = std::uint32_t{kPaper[0]} << 16 | std::uint32_t{kPaper[1]} << 8 | kPaper[2];
      for (std::size_t index = 0; index < layout.places.size(); ++index) {
        const Layout::Place& place = layout.places[index];
        VideoView::Area part{place.x, place.y, place.width, place.height};
        if (const auto scene = artwork.behind(static_cast<int>(index), place.width, place.height, paper)) {
          const auto& covered = scene->covered;
          const auto seen =
              glass_.set_scenery({place.x, place.y, place.width, place.height}, scene->picture.pixels,
                                 {place.x + covered.x, place.y + covered.y, covered.width, covered.height});
          part = {seen.x, seen.y, seen.width, seen.height};
          any = true;
        }
        seen_ = index == 0 ? part : both(seen_, part);
      }
      if (!any) {
        seen_ = {};
      }
    } catch (const std::exception& e) {
      seen_ = {};
      if (params.message) {
        params.message("The artwork of " + std::string(game.name) + " can't be used: " + e.what());
      }
    }
  }

  using Cpu = devices::Sm510<LcdMachine>;
  static constexpr int kCycles = 32; // the machine's clock in a period of the crystal, which the sound needs
  static constexpr int kClock = Cpu::kClockHz * kCycles;
  static constexpr int kFramesASecond = 60; // the machine has none of its own
  static constexpr std::uint8_t kLcdPeriods = 32;
  static constexpr int kResponse = 3; // of 255 in 1/1024 second, so that a segment takes 83 milliseconds
  static constexpr std::size_t kStrobes = 8;
  static constexpr std::size_t kLines = 10;
  static constexpr int kDividerSound = 2; // the divider's third stage, 4096 Hz, in every SM510 of these
  static constexpr int kLoudest = 12000;

  LcdMachine(const std::string& core, const Game& game, const CoreCreateParams& params, const Layout& layout)
      : MachineBase(std::string(game.name), kClock, kClock / kFramesASecond), game_(game),
        glass_(layout.width, layout.height, game.socket == Socket::None ? kFrame : devices::LcdGlass::Colour{}),
        response_(kSegments, kResponse),
        cpu_(*this, game.chip, load(params, core, game, kProgram, game.program),
             game.melody.size != 0 ? load(params, core, game, kMelody, game.melody) : std::vector<std::uint8_t>{},
             game.chip == Sm510Model::Sm510 && !game.direct_sound ? kDividerSound : Cpu::kDirect),
        debug_(cpu_, game.chip, clock_), ram_domain_("RAM", cpu_.ram()),
        display_domain_("Display", std::span(driven_), false), program_domain_("Program", std::span(listing_), false) {
    for (const Key& key : game.keys) {
      buttons_.push_back(controller_.add_button(std::string(key.control), "Game"));
      if (key.line >= Key::kBa) {
        pins_[static_cast<std::size_t>(key.line - Key::kBa)] = &key;
      } else {
        last_line_ = std::max(last_line_, static_cast<std::size_t>(key.line));
      }
    }
    add_power_buttons();
    for (std::size_t index = 0; index < game.panes.size(); ++index) {
      const auto drawing = load(params, core, game, kDrawings.at(index), game.panes[index].drawing);
      const Layout::Place& place = layout.places[index];
      const VideoView::Area pane{place.x, place.y, place.width, place.height};
      panes_ = index == 0 ? pane : both(panes_, pane);
      const std::string_view svg(reinterpret_cast<const char*>(drawing.data()), drawing.size());
      if (game.socket == Socket::None) {
        glass_.add_pane(svg, place.x, place.y, place.width, place.height, kPaper, segment_of);
      } else { // whose figures let the lamp's light through
        glass_.add_lit_pane(svg, place.x, place.y, place.width, place.height, {}, segment_of);
      }
    }
    if (game.socket == Socket::None) {
      hang_scenery(params, game, layout);
    }
    for (std::uint32_t at = 0; at < game.program.size; ++at) {
      listing_.push_back(cpu_.peek_rom(static_cast<std::uint16_t>(debug_.order().address(at))));
    }
    program_domain_.rebind(std::span(listing_));
    add_domain(ram_domain_);
    add_domain(display_domain_);
    add_domain(program_domain_);
    offer_debugger(debug_);
    offer<OnScreenKeyboard>(*this);
    put_settings(params.settings);
    cpu_.power_on();
    glass_.draw(response_.darkness());
    lit_.resize(game.lamp || game.socket != Socket::None ? glass_.picture().size() : 0);
  }

  void power_on() override {
    response_.clear();
    driven_.fill(0);
    strobes_ = 0;
    outputs_ = 0;
    console_.power_on();
    cpu_.power_on();
  }
  // The hole marked ACL, for a pointed thing.
  void reset_line() override { cpu_.reset(); }

  void sample(const InputFrame& input) {
    lines_.fill(0);
    if (game_.socket != Socket::None) {
      unsigned pressed = 0;
      for (std::size_t index = 0; index < buttons_.size(); ++index) {
        pressed |= input.pressed(buttons_[index]) ? 1U << index : 0U;
      }
      console_.set_buttons(static_cast<std::uint16_t>(pressed));
      return;
    }
    for (std::size_t index = 0; index < buttons_.size(); ++index) {
      if (input.pressed(buttons_[index])) {
        lines_[static_cast<std::size_t>(game_.keys[index].line)] |= static_cast<std::uint8_t>(game_.keys[index].bits);
      }
    }
  }
  [[nodiscard]] bool read_pin(int pin) {
    const Key* key = pins_[static_cast<std::size_t>(pin - Key::kBa)];
    if (key == nullptr) {
      return !game_.pins_low;
    }
    polled_ = true;
    return (lines_[static_cast<std::size_t>(pin)] != 0) != key->pulls_low;
  }

  // A cartridge's outputs, on their way to the console.
  void drive_console() {
    const bool simple = game_.socket == Socket::Simple;
    const bool clock = (strobes_ & 2) != 0;
    polled_ = polled_ || clock;
    console_.load(((simple ? outputs_ >> 1 : strobes_) & 1) != 0);
    console_.clock(clock);
    console_.set_lamp(((simple ? strobes_ : strobes_ >> 3) & 1) != 0);
    speaker_ = (simple ? outputs_ : outputs_ | strobes_ >> 2) & 1;
    play();
  }

  void drive(std::size_t segment, bool on) {
    driven_[segment] = on ? 1 : 0;
    response_.update(segment, on);
  }
  void drive_segments() {
    if (game_.chip == Sm510Model::Sm5a) {
      for (std::size_t output = 0; output < Cpu::kOutputs; ++output) {
        for (std::size_t backplane = 0; backplane < 2; ++backplane) {
          const unsigned on = cpu_.segments_o(output, static_cast<int>(backplane));
          for (std::size_t segment = 0; segment < 4; ++segment) {
            drive(segment_number(output, segment, backplane), (on >> segment & 1) != 0);
          }
        }
      }
      return;
    }
    static constexpr std::array<char, 4> kGroups = {'a', 'b', 's', 'c'};
    for (std::size_t group = 0; group < kGroups.size(); ++group) {
      for (std::size_t backplane = 0; backplane < 4; ++backplane) {
        const unsigned on = cpu_.segments(kGroups[group], static_cast<int>(backplane));
        for (std::size_t segment = 0; segment < 16; ++segment) {
          drive(segment_number(group, segment, backplane), (on >> segment & 1) != 0);
        }
      }
    }
  }

  void play() {
    // with two outputs, the resistor of S1 is a third of R1's
    const int parts = game_.two_sounds ? speaker_ : speaker_ * 3;
    const int wanted = kLoudest * volume_ / 100 * parts / 3;
    if (wanted != heard_) {
      synth_.add_delta(sound_time(), wanted - heard_, wanted - heard_);
      heard_ = wanted;
    }
  }

  // The lamp behind the display.
  void light() {
    if (game_.socket != Socket::None) {
      lit_shown_ = true;
      light_rzone();
      return;
    }
    lit_shown_ = lamp_on_;
    if (lamp_on_) {
      std::ranges::transform(glass_.picture(), lit_.begin(), [](std::uint32_t pixel) {
        return (pixel & 0xFF0000FFu) | (pixel >> 1 & 0x007F7F00u); // red: half the green and the blue
      });
    }
  }

  // The glass has white figures on black here. Two consoles show it to one eye in a mirror, by a red lamp; the third
  // has its filter the other way round and is seen by daylight as well.
  void light_rzone() {
    constexpr std::uint32_t kOpaque = 0xFF000000;
    constexpr int kUnlit = 12; // parts of 100
    const bool lit = console_.lit();
    std::array<std::uint32_t, 256> colours{};
    for (std::uint32_t value = 0; value < colours.size(); ++value) {
      if (inverted_) {
        constexpr std::array<std::uint32_t, 3> kLight = {214, 206, 186}, kDark = {28, 26, 34};
        std::uint32_t colour = 0;
        for (std::size_t part = 0; part < kLight.size(); ++part) {
          const std::uint32_t mixed = (kLight[part] * (255 - value) + kDark[part] * value) / 255;
          colour = colour << 8 | (lit ? mixed : mixed * 4 / 5);
        }
        colours[value] = kOpaque | colour;
      } else {
        const std::uint32_t red = lit ? value : value * kUnlit / 100;
        colours[value] = kOpaque | red << 16 | red / 12 << 8 | red / 16;
      }
    }
    std::ranges::transform(glass_.picture(), lit_.begin(), [&](std::uint32_t pixel) { return colours[pixel & 0xFF]; });
  }

  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"handheld"}; }
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override {
    constexpr std::size_t kInRow = 6;
    std::vector<KeyboardRow> rows;
    for (std::size_t index = 0; index < game_.keys.size(); ++index) {
      if (index % kInRow == 0) {
        rows.emplace_back();
      }
      KeyCap cap;
      cap.control = std::string(game_.keys[index].control);
      cap.label = game_.keys[index].label.empty() ? cap.control : std::string(game_.keys[index].label);
      cap.width = 1.8f;
      rows.back().keys.push_back(std::move(cap));
    }
    return rows;
  }

  const Game& game_;
  devices::LcdGlass glass_;
  VideoView::Area panes_{};   // the glass without its rim
  VideoView::Area seen_{};    // with a printed background: what the case leaves open
  bool scenery_shown_ = true; // a cosmetic setting
  devices::LcdResponse response_;
  std::array<std::uint8_t, kSegments> driven_{}; // which segments have a voltage across them
  std::vector<std::size_t> buttons_;
  std::array<const Key*, 2> pins_{}; // the button on BA, and on B
  std::array<std::uint8_t, kLines> lines_{};
  std::uint8_t strobes_ = 0;
  std::uint8_t periods_ = 0;
  int speaker_ = 0;          // R1, and S1 in bit 1 where it hangs on both
  std::uint8_t outputs_ = 0; // R, of the R-Zone's cartridges
  RzoneConsole console_;
  bool inverted_ = false;
  bool lamp_on_ = false;
  bool lit_shown_ = false;         // the last picture was with the lamp (not state)
  std::vector<std::uint32_t> lit_; // that picture
  std::size_t last_line_ = 0;      // of the buttons
  int volume_ = 0;
  int heard_ = 0;
  Cpu cpu_;
  Sm510Debug<Cpu> debug_;
  std::vector<std::uint8_t> listing_; // the program in the debugger's order
  ByteSpanDomain ram_domain_;
  ByteSpanDomain display_domain_;
  ByteSpanDomain program_domain_;
};

// ---- the factory ----

[[nodiscard]] std::string_view chip_name(Sm510Model chip) {
  switch (chip) {
  case Sm510Model::Sm5a:
    return "Sharp SM5A";
  case Sm510Model::Sm510:
    return "Sharp SM510";
  case Sm510Model::Sm511:
    return "Sharp SM511";
  case Sm510Model::Sm512:
    break;
  }
  return "Sharp SM512";
}

// A core of games out of a table.
class LcdFactory final : public CoreFactory {
public:
  LcdFactory(CoreInfo info, std::span<const Game> games, const SettingsSchema& settings = machine_settings())
      : info_(std::move(info)), games_(games), settings_(settings) {
    std::vector<SettingOption> options;
    for (const Game& game : games_) {
      std::string origin(game.maker);
      if (game.year != 0) {
        origin += (origin.empty() ? "" : ", ") + std::to_string(game.year);
      }
      options.push_back({std::string(game.id), std::string(game.name) + " (" + origin + ")"});
      const bool sm5a = game.chip == Sm510Model::Sm5a;
      parts_.push_back({game.id, chip_name(game.chip),
                        game.panes.size() == 3   ? "three liquid crystal displays"
                        : game.panes.size() == 2 ? "two liquid crystal displays"
                                                 : "liquid crystal display",
                        game.melody.size != 0 ? "melody generator, 1-bit" : "1-bit",
                        sm5a ? "65 nibbles" : "128 nibbles",
                        game.socket == Socket::None ? "built in" : "in the cartridge, with its processor and display"});
      if (game.socket == Socket::None) {
        ArtworkItem scenery{lcdgames::artwork_name(game), std::string(game.name), std::string(game.id), {}, {},
                            "The printed background"};
        if (game.program.label.find('-') != std::string_view::npos) { // the game's own number
          scenery.names.emplace_back(game.program.label);
        }
        artwork_.push_back(std::move(scenery));
      }
      declare(game, kProgram, "program", game.program);
      if (game.melody.size != 0) {
        declare(game, kMelody, "melody", game.melody);
      }
      for (std::size_t pane = 0; pane < game.panes.size(); ++pane) {
        const bool first = pane == 0;
        const bool last = pane + 1 == game.panes.size();
        const char* which = first && last       ? ""
                            : !first && !last   ? "middle "
                            : game.side_by_side ? (first ? "left " : "right ")
                                                : (first ? "upper " : "lower ");
        declare(game, kDrawings.at(pane), "drawing of the " + std::string(which) + "display", game.panes[pane].drawing);
      }
    }
    sync_.add_enum("model", "Game", "The game: each is a machine of its own, with the same kind of processor.",
                   std::string(games_.front().id), std::move(options));
  }

  const CoreInfo& info() const override { return info_; }
  bool flat_screen(std::string_view /*model*/) const override { return true; }
  std::span<const ModelParts> parts() const override { return parts_; }
  const SettingsSchema& sync_schema() const override { return sync_; }
  const SettingsSchema& settings_schema() const override { return settings_; }
  std::span<const FirmwareRequirement> firmware() const override { return firmware_; }
  std::span<const ArtworkItem> artwork() const override { return artwork_; }

  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> bindings{{"Reset", "Backspace"}};
    for (const Game& game : games_) {
      for (const Key& key : game.keys) {
        const auto found = std::ranges::find(kBindings, key.control, &Binding::control);
        if (found != std::end(kBindings)) {
          bindings.emplace(key.control, found->host);
        }
      }
    }
    return bindings;
  }

  std::vector<MachinePreset> presets() const override { return model_presets(sync_, "model", ""); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    const std::string& model = params.sync_settings.get_string("model");
    const auto game = std::ranges::find(games_, model, &Game::id);
    if (game == games_.end()) {
      throw std::runtime_error("There is no such game: " + model);
    }
    return std::make_unique<LcdMachine>(info_.id, *game, params);
  }

private:
  void declare(const Game& game, std::string_view part, const std::string& what, const lcdgames::File& file) {
    FirmwareRequirement needed;
    needed.id = firmware_name(info_.id, game, part);
    needed.description = std::string(game.name) + ": " + what;
    needed.required = &game == &games_.front(); // the game that the start screen offers first
    needed.known_dumps.push_back(
        {std::string(file.sha1), file.size, std::string(file.label), KnownDump::Status::Ideal});
    if (!file.older_sha1.empty()) {
      needed.known_dumps.push_back({std::string(file.older_sha1), file.size, std::string(file.label) + ", older dump",
                                    KnownDump::Status::Acceptable});
    }
    firmware_.push_back(std::move(needed));
  }

  CoreInfo info_;
  std::span<const Game> games_;
  const SettingsSchema& settings_;
  std::vector<ModelParts> parts_;
  SettingsSchema sync_;
  std::vector<FirmwareRequirement> firmware_;
  std::vector<ArtworkItem> artwork_;
};

} // namespace

const emu::CoreFactory& gamewatch_factory() {
  static const LcdFactory kFactory({"gamewatch", "", "Nintendo Game & Watch", "Nintendo Game & Watch",
                                    "Vitrine contributors",
                                    "Nintendo's pocket games with a liquid crystal display, from Ball to Mario the "
                                    "Juggler, and the three of the Micro Vs. System.",
                                    "Nintendo", 1980},
                                   lcdgames::nintendo_games());
  return kFactory;
}

const emu::CoreFactory& lcdgames_factory() {
  static const LcdFactory kFactory({"lcdgames", "", "LCD handheld games", "Konami, Tiger and other LCD games",
                                    "Vitrine contributors",
                                    "Pocket games with a liquid crystal display by Konami, Tiger Electronics, "
                                    "Elektronika, Tronica and VTech, from Space Rescue to Space Jam.",
                                    "Sharp", 1982},
                                   lcdgames::other_games());
  return kFactory;
}

const emu::CoreFactory& rzone_factory() {
  static const LcdFactory kFactory(
      {"rzone", "", "R-Zone", "Tiger R-Zone", "hap (MAME); Vitrine contributors",
       "Tiger's console of 1995 to wear on the head, with a red picture in a mirror before "
       "one eye, and its later handhelds. Each cartridge has its own processor and "
       "display.",
       "Tiger", 1995},
      lcdgames::rzone_games(), rzone_settings());
  return kFactory;
}

} // namespace vitrine::cores
