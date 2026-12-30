// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Dan Boris, hap
// Derived from: MAME @ db241df3f0 src/mame/entex/advision.cpp (what the processors' pins are wired to, the clocks and
// the firmware set) Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Vitrine's own machine.

// Entex's Adventure Vision of 1982: an 8048 at 11 MHz with 1K of ROM inside it, 1K of RAM beside it, a column of forty
// red lights in a turning mirror and a COP411L for the sound.
//
//   program  000h  the 8048's own ROM, or the cartridge while P12 is high
//            400h  the cartridge, 4K from 000h
//   data     00h   256 bytes of the RAM, P10 and P11 say which. What is read goes to the lights' latches too, or
//                  resets the sound processor, as P25 to P27 say
//   P13-P17  the stick and the buttons
//   P24      puts the latches on the lights; P24 to P27 are the sound's order as well
//   T1       the mirror's pulse, low
//
// See docs/advision.md.

#include "cores/advision/advision.h"

#include "cores/advision/mirror.h"
#include "cores/advision/sound.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/mcs48_debug.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/mcs48/mcs48.h"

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
using advision::Mirror;
using advision::Sound;

constexpr int kClockHz = 11'000'000;
constexpr int kMachineCycle = 15;
constexpr int kInternalRam = 64;

// The mirror turns about seven times a second, and shows a picture with each of its two sides. A frame is a quarter of
// a half turn, so that the controls are looked at often enough.
constexpr int kFramesInTurn = 4;
constexpr int kFrameClocks = kClockHz / (14 * kFramesInTurn);

constexpr std::size_t kBiosSize = 0x400;
constexpr std::size_t kSoundSize = 0x200;
constexpr std::size_t kCartridgeSize = 0x1000;

struct Rom {
  const char* id;
  const char* description;
  const char* label;
  std::size_t size;
  const char* sha1;
};
constexpr Rom kBios = {"advision.bios", "The 8048's ROM", "ins8048-11kdp_n.u5", kBiosSize,
                       "bf7b0663e9125c9bfb950232eab627d9dbda8460"};
constexpr Rom kSoundProgram = {"advision.sound", "The sound processor's ROM", "cop411l-kcn_n.u8", kSoundSize,
                               "8b6f8c30dd3e9d8e43f1ea20fba2361b383790eb"};

[[nodiscard]] std::vector<std::uint8_t> load(const Rom& rom, const FirmwareProvider& firmware) {
  auto bytes = firmware ? firmware(rom.id) : std::nullopt;
  if (!bytes) {
    throw std::runtime_error("The Adventure Vision needs its firmware: " + std::string(rom.description) + " (" +
                             rom.label + ")");
  }
  bytes->resize(rom.size);
  return std::move(*bytes);
}

void check_cartridge(std::span<const std::uint8_t> image) {
  if (image.size() != kCartridgeSize) {
    throw std::runtime_error("This isn't a cartridge for the Adventure Vision: they have 4K.");
  }
}

class AdventureVision;
struct MainLink {
  AdventureVision* machine;
  [[nodiscard]] std::uint8_t port_in(int port);
  void port_out(int port, std::uint8_t value);
  [[nodiscard]] std::uint8_t bus_in() { return 0xFF; }
  void bus_out(std::uint8_t /*value*/) {}
  [[nodiscard]] bool t0() const { return true; }
  [[nodiscard]] bool t1() const;
  [[nodiscard]] bool irq() const { return false; }
  [[nodiscard]] std::uint8_t external_in(std::uint8_t address);
  void external_out(std::uint8_t address, std::uint8_t value);
};
using Cpu = devices::Mcs48<MainLink>;

class AdventureVision final : public MachineBase {
  friend struct MainLink;

public:
  explicit AdventureVision(const CoreCreateParams& params)
      : MachineBase("Adventure Vision", kClockHz, kFrameClocks), bios_(load(kBios, params.firmware)),
        cpu_(MainLink{this}, {}, kInternalRam), sound_(load(kSoundProgram, params.firmware)),
        debug_(cpu_, clock_, [this](std::uint16_t address) { return program_[address % program_.size()]; }),
        ram_domain_("RAM", std::span(ram_)), internal_domain_("8048 RAM", cpu_.ram()),
        sound_domain_("Sound RAM", sound_.ram()), cartridge_domain_("Cartridge", std::span(cartridge_), false),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"bin", "rom"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) { check_cartridge(image); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              plug_in(image);
              if (!restored) {
                power_on();
              }
            }) {
    for (std::size_t index = 0; index < kControls.size(); ++index) {
      buttons_[index] = controller_.add_button(kControls[index].name, "Controls");
    }
    add_power_buttons();
    add_domain(ram_domain_);
    add_domain(internal_domain_);
    add_domain(sound_domain_);
    add_domain(cartridge_domain_);
    bay_.attach(cartridge_slot_);
    offer<MediaBay>(bay_);
    offer_debugger(debug_);
    put_settings(params.settings);
    plug_in({});
    power_on();
  }

  struct Control {
    const char* name;
    const char* host;
    std::uint8_t lines; // of port 1 that it pulls low
  };
  // The buttons share the stick's lines: each pulls two of them. The left and the right panel are wired to each other.
  static constexpr std::array<Control, 8> kControls = {{{"P1 Up", "Up, Pad1 Up", 0x20},
                                                        {"P1 Down", "Down, Pad1 Down", 0x10},
                                                        {"P1 Left", "Left, Pad1 Left", 0x80},
                                                        {"P1 Right", "Right, Pad1 Right", 0x40},
                                                        {"P1 Button 1", "Z, Space, Pad1 A", 0x30},
                                                        {"P1 Button 2", "X, Pad1 B", 0x50},
                                                        {"P1 Button 3", "C, Pad1 X", 0x08},
                                                        {"P1 Button 4", "V, Pad1 Y", 0x90}}};

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    pressed_ = 0;
    for (std::size_t index = 0; index < buttons_.size(); ++index) {
      pressed_ |= input.pressed(buttons_[index]) ? kControls[index].lines : std::uint8_t{0};
    }
    if (part_ == 0) {
      mirror_.start_turn(clock_);
    }
    part_ = (part_ + 1) % kFramesInTurn;
    while (frame_cycle_ < frame_cycles_) {
      step();
    }
    if (flags.render_video) {
      mirror_.draw();
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    constexpr int kShownHeight = 240; // the lights are higher than they are wide
    return {mirror_.pixels(), Mirror::kWidth, Mirror::kHeight, Mirror::kWidth, Mirror::kWidth, kShownHeight};
  }

  void put_settings(const SettingsValues& settings) override {
    constexpr int kLoudest = 12000;
    amplitude_ = static_cast<int>(settings.get_int("volume")) * kLoudest / 100;
    play();
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    cartridge_slot_.sync_state(archive);
    cpu_.sync_state(archive);
    sound_.sync_state(archive);
    mirror_.sync_state(archive);
    archive.section("advision", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("port1", port1_);
      archive.sync("part", part_);
      archive.sync("sound_time", sound_time_);
      archive.sync("heard", heard_);
      part_ %= kFramesInTurn;
    });
    choose_program();
  }

private:
  void plug_in(std::span<const std::uint8_t> image) {
    cartridge_.assign(kCartridgeSize, 0xFF);
    std::ranges::copy(image, cartridge_.begin());
    cartridge_domain_.rebind(std::span(cartridge_));
    inside_ = cartridge_;
    std::ranges::copy(bios_, inside_.begin());
    choose_program();
  }
  // P12 is the 8048's pin EA: high, all of the program is outside it.
  void choose_program() {
    program_ =
        (port1_ & 0x04) != 0 ? std::span<const std::uint8_t>(cartridge_) : std::span<const std::uint8_t>(inside_);
    cpu_.set_rom(program_);
  }

  void power_on() override {
    ram_.fill(0);
    std::ranges::fill(cpu_.ram(), std::uint8_t{0});
    part_ = 0;
    sound_time_ = 0;
    mirror_.power_on();
    sound_.power_on();
    cpu_.reset(); // the ports come up high: the program starts in the cartridge
    play();
  }
  void reset_line() override { power_on(); } // there is no such button: the switch, off and on

  void step() {
    debug_.instruction(cpu_.pc(), false);
    const int clocks = cpu_.step() * kMachineCycle;
    advance_clock(clocks);
    sound_time_ += clocks;
    mirror_.show_until(clock_);
    constexpr int kSoundCycle = kClockHz / (Sound::kClockHz / Sound::kPeriods);
    while (sound_time_ >= kSoundCycle) {
      sound_time_ -= kSoundCycle;
      sound_.cycle();
      play();
    }
  }
  void play() {
    const int level = sound_.level() * amplitude_ / Sound::kFull;
    if (level != heard_) {
      synth_.add_delta(sound_time(), level - heard_, level - heard_);
      heard_ = level;
    }
  }

  std::vector<std::uint8_t> bios_;
  std::vector<std::uint8_t> cartridge_ = std::vector<std::uint8_t>(kCartridgeSize, 0xFF);
  std::vector<std::uint8_t> inside_;      // the same with the 8048's own ROM in front
  std::span<const std::uint8_t> program_; // the one of the two that runs
  std::array<std::uint8_t, 0x400> ram_{};
  std::array<std::size_t, kControls.size()> buttons_{};
  std::uint8_t pressed_ = 0; // this frame's input (not state)
  std::uint8_t port1_ = 0;
  int part_ = 0; // of the half turn
  int sound_time_ = 0;
  int heard_ = 0;     // the level in the synthesizer
  int amplitude_ = 0; // a setting (not state)
  Mirror mirror_;
  Cpu cpu_;
  Sound sound_;
  Mcs48Debug<Cpu> debug_;
  ByteSpanDomain ram_domain_;
  ByteSpanDomain internal_domain_;
  ByteSpanDomain sound_domain_;
  ByteSpanDomain cartridge_domain_;
  SlotBay bay_;
  ImageSlot cartridge_slot_;
};

std::uint8_t MainLink::port_in(int port) {
  if (port != 1) {
    return 0xFF;
  }
  machine->polled_ = true;
  return static_cast<std::uint8_t>(~machine->pressed_);
}
void MainLink::port_out(int port, std::uint8_t value) {
  if (port == 1) {
    machine->port1_ = value;
    machine->choose_program();
  } else {
    machine->mirror_.control(value, machine->clock_);
    machine->sound_.put_order(static_cast<std::uint8_t>(value >> 4));
  }
}
bool MainLink::t1() const { return !machine->mirror_.pulse(machine->clock_); }
std::uint8_t MainLink::external_in(std::uint8_t address) {
  constexpr std::uint8_t kSoundReset = 6; // beside the five latches
  const std::uint8_t value = machine->ram_[static_cast<std::size_t>(machine->port1_ & 3) << 8 | address];
  if (machine->mirror_.select() == kSoundReset) {
    machine->sound_.set_reset((value & 1) == 0);
  } else {
    machine->mirror_.data(value);
  }
  return value;
}
void MainLink::external_out(std::uint8_t address, std::uint8_t value) {
  machine->ram_[static_cast<std::size_t>(machine->port1_ & 3) << 8 | address] = value;
}

class AdventureVisionFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"advision",
                                "",
                                "Adventure Vision",
                                "Entex Adventure Vision",
                                "Vitrine contributors",
                                "A tabletop console whose picture is forty red lights, seen in a mirror that turns.",
                                "Entex",
                                1982};
    return kInfo;
  }

  bool flat_screen(std::string_view /*model*/) const override { return true; }
  std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {{"", "Intel 8048, 11 MHz", "40 LEDs and a turning mirror, 150 by 40",
                                             "COP411L, 1-bit", "64 bytes in the 8048, 1 KB", "cartridge"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kNone;
    return kNone;
  }
  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The console's loudspeaker.", 50, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> all;
      for (const Rom* rom : {&kBios, &kSoundProgram}) {
        FirmwareRequirement needed;
        needed.id = rom->id;
        needed.description = rom->description;
        needed.required = true;
        needed.known_dumps.push_back({rom->sha1, rom->size, rom->label, KnownDump::Status::Ideal});
        all.push_back(std::move(needed));
      }
      return all;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> bindings = {{"Reset", "Backspace, Pad1 Start"}};
    for (const AdventureVision::Control& control : AdventureVision::kControls) {
      bindings[control.name] = control.host;
    }
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<AdventureVision>(params);
  }
};

} // namespace

const emu::CoreFactory& advision_factory() {
  static const AdventureVisionFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
