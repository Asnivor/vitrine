// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/nintendo/gb.cpp (the map and the panel's colours), copyright-holders
// Wilbert Pol

// Welback's Mega Duck of 1993, sold as the Cougar Boy too: a Game Boy's chip (devices/soc/game_boy) with its registers
// in another order, without a program of its own.
//
//   0000h  the cartridge's ROM, its upper half or all of it in banks
//   8000h  8K for the picture
//   C000h  8K of RAM
//   FE00h  the objects
//   FF00h  the chip's registers, 127 bytes of RAM and the interrupts' enable
//
// See docs/megaduck.md.

#include "cores/megaduck/megaduck.h"

#include "cores/gameboy/debug.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/slow_panel.h"
#include "devices/soc/game_boy/cartridge.h"
#include "devices/soc/game_boy/game_boy_chip.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using Chip = devices::GameBoyChip;
using devices::GameBoyCartridge;

constexpr int kClockHz = 4'194'304;
constexpr int kTicksPerCycle = 2;
constexpr int kFrameCycles = Chip::kTicksPerFrame / kTicksPerCycle;

struct Button {
  const char* control;
  Chip::Key key;
};
constexpr std::array<Button, Chip::kKeys> kButtons = {{{"P1 Up", Chip::kUp},
                                                       {"P1 Down", Chip::kDown},
                                                       {"P1 Left", Chip::kLeft},
                                                       {"P1 Right", Chip::kRight},
                                                       {"P1 Select", Chip::kSelect},
                                                       {"P1 Start", Chip::kStart},
                                                       {"P1 B", Chip::kB},
                                                       {"P1 A", Chip::kA}}};

// From the lightest, and the panel when it is off.
constexpr std::array<std::uint32_t, 5> kGreys = {0xFF6BA64A, 0xFF437A63, 0xFF255955, 0xFF12424C, 0xFF78AE56};

class Console final : public MachineBase {
public:
  explicit Console(const CoreCreateParams& params)
      : MachineBase("Mega Duck", kClockHz, kFrameCycles),
        chip_(Chip::Model::Dmg, cartridge_, synth_, Chip::Registers::MegaDuck),
        pixels_(static_cast<std::size_t>(Chip::kWidth) * Chip::kHeight, kGreys.back()),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"bin", "rom"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) { GameBoyCartridge::check_mega_duck(image); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              cartridge_.remove();
              if (!image.empty()) {
                cartridge_.insert_mega_duck(image);
              }
              cartridge_domain_.rebind(cartridge_.rom());
              if (!restored) {
                power_on(); // it goes in with the power off
              }
            }),
        debug_(chip_, clock_), bus_([this](std::uint16_t address) { return chip_.peek(address); },
                                    [this](std::uint16_t address, std::uint8_t value) { chip_.poke(address, value); }),
        ram_domain_("RAM", chip_.ram()), video_ram_domain_("Video RAM", chip_.video_ram()),
        oam_domain_("OAM", chip_.oam()), high_ram_domain_("High RAM", chip_.high_ram()) {
    for (std::size_t index = 0; index < kButtons.size(); ++index) {
      buttons_[index] = controller_.add_button(kButtons[index].control, "Controls");
    }
    add_power_buttons();
    bay_.attach(cartridge_slot_);
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(video_ram_domain_);
    add_domain(oam_domain_);
    add_domain(high_ram_domain_);
    add_domain(cartridge_domain_);
    offer<MediaBay>(bay_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    chip_.begin_sound_frame(frame_cycle_ * kTicksPerCycle);
    begin_frame(input);
    chip_.set_keys(keys(input));
    while (frame_cycle_ < kFrameCycles) {
      if (!chip_.waits()) {
        debug_.instruction(chip_.reg(Chip::kPC), chip_.interrupted());
      }
      half_cycles_ += chip_.step();
      advance_clock(half_cycles_ / kTicksPerCycle);
      half_cycles_ %= kTicksPerCycle;
      for (const Chip::Access& access : chip_.accesses()) {
        tell_debugger(access);
      }
    }
    chip_.finish_sound();
    polled_ = chip_.take_polled();
    draw();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {pixels_.data(), Chip::kWidth, Chip::kHeight, Chip::kWidth, Chip::kWidth, Chip::kHeight};
  }

  void put_settings(const SettingsValues& settings) override {
    chip_.set_volume(static_cast<int>(settings.get_int("volume")));
    slow_ = settings.get_bool("slow_lcd");
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("megaduck", 1, [&] {
      cartridge_slot_.sync_state(archive);
      cartridge_.sync_state(archive);
      chip_.sync_state(archive);
      archive.sync("half_cycles", half_cycles_);
      archive.sync_array("pixels", std::span(pixels_));
    });
  }

private:
  void power_on() override {
    constexpr std::uint32_t kSeed = 0;
    cartridge_.power_on();
    chip_.power_on(kSeed);
  }
  void reset_line() override { power_on(); }

  [[nodiscard]] unsigned keys(const InputFrame& input) const {
    constexpr unsigned kAcross = 1U << Chip::kLeft | 1U << Chip::kRight;
    constexpr unsigned kUpright = 1U << Chip::kUp | 1U << Chip::kDown;
    unsigned held = 0;
    for (std::size_t index = 0; index < kButtons.size(); ++index) {
      if (input.pressed(buttons_[index])) {
        held |= 1U << kButtons[index].key;
      }
    }
    // The cross rocks: it can't be down on both sides.
    for (const unsigned both : {kAcross, kUpright}) {
      if ((held & both) == both) {
        held &= ~both;
      }
    }
    return held;
  }

  void tell_debugger(const Chip::Access& access) {
    constexpr std::uint16_t kRegisters = 0xFF00;
    constexpr std::uint16_t kHighRam = 0xFF80;
    if (access.address >= kRegisters && access.address < kHighRam) {
      if (access.write) {
        debug_.port_write(access.address, access.value);
      }
    } else {
      debug_.ram_access(access.address, access.write);
    }
  }

  // The panel's dots take some pictures to follow.
  void draw() {
    constexpr int kSpeed = 8; // sixteenths of the way in a picture
    const auto& picture = chip_.picture();
    for (std::size_t at = 0; at < pixels_.size(); ++at) {
      const std::uint32_t wanted = picture[at] == Chip::kPanelOff ? kGreys.back() : kGreys[picture[at] & 3U];
      pixels_[at] = slow_ ? slow_dot(pixels_[at], wanted, kSpeed) : wanted;
    }
  }

  GameBoyCartridge cartridge_;
  Chip chip_;
  std::vector<std::uint32_t> pixels_;
  std::array<std::size_t, kButtons.size()> buttons_{};
  int half_cycles_ = 0;
  bool slow_ = true;

  ImageSlot cartridge_slot_;
  SlotBay bay_;
  gameboy::Debug debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_;
  ByteSpanDomain video_ram_domain_;
  ByteSpanDomain oam_domain_;
  ByteSpanDomain high_ram_domain_;
  ByteSpanDomain cartridge_domain_{"Cartridge", std::span<std::uint8_t>{}, false};
};

class MegaDuckFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"megaduck",
                                "",
                                "Mega Duck",
                                "Welback Mega Duck and Cougar Boy",
                                "Vitrine contributors",
                                "A handheld of 1993 that is a Game Boy inside, with cartridges of its own; the Cougar "
                                "Boy in South America.",
                                "Welback",
                                1993};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] emu::LcdDots lcd_dots(std::string_view /*model*/) const override { return emu::LcdDots::Light; }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "Sharp SM83, 4.19 MHz", "liquid crystal display of 160 by 144 dots, 4 greys",
         "2 pulses, 4-bit samples and noise, in stereo", "8K, 8K for the picture", "cartridge"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync;
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_bool("slow_lcd", "Slow LCD", "The panel is slow: what moves leaves a trail.", true);
      schema.add_int("volume", "Volume", "", 75, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return {{"P1 Up", "Up, Pad1 Up, Pad1 LStickUp"},
            {"P1 Down", "Down, Pad1 Down, Pad1 LStickDown"},
            {"P1 Left", "Left, Pad1 Left, Pad1 LStickLeft"},
            {"P1 Right", "Right, Pad1 Right, Pad1 LStickRight"},
            {"P1 A", "X, Pad1 A"},
            {"P1 B", "Z, Pad1 X, Pad1 B"},
            {"P1 Select", "Backspace, Pad1 Back"},
            {"P1 Start", "Return, Pad1 Start"}};
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Console>(params);
  }
};

} // namespace

const emu::CoreFactory& megaduck_factory() {
  static const MegaDuckFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
