// SPDX-License-Identifier: GPL-3.0-or-later AND MIT AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: BizHawk @ b30494f03b
//               src/BizHawk.Emulation.Cores/Consoles/Atari/A7800Hawk/ (MIT; the map, the slow accesses, the
// light gun's timing)
// Derived from: MAME @ db241df3f0 src/mame/atari/a7800.cpp (the control register, the two buttons), copyright-holders
// Dan Boris, Fabio Priuli, Mike Saarna, Robert Tuccitto

// Atari's 7800 of 1986: MARIA for the picture, a 6502 that it can halt, 4K of RAM, and the TIA and the RIOT of a 2600,
// which give it its sound and its controllers, and make it a whole 2600 when such a cartridge is in.
//
//   0000h  the TIA, or the control register until that is locked; 0020h MARIA; 0040h and 0140h a part of the RAM
//   0280h  the RIOT, and its RAM at 0480h
//   1800h  4K of RAM
//   4000h  the cartridge, and the console's own ROM over its end until that has done
//
// See docs/atari7800.md.

#include "cores/atari7800/atari7800.h"

#include "cores/atari2600/cartridge.h"
#include "cores/atari2600/controllers.h"
#include "cores/atari2600/palettes.h"
#include "cores/atari2600/recognise.h"
#include "cores/atari7800/cartridge.h"
#include "cores/atari7800/palettes.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/m6502_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/m6502/m6502.h"
#include "devices/io/mos6530/mos6530.h"
#include "devices/sound/pokey/pokey.h"
#include "devices/video/maria/maria.h"
#include "devices/video/tia/tia.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using atari2600::Controller;
using atari2600::Controllers;
using atari7800::Cartridge;
using devices::Maria;
using devices::Tia;
using Cartridge2600 = atari2600::Cartridge;

constexpr const char* kUsRom = "atari7800.bios";
constexpr const char* kEuropeanRom = "atari7800.bios_pal";
constexpr const char* kScoreRom = "atari7800.hsc";

// The clock here is MARIA's, twice the TIA's.
constexpr int kFastCycle = 4;
constexpr int kSlowCycle = 6; // for the TIA and the RIOT, and always as a 2600
constexpr int kDotClocks = 2; // the TIA's

struct Model {
  std::string_view value;
  std::string_view name;
  int clock_hz;
  int lines;
  int rows;       // that show
  int first_line; // of them, after the sync, as a 2600
  int most_lines; // the same: when the set gives up waiting for a sync
  int width;      // of the picture at the shape a set gives it, in lines of half height
  const char* firmware;
  const atari7800::Palette* colours;
  const atari2600::Palette* colours_2600;
};
// A dot's shape against a square one: at 12.27 MHz by NTSC, at 14.75 by PAL.
constexpr std::array<Model, 2> kModels = {
    {{"ntsc", "Atari 7800 (America)", 7'159'090, 263, 242, 16, 320, Maria::kVisibleWidth * 12 / 7, kUsRom,
      &atari7800::kNtscColours, &atari2600::kNtscPalette},
     {"pal", "Atari 7800 (Europe)", 7'093'788, 313, 292, 19, 370, Maria::kVisibleWidth * 25 / 12, kEuropeanRom,
      &atari7800::kPalColours, &atari2600::kPalPalette}}};

const Model& find_model(std::string_view value) {
  const auto found = std::ranges::find(kModels, value, &Model::value);
  return found != kModels.end() ? *found : kModels.front();
}

struct ControllerName {
  Controller controller;
  const char* value;
  const char* label;
};
constexpr std::array<ControllerName, 8> kControllers = {{
    {Controller::ProLine, "proline", "ProLine joystick or pad (two buttons)"},
    {Controller::LightGun, "gun", "Light gun"},
    {Controller::Joystick, "joystick", "2600 joystick"},
    {Controller::Paddles, "paddles", "Paddles"},
    {Controller::Keypad, "keypad", "Keypad"},
    {Controller::Driving, "driving", "Driving controller"},
    {Controller::Genesis, "genesis", "Genesis pad"},
    {Controller::BoosterGrip, "booster", "Booster grip"},
}};

class Console final : public MachineBase, private OnScreenKeyboard, private SaveRam {
public:
  Console(const CoreCreateParams& params, const Model& model)
      : MachineBase(std::string(model.name), model.clock_hz, model.lines * Maria::kLineClocks), model_(model),
        message_(params.message),
        bios_(params.sync_settings.get_bool("bios") ? firmware(params, model.firmware) : std::vector<std::uint8_t>{}),
        score_rom_(params.sync_settings.get_bool("hsc") ? firmware(params, kScoreRom) : std::vector<std::uint8_t>{}),
        controllers_(controller_), cpu_(*this, devices::M6502Variant::Nmos6502),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"a78", "bin", "rom", "a26"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) {
              if (!atari7800::find_game(image)) {
                static_cast<void>(atari2600::recognise(image)); // it throws for what is no cartridge
              }
            },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              insert(image);
              if (!restored) {
                power_on(); // the cartridge is changed with the console off
              }
            }),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_domain_([this](std::uint16_t address) { return peek(address); },
                    [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    constexpr std::array<const char*, 2> kPortKeys = {"left", "right"};
    for (std::size_t port = 0; port < kPortKeys.size(); ++port) {
      const auto found = std::ranges::find_if(kControllers, [&](const ControllerName& name) {
        return params.sync_settings.get_string(kPortKeys[port]) == name.value;
      });
      if (found != kControllers.end()) {
        wanted_controllers_[port] = found->controller;
      }
    }
    switches_.expert = {params.sync_settings.get_bool("left_expert"), params.sync_settings.get_bool("right_expert")};
    gun_x_ = controller_.add_axis("P1 Gun X", {0, kAimMost, kAimMost / 2}, "Player 1");
    gun_y_ = controller_.add_axis("P1 Gun Y", {0, kAimMost, kAimMost / 2}, "Player 1");
    pause_button_ = controller_.add_button("Pause", "Console");
    add_power_buttons();
    numbers_.resize(static_cast<std::size_t>(kWidth) * static_cast<std::size_t>(model.rows));
    picture_.assign(numbers_.size(), kBlackPixel);
    cartridge_2600_.lend_console_ram(riot_ram_);
    score_ram_.fill(0xFF);
    bay_.attach(cartridge_slot_);
    add_domain(ram_domain_);
    add_domain(riot_ram_domain_);
    add_domain(bus_domain_);
    add_domain(rom_domain_);
    add_domain(cartridge_ram_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    if (!score_rom_.empty()) {
      offer<SaveRam>(*this);
    }
    offer_debugger(debug_);
    put_settings(params.settings);
    insert({});
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    controllers_.sample(input);
    if (controllers_.move_switches(switches_)) {
      tell_switches();
    }
    pause_ = input.pressed(pause_button_);
    aim_x_ = input.axis(gun_x_);
    aim_y_ = input.axis(gun_y_);
    update_inputs();
    frame_over_ = false;
    while (!frame_over_) {
      run_cycle();
    }
    if (flags.render_video) {
      paint();
    }
    return end_frame(flags, frame_cycle_);
  }

  [[nodiscard]] VideoView video() const override {
    return {picture_.data(), kWidth, model_.rows, kWidth, model_.width, 2 * model_.rows, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    constexpr int kLoudest = 16'000;
    amplitude_ = static_cast<int>(settings.get_int("volume")) * kLoudest / 100;
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    cartridge_slot_.sync_state(archive);
    archive.section("atari7800", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("riot_ram", std::span(riot_ram_));
      archive.sync_array("score_ram", std::span(score_ram_));
      archive.sync_array("numbers", std::span(numbers_));
      archive.sync("bus", bus_);
      archive.sync("control", control_);
      archive.sync("as_2600", as_2600_);
      archive.sync("line_clock", line_clock_);
      archive.sync("had_bus", had_bus_);
      archive.sync("waiting", waiting_);
      archive.sync("slow", slow_);
      archive.sync("tv_line", tv_line_);
      archive.sync("frame_lines", frame_lines_);
      archive.sync("syncing", syncing_);
      archive.sync("level", level_);
      archive.sync("select", switches_.select);
      archive.sync("left_expert", switches_.expert[0]);
      archive.sync("right_expert", switches_.expert[1]);
      archive.sync("colour", switches_.colour);
      archive.sync("pause", pause_);
      archive.sync("aim_x", aim_x_);
      archive.sync("aim_y", aim_y_);
      cpu_.sync_state(archive);
      maria_.sync_state(archive);
      tia_.sync_state(archive);
      riot_.sync_state(archive, "riot");
      pokey_.sync_state(archive);
      cartridge_.sync_state(archive);
      cartridge_2600_.sync_state(archive);
      controllers_.sync_state(archive);
    });
    if (archive.is_reading()) {
      tv_line_ = std::clamp(tv_line_, 0, model_.most_lines);
      line_clock_ = std::clamp(line_clock_, 0, Maria::kLineClocks - 1) & ~1;
      show_rom();
      paint();
    }
  }

  // ---- the processor's bus ----
  std::uint8_t read(std::uint16_t address) {
    bus_ = as_2600_ ? read_2600(address) : read_7800(address);
    return bus_;
  }
  void write(std::uint16_t address, std::uint8_t value) {
    bus_ = value;
    if (as_2600_) {
      write_2600(address, value);
    } else {
      write_7800(address, value);
    }
  }

private:
  using Cpu = devices::M6502<Console>;

  static constexpr int kWidth = Maria::kVisibleWidth;
  static constexpr std::int32_t kAimMost = 1023;
  static constexpr std::uint32_t kBlackPixel = 0xFF000000U;
  static constexpr std::uint8_t kOpenBits = 0x3F; // which the TIA doesn't drive
  static constexpr std::size_t kRamSize = 0x1000;
  static constexpr std::uint16_t kRamBase = 0x1800;

  // The control register, which can be locked until the power goes.
  static constexpr std::uint8_t kLock = 0x01;
  static constexpr std::uint8_t kMariaOn = 0x02;
  static constexpr std::uint8_t kNoBios = 0x04;
  static constexpr std::uint8_t kTiaPicture = 0x08;

  static std::vector<std::uint8_t> firmware(const CoreCreateParams& params, const char* id) {
    if (!params.firmware) {
      return {};
    }
    return params.firmware(id).value_or(std::vector<std::uint8_t>{});
  }

  // ---- the cartridge ----
  void insert(std::span<const std::uint8_t> image) {
    cartridge_.eject();
    cartridge_2600_.eject();
    std::array<Controller, 2> needed = {Controller::ProLine, Controller::ProLine};
    bool swap_ports = false;
    bool swap_paddles = false;
    if (const auto game = atari7800::find_game(image)) {
      cartridge_.insert(image, game->board);
      needed[0] = game->light_gun ? Controller::LightGun : Controller::ProLine;
    } else if (!image.empty()) {
      const atari2600::Recognised found = atari2600::recognise(image);
      cartridge_2600_.insert(image, found.kind, found.games);
      needed = found.controllers;
      for (Controller& controller : needed) {
        if (std::ranges::find(kControllers, controller, &ControllerName::controller) == kControllers.end()) {
          controller = Controller::Joystick; // only the 2600 core has these
        }
      }
      swap_ports = found.swap_ports;
      swap_paddles = found.swap_paddles;
    }
    plugged_ = {wanted_controllers_[0].value_or(needed[0]), wanted_controllers_[1].value_or(needed[1])};
    controllers_.plug(plugged_, swap_ports, swap_paddles);
    show_rom();
  }
  void show_rom() {
    rom_domain_.rebind(cartridge_2600_.inserted() ? cartridge_2600_.rom() : cartridge_.rom());
    cartridge_ram_domain_.rebind(cartridge_2600_.inserted() ? cartridge_2600_.ram() : cartridge_.ram());
  }

  // ---- power and the switches ----
  void power_on() override {
    ram_.fill(0);
    riot_ram_.fill(0);
    bus_ = 0xFF;
    control_ = 0;
    as_2600_ = false;
    if (bios_.empty()) { // as the console's ROM leaves it for the cartridge that is in
      control_ = cartridge_2600_.inserted() ? kLock | kNoBios | kTiaPicture : kLock | kMariaOn | kNoBios;
      as_2600_ = cartridge_2600_.inserted();
    }
    cpu_.power_on();
    cpu_.set_nmi(false);
    maria_.reset();
    tia_.reset();
    riot_.reset();
    pokey_.reset();
    cartridge_.power_on();
    cartridge_2600_.power_on();
    show_rom(); // a cartridge of several games shows its next
    had_bus_ = waiting_ = slow_ = false;
    tv_line_ = 0;
    frame_lines_ = 0;
    syncing_ = false;
    std::ranges::fill(numbers_, std::uint8_t{0});
    update_inputs();
  }
  // Reset is a switch like the others, which the program reads.
  void reset_line() override {}

  void tell_switches() const {
    if (message_) {
      const auto side = [](bool on) { return on ? std::string("A") : std::string("B"); };
      message_("Difficulty: left " + side(switches_.expert[0]) + ", right " + side(switches_.expert[1]) + ".");
    }
  }

  void update_inputs() {
    const std::uint8_t driven = riot_.port_a();
    riot_.set_port_a(controllers_.port_a(driven));
    // A joystick of two buttons has them as one too, until the program pulls a pin of its port low.
    constexpr std::array<unsigned, 2> kOneButton = {0x04, 0x10};
    for (std::size_t port = 0; port < Controllers::kPorts; ++port) {
      const bool two = plugged_[port] == Controller::ProLine && (riot_.port_b() & kOneButton[port]) == 0;
      tia_.set_trigger(port, !two && controllers_.trigger(port, driven));
    }
    for (std::size_t pot = 0; pot < Tia::kPots; ++pot) {
      tia_.set_pot(pot, controllers_.pot(pot, driven));
    }
    constexpr unsigned kReset = 0x01;
    constexpr unsigned kSelect = 0x02;
    constexpr unsigned kPause = 0x08; // the 2600's switch for black and white
    constexpr unsigned kLeftExpert = 0x40;
    constexpr unsigned kRightExpert = 0x80;
    unsigned pins = 0xFFU;
    pins &= reset_held_ ? ~kReset : ~0U;
    pins &= switches_.select ? ~kSelect : ~0U;
    pins &= pause_ || !switches_.colour ? ~kPause : ~0U;
    pins &= switches_.expert[0] ? ~0U : ~kLeftExpert;
    pins &= switches_.expert[1] ? ~0U : ~kRightExpert;
    riot_.set_port_b(static_cast<std::uint8_t>(pins));
  }

  // ---- the clock ----
  void run_cycle() {
    if (!as_2600_ && !had_bus_ && line_clock_ >= Maria::kDmaClock) {
      give_bus();
    }
    cpu_.set_rdy(as_2600_ ? tia_.waiting() : waiting_);
    pass(as_2600_ ? kSlowCycle : kFastCycle);
    riot_.tick();
    cartridge_2600_.tick();
    debug_.tick();
    if (slow_) {
      slow_ = false;
      pass(kSlowCycle - kFastCycle);
    }
  }

  // MARIA halts the processor between two of its cycles, and lets it go at one.
  void give_bus() {
    had_bus_ = true;
    if (!maria_.wants_bus()) {
      return;
    }
    const int clocks = maria_.dma(line_clock_, [this](std::uint16_t address) { return peek(address); });
    for (int passed = 0; passed < clocks; passed += kFastCycle) {
      pass(kFastCycle);
      riot_.tick();
    }
    if (maria_.take_interrupt()) {
      cpu_.set_nmi(true);
    }
  }

  void pass(int clocks) {
    for (int clock = 0; clock < clocks; clock += kDotClocks) {
      const bool line_over = tia_.tick();
      advance_clock(kDotClocks);
      if (const int level = tia_.sound() * amplitude_ / 32'768; level != level_) {
        synth_.add_delta(static_cast<std::uint32_t>(frame_cycle_ - 1), level - level_, level - level_);
        level_ = level;
      }
      if ((clock_ & (kFastCycle - 1)) == 0 && cartridge_.has_pokey()) {
        pokey_.tick(synth_, static_cast<std::uint32_t>(frame_cycle_ - 1));
      }
      if (as_2600_) {
        if (line_over) {
          end_tv_line();
        }
        continue;
      }
      line_clock_ += kDotClocks;
      if (line_clock_ == Maria::kLineClocks) {
        draw(line_clock_);
        line_clock_ = 0;
        frame_over_ = maria_.next_line(model_.lines) || frame_over_;
        had_bus_ = waiting_ = false;
        cpu_.set_nmi(false);
      }
    }
  }

  // ---- the picture ----
  [[nodiscard]] std::span<std::uint8_t> row(int number) {
    if (number < 0 || number >= model_.rows) {
      return {};
    }
    constexpr auto kRowSize = static_cast<std::size_t>(kWidth);
    return std::span(numbers_).subspan(static_cast<std::size_t>(number) * kRowSize, kRowSize);
  }
  void draw(int clock) {
    const int here = maria_.line() - Maria::kFirstLine;
    maria_.draw(clock, row(here), row(here - 1));
  }

  // The same for the TIA: a set begins its picture anew with the sync, and by itself when none comes for too long.
  void end_tv_line() {
    ++frame_lines_;
    if (tia_.vsync()) {
      frame_over_ = frame_over_ || !syncing_;
      syncing_ = true;
    } else if (syncing_) {
      syncing_ = false;
      tv_line_ = 0;
      return;
    } else {
      show_tia_line();
      ++tv_line_;
    }
    if (frame_lines_ >= model_.most_lines) {
      frame_over_ = true;
      tv_line_ = 0;
    }
    if (frame_over_) {
      frame_lines_ = 0;
      for (int left = std::max(tv_line_ - model_.first_line, 0); tv_line_ != 0 && left < model_.rows; ++left) {
        std::ranges::fill(row(left), std::uint8_t{0}); // what a short frame didn't reach
      }
    }
  }
  void show_tia_line() {
    const auto to = row(tv_line_ - model_.first_line);
    if (to.empty()) {
      return;
    }
    std::ranges::fill(to, std::uint8_t{0});
    std::size_t place = Maria::kBorder;
    for (const std::uint8_t colour : tia_.line()) {
      to[place] = to[place + 1] = colour;
      place += 2;
    }
  }

  void paint() {
    if (as_2600_) {
      std::ranges::transform(numbers_, picture_.begin(),
                             [this](std::uint8_t number) { return (*model_.colours_2600)[number >> 1]; });
    } else {
      std::ranges::transform(numbers_, picture_.begin(),
                             [this](std::uint8_t number) { return (*model_.colours)[number]; });
    }
  }

  // ---- the light gun, which sees the beam pass a little late, in nine lines ----
  [[nodiscard]] bool sees_light() const {
    constexpr int kLate = 64;
    constexpr int kLong = 30;
    constexpr int kLines = 9;
    const int x = aim_x_ * kWidth / (kAimMost + 1) + Maria::kFirstDot - Maria::kBorder;
    const int first = aim_y_ * model_.rows / (kAimMost + 1) + Maria::kFirstLine - kLines / 2 - 1;
    const int since = (maria_.line() - first) * Maria::kLineClocks + line_clock_ - x - kLate;
    return since >= 0 && since < kLines * Maria::kLineClocks && since % Maria::kLineClocks < kLong;
  }

  // ---- the bus of the 7800 ----
  enum class Place : std::uint8_t { Tia, Maria, Ram, Riot, RiotRam, ScoreRam, ScoreRom, Bios, Cartridge, None };

  [[nodiscard]] Place place_of(std::uint16_t address) const {
    constexpr std::uint16_t kCartridgeBase = 0x4000;
    const int low = address & 0xFF;
    if (address < 0x0400) {
      if (low < 0x40) {
        return low < 0x20 ? Place::Tia : Place::Maria;
      }
      return address < 0x0200 ? Place::Ram : low >= 0x80 ? Place::Riot : Place::None;
    }
    if (address < 0x0600) {
      return low >= 0x80 ? Place::RiotRam : Place::None;
    }
    if (address >= kRamBase && address < kRamBase + kRamSize) {
      return Place::Ram;
    }
    if (address < kCartridgeBase) {
      const bool ram = address >= 0x1000 && address < kRamBase;
      return score_rom_.empty()  ? Place::None
             : ram               ? Place::ScoreRam
             : address >= 0x3000 ? Place::ScoreRom
                                 : Place::None;
    }
    constexpr std::size_t kTop = 0x10000;
    return (control_ & kNoBios) == 0 && kTop - address <= bios_.size() ? Place::Bios : Place::Cartridge;
  }
  // Pages 0 and 1 are a part of the second 2K.
  [[nodiscard]] static std::size_t ram_place(std::uint16_t address) {
    constexpr std::size_t kLowPages = 0x0800;
    return address < 0x0200 ? address + kLowPages : address - std::size_t{kRamBase};
  }

  // What a program reads without any effect: for MARIA, and for debuggers.
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    constexpr std::size_t kTop = 0x10000;
    if (as_2600_) {
      return peek_2600(address);
    }
    switch (place_of(address)) {
    case Place::Tia:
      return tia_.peek(static_cast<std::uint8_t>(address & 0x0F));
    case Place::Maria:
      return maria_.read(static_cast<std::uint8_t>(address));
    case Place::Ram:
      return ram_[ram_place(address)];
    case Place::Riot:
      return riot_.peek(static_cast<std::uint8_t>(address & 0x1F));
    case Place::RiotRam:
      return riot_ram_[address & 0x7FU];
    case Place::ScoreRam:
      return score_ram_[address % score_ram_.size()];
    case Place::ScoreRom:
      return score_rom_[address % score_rom_.size()];
    case Place::Bios:
      return bios_[bios_.size() - (kTop - address)];
    case Place::Cartridge:
      if (cartridge_2600_.inserted()) {
        return (address & kChip2600) != 0 ? cartridge_2600_.peek(address & kMask2600) : std::uint8_t{0xFF};
      }
      return cartridge_.read(address);
    case Place::None:
      break;
    }
    return 0; // Summer Games waits for ever if there is more RAM here
  }

  std::uint8_t read_7800(std::uint16_t address) {
    if (cartridge_.is_pokey(address)) {
      return pokey_.read(address & 0x0F);
    }
    switch (place_of(address)) {
    case Place::Tia: {
      constexpr std::uint16_t kInputs = 0x08;
      slow_ = true;
      polled_ = polled_ || (address & kInputs) != 0;
      for (std::size_t port = 0; port < Controllers::kPorts; ++port) {
        if (plugged_[port] == Controller::LightGun) {
          tia_.set_trigger(port, sees_light());
        }
      }
      return static_cast<std::uint8_t>(tia_.read(static_cast<std::uint8_t>(address & 0x0F)) | (bus_ & kOpenBits));
    }
    case Place::Riot:
      slow_ = true;
      polled_ = polled_ || (address & 0x05) == 0; // the ports, not their directions or the timer
      return riot_.read(static_cast<std::uint8_t>(address & 0x1F));
    case Place::RiotRam:
      slow_ = true;
      break;
    case Place::Ram:
      debug_.ram_access(address, false);
      break;
    case Place::Cartridge:
      if (cartridge_2600_.inserted() && (address & kChip2600) != 0) {
        return cartridge_2600_.read(address & kMask2600, bus_);
      }
      break;
    default:
      break;
    }
    return peek(address);
  }

  void write_7800(std::uint16_t address, std::uint8_t value) {
    if (cartridge_.is_pokey(address)) {
      pokey_.write(address & 0x0F, value, synth_, sound_time());
      return;
    }
    switch (place_of(address)) {
    case Place::Tia:
      if ((control_ & kLock) == 0) {
        control_ = value;
        as_2600_ = (value & (kLock | kMariaOn)) == kLock;
        return;
      }
      slow_ = true;
      tia_.write(static_cast<std::uint8_t>(address & 0x1F), value);
      break;
    case Place::Maria: {
      const auto number = static_cast<std::uint8_t>(address & 0x1F);
      draw(line_clock_);
      maria_.write(number, value);
      waiting_ = waiting_ || number == Maria::kWaitRegister;
      break;
    }
    case Place::Ram:
      debug_.ram_access(address, true);
      ram_[ram_place(address)] = value;
      break;
    case Place::Riot:
      slow_ = true;
      riot_.write(static_cast<std::uint8_t>(address & 0x1F), value);
      update_inputs();
      break;
    case Place::RiotRam:
      slow_ = true;
      riot_ram_[address & 0x7FU] = value;
      break;
    case Place::ScoreRam:
      score_ram_[address % score_ram_.size()] = value;
      break;
    case Place::Bios:
    case Place::Cartridge:
      if (cartridge_2600_.inserted()) {
        if ((address & kChip2600) != 0) {
          cartridge_2600_.write(address & kMask2600, value);
        }
      } else {
        cartridge_.write(address, value);
      }
      break;
    default:
      break;
    }
  }

  // ---- the bus of a 2600, which has thirteen lines ----
  static constexpr std::uint16_t kMask2600 = 0x1FFF;
  static constexpr std::uint16_t kChip2600 = 0x1000;
  static constexpr std::uint16_t kNotTia = 0x0080;
  static constexpr std::uint16_t kNotRam = 0x0200;

  std::uint8_t read_2600(std::uint16_t address) {
    address &= kMask2600;
    if ((address & kChip2600) != 0) {
      return cartridge_2600_.read(address, bus_);
    }
    std::uint8_t value = 0;
    if ((address & kNotTia) == 0) {
      polled_ = polled_ || (address & 0x08) != 0;
      value = static_cast<std::uint8_t>(tia_.read(static_cast<std::uint8_t>(address & 0x0F)) | (bus_ & kOpenBits));
    } else if ((address & kNotRam) == 0) {
      debug_.ram_access(address, false);
      value = riot_ram_[address & 0x7FU];
    } else {
      polled_ = polled_ || (address & 0x05) == 0;
      value = riot_.read(static_cast<std::uint8_t>(address & 0x1F));
    }
    cartridge_2600_.watch(address, value, false);
    return value;
  }
  void write_2600(std::uint16_t address, std::uint8_t value) {
    address &= kMask2600;
    if ((address & kChip2600) != 0) {
      cartridge_2600_.write(address, value);
      return;
    }
    if ((address & kNotTia) == 0) {
      tia_.write(static_cast<std::uint8_t>(address & 0x3F), value);
    } else if ((address & kNotRam) == 0) {
      debug_.ram_access(address, true);
      riot_ram_[address & 0x7FU] = value;
    } else {
      riot_.write(static_cast<std::uint8_t>(address & 0x1F), value);
      update_inputs();
    }
    cartridge_2600_.watch(address, value, true);
  }
  [[nodiscard]] std::uint8_t peek_2600(std::uint16_t address) const {
    address &= kMask2600;
    if ((address & kChip2600) != 0) {
      return cartridge_2600_.peek(address);
    }
    if ((address & kNotTia) == 0) {
      return tia_.peek(static_cast<std::uint8_t>(address & 0x0F));
    }
    return (address & kNotRam) == 0 ? riot_ram_[address & 0x7FU]
                                    : riot_.peek(static_cast<std::uint8_t>(address & 0x1F));
  }

  void poke(std::uint16_t address, std::uint8_t value) {
    if (as_2600_) {
      if ((address & (kChip2600 | kNotTia | kNotRam)) == kNotTia) {
        riot_ram_[address & 0x7FU] = value;
      }
    } else if (place_of(address) == Place::Ram) {
      ram_[ram_place(address)] = value;
    }
  }

  // ---- emu::SaveRam: the High Score Cartridge's ----
  [[nodiscard]] std::string save_ram_name() const override { return "Atari7800-scores"; }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override { return {score_ram_.begin(), score_ram_.end()}; }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    score_ram_.fill(0xFF);
    std::copy_n(data.begin(), std::min(data.size(), score_ram_.size()), score_ram_.begin());
  }

  // ---- emu::OnScreenKeyboard: the console's switches and the 2600's keypads ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override {
    auto rows = controllers_.layout();
    KeyCap pause;
    pause.control = "Pause";
    pause.label = "PAUSE";
    pause.width = 1.5f;
    pause.accent = true;
    rows.front().keys.insert(rows.front().keys.begin(), pause);
    return rows;
  }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"atari7800"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override {
    std::vector<std::string> lit;
    if (switches_.expert[0]) {
      lit.emplace_back("Toggle Left Difficulty");
    }
    if (switches_.expert[1]) {
      lit.emplace_back("Toggle Right Difficulty");
    }
    if (!switches_.colour) {
      lit.emplace_back("Toggle Colour");
    }
    return lit;
  }

  const Model& model_;
  MessageSink message_;
  std::vector<std::uint8_t> bios_;      // empty without one
  std::vector<std::uint8_t> score_rom_; // empty without the High Score Cartridge
  std::array<std::optional<Controller>, 2> wanted_controllers_{};
  std::array<Controller, 2> plugged_{};

  Controllers controllers_;
  atari2600::Switches switches_;
  std::size_t gun_x_ = 0;
  std::size_t gun_y_ = 0;
  std::size_t pause_button_ = 0;
  bool pause_ = false;
  std::int32_t aim_x_ = 0;
  std::int32_t aim_y_ = 0;

  Cpu cpu_;
  Maria maria_;
  Tia tia_;
  devices::Mos6530 riot_{devices::Mos6530::Part::Riot6532};
  devices::Pokey pokey_;
  Cartridge cartridge_;
  Cartridge2600 cartridge_2600_;
  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint8_t, 128> riot_ram_{};
  std::array<std::uint8_t, 0x800> score_ram_{};
  std::uint8_t bus_ = 0xFF; // what the data lines had last
  std::uint8_t control_ = 0;
  bool as_2600_ = false;

  int line_clock_ = 0;
  bool had_bus_ = false; // MARIA, in this line
  bool waiting_ = false; // the processor, for the next
  bool slow_ = false;    // the access of this cycle was one of the slow ones
  bool frame_over_ = false;
  // As a 2600:
  int tv_line_ = 0;     // since the vertical sync
  int frame_lines_ = 0; // since the last frame ended
  bool syncing_ = false;

  std::vector<std::uint8_t> numbers_; // the picture in colour numbers
  std::vector<std::uint32_t> picture_;
  int amplitude_ = 0;
  int level_ = 0;

  SlotBay bay_;
  ImageSlot cartridge_slot_;
  M6502Debug<Cpu> debug_;
  BusDomain bus_domain_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain riot_ram_domain_{"RIOT RAM", std::span<std::uint8_t>(riot_ram_)};
  ByteSpanDomain rom_domain_{"Cartridge", std::span<std::uint8_t>{}, false};
  ByteSpanDomain cartridge_ram_domain_{"Cartridge RAM", cartridge_.ram()};
};

class Atari7800Factory final : public CoreFactory {
public:
  std::vector<MachinePreset> presets() const override { return model_presets(sync_schema(), "model", ""); }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"atari7800",
                                "",
                                "Atari 7800",
                                "Atari 7800 ProSystem",
                                "Vitrine contributors",
                                "Atari's console of 1986, whose picture chip moves far more than others of its time, "
                                "and which plays the 2600's cartridges too.",
                                "Atari",
                                1986};
    return kInfo;
  }

  std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"ntsc", "Atari SALLY (6502C), 1.79 MHz", "Atari MARIA, 320 dots a line, 256 colours; TIA for 2600 games",
         "TIA, 2 voices; POKEY in some cartridges", "4K", "cartridge"},
        {"pal", "Atari SALLY (6502C), 1.77 MHz", "Atari MARIA, 320 dots a line, 256 colours; TIA for 2600 games",
         "TIA, 2 voices; POKEY in some cartridges", "4K", "cartridge"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model",
                      "The console. A game wants the one of its own country: with another its colours are wrong and "
                      "its speed may be.",
                      "ntsc", {{"ntsc", "Atari 7800 (America)"}, {"pal", "Atari 7800 (Europe)"}});
      schema.add_bool("bios", "Console ROM",
                      "Start with Atari's screen. The American one plays a cartridge without Atari's signature as a "
                      "2600's, so turn it off for new games that don't start. Without its file a cartridge starts at "
                      "once.",
                      true);
      std::vector<SettingOption> controllers = {{"auto", "What the game wants"}};
      for (const ControllerName& controller : kControllers) {
        controllers.push_back({controller.value, controller.label});
      }
      schema.add_enum("left", "Left controller", "What is in the left port.", "auto", controllers);
      schema.add_enum("right", "Right controller", "What is in the right port.", "auto", controllers);
      schema.add_bool("left_expert", "Left difficulty A", "Where the switch stands at the start.", false);
      schema.add_bool("right_expert", "Right difficulty A", "The same for the right-hand player.", false);
      schema.add_bool("hsc", "High Score Cartridge",
                      "Goes between the console and a cartridge, and keeps the best scores of the games that know it.",
                      false);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The console's own voices.", 75, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {kUsRom,
         "Console ROM",
         false,
         {{"d9d134bb6b36907c615a594cc7688f7bfcef5b43", 0x1000, "7800.u7", KnownDump::Status::Ideal},
          {"14584b1eafe9721804782d4b1ac3a4a7313e455f", 0x4000, "c300558-001a.u7", KnownDump::Status::Acceptable}}},
        {kEuropeanRom,
         "Console ROM (Europe, with Asteroids)",
         false,
         {{"5a140136a16d1d83e4ff32a19409ca376a8df874", 0x4000, "c300558-001b.u7", KnownDump::Status::Ideal}}},
        {kScoreRom,
         "High Score Cartridge",
         false,
         {{"a3af676991391a6dd716c79022d4947206b78164", 0x1000, "hiscore.bin", KnownDump::Status::Ideal}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto all = Controllers::bindings();
    all["P1 Button"] += ", Mouse Left";
    all["Pause"] = "P, Pad1 Y";
    return all;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Console>(params, find_model(params.sync_settings.get_string("model")));
  }
};

} // namespace

const emu::CoreFactory& atari7800_factory() {
  static const Atari7800Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
