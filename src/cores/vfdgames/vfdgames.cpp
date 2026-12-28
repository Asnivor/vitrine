// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/vfdgames/vfdgames.h"

#include "cores/shared/machine_base.h"
#include "cores/shared/melps4_debug.h"
#include "cores/shared/ucom4_debug.h"
#include "cores/vfdgames/cop_sound.h"
#include "cores/vfdgames/debug.h"
#include "cores/vfdgames/games.h"
#include "cores/vfdgames/pair_match.h"
#include "cores/vfdgames/pins.h"
#include "cores/vfdgames/vfd_meter.h"
#include "devices/cpu/hmcs40/hmcs40.h"
#include "devices/cpu/melps4/melps4.h"
#include "devices/cpu/ucom4/ucom4.h"
#include "devices/video/lcd_glass/lcd_glass.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace emu;
using vfdgames::Chip;
using vfdgames::Family;
using vfdgames::Game;
using vfdgames::Key;
using vfdgames::Switch;
using vfdgames::VfdMeter;

constexpr std::string_view kFirstGame = "cpacman"; // the one that the start screen offers first

// All the games, by maker and year.
[[nodiscard]] const std::vector<const Game*>& games() {
  static const std::vector<const Game*> kGames = [] {
    std::vector<const Game*> all;
    for (const auto part : {vfdgames::hmcs40_games(), vfdgames::ucom4_games(), vfdgames::melps4_games()}) {
      for (const Game& game : part) {
        all.push_back(&game);
      }
    }
    std::ranges::stable_sort(all, [](const Game* one, const Game* other) {
      return one->maker != other->maker ? one->maker < other->maker : one->year < other->year;
    });
    return all;
  }();
  return kGames;
}

// ---- the firmware ----

[[nodiscard]] std::string program_name(const Game& game) { return "vfdgames." + std::string(game.id); }
[[nodiscard]] std::string drawing_name(const Game& game) { return program_name(game) + ".display"; }
[[nodiscard]] std::string sound_program_name(const Game& game) { return program_name(game) + ".sound"; }
[[nodiscard]] bool has_sound_program(const Game& game) { return game.sound_program.size != 0; }
[[nodiscard]] bool has_cop(const Game& game) { return game.cop_clock_hz != 0; }

[[nodiscard]] std::vector<std::uint8_t> load(const CoreCreateParams& params, const Game& game, const std::string& name,
                                             const vfdgames::File& file) {
  auto bytes = params.firmware ? params.firmware(name) : std::nullopt;
  if (!bytes) {
    throw std::runtime_error(std::string(game.name) + " needs its firmware: " + std::string(file.label));
  }
  return std::move(*bytes);
}

// The drawing of the display: a file, or ours.
[[nodiscard]] std::string load_drawing(const CoreCreateParams& params, const Game& game) {
  if (game.drawing.size == 0) {
    return vfdgames::pair_match_drawing();
  }
  const auto bytes = load(params, game, drawing_name(game), game.drawing);
  return std::string(bytes.begin(), bytes.end());
}

// ---- the picture ----

constexpr int kMargin = 16; // round the display
constexpr devices::LcdGlass::Colour kFrame{38, 40, 44};
constexpr devices::LcdGlass::Colour kGlass{12, 14, 16};

struct Size {
  int width = 0;
  int height = 0;
};
// As large as fits in 1280 by 720.
[[nodiscard]] Size display_size(const Game& game) {
  constexpr int kWidth = 1280;
  constexpr int kHeight = 720;
  if (game.width * kHeight > game.height * kWidth) {
    return {kWidth, kWidth * game.height / game.width};
  }
  return {kHeight * game.width / game.height, kHeight};
}

// The number of the segment whose shapes have the title "grid.plate", or "grid.a" for what lights with its grid; or -1.
[[nodiscard]] int segment_of(std::string_view title) {
  const std::size_t point = title.find('.');
  if (point == std::string_view::npos) {
    return -1;
  }
  const auto number = [](std::string_view digits) -> int {
    if (digits.empty() || digits.size() > 2) {
      return -1;
    }
    int value = 0;
    for (const char c : digits) {
      if (c < '0' || c > '9') {
        return -1;
      }
      value = value * 10 + (c - '0');
    }
    return value;
  };
  constexpr int kPlates = static_cast<int>(VfdMeter::kPlates);
  constexpr int kAlways = static_cast<int>(VfdMeter::kAlways);
  const std::string_view name = title.substr(point + 1);
  const int grid = number(title.substr(0, point));
  const int plate = name == "a" ? kAlways : number(name);
  if (grid < 0 || grid > 15 || plate < 0 || plate > kAlways) {
    return -1;
  }
  return grid * kPlates + plate;
}

// ---- the controls ----

struct Binding {
  std::string_view control;
  std::string_view host;
};
constexpr Binding kBindings[] = {
    {"P1 Up", "Up, Pad1 Up, Pad1 LStickUp"},
    {"P1 Down", "Down, Pad1 Down, Pad1 LStickDown"},
    {"P1 Left", "Left, Pad1 Left, Pad1 LStickLeft"},
    {"P1 Right", "Right, Pad1 Right, Pad1 LStickRight"},
    {"P1 Button", "Space, Pad1 A"},
    {"P1 Button 2", "X, Pad1 B"},
    {"Thrust", "C, Right, Pad1 Right, Pad1 X"},
    {"Reverse", "Z, Left, Pad1 Left, Pad1 Y"},
    {"Inviso", "V, Pad1 LT"},
    {"P2 Up", "W, Pad2 Up, Pad2 LStickUp"},
    {"P2 Down", "S, Pad2 Down, Pad2 LStickDown"},
    {"P2 Left", "A, Pad2 Left, Pad2 LStickLeft"},
    {"P2 Right", "D, Pad2 Right, Pad2 LStickRight"},
    {"P2 Button", "Q, Pad2 A"},
    {"Start", "Return, Pad1 Start"},
    {"Select", "Tab, Pad1 Back"},
    {"Skill Switch", "3, Pad1 LB"},
    {"Players Switch", "4, Pad1 RB"},
    // a stick for each hand
    {"P1 Left Up", "Q, Pad1 Up, Pad1 LStickUp"},
    {"P1 Left Down", "A, Pad1 Down, Pad1 LStickDown"},
    {"P1 Left Left", "Left, Pad1 Left, Pad1 LStickLeft"},
    {"P1 Right Up", "P, Pad1 Y, Pad1 RStickUp"},
    {"P1 Right Down", "L, Pad1 A, Pad1 RStickDown"},
    {"P1 Right Right", "Right, Pad1 B, Pad1 RStickRight"},
    // football
    {"Formation A", "Z, Pad1 Left"},
    {"Formation B", "X, Pad1 Y"},
    {"Formation C", "C, Pad1 Right"},
    {"Pass", "V, Pad1 B"},
    // basketball
    {"Dribble Low", "Z, Pad1 A"},
    {"Dribble Medium", "X, Pad1 X"},
    {"Dribble High", "C, Pad1 Y"},
    {"Shoot", "Space, Pad1 B"},
    // the fighters: where the arm or the beam goes, and how the man stands
    {"P1 High", "U, Pad1 Y"},
    {"P1 Medium", "J, Pad1 B"},
    {"P1 Low", "M, Pad1 A"},
    {"P1 Stand", "K, Pad1 Left, Pad1 Right"},
    {"P1 Jump", "I, Pad1 Up"},
    {"P1 Duck", "L, Pad1 Down"},
    {"P2 High", "W, Pad2 Y"},
    {"P2 Medium", "S, Pad2 B"},
    {"P2 Low", "X, Pad2 A"},
    {"P2 Stand", "A, Pad2 Left, Pad2 Right"},
    {"P2 Jump", "Q, Pad2 Up"},
    {"P2 Duck", "Z, Pad2 Down"},
    // tennis: the places on each half of the court
    {"P1 Serve", "Space, Pad1 Start"},
    {"P1 Place 1", "O, Pad1 LT"},
    {"P1 Place 2", "I, Pad1 Y"},
    {"P1 Place 3", "U, Pad1 X"},
    {"P1 Place 4", "L, Pad1 RT"},
    {"P1 Place 5", "K, Pad1 B"},
    {"P1 Place 6", "J, Pad1 A"},
    {"P2 Serve", "Tab, Pad2 Start"},
    {"P2 Place 1", "Q, Pad2 RB"},
    {"P2 Place 2", "W, Pad2 Y"},
    {"P2 Place 3", "E, Pad2 X"},
    {"P2 Place 4", "A, Pad2 RT"},
    {"P2 Place 5", "S, Pad2 B"},
    {"P2 Place 6", "D, Pad2 A"},
    // baseball: a pad of figures for each side
    {"P1 Key 1", "1, Keypad 7, Pad1 LB"},
    {"P1 Key 2", "2, Keypad 8, Pad1 Up"},
    {"P1 Key 3", "3, Keypad 9, Pad1 RB"},
    {"P1 Key 4", "Q, Keypad 4, Pad1 Left"},
    {"P1 Key 5", "W, Keypad 5, Pad1 Start"},
    {"P1 Key 6", "E, Keypad 6, Pad1 Right"},
    {"P1 Key 7", "A, Keypad 1, Pad1 X"},
    {"P1 Key 8", "S, Keypad 2, Pad1 A"},
    {"P1 Key 9", "D, Keypad 3, Pad1 B"},
    {"P1 Key 0", "X, Keypad 0, Pad1 Down"},
    {"P1 Clear", "Z, Keypad ., Pad1 Back"},
    {"P1 Enter", "C, Keypad Enter, Pad1 Y"},
    {"P2 Key 1", "6, Pad2 LB"},
    {"P2 Key 2", "7, Pad2 Up"},
    {"P2 Key 3", "8, Pad2 RB"},
    {"P2 Key 4", "Y, Pad2 Left"},
    {"P2 Key 5", "U, Pad2 Start"},
    {"P2 Key 6", "I, Pad2 Right"},
    {"P2 Key 7", "H, Pad2 X"},
    {"P2 Key 8", "J, Pad2 A"},
    {"P2 Key 9", "K, Pad2 B"},
    {"P2 Key 0", "M, Pad2 Down"},
    {"P2 Clear", "N, Pad2 Back"},
    {"P2 Enter", "L, Pad2 Y"},
    {"Score", "R, Pad1 LT"},
    {"Inning", "T, Pad1 RT"},
};

const SettingsSchema& machine_settings() {
  static const SettingsSchema kSettings = [] {
    SettingsSchema schema;
    schema.add_int("volume", "Sound volume", "The game's loudspeaker.", 40, 0, 100);
    schema.add_int("ghost", "Unlit segments",
                   "How much the figures that are off can be seen, in percent. In a bright room a real display shows "
                   "them faintly.",
                   3, 0, 40);
    return schema;
  }();
  return kSettings;
}

// ---- the machine ----

template <Family kFamily>
class VfdMachine final : public MachineBase, private OnScreenKeyboard {
public:
  VfdMachine(const Game& game, const CoreCreateParams& params) : VfdMachine(game, params, display_size(game)) {}

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    sample(input);
    begin_frame(input);
    if ((direct_ >> vfdgames::kReset & 1) != 0) { // held in its reset for the frame
      cpu_.reset();
      advance_clock(frame_cycles_ - frame_cycle_);
    }
    while (frame_cycle_ < frame_cycles_) {
      cpu_.step();
    }
    meter_.end_frame(clock_, frame_cycles_);
    show_domain();
    if (flags.render_video) {
      draw();
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {glass_.picture().data(), glass_.width(), glass_.height(), glass_.width(), glass_.width(), glass_.height()};
  }
  void put_settings(const SettingsValues& settings) override {
    volume_ = static_cast<int>(settings.get_int("volume"));
    glass_.set_ghost(static_cast<std::uint8_t>(settings.get_int("ghost") * 255 / 100));
    play();
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    cpu_.sync_state(archive);
    archive.section("fluorescent game", 1, [&] {
      archive.sync_array("outputs", std::span(wiring_.values()));
      archive.sync("switch_plates", switch_plates_);
      archive.sync("direct", direct_);
      archive.sync_array("lines", std::span(lines_));
      archive.sync("strobes", strobes_);
      archive.sync("speaker", speaker_);
      archive.sync("heard", heard_);
      archive.sync("sound_left", sound_left_);
      archive.sync("fading_since", fading_since_);
      archive.sync("cycles", cycles_);
      archive.sync_array("switch_held", std::span(switch_held_));
      archive.sync_array("stand", std::span(stand_));
      archive.sync_array("shown", std::span(shown_));
    });
    for (std::size_t index = 0; index < game_.switches.size(); ++index) {
      stand_[index] = static_cast<std::uint8_t>(stand_[index] % game_.switches[index].positions.size());
    }
    meter_.sync_state(archive);
    if (sound_) {
      sound_->sync_state(archive);
    }
    if (cop_) {
      cop_->sync_state(archive);
    }
  }

  // ---- the chip's pins ----
  void instruction_start(std::uint16_t address) { debug_.instruction(debug_.place(address), false); }
  [[nodiscard]] std::uint8_t read_r(int port) { return read_port(port); }
  [[nodiscard]] std::uint8_t read_port(int port) {
    polled_ = polled_ || !sound_ || port != kReply;
    return static_cast<std::uint8_t>(inputs() >> (4 * port) & 0xF);
  }
  [[nodiscard]] std::uint16_t read_d() {
    polled_ = true;
    return static_cast<std::uint16_t>(inputs() >> vfdgames::kFirstD & 0xFFFF);
  }
  void write_r(int port, std::uint8_t lines) { write_port(port, lines); }
  void write_port(int port, std::uint8_t lines) {
    wiring_.put(static_cast<std::size_t>(port), lines);
    outputs_changed();
  }
  void write_d(std::uint16_t lines) {
    for (std::size_t group = 0; group < 4; ++group) {
      wiring_.put(vfdgames::kFirstD / 4 + group, static_cast<std::uint8_t>(lines >> (4 * group) & 0xF));
    }
    outputs_changed();
  }
  void tick() {
    advance_clock(cycles_);
    if (sound_ && sound_->run()) {
      tell_interrupts();
      put_speaker(sound_->speaker());
    }
    if (cop_ && cop_->run(cycles_, game_.clock_hz)) {
      tell_interrupts();
      put_speaker(cop_->speaker());
    }
    if (fading_pin_ != vfdgames::kNoPin) {
      fade();
    }
  }

private:
  static constexpr bool kHitachi = kFamily == Family::Hitachi;
  static constexpr bool kMitsubishi = kFamily == Family::Mitsubishi;
  using Cpu =
      std::conditional_t<kHitachi, devices::Hmcs40<VfdMachine>,
                         std::conditional_t<kMitsubishi, devices::Melps4<VfdMachine>, devices::Ucom4<VfdMachine>>>;
  using Debug = std::conditional_t<kHitachi, vfdgames::Hmcs40Debug<Cpu>,
                                   std::conditional_t<kMitsubishi, Melps4Debug<Cpu>, Ucom4Debug<Cpu>>>;
  static constexpr int kFramesASecond = 60; // the machine has none of its own
  static constexpr int kLoudest = 12000;
  static constexpr int kFullSound = 0x10000;
  static constexpr std::size_t kLines = 8;
  static constexpr std::size_t kMostSwitches = 2;
  static constexpr std::size_t kBytesAGrid = 4; // in the memory domain "Display"
  // Between Pair Match's processors: a port each way, and two pins.
  static constexpr int kReply = 5;
  static constexpr int kSoundReset = vfdgames::kFirstD + 7;
  static constexpr int kSoundStart = vfdgames::kFirstD + 9;

  VfdMachine(const Game& game, const CoreCreateParams& params, const Size& size)
      : MachineBase(std::string(game.name), game.clock_hz, game.clock_hz / kFramesASecond), game_(game),
        message_(params.message), glass_(size.width + 2 * kMargin, size.height + 2 * kMargin, kFrame),
        wiring_(game.grids, game.plates, game.strobes, game.speaker, kFamily, game.plates_too),
        meter_(wiring_.grid_count(), static_cast<int>(wiring_.grid_count()) * 2 * game.boost), cycles_(game.cycles),
        sound_(has_sound_program(game) && !has_cop(game)
                   ? std::make_unique<vfdgames::SoundProcessor>(
                         load(params, game, sound_program_name(game), game.sound_program))
                   : nullptr),
        cop_(has_cop(game) ? std::make_unique<vfdgames::CopSound>(
                                 load(params, game, sound_program_name(game), game.sound_program), game.cop_clock_hz,
                                 game.cop_loudness)
                           : nullptr),
        cpu_(make_cpu(*this, game, load(params, game, program_name(game), game.program))), debug_(cpu_, clock_),
        shown_(wiring_.grid_count() * kBytesAGrid), listing_(debug_.listing()), ram_domain_("RAM", cpu_.ram()),
        display_domain_("Display", std::span(shown_), false), program_domain_("Program", std::span(listing_), false) {
    for (const Key& key : game.keys) {
      buttons_.push_back(controller_.add_button(std::string(key.control), "Game"));
      contacts_.push_back(vfdgames::pin_mask(key.pins, kFamily));
      key_pins_ |= contacts_.back();
    }
    for (const Switch& item : game.switches) {
      switches_.push_back(controller_.add_button(std::string(item.control), "Game"));
      for (const Switch::Position& position : item.positions) {
        key_pins_ |= vfdgames::pin_mask(position.pins, kFamily);
      }
    }
    add_power_buttons();
    centre_ = vfdgames::pin_mask(game.centre, kFamily);
    if (!game.fading.empty()) {
      fading_pin_ = vfdgames::read_pins(game.fading, kFamily).front();
    }
    for (std::size_t level = 0; level < seen_.size(); ++level) { // the eye makes much of a little light
      seen_[level] = static_cast<std::uint8_t>(std::lround(255.0 * std::pow(static_cast<double>(level) / 255.0, 0.6)));
    }
    glass_.add_lit_pane(load_drawing(params, game), kMargin, kMargin, size.width, size.height, kGlass, segment_of);
    add_domain(ram_domain_);
    add_domain(display_domain_);
    add_domain(program_domain_);
    if (sound_) {
      sound_ram_domain_.emplace("Sound RAM", sound_->ram());
      add_domain(*sound_ram_domain_);
    }
    if (cop_) {
      sound_ram_domain_.emplace("Sound RAM", cop_->ram());
      add_domain(*sound_ram_domain_);
    }
    offer_debugger(debug_);
    offer<OnScreenKeyboard>(*this);
    put_settings(params.settings);
    close_contacts();
    switch_on();
    draw();
  }

  [[nodiscard]] static Cpu make_cpu(VfdMachine& machine, const Game& game, std::vector<std::uint8_t> rom) {
    if constexpr (kHitachi) {
      const auto model = game.chip == Chip::Hd38750   ? devices::Hmcs40Model::Hmcs43
                         : game.chip == Chip::Hd38800 ? devices::Hmcs40Model::Hmcs44
                                                      : devices::Hmcs40Model::Hmcs45;
      return Cpu(machine, model, false, rom);
    } else if constexpr (kMitsubishi) {
      return Cpu(machine, rom);
    } else {
      const auto model = game.chip == Chip::D553 ? devices::Ucom4Model::D553 : devices::Ucom4Model::D552;
      return Cpu(machine, model, std::move(rom));
    }
  }

  void power_on() override {
    meter_.clear();
    std::ranges::fill(shown_, std::uint8_t{0});
    sound_left_ = kFullSound;
    switch_on();
    tell_interrupts();
  }
  void switch_on() {
    if (sound_) {
      sound_->power_on();
    }
    if (cop_) {
      cop_->power_on();
    }
    cpu_.power_on();
  }
  // The games have no reset but their switch.
  void reset_line() override { power_on(); }

  // ---- the buttons ----
  void sample(const InputFrame& input) {
    down_ = 0;
    for (std::size_t index = 0; index < buttons_.size(); ++index) {
      down_ |= input.pressed(buttons_[index]) ? std::uint32_t{1} << index : 0u;
    }
    for (std::size_t index = 0; index < switches_.size(); ++index) {
      const bool pressed = input.pressed(switches_[index]);
      if (pressed && !switch_held_[index]) {
        const Switch& item = game_.switches[index];
        stand_[index] = static_cast<std::uint8_t>((stand_[index] + std::size_t{1}) % item.positions.size());
        if (message_) {
          message_(std::string(item.name) + ": " + std::string(item.positions[stand_[index]].label));
        }
      }
      switch_held_[index] = pressed;
    }
    close_contacts();
    tell_interrupts();
    outputs_changed();
  }
  void close(int line, std::uint64_t pins) {
    (line == vfdgames::kDirect ? direct_ : lines_[static_cast<std::size_t>(line)]) |= pins;
  }
  void close_contacts() {
    direct_ = 0;
    lines_.fill(0);
    for (std::size_t index = 0; index < contacts_.size(); ++index) {
      if ((down_ >> index & 1) != 0) {
        close(game_.keys[index].line, contacts_[index]);
      }
    }
    switch_plates_ = 0;
    for (std::size_t index = 0; index < game_.switches.size(); ++index) {
      const Switch::Position& position = game_.switches[index].positions[stand_[index]];
      close(position.line, vfdgames::pin_mask(position.pins, kFamily));
      switch_plates_ |= position.plates;
      cycles_ = position.cycles != 0 ? position.cycles : cycles_;
    }
    if (centre_ != 0 && !stick_held()) {
      direct_ |= centre_;
    }
  }
  [[nodiscard]] bool stick_held() const {
    for (std::size_t index = 0; index < game_.keys.size(); ++index) {
      const std::string_view control = game_.keys[index].control;
      if ((down_ >> index & 1) != 0 && (control == "P1 Left" || control == "P1 Right")) {
        return true;
      }
    }
    return false;
  }
  // What the buttons put on the pins, by the lines that the program has set.
  [[nodiscard]] std::uint64_t inputs() const {
    std::uint64_t closed = direct_;
    for (std::uint32_t lines = strobes_; lines != 0; lines &= lines - 1) {
      closed |= lines_[static_cast<std::size_t>(std::countr_zero(lines))];
    }
    if (sound_) {
      closed |= std::uint64_t{sound_->reply()} << (4 * kReply) | std::uint64_t{sound_->ready() ? 1u : 0u}
                                                                     << vfdgames::kInt0;
    }
    if (cop_ && cop_->asks()) {
      closed |= std::uint64_t{1} << vfdgames::kInt0;
    }
    return game_.pulled_low ? ~closed & key_pins_ : closed;
  }
  void tell_interrupts() {
    const std::uint64_t pins = inputs();
    if constexpr (kHitachi) {
      cpu_.set_interrupt(0, (pins >> vfdgames::kInt0 & 1) != 0);
      cpu_.set_interrupt(1, (pins >> vfdgames::kInt1 & 1) != 0);
    } else {
      cpu_.set_interrupt((pins >> vfdgames::kInt0 & 1) != 0);
    }
  }

  // ---- the display and the sound ----
  void outputs_changed() {
    const vfdgames::Wiring::Lines lines = wiring_.lines();
    meter_.show(clock_, lines.grids, lines.plates | switch_plates_);
    if (lines.strobes != strobes_) {
      strobes_ = lines.strobes;
      polled_ = polled_ || strobes_ != 0;
      tell_interrupts();
    }
    if (fading_pin_ != vfdgames::kNoPin && wiring_.high(fading_pin_)) {
      sound_left_ = kFullSound;
      fading_since_ = clock_;
    }
    if (sound_) {
      sound_->put_order(wiring_.values()[static_cast<std::size_t>(kReply)]);
      sound_->put_control(wiring_.high(kSoundReset), wiring_.high(kSoundStart));
    }
    if (cop_) {
      cop_->put_order(wiring_.values()[0], wiring_.high(vfdgames::kFirstD));
    }
    put_speaker(sound_ ? sound_->speaker() : cop_ ? cop_->speaker() : lines.speaker);
  }
  void put_speaker(int speaker) {
    if (speaker != speaker_) {
      speaker_ = speaker;
      play();
    }
  }
  // After its pin has gone low the sound loses a fiftieth with each millisecond.
  void fade() {
    const int step = game_.clock_hz / 1000;
    if (sound_left_ != 0 && !wiring_.high(fading_pin_) && clock_ - fading_since_ >= step) {
      fading_since_ += step;
      sound_left_ = sound_left_ * 50 / 51;
      play();
    }
  }
  void play() {
    const std::int64_t loud = std::int64_t{kLoudest} * volume_ / 100 * sound_left_ / kFullSound;
    const int wanted = static_cast<int>(loud) * speaker_ / (cop_ ? vfdgames::CopSound::kFull : wiring_.loudest());
    if (wanted != heard_) {
      synth_.add_delta(sound_time(), wanted - heard_, wanted - heard_);
      heard_ = wanted;
    }
  }
  void draw() {
    brightness_.resize(meter_.levels().size());
    std::ranges::transform(meter_.levels(), brightness_.begin(), [&](std::uint8_t level) { return seen_[level]; });
    glass_.draw(brightness_);
  }
  // The memory domain "Display": a bit for each plate, of those that can be seen.
  void show_domain() {
    constexpr std::uint8_t kSeen = 32;
    const auto levels = meter_.levels();
    for (std::size_t at = 0; at < shown_.size(); ++at) {
      const std::size_t first = at / kBytesAGrid * VfdMeter::kPlates + at % kBytesAGrid * 8;
      unsigned bits = 0;
      for (std::size_t bit = 0; bit < 8; ++bit) {
        bits |= levels[first + bit] >= kSeen ? 1u << bit : 0u;
      }
      shown_[at] = static_cast<std::uint8_t>(bits);
    }
  }

  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"handheld"}; }
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override {
    constexpr std::size_t kInRow = 6;
    std::vector<KeyboardRow> rows;
    std::size_t placed = 0;
    const auto add = [&](std::string_view control, std::string_view label) {
      if (placed++ % kInRow == 0) {
        rows.emplace_back();
      }
      KeyCap cap;
      cap.control = std::string(control);
      cap.label = std::string(label.empty() ? control : label);
      cap.width = 1.8f;
      rows.back().keys.push_back(std::move(cap));
    };
    for (const Key& key : game_.keys) {
      add(key.control, key.label);
    }
    for (const Switch& item : game_.switches) {
      add(item.control, item.name);
    }
    return rows;
  }

  const Game& game_;
  MessageSink message_;
  devices::LcdGlass glass_;
  vfdgames::Wiring wiring_;
  VfdMeter meter_;
  std::array<std::uint8_t, 256> seen_{}; // how bright a segment looks, by its level
  std::vector<std::uint8_t> brightness_;
  std::vector<std::size_t> buttons_;
  std::vector<std::uint64_t> contacts_; // the pins of each button
  std::vector<std::size_t> switches_;
  std::array<bool, kMostSwitches> switch_held_{};
  std::array<std::uint8_t, kMostSwitches> stand_{};
  std::uint32_t down_ = 0;
  std::uint32_t switch_plates_ = 0; // that the switches connect to the supply
  std::uint64_t key_pins_ = 0;
  std::uint64_t centre_ = 0;
  std::uint64_t direct_ = 0;
  std::array<std::uint64_t, kLines> lines_{};
  std::uint32_t strobes_ = 0;
  int cycles_; // of the clock to an instruction
  int fading_pin_ = vfdgames::kNoPin;
  int sound_left_ = kFullSound;
  std::int64_t fading_since_ = 0;
  int speaker_ = 0;
  int volume_ = 0;
  int heard_ = 0;
  std::unique_ptr<vfdgames::SoundProcessor> sound_; // Pair Match's
  std::unique_ptr<vfdgames::CopSound> cop_;
  Cpu cpu_;
  Debug debug_;
  std::vector<std::uint8_t> shown_;
  std::vector<std::uint8_t> listing_;
  ByteSpanDomain ram_domain_;
  ByteSpanDomain display_domain_;
  ByteSpanDomain program_domain_;
  std::optional<ByteSpanDomain> sound_ram_domain_;
};

// ---- the factory ----

[[nodiscard]] ModelParts parts_of(const Game& game) {
  const auto made_of = [&](std::string_view processor, std::string_view memory) {
    return ModelParts{game.id, processor, "vacuum fluorescent display", "1-bit", memory, "built in"};
  };
  switch (game.chip) {
  case Chip::Hd38750:
    return made_of("Hitachi HD38750 (HMCS43)", "80 nibbles");
  case Chip::Hd38800:
    return made_of("Hitachi HD38800 (HMCS44)", "160 nibbles");
  case Chip::Hd38820:
    return has_cop(game)             ? made_of("Hitachi HD38820 (HMCS45), COP411L", "160 and 32 nibbles")
           : has_sound_program(game) ? made_of("2 x Hitachi HD38820 (HMCS45)", "2 x 160 nibbles")
                                     : made_of("Hitachi HD38820 (HMCS45)", "160 nibbles");
  case Chip::D553:
    return made_of("NEC uPD553 (uCOM-43)", "96 nibbles");
  case Chip::M58846:
    return made_of("Mitsubishi M58846 (MELPS 4)", "128 nibbles");
  case Chip::D552:
    break;
  }
  return made_of("NEC uPD552 (uCOM-44)", "64 nibbles");
}

class VfdFactory final : public CoreFactory {
public:
  VfdFactory() {
    std::vector<SettingOption> options;
    for (const Game* game : games()) {
      options.push_back({std::string(game->id), std::string(game->name) + " (" + std::string(game->maker) + ", " +
                                                    std::to_string(game->year) + ")"});
      parts_.push_back(parts_of(*game));
      declare(*game, program_name(*game), "program", game->program);
      if (game->second_program.size != 0) {
        const vfdgames::File& other = game->second_program;
        firmware_.back().known_dumps.push_back(
            {std::string(other.sha1), other.size, std::string(other.label), KnownDump::Status::Acceptable});
      }
      if (has_sound_program(*game)) {
        declare(*game, sound_program_name(*game), "the sound processor's program", game->sound_program);
      }
      if (game->drawing.size != 0) {
        declare(*game, drawing_name(*game), "drawing of the display", game->drawing);
      }
    }
    sync_.add_enum("model", "Game", "The game: each is a machine of its own, with one of a few processors.",
                   std::string(kFirstGame), std::move(options));
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"vfdgames",
                                "",
                                "Fluorescent tabletop games",
                                "Bandai, Coleco, Entex and other fluorescent games",
                                "Vitrine contributors",
                                "Tabletop and pocket games with a glowing fluorescent display, by Bambino, Bandai, "
                                "Coleco, Entex, Epoch, Gakken, Mattel, Tomy and others.",
                                "Hitachi, NEC and Mitsubishi",
                                1979};
    return kInfo;
  }
  bool flat_screen(std::string_view /*model*/) const override { return true; }
  std::span<const ModelParts> parts() const override { return parts_; }
  const SettingsSchema& sync_schema() const override { return sync_; }
  const SettingsSchema& settings_schema() const override { return machine_settings(); }
  std::span<const FirmwareRequirement> firmware() const override { return firmware_; }

  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> bindings{{"Reset", "Backspace"}};
    const auto add = [&](std::string_view control) {
      const auto found = std::ranges::find(kBindings, control, &Binding::control);
      if (found != std::end(kBindings)) {
        bindings.emplace(control, found->host);
      }
    };
    for (const Game* game : games()) {
      std::ranges::for_each(game->keys, add, &Key::control);
      std::ranges::for_each(game->switches, add, &Switch::control);
    }
    return bindings;
  }

  std::vector<MachinePreset> presets() const override { return model_presets(sync_, "model", ""); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    const std::string& model = params.sync_settings.get_string("model");
    const auto game = std::ranges::find(games(), model, &Game::id);
    if (game == games().end()) {
      throw std::runtime_error("There is no such game: " + model);
    }
    switch ((*game)->chip) {
    case Chip::D553:
    case Chip::D552:
      return std::make_unique<VfdMachine<Family::Nec>>(**game, params);
    case Chip::M58846:
      return std::make_unique<VfdMachine<Family::Mitsubishi>>(**game, params);
    default:
      return std::make_unique<VfdMachine<Family::Hitachi>>(**game, params);
    }
  }

private:
  void declare(const Game& game, std::string name, const std::string& what, const vfdgames::File& file) {
    FirmwareRequirement needed;
    needed.id = std::move(name);
    needed.description = std::string(game.name) + ": " + what;
    needed.required = game.id == kFirstGame;
    needed.known_dumps.push_back(
        {std::string(file.sha1), file.size, std::string(file.label), KnownDump::Status::Ideal});
    firmware_.push_back(std::move(needed));
  }

  std::vector<ModelParts> parts_;
  SettingsSchema sync_;
  std::vector<FirmwareRequirement> firmware_;
};

} // namespace

const emu::CoreFactory& vfdgames_factory() {
  static const VfdFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
