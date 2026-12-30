// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/cop400/cop400.h"

#include "cores/cop400/games.h"
#include "cores/handhelds/handheld.h"
#include "cores/shared/cop400_debug.h"
#include "devices/cpu/cop400/cop400.h"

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
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace emu;
using cop400::CopGame;
using cop400::Extra;
using cop400::Inputs;
using cop400::Pins;
using handhelds::Button;

[[nodiscard]] std::vector<const handhelds::Game*> tables() {
  std::vector<const handhelds::Game*> all;
  for (const CopGame* game : cop400::games()) {
    all.push_back(&game->game);
  }
  return all;
}
[[nodiscard]] std::string firmware_name(const CopGame& game) { return "cop400." + std::string(game.game.id); }
[[nodiscard]] std::string second_name(const CopGame& game) { return firmware_name(game) + ".second"; }

[[nodiscard]] std::vector<std::uint8_t> load(const CopGame& game, const std::string& id, const char* label,
                                             const FirmwareProvider& firmware) {
  auto bytes = firmware ? firmware(id) : std::nullopt;
  if (!bytes) {
    throw std::runtime_error(std::string(game.game.name) + " needs its firmware: the chip's program (" + label + ")");
  }
  return std::move(*bytes);
}

class CopMachine;

// One of a game's one or two processors on its board.
struct CopLink {
  CopMachine* machine;
  int number; // 0 or 1
  std::uint8_t g_in();
  std::uint8_t l_in();
  std::uint8_t in_in();
  bool si();
  bool cko();
  void d_out(std::uint8_t value);
  void g_out(std::uint8_t value);
  void instruction(std::uint16_t pc);
};
using Chip = devices::Cop420<CopLink>;

class CopMachine final : public handhelds::HandheldMachine {
public:
  CopMachine(const CopGame& game, const CoreCreateParams& params)
      : HandheldMachine(game.game, params.message), cop_(game),
        program_(load(game, firmware_name(game), game.program.label, params.firmware)),
        chips_{Chip(CopLink{this, 0}, game.chip), Chip(CopLink{this, 1}, game.chip)}, debug_(chips_[0], clock_),
        ram_domain_("RAM", chips_[0].ram()), second_ram_domain_("Second RAM", chips_[1].ram()),
        program_domain_("Program", std::span(program_), false) {
    chips_[0].set_rom(program_);
    if (two_chips()) {
      second_program_ = load(game, second_name(game), game.second.label, params.firmware);
      chips_[1].set_rom(second_program_);
    }
    add_domain(ram_domain_);
    if (two_chips()) {
      add_domain(second_ram_domain_);
    }
    add_domain(display_domain());
    add_domain(program_domain_);
    offer_debugger(debug_);
    put_settings(params.settings);
    start();
  }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_handheld_frame(input);
    if (!running_ && pressed(Button::Power::On)) {
      start();
    }
    if (pressed(Button::Power::Restart)) {
      start(); // the button holds the chip's RESET line
      held_ = true;
    } else {
      held_ = false;
    }
    if (cop_.extra == Extra::Wand) {
      move_wand();
    }
    while (frame_cycle_ < frame_cycles_) {
      if (running_ && !held_) {
        run_instruction();
      }
      advance_clock(instruction_cycles());
      if (running_) {
        time_passes();
      }
    }
    return end_handheld_frame(flags);
  }

  void sync_state(StateArchive& archive) override {
    sync_handheld(archive);
    chips_[0].sync_state(archive);
    if (two_chips()) {
      chips_[1].sync_state(archive);
    }
    archive.section("pins", 1, [&] {
      archive.sync("l", pins_.l);
      archive.sync("d", pins_.d);
      archive.sync("g", pins_.g);
      archive.sync("so", pins_.so);
      archive.sync("sk", pins_.sk);
      archive.sync("first_g", pins_.first_g);
      archive.sync("position", pins_.position);
      archive.sync("turned", turned_);
      archive.sync("started", started_);
      archive.sync("asked_off", asked_off_);
      archive.sync("held", held_);
      archive.sync("running", running_);
    });
  }

  // ---- the chips' pins ----
  void instruction_start(int number, std::uint16_t address) {
    if (number == 0) {
      debug_.instruction(address, false);
    }
  }
  [[nodiscard]] Inputs inputs() {
    if (!switch_settled()) {
      std::array<std::uint32_t, kLinesOfTwo> closed{};
      std::ranges::copy(lines().first(kLinesOfTwo), closed.begin());
      closed[kSwitchLine] &= ~kSwitchBit;
      return cop_.read(pins_, closed);
    }
    return cop_.read(pins_, lines());
  }
  // What the other chip of two puts on the lines that they share.
  [[nodiscard]] std::uint8_t shared_l(int number) const {
    const Chip& chip = chips_[static_cast<std::size_t>(number)];
    return chip.l_enabled() ? chip.l_out() : cop_.floating_l;
  }
  [[nodiscard]] const Chip& other(int number) const { return chips_[number == 0 ? 1 : 0]; }
  [[nodiscard]] bool two_chips() const { return cop_.second.sha1[0] != '\0'; }
  // Whether this is the chip with the buttons and the lights.
  [[nodiscard]] bool has_board(int number) const { return number == (two_chips() ? 1 : 0); }
  void put_d(int number, std::uint8_t value) {
    if (has_board(number)) {
      next_.d = value;
    }
  }
  void put_g(int number, std::uint8_t value) { (has_board(number) ? next_.g : next_.first_g) = value; }

private:
  // The games with two chips: a slide switch is on its way from off to 2, and passes 1 for a moment. A program that
  // starts with it at 2 takes that for the factory's test.
  static constexpr std::size_t kLinesOfTwo = 4;
  static constexpr std::size_t kSwitchLine = 2;
  static constexpr std::uint32_t kSwitchBit = 8;
  static constexpr int kSwitchMilliseconds = 5;

  [[nodiscard]] bool switch_settled() const {
    return !two_chips() || clock_ - started_ >= milliseconds(kSwitchMilliseconds);
  }
  [[nodiscard]] std::int64_t milliseconds(int count) const {
    return static_cast<std::int64_t>(game_.clock_hz) * count / 1000;
  }

  void run_instruction() {
    chips_[0].step();
    if (two_chips()) {
      chips_[1].step();
    }
    const Chip& chip = chips_[two_chips() ? 1 : 0];
    next_.l = two_chips() ? static_cast<std::uint8_t>(shared_l(0) | shared_l(1)) : shared_l(0);
    next_.so = chip.so();
    next_.sk = chip.sk();
    show();
  }
  void show() {
    if (next_ != pins_) {
      pins_ = next_;
      const auto outputs = cop_.wire(pins_);
      polled_ = polled_ || outputs.asked != 0;
      put(outputs);
    }
  }

  void move_wand() {
    constexpr std::size_t kLine = 1;
    constexpr int kStep = 3; // of 256: a second and a half from end to end
    const std::uint32_t closed = lines()[kLine];
    const int move = ((closed & 2) != 0 ? kStep : 0) - ((closed & 1) != 0 ? kStep : 0);
    next_.position = static_cast<std::uint8_t>(std::clamp(next_.position + move, 0, 255));
    show();
  }

  void time_passes() {
    if (cop_.extra == Extra::Motor && (pins_.d & 8) == 0) {
      constexpr int kStepMilliseconds = 23; // 256 of them make a turn
      turned_ += instruction_cycles();
      if (turned_ >= milliseconds(kStepMilliseconds)) {
        turned_ = 0;
        ++next_.position;
        show();
      }
    }
    if (cop_.extra == Extra::PowerOff) {
      constexpr int kOffMilliseconds = 100; // SK also rises for a moment at the start
      asked_off_ = chips_[0].sk() && chips_[0].counting() ? asked_off_ + instruction_cycles() : 0;
      if (asked_off_ >= milliseconds(kOffMilliseconds)) {
        start();
        running_ = false;
      }
    }
  }

  void start() {
    restart_handheld();
    for (Chip& chip : chips_) {
      chip.reset();
    }
    const std::uint8_t position = pins_.position;
    pins_ = {};
    pins_.position = position;
    next_ = pins_;
    next_.l = cop_.floating_l;
    show();
    asked_off_ = 0;
    started_ = clock_;
    running_ = true;
  }
  void power_on() override {
    for (Chip& chip : chips_) {
      std::ranges::fill(chip.ram(), std::uint8_t{0});
    }
    start();
  }
  // The only reset these games have is their switch, but for the one that has a button for it.
  void reset_line() override { power_on(); }

  static constexpr std::uint8_t kMiddle = 0x80;

  const CopGame& cop_;
  std::vector<std::uint8_t> program_;
  std::vector<std::uint8_t> second_program_;
  Pins pins_{.position = kMiddle};
  Pins next_{.position = kMiddle}; // as the instruction that is running leaves them
  std::int64_t turned_ = 0;        // since the motor's last step
  std::int64_t started_ = 0;
  std::int64_t asked_off_ = 0; // for how long SK has been high
  bool held_ = false;          // by the button on the RESET line
  bool running_ = true;
  std::array<Chip, 2> chips_;
  Cop400Debug<Chip> debug_;
  ByteSpanDomain ram_domain_;
  ByteSpanDomain second_ram_domain_;
  ByteSpanDomain program_domain_;
};

std::uint8_t CopLink::g_in() {
  if (!machine->has_board(number)) {
    return 0;
  }
  return machine->inputs().g;
}
std::uint8_t CopLink::l_in() {
  if (machine->two_chips()) {
    return machine->shared_l(1 - number);
  }
  return machine->inputs().l;
}
std::uint8_t CopLink::in_in() { return machine->has_board(number) ? machine->inputs().in : std::uint8_t{0}; }
bool CopLink::si() { return machine->two_chips() ? machine->other(number).so() : machine->inputs().si; }
bool CopLink::cko() { return machine->two_chips() && number == 1 && machine->other(number).sk(); }
void CopLink::d_out(std::uint8_t value) { machine->put_d(number, value); }
void CopLink::g_out(std::uint8_t value) { machine->put_g(number, value); }
void CopLink::instruction(std::uint16_t pc) { machine->instruction_start(number, pc); }

class CopFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"cop400",
                                "",
                                "Electronic games on National's COP400",
                                "COP400 Games",
                                "Vitrine contributors",
                                "Electronic games of around 1980 on National Semiconductor's four-bit processors: "
                                "Mattel's Basketball 2, Soccer 2 and Funtronics, Coleco's Head to Head Soccer, "
                                "Lightfight, Electronic Battleship and others.",
                                "Various",
                                1979};
    return kInfo;
  }

  bool flat_screen(std::string_view /*model*/) const override { return true; }
  std::span<const ModelParts> parts() const override {
    static constexpr const char* kCop410 = "National COP410L";
    static constexpr const char* kCop420 = "National COP420";
    static constexpr const char* kCop421 = "National COP421";
    static constexpr const char* kCop444 = "National COP444L";
    static constexpr const char* kTwo = "2 National COP420L";
    static constexpr const char* kSmall = "32 nibbles";
    static constexpr const char* kMiddling = "64 nibbles";
    static constexpr const char* kLarge = "128 nibbles";
    static constexpr const char* kCourt = "2 LED digits and 41 LEDs";
    static constexpr const char* kPitch = "2 LED digits and 36 LEDs";
    static constexpr const char* kDigits = "8 LED digits";
    static constexpr ModelParts kModels[] = {
        {"h2hbaskbc", kCop420, kCourt, "1-bit", kMiddling, "built in"},
        {"h2hhockeyc", kCop420, kCourt, "1-bit", kMiddling, "built in"},
        {"h2hsoccerc", kCop420, kCourt, "1-bit", kMiddling, "built in"},
        {"mbaskb2", kTwo, kPitch, "1-bit", "2 x 64 nibbles", "built in"},
        {"msoccer2", kTwo, kPitch, "1-bit", "2 x 64 nibbles", "built in"},
        {"lafootb", kCop421, "2 LED digits and 15 players", "1-bit", kMiddling, "built in"},
        {"ctstein", kCop421, "4 lamps", "1-bit", kMiddling, "built in"},
        {"lchicken", kCop421, "11 LEDs and a chicken that turns", "1-bit", kMiddling, "built in"},
        {"funjacks", kCop410, "8 LEDs", "1-bit", kSmall, "built in"},
        {"funrlgl", kCop410, "14 LEDs", "1-bit", kSmall, "built in"},
        {"funtag", kCop410, "7 LEDs", "1-bit", kSmall, "built in"},
        {"minspace", kCop421, "36 LEDs, and 9 on an arm that moves", "1-bit", kMiddling, "built in"},
        {"plus1", kCop410, "None", "1-bit", kSmall, "built in"},
        {"lightfgt", kCop421, "25 LEDs", "1-bit", kMiddling, "built in"},
        {"bshipg", kCop420, "2 LEDs", "3-bit", kMiddling, "built in"},
        {"lilcomp", kCop444, "16 LEDs", "1-bit", kLarge, "built in"},
        {"mdallas", kCop444, kDigits, "1-bit", kLarge, "built in"},
        {"copspa", kCop444, kDigits, "1-bit", kLarge, "built in"},
        {"dimension", "National COP404L", kDigits, "None", kLarge, "built in"},
        {"solution", "National COP404L", kDigits, "None", kLarge, "built in"},
        {"einvaderc", kCop444, "3 LED digits and 44 LEDs behind a mask", "1-bit", kLarge, "built in"},
        {"qkracera", kCop420, "8 LED digits and an LED", "None", kMiddling, "built in"},
        {"comparca", kCop421, "12 lamps", "1-bit", kMiddling, "built in"},
    };
    return kModels;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      handhelds::add_model_setting(schema, tables(), "h2hbaskbc");
      return schema;
    }();
    return kSync;
  }
  const SettingsSchema& settings_schema() const override { return handhelds::handheld_settings(); }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> all;
      const auto add = [&all](const CopGame& game, const std::string& id, const cop400::ProgramFile& file,
                              const char* what) {
        FirmwareRequirement needed;
        needed.id = id;
        needed.description = std::string(game.game.name) + what;
        needed.required = all.empty(); // the game that the start screen offers first
        needed.known_dumps.push_back({file.sha1, Chip::rom_bytes(game.chip), file.label, KnownDump::Status::Ideal});
        all.push_back(std::move(needed));
      };
      for (const CopGame* game : cop400::games()) {
        const bool two = game->second.sha1[0] != '\0';
        add(*game, firmware_name(*game), game->program, two ? ": first program" : ": program");
        if (two) {
          add(*game, second_name(*game), game->second, ": second program");
        }
      }
      return all;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return handhelds::handheld_bindings(tables());
  }

  std::vector<MachinePreset> presets() const override { return model_presets(sync_schema()); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    const std::string& model = params.sync_settings.get_string("model");
    for (const CopGame* game : cop400::games()) {
      if (game->game.id == model) {
        return std::make_unique<CopMachine>(*game, params);
      }
    }
    throw std::runtime_error("There is no such game: " + model);
  }
};

} // namespace

const emu::CoreFactory& cop400_factory() {
  static const CopFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
