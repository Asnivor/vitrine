// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) Peter Trauner (GPL-2.0-or-later)
// Derived from: MAME @ db241df3f0 src/mame/arcadia/arcadia.cpp (the map, the keys' wiring)
// Modifications: Copyright (C) 2026 Vitrine contributors. Vitrine's own machine, with the two kinds of board and the
// chip's hold on the processor.

// Emerson's Arcadia 2001 of 1982, made by Universal Appliances in Hong Kong, and some thirty consoles of other names
// with the same parts: a 2650A, a 2637 UVI and 512 bytes of memory that both use.
//
//   0000h  cartridge, 4K at the start of each 8K
//   1800h  the UVI with the memory: 1800h and 1A00h memory, 1980h its registers
//   1900h  a column of the keypads, by the low four lines; 1908h the console's buttons
//
// On Emerson's board the UVI has the upper half of each 8K, over and over. The MPT-03 and the Palladium have it at
// 1800h alone and leave the rest to the cartridge.
//
// See docs/arcadia.md.

#include "cores/arcadia/arcadia.h"

#include "cores/arcadia/cartridge.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/s2650_debug.h"
#include "cores/shared/slot_bay.h"
#include "cores/vc4000/sticks.h"
#include "devices/cpu/s2650/s2650.h"
#include "devices/video/s2637/s2637.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using arcadia::Cartridge;
using devices::S2637;
using vc4000::Stick;
using vc4000::stick_bindings;

struct Model {
  std::string_view value;
  std::string_view name;
  bool pal;
  bool inverts; // the processor's FLAG turns the colours over
  bool one_uvi; // and doesn't repeat it
  bool sixteen; // keys on each pad
};
constexpr std::array<Model, 5> kModels = {{{"arcadia", "Emerson Arcadia 2001", false, false, false, false},
                                           {"bandai", "Bandai Arcadia", false, true, false, false},
                                           {"hmg2650", "Hanimex HMG 2650", true, true, false, false},
                                           {"mpt03", "Soundic MPT-03", true, true, true, false},
                                           {"palladium", "Palladium Video-Computer-Game", true, true, true, true}}};

const Model& find_model(std::string_view value) {
  const auto found = std::ranges::find(kModels, value, &Model::value);
  return found != kModels.end() ? *found : kModels.front();
}

// The clock is a dot, and the CPU has a quarter of it. The CPU's cycles are of three clocks.
constexpr int kNtscHz = 3'579'545;
constexpr int kPalHz = 3'546'895; // 4.43 MHz over five fourths
constexpr int kDotsPerClock = 4;
constexpr int kDotsPerCycle = 3 * kDotsPerClock;
constexpr int frame_dots(bool pal) { return S2637::kLineClocks * (pal ? 312 : 262); }

constexpr std::uint16_t kUpperHalf = 0x1000; // of 8K
constexpr std::uint16_t kInUvi = 0x3FF;

// Two rows for each line. 188 dots are 52.5 us of an NTSC line, all that a set shows, and 53 of a PAL one.
constexpr int kNtscWidth = 638;
constexpr int kPalWidth = 783;

// White, yellow, cyan, green, magenta, red, blue and black.
constexpr std::array<std::uint32_t, 8> kColours = {0xFFEBEBEBu, 0xFFE6DC14u, 0xFF14DCDCu, 0xFF14C814u,
                                                   0xFFE614E6u, 0xFFE61414u, 0xFF1414E6u, 0xFF000000u};

// ---- the controls ----
constexpr std::size_t kPlayers = vc4000::kPlayers;
constexpr std::size_t kConsoleColumn = 8;
constexpr std::uint8_t kNoKeys = 0xF0; // the lines that no key is on
constexpr Stick::Range kStickRange = {0x00, 0x68, 0xFE};

struct Cap {
  const char* control;
  const char* label;
  int column;
  int bit;
  const char* host;
};

using CapRow = std::array<Cap, 7>; // the first player's three, a gap, and the second's
constexpr Cap kGap = {"", "", -1, 0, ""};

std::vector<MatrixRow> key_rows(bool sixteen) {
  static constexpr std::array<CapRow, 5> kTwelve = {{
      {{{"Start", "START", kConsoleColumn, 0, "Return, Pad1 Start, Pad2 Start"},
        {"Select", "SELECT", kConsoleColumn, 1, "Tab, Pad1 Back, Pad2 Back"},
        {"Option", "OPTION", kConsoleColumn, 2, "O, Pad1 LT, Pad2 LT"},
        kGap,
        kGap,
        kGap,
        kGap}},
      {{{"P1 1", "1", 0, 3, "Keypad 1, 1, Pad1 X"},
        {"P1 2", "2", 1, 3, "Keypad 2, 2, Space, Pad1 A"},
        {"P1 3", "3", 2, 3, "Keypad 3, 3, Pad1 B"},
        kGap,
        {"P2 1", "1", 4, 3, "Z, Pad2 X"},
        {"P2 2", "2", 5, 3, "X, Pad2 A"},
        {"P2 3", "3", 6, 3, "C, Pad2 B"}}},
      {{{"P1 4", "4", 0, 2, "Keypad 4, 4"},
        {"P1 5", "5", 1, 2, "Keypad 5, 5, Pad1 Y"},
        {"P1 6", "6", 2, 2, "Keypad 6, 6"},
        kGap,
        {"P2 4", "4", 4, 2, "A"},
        {"P2 5", "5", 5, 2, "S, Pad2 Y"},
        {"P2 6", "6", 6, 2, "D"}}},
      {{{"P1 7", "7", 0, 1, "Keypad 7, 7"},
        {"P1 8", "8", 1, 1, "Keypad 8, 8"},
        {"P1 9", "9", 2, 1, "Keypad 9, 9"},
        kGap,
        {"P2 7", "7", 4, 1, "Q"},
        {"P2 8", "8", 5, 1, "W"},
        {"P2 9", "9", 6, 1, "E"}}},
      {{{"P1 Clear", "CLEAR", 0, 0, "Keypad -, Backspace, Pad1 LB"},
        {"P1 0", "0", 1, 0, "Keypad 0, 0"},
        {"P1 Enter", "ENTER", 2, 0, "Keypad Enter, Keypad +, Pad1 RB"},
        kGap,
        {"P2 Clear", "CLEAR", 4, 0, "R, Pad2 LB"},
        {"P2 0", "0", 5, 0, "F"},
        {"P2 Enter", "ENTER", 6, 0, "V, Pad2 RB"}}},
  }};
  // The Palladium's four more
  static constexpr CapRow kMore = {{{"P1 13", "13", 3, 0, "Keypad /"},
                                    {"P1 14", "14", 3, 1, "Keypad *"},
                                    {"P1 15", "15", 3, 2, "Keypad ."},
                                    kGap,
                                    {"P2 13", "13", 7, 0, "T"},
                                    {"P2 14", "14", 7, 1, "G"},
                                    {"P2 15", "15", 7, 2, "B"}}};
  static constexpr CapRow kLast = {
      {kGap, {"P1 16", "16", 3, 3, "Delete"}, kGap, kGap, kGap, {"P2 16", "16", 7, 3, "H"}, kGap}};
  std::vector<MatrixRow> rows;
  const auto add = [&rows](const CapRow& caps) {
    MatrixRow row;
    for (const Cap& cap : caps) {
      MatrixKey key;
      key.control = cap.control;
      key.label = cap.label;
      key.line = cap.column;
      key.bit = cap.bit;
      key.host = cap.host;
      row.keys.push_back(key);
    }
    rows.push_back(std::move(row));
  };
  std::ranges::for_each(kTwelve, add);
  if (sixteen) {
    add(kMore);
    add(kLast);
  }
  return rows;
}

std::map<std::string, std::string> all_bindings() {
  auto bindings = MatrixKeyboard::bindings(key_rows(true));
  bindings.merge(stick_bindings());
  return bindings;
}

class Arcadia;

struct Link {
  Arcadia* machine_;
  void instruction_start(std::uint16_t address, bool interrupt);
  std::uint8_t fetch(std::uint16_t address);
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t read_port(int /*port*/) { return 0xFF; }
  void write_port(int /*port*/, std::uint8_t /*value*/) {}
  std::uint8_t read_control() { return 0xFF; }
  void write_control(std::uint8_t /*value*/) {}
  std::uint8_t read_data() { return 0xFF; }
  void write_data(std::uint8_t /*value*/) {}
  bool sense();
  void flag_changed(bool level);
  bool interrupt_request();
  std::uint8_t interrupt_vector();
};

class Arcadia final : public MachineBase, private OnScreenKeyboard {
  using Cpu = devices::S2650<Link>;
  friend Link;

public:
  Arcadia(const CoreCreateParams& params, const Model& model)
      : MachineBase(std::string(model.name), model.pal ? kPalHz : kNtscHz, frame_dots(model.pal)), model_(model),
        keys_(controller_, key_rows(model.sixteen)),
        sticks_{Stick(controller_, "P1", kStickRange), Stick(controller_, "P2", kStickRange)}, link_{this}, cpu_(link_),
        uvi_(model.pal), cartridge_slot_(
                             {"cartridge", "Cartridge", {"bin", "rom"}, false},
                             [](std::span<const std::uint8_t> image, const std::string&) { Cartridge::check(image); },
                             [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
                               cartridge_.insert(image);
                               if (!restored) {
                                 power_on();
                               }
                             }),
        debug_(cpu_, clock_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    picture_.assign(static_cast<std::size_t>(S2637::kWidth) * static_cast<std::size_t>(uvi_.height()), kColours.back());
    add_power_buttons();
    bay_.attach(cartridge_slot_);
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(uvi_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keys_.sample(input);
    for (Stick& stick : sticks_) {
      stick.sample(input, false);
    }
    for (std::size_t way = 0; way < 2; ++way) { // down first
      uvi_.set_pots(way, sticks_[1].value(1 - way), sticks_[0].value(1 - way));
    }
    while (frame_cycle_ < frame_cycles_) {
      if (reset_held_) {
        run_dots(kDotsPerClock);
      } else if (uvi_.holds_bus()) {
        run_dots(1);
      } else {
        owed_ += cpu_.step() * kDotsPerClock;
        run_dots(std::max(owed_, 0));
        continue;
      }
      owed_ = 0;
    }
    const auto dots = uvi_.picture();
    std::ranges::transform(dots, picture_.begin(), [](std::uint8_t colour) { return kColours[colour & 7u]; });
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {picture_.data(),
            S2637::kWidth,
            uvi_.height(),
            S2637::kWidth,
            model_.pal ? kPalWidth : kNtscWidth,
            2 * uvi_.height(),
            1};
  }

  void put_settings(const SettingsValues& settings) override {
    constexpr int kLoudest = 14'000;
    amplitude_ = static_cast<int>(settings.get_int("volume")) * kLoudest / 100;
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    cartridge_slot_.sync_state(archive);
    archive.section("arcadia", 1, [&] {
      archive.sync("owed", owed_);
      archive.sync("level", level_);
      archive.sync_array("picture", std::span(picture_));
      for (std::size_t player = 0; player < kPlayers; ++player) {
        sticks_[player].sync_state(archive, "stick" + std::to_string(player));
      }
      cpu_.sync_state(archive);
      uvi_.sync_state(archive, "uvi");
    });
  }

private:
  // ---- power and reset ----
  void power_on() override {
    uvi_.reset();
    cpu_.power_on();
    owed_ = 0;
  }
  // It has a button for it, which leaves the UVI and the memory alone.
  void reset_line() override { cpu_.reset(); }

  // ---- the clock ----
  void run_dots(int dots) {
    owed_ -= dots;
    for (int dot = 0; dot < dots; ++dot) {
      if (uvi_.tick()) {
        advance_clock(dot);
        put_sound();
        advance_clock(-dot);
      }
    }
    advance_clock(dots);
  }
  void put_sound() {
    const int level = uvi_.level() * amplitude_ / S2637::kLoudest;
    if (level != level_) {
      synth_.add_delta(sound_time(), level - level_, level - level_);
      level_ = level;
    }
  }
  // Each access takes a cycle, at whose end the byte is there. What an instruction does besides comes after.
  void bus_cycle() { run_dots(kDotsPerCycle); }

  // ---- the bus ----
  [[nodiscard]] bool is_uvi(std::uint16_t address) const {
    constexpr std::uint16_t kPlace = 0x1800;
    return model_.one_uvi ? (address & ~kInUvi & 0x7FFF) == kPlace : (address & kUpperHalf) != 0;
  }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (!is_uvi(address)) {
      return (address & kUpperHalf) != 0 ? std::uint8_t{0xFF} : cartridge_.read(address);
    }
    const auto inside = static_cast<std::uint16_t>(address & kInUvi);
    return S2637::selects(inside) ? keys_at(inside) : uvi_.peek(inside);
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (is_uvi(address)) {
      uvi_.write(static_cast<std::uint16_t>(address & kInUvi), value);
    }
  }
  [[nodiscard]] std::uint8_t keys_at(std::uint16_t address) const {
    const std::size_t column = address & 0x0Fu;
    return static_cast<std::uint8_t>(kNoKeys | (column <= kConsoleColumn ? keys_.line(column) : 0u));
  }

  std::uint8_t read(std::uint16_t address) {
    bus_cycle();
    if (!is_uvi(address)) {
      return peek(address);
    }
    const auto inside = static_cast<std::uint16_t>(address & kInUvi);
    if (S2637::selects(inside)) {
      polled_ = true;
      return keys_at(inside);
    }
    polled_ = polled_ || (inside & 0x1FE) == 0x1FE;
    debug_.ram_access(address, false);
    return uvi_.read(inside);
  }
  void write(std::uint16_t address, std::uint8_t value) {
    bus_cycle();
    if (is_uvi(address)) {
      debug_.ram_access(address, true);
    }
    poke(address, value);
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keys_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"arcadia"}; }

  const Model& model_;
  MatrixKeyboard keys_;
  std::array<Stick, kPlayers> sticks_;
  Link link_;
  Cpu cpu_;
  S2637 uvi_;
  Cartridge cartridge_;
  SlotBay bay_;
  ImageSlot cartridge_slot_;

  std::vector<std::uint32_t> picture_;
  std::int32_t owed_ = 0; // dots that the CPU is ahead
  std::int32_t level_ = 0;
  int amplitude_ = 0;

  S2650Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", uvi_.ram()};
  ByteSpanDomain uvi_domain_{"UVI", uvi_.registers()};
};

void Link::instruction_start(std::uint16_t address, bool interrupt) {
  machine_->debug_.instruction(address, interrupt);
}
std::uint8_t Link::fetch(std::uint16_t address) {
  machine_->bus_cycle();
  return machine_->peek(address);
}
std::uint8_t Link::read(std::uint16_t address) { return machine_->read(address); }
void Link::write(std::uint16_t address, std::uint8_t value) { machine_->write(address, value); }
bool Link::sense() { return machine_->uvi_.vertical_reset(); }
void Link::flag_changed(bool level) { machine_->uvi_.set_inverted(level && machine_->model_.inverts); }
bool Link::interrupt_request() { return false; }
std::uint8_t Link::interrupt_vector() { return 0; }

class ArcadiaFactory final : public CoreFactory {
public:
  std::vector<MachinePreset> presets() const override { return model_presets(sync_schema(), "model", ""); }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"arcadia",
                                "",
                                "Emerson Arcadia 2001",
                                "Emerson Arcadia 2001 and its relatives",
                                "Vitrine contributors",
                                "A small console of 1982 with keypads, sold round the world under some thirty names: "
                                "Emerson's in America, Bandai's in Japan, Hanimex's, the MPT-03 and Palladium's.",
                                "Emerson",
                                1982};
    return kInfo;
  }

  std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "Signetics 2650A, 0.89 MHz", "Signetics 2637 UVI", "2637's tone and noise", "512 bytes", "cartridge"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      std::vector<SettingOption> models;
      for (const Model& model : kModels) {
        models.push_back({std::string(model.value), std::string(model.name)});
      }
      schema.add_enum("model", "Model",
                      "Emerson's and Bandai's are for NTSC televisions and the others for PAL ones, on which games run "
                      "a sixth slower. The slots differ in shape, and Bandai's own games came out in Japan alone.",
                      "arcadia", models);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The console's.", 75, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::map<std::string, std::string> default_bindings() const override { return all_bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Arcadia>(params, find_model(params.sync_settings.get_string("model")));
  }
};

} // namespace

const emu::CoreFactory& arcadia_factory() {
  static const ArcadiaFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
