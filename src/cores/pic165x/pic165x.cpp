// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/pic165x/pic165x.h"

#include "cores/handhelds/handheld.h"
#include "cores/pic165x/games.h"
#include "cores/pic165x/volume.h"
#include "cores/shared/pic165x_debug.h"
#include "devices/cpu/pic165x/pic165x.h"

#include <algorithm>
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
using handhelds::Button;
using pic165x::Counts;
using pic165x::Fade;
using pic165x::PicGame;
using pic165x::Pins;
using pic165x::Port;
using pic165x::Sound;
using pic165x::Volume;

[[nodiscard]] std::vector<const handhelds::Game*> tables() {
  std::vector<const handhelds::Game*> all;
  for (const PicGame* game : pic165x::games()) {
    all.push_back(&game->game);
  }
  return all;
}
[[nodiscard]] std::string firmware_name(const PicGame& game) { return "pic165x." + std::string(game.game.id); }

[[nodiscard]] std::vector<std::uint8_t> load(const PicGame& game, const FirmwareProvider& firmware) {
  auto bytes = firmware ? firmware(firmware_name(game)) : std::nullopt;
  if (!bytes) {
    throw std::runtime_error(std::string(game.game.name) + " needs its firmware: the chip's program (" + game.label +
                             ")");
  }
  return std::move(*bytes);
}

class PicMachine;

struct PicLink {
  PicMachine* machine;
  std::uint8_t port_in(int port);
  void port_out(int port, std::uint8_t value);
  void instruction(std::uint16_t pc);
};
using Chip = devices::Pic165x<PicLink>;

class PicMachine final : public handhelds::HandheldMachine {
public:
  PicMachine(const PicGame& game, const CoreCreateParams& params)
      : HandheldMachine(game.game, params.message), pic_(game), program_(load(game, params.firmware)),
        chip_(PicLink{this}, game.chip), debug_(chip_, clock_), ram_domain_("RAM", chip_.ram()),
        program_domain_("Program", std::span(program_), false) {
    chip_.set_rom(program_);
    add_domain(ram_domain_);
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
    while (frame_cycle_ < frame_cycles_) {
      // a cycle of the chip is four clocks, whose length a switch can change
      const int cycles = running_ ? chip_.step(pic_.counts == Counts::Cycles) : 1;
      advance_clock(cycles * instruction_cycles());
      sound_goes_on();
    }
    return end_handheld_frame(flags);
  }

  void sync_state(StateArchive& archive) override {
    sync_handheld(archive);
    chip_.sync_state(archive);
    archive.section("pins", 1, [&] {
      archive.sync("a", pins_.a);
      archive.sync("b", pins_.b);
      archive.sync("c", pins_.c);
      archive.sync("d", pins_.d);
      archive.sync("tone", pins_.tone);
      archive.sync("next_millisecond", next_millisecond_);
      archive.sync("running", running_);
      volume_.sync_state(archive);
      synthesiser_.sync_state(archive);
    });
  }

  // ---- the chip's pins ----
  void instruction_start(std::uint16_t address) { debug_.instruction(address, false); }
  [[nodiscard]] std::uint8_t port_in(Port port) {
    polled_ = polled_ || port == pic_.buttons;
    return static_cast<std::uint8_t>(~pic_.read(port, pins_, lines()));
  }
  void port_out(Port port, std::uint8_t value) {
    switch (port) {
    case Port::A:
      pins_.a = value;
      break;
    case Port::B:
      switch_off_ = switch_off_ || (pic_.sound == Sound::Synthesiser && (value & ~pins_.b & kSwitchesOff) != 0);
      pins_.b = value;
      if (pic_.counts == Counts::PortB0) {
        chip_.rtcc((value & 1) != 0);
      }
      break;
    case Port::C:
      pins_.c = value;
      if (pic_.counts == Counts::PortC7) {
        chip_.rtcc((value & 0x80) != 0);
      }
      break;
    case Port::D:
      pins_.d = value;
      break;
    }
    volume_follows();
    show();
  }

private:
  static constexpr std::uint8_t kSwitchesOff = 4; // B2 of the synthesiser, as it rises
  static constexpr Fade kFadeByB6{50 * Volume::kOne, 65'048};
  static constexpr Fade kFadeByC7{Volume::kOne, 65'471};
  static constexpr std::int64_t kToneHz = 3'500; // MAME's estimate

  [[nodiscard]] bool fades() const { return pic_.sound == Sound::FadingByB6 || pic_.sound == Sound::FadingByC7; }
  [[nodiscard]] const Fade& fade() const { return pic_.sound == Sound::FadingByB6 ? kFadeByB6 : kFadeByC7; }

  // What the pins do at once to the volume.
  void volume_follows() {
    if (fades()) {
      const bool filling = pic_.sound == Sound::FadingByB6 ? (pins_.b & 0x40) == 0 : (pins_.c & 0x80) == 0;
      if (filling) {
        volume_.fill(fade().filled);
      }
    } else if (pic_.sound == Sound::Synthesiser) {
      synthesiser_.pins(pins_.b);
    }
  }
  void show() {
    auto outputs = pic_.wire(pins_);
    if (!running_) {
      outputs = {};
    } else if (fades()) {
      outputs.speaker = volume_.apply(outputs.speaker);
    } else if (pic_.sound == Sound::Synthesiser) {
      outputs.speaker = synthesiser_.level();
    }
    put(outputs);
  }

  void sound_goes_on() {
    if (switch_off_) {
      switch_off_ = false;
      running_ = false;
      synthesiser_.clear();
      show();
      return;
    }
    if (pic_.sound == Sound::Gated) {
      const bool tone = ((clock_ * kToneHz * 2 / game_.clock_hz) & 1) != 0;
      if (tone != pins_.tone) {
        pins_.tone = tone;
        show();
      }
    }
    if (clock_ >= next_millisecond_) {
      constexpr int kMilliseconds = 1000;
      next_millisecond_ += game_.clock_hz / kMilliseconds;
      if (fades()) {
        volume_follows();
        volume_.millisecond(fade().kept);
        show();
      } else if (pic_.sound == Sound::Synthesiser) {
        synthesiser_.millisecond();
        show();
      }
    }
  }

  void start() {
    restart_handheld();
    running_ = true;
    switch_off_ = false;
    volume_.clear();
    synthesiser_.clear();
    pins_ = {};
    next_millisecond_ = clock_;
    chip_.reset();
    show();
  }
  void power_on() override {
    std::ranges::fill(chip_.ram(), std::uint8_t{0});
    start();
  }
  void reset_line() override { power_on(); } // the only reset that these games have is their switch

  const PicGame& pic_;
  std::vector<std::uint8_t> program_;
  Pins pins_;
  Volume volume_;
  pic165x::Synthesiser synthesiser_;
  std::int64_t next_millisecond_ = 0;
  bool running_ = true;
  bool switch_off_ = false; // the program has just asked for it
  Chip chip_;
  Pic165xDebug<Chip> debug_;
  ByteSpanDomain ram_domain_;
  ByteSpanDomain program_domain_;
};

std::uint8_t PicLink::port_in(int port) { return machine->port_in(static_cast<Port>(port)); }
void PicLink::port_out(int port, std::uint8_t value) { machine->port_out(static_cast<Port>(port), value); }
void PicLink::instruction(std::uint16_t pc) { machine->instruction_start(pc); }

class PicFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"pic165x",
                                "",
                                "Electronic games on General Instrument's PIC",
                                "PIC Games",
                                "Vitrine contributors",
                                "Electronic games of around 1980 on General Instrument's PIC1650 and PIC1655: Atari's "
                                "Touch Me, Ideal's Maniac and Flash, Lakeside's Le Boom, Tiger's Rocket Pinball, "
                                "Toytronic's Football and others.",
                                "Various",
                                1979};
    return kInfo;
  }

  bool flat_screen(std::string_view /*model*/) const override { return true; }
  std::span<const ModelParts> parts() const override {
    static constexpr const char* kPic1650 = "GI PIC1650A";
    static constexpr const char* kPic1655 = "GI PIC1655A";
    static constexpr const char* kSmall = "24 bytes";
    static constexpr const char* kLarge = "23 bytes";
    static constexpr const char* kFootball = "7 LED digits and 27 LEDs";
    static constexpr ModelParts kModels[] = {
        {"touchme", kPic1655, "2 LED digits and 4 LEDs", "1-bit", kSmall, "built in"},
        {"maniac", kPic1655, "2 LED digits", "1-bit", kSmall, "built in"},
        {"flash", kPic1655, "2 LED digits and 8 LEDs", "1-bit, fading", kSmall, "built in"},
        {"matchme", kPic1655, "8 lamps", "1-bit", kSmall, "built in"},
        {"melodym", kPic1655, "2 lamps", "1-bit", kSmall, "built in"},
        {"leboom", kPic1655, "1 LED", "1-bit, fading", kSmall, "built in"},
        {"sfxphasor", kPic1655, "None", "3-bit, fading", kSmall, "built in"},
        {"rockpin", kPic1650, "3 LED digits and 44 LEDs", "1-bit", kLarge, "built in"},
        {"hccbaskb", kPic1655, "2 LED digits and 26 LEDs", "1-bit", kSmall, "built in"},
        {"drdunk", kPic1655, "2 LED digits and 21 LEDs", "1-bit", kSmall, "built in"},
        {"ttfball", kPic1655, kFootball, "1-bit", kSmall, "built in"},
        {"ttfballa", "GI PIC1655", kFootball, "1-bit", kSmall, "built in"},
        {"us2pfball", kPic1650, "8 LED digits and 2 LEDs", "1-bit", kLarge, "built in"},
    };
    return kModels;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      handhelds::add_model_setting(schema, tables(), "touchme");
      return schema;
    }();
    return kSync;
  }
  const SettingsSchema& settings_schema() const override { return handhelds::handheld_settings(); }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> all;
      for (const PicGame* game : pic165x::games()) {
        FirmwareRequirement needed;
        needed.id = firmware_name(*game);
        needed.description = std::string(game->game.name) + ": program";
        needed.required = all.empty(); // the game that the start screen offers first
        needed.known_dumps.push_back({game->sha1, Chip::kRomBytes, game->label, KnownDump::Status::Ideal});
        all.push_back(std::move(needed));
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
    for (const PicGame* game : pic165x::games()) {
      if (game->game.id == model) {
        return std::make_unique<PicMachine>(*game, params);
      }
    }
    throw std::runtime_error("There is no such game: " + model);
  }
};

} // namespace

const emu::CoreFactory& pic165x_factory() {
  static const PicFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
