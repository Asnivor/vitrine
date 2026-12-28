// SPDX-License-Identifier: GPL-3.0-or-later
// copyright-holders:Juergen Buchmueller, Angelo Salese (GPL-2.0-or-later)
// Derived from: MAME @ db241df3f0 src/mame/atari/atari400.cpp (the 5200's map, the keypad's codes)
// Modifications: Copyright (C) 2026 Vitrine contributors. Vitrine's own machine, on the parts of its Atari 8-bit core.

// Atari's 5200 SuperSystem of 1982: the 400's processor, ANTIC, GTIA and POKEY with another map, 16K of memory, 2K of
// ROM and no PIA. Its sticks are potentiometers that POKEY measures, and their keypads are POKEY's keyboard.
//
//   0000h  16K of RAM
//   4000h  the cartridge, to BFFFh
//   C000h  GTIA, to CFFFh. CONSOL's lines go out: 0 and 1 choose the controller whose keys and upper buttons POKEY
//          sees, and 2 lets current into the sticks
//   D400h  ANTIC
//   E800h  POKEY, to EFFFh
//   F800h  the ROM, at F000h as well
//
// See docs/atari5200.md.

#include "cores/atari5200/atari5200.h"

#include "cores/atari5200/cartridge.h"
#include "cores/atari5200/controls.h"
#include "cores/atari800/bus_timing.h"
#include "cores/atari800/screen.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/m6502_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/m6502/m6502.h"
#include "devices/sound/pokey/pokey.h"
#include "devices/video/antic/antic.h"
#include "devices/video/gtia/gtia.h"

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
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using atari5200::Cartridge;
using atari5200::Controls;

constexpr int kClockHz = 1'789'773; // half the colour subcarrier
constexpr int kLineCycles = 114;
constexpr int kLines = 262;
constexpr std::size_t kRomSize = 0x800;

struct Model {
  std::string_view value;
  std::string_view name;
  std::size_t sockets;
  std::array<const char*, 3> roms; // its own and what else will do
};
constexpr const char* kFourPortRom = "atari5200.os";
constexpr const char* kTwoPortRom = "atari5200.os_a";
constexpr const char* kAltirraRom = "atari5200.altirra_os";
constexpr std::array<Model, 2> kModels = {
    {{"a5200", "Atari 5200 (four controllers)", 4, {kFourPortRom, kTwoPortRom, kAltirraRom}},
     {"a5200a", "Atari 5200 (two controllers)", 2, {kTwoPortRom, kFourPortRom, kAltirraRom}}}};

const Model& find_model(std::string_view value) {
  const auto found = std::ranges::find(kModels, value, &Model::value);
  return found != kModels.end() ? *found : kModels.front();
}

class Console;

struct Link {
  Console* machine_;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
};

class Console final : public MachineBase, private OnScreenKeyboard {
  using Cpu = devices::M6502<Link>;
  friend Link;

public:
  Console(const CoreCreateParams& params, const Model& model)
      : MachineBase(std::string(model.name), kClockHz, kLineCycles * kLines), model_(model),
        controls_(controller_, std::min(plugged_in(params.sync_settings), model.sockets),
                  params.sync_settings.get_string("controller1") == "trak_ball"),
        rom_(find_rom(params, model)), link_{this}, cpu_(link_, devices::M6502Variant::Nmos6502),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"a52", "car", "bin", "rom"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) { Cartridge::check(image); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              cartridge_.insert(image);
              cartridge_domain_.rebind(cartridge_.rom());
              if (!restored) {
                power_on();
              }
            }),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_domain_([this](std::uint16_t address) { return peek(address); },
                    [this](std::uint16_t address, std::uint8_t value) {
                      if (address < kRamSize) {
                        ram_[address] = value;
                      }
                    }) {
    add_power_buttons();
    bay_.attach(cartridge_slot_);
    add_domain(ram_domain_);
    add_domain(bus_domain_);
    add_domain(cartridge_domain_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    controls_.sample(input);
    for (std::size_t player = 0; player < Controls::kMost; ++player) {
      gtia_.set_trigger(static_cast<int>(player), controls_.fire(player));
    }
    connect();
    do {
      run_cycle();
    } while (!antic_.take_frame_end());
    if (flags.render_video) {
      screen_.draw(gtia_.frame());
    }
    return end_frame(flags, frame_cycle_);
  }

  [[nodiscard]] VideoView video() const override { return screen_.view(); }

  void put_settings(const SettingsValues& settings) override {
    screen_.configure(settings);
    pokey_.set_nonlinear(settings.get_bool("nonlinear_mixing"));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    cartridge_slot_.sync_state(archive);
    archive.section("atari5200", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("bus", bus_);
      cartridge_.sync_state(archive);
      controls_.sync_state(archive);
      timing_.sync_state(archive);
      cpu_.sync_state(archive);
      antic_.sync_state(archive);
      gtia_.sync_state(archive);
      pokey_.sync_state(archive);
    });
  }

  // ---- ANTIC's side of the bus ----
  [[nodiscard]] std::uint8_t antic_read(std::uint16_t address) {
    bus_ = is_chip(address) ? kIdle : memory(address);
    return bus_;
  }
  [[nodiscard]] std::uint8_t bus_data() const { return bus_; }

private:
  static constexpr std::size_t kRamSize = 0x4000;
  static constexpr std::uint16_t kGtia = 0xC000;
  static constexpr std::uint16_t kAntic = 0xD400;
  static constexpr std::uint16_t kPokey = 0xE800;
  static constexpr std::uint16_t kRom = 0xF000;
  static constexpr std::uint8_t kIdle = 0xFF;
  static constexpr int kConsol = 0x1F;

  [[nodiscard]] static std::size_t plugged_in(const SettingsValues& sync) {
    return sync.get_string("controllers") == "4" ? 4 : 2;
  }

  [[nodiscard]] static std::vector<std::uint8_t> find_rom(const CoreCreateParams& params, const Model& model) {
    const bool own = params.sync_settings.get_string("os") != "Altirra";
    for (const char* id : model.roms) {
      if (!own && std::string_view(id) != kAltirraRom) {
        continue;
      }
      auto rom = params.firmware ? params.firmware(id) : std::nullopt;
      if (rom && rom->size() == kRomSize) {
        return std::move(*rom);
      }
    }
    throw std::runtime_error("The 5200 has no ROM: AltirraOS's firmware file (firmware/atari800) is missing.");
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    cpu_.power_on();
    antic_.reset_cold();
    gtia_.reset();
    pokey_.reset();
    timing_.reset();
    cartridge_.reset();
    bus_ = kIdle;
    gtia_.begin_line(0, false, true);
    connect();
  }
  // It has no such button: the switch, off and on. The keypad's Reset is a key like the others.
  void reset_line() override { power_on(); }

  // ---- the clock ----
  void run_cycle() {
    const bool halted = antic_.step(*this, gtia_);
    timing_.before_cpu(cpu_, antic_, halted, pokey_.irq());
    if (!halted) {
      debug_.tick();
      timing_.after_cpu(cpu_);
    }
    timing_.end_cycle(cpu_, antic_);
    pokey_.tick(synth_, sound_time());
    antic_.advance(gtia_);
    advance_clock(1);
  }

  // ---- the controllers ----
  // What CONSOL's lines let POKEY see. A key answers whatever the scan's lines 0 and 5 are, as they aren't wired, and
  // the upper button is on the line for Shift, Control and Break.
  void connect() {
    const std::uint8_t lines = gtia_.console_out();
    const std::size_t player = lines & (model_.sockets - 1);
    std::uint64_t scan = 0;
    const std::uint64_t keys = controls_.keys(player);
    for (std::uint32_t code = 1; code < 16; ++code) {
      constexpr std::uint64_t kPlaces = 0x3'0000'0003; // both of line 0, for both of line 5
      if ((keys >> code & 1) != 0) {
        scan |= kPlaces << (code * 2);
      }
    }
    pokey_.set_keys(scan);
    const bool upper = controls_.upper(player);
    pokey_.set_shift(upper);
    pokey_.set_control(upper);
    pokey_.set_break(upper);
    const bool powered = (lines & 4) != 0;
    for (int pot = 0; pot < static_cast<int>(Controls::kMost * 2); ++pot) {
      const auto at = static_cast<std::size_t>(pot);
      pokey_.set_pot(pot, powered ? controls_.pot(at / 2, at % 2) : Controls::kNothing);
    }
  }

  // ---- the bus ----
  [[nodiscard]] static bool is_chip(std::uint16_t address) { return address >= kGtia && address < kRom; }

  [[nodiscard]] std::uint8_t memory(std::uint16_t address) {
    if (address < kRamSize) {
      return ram_[address];
    }
    return address < kGtia ? cartridge_.read(address, bus_) : rom_[address % kRomSize];
  }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < kRamSize) {
      return ram_[address];
    }
    if (address < kGtia) {
      return cartridge_.peek(address, kIdle);
    }
    if (address >= kRom) {
      return rom_[address % kRomSize];
    }
    switch (address >> 8) {
    case 0xD4:
      return antic_.read(address & 0x0F);
    case 0xE8:
    case 0xE9:
    case 0xEA:
    case 0xEB:
    case 0xEC:
    case 0xED:
    case 0xEE:
    case 0xEF:
      return pokey_.peek(address & 0x0F);
    default:
      return address < kGtia + 0x1000 ? gtia_.peek(address & 0x1F) : kIdle;
    }
  }

  std::uint8_t read(std::uint16_t address) {
    if (is_chip(address)) {
      bus_ = read_chip(address);
      return bus_;
    }
    if (address < kRamSize) {
      debug_.ram_access(address, false);
    }
    bus_ = memory(address);
    return bus_;
  }
  [[nodiscard]] std::uint8_t read_chip(std::uint16_t address) {
    if (address < kGtia + 0x1000) {
      const int reg = address & 0x1F;
      polled_ = polled_ || (reg >= 0x10 && reg <= 0x13);
      return gtia_.read(reg, antic_.x());
    }
    if ((address & 0xFF00) == kAntic) {
      return antic_.read(address & 0x0F);
    }
    if (address >= kPokey) {
      const int reg = address & 0x0F;
      polled_ = polled_ || reg <= 0x09 || reg == 0x0F;
      return pokey_.read(reg);
    }
    return bus_;
  }

  void write(std::uint16_t address, std::uint8_t value) {
    bus_ = value;
    if (address < kRamSize) {
      ram_[address] = value;
      debug_.ram_access(address, true);
    } else if (address < kGtia) {
      cartridge_.write(address);
    } else if (is_chip(address)) {
      debug_.port_write(address, value);
      write_chip(address, value);
    }
  }
  void write_chip(std::uint16_t address, std::uint8_t value) {
    if (address < kGtia + 0x1000) {
      const int reg = address & 0x1F;
      gtia_.write(reg, value, antic_.x());
      if (reg == kConsol) {
        connect();
      }
    } else if ((address & 0xFF00) == kAntic) {
      antic_.write(address & 0x0F, value, gtia_);
    } else if (address >= kPokey) {
      pokey_.write(address & 0x0F, value, synth_, sound_time());
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return controls_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"atari5200"}; }

  const Model& model_;
  Controls controls_;
  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, kRamSize> ram_{};
  std::uint8_t bus_ = kIdle; // the last byte on it, for reads that nothing answers
  Link link_;
  Cpu cpu_;
  devices::Antic antic_;
  devices::Gtia gtia_;
  devices::Pokey pokey_;
  atari800::BusTiming timing_;
  atari800::Screen screen_{false};
  Cartridge cartridge_;
  SlotBay bay_;
  ImageSlot cartridge_slot_;

  M6502Debug<Cpu> debug_;
  BusDomain bus_domain_;
  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain cartridge_domain_{"Cartridge", cartridge_.rom(), false};
  ByteSpanDomain rom_domain_{"ROM", rom_, false};
};

std::uint8_t Link::read(std::uint16_t address) { return machine_->read(address); }
void Link::write(std::uint16_t address, std::uint8_t value) { machine_->write(address, value); }

class Atari5200Factory final : public CoreFactory {
public:
  std::vector<MachinePreset> presets() const override { return model_presets(sync_schema(), "model", ""); }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"atari5200",
                                "",
                                "Atari 5200",
                                "Atari 5200 SuperSystem",
                                "Vitrine contributors",
                                "Atari's console of 1982: the 400 computer's chips, with sticks that are measured "
                                "instead of switched and a keypad on each.",
                                "Atari",
                                1982};
    return kInfo;
  }

  std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "MOS 6502C, 1.79 MHz", "Atari ANTIC and GTIA", "Atari POKEY", "16K", "cartridge"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      std::vector<SettingOption> models;
      for (const Model& model : kModels) {
        models.push_back({std::string(model.value), std::string(model.name)});
      }
      schema.add_enum(
          "model", "Model",
          "The first 5200s had sockets for four controllers. From 1983 there were two, and a ROM with which a "
          "few of the earlier cartridges don't start.",
          "a5200", models);
      schema.add_enum("controllers", "Controllers plugged in",
                      "Few games are for more than two. The model with two sockets takes no more.", "2",
                      {{"2", "Two"}, {"4", "Four"}});
      schema.add_enum("controller1", "First controller",
                      "The Trak-Ball follows the mouse. Centipede, Missile Command and others know it by themselves or "
                      "from their options.",
                      "joystick", {{"joystick", "Joystick"}, {"trak_ball", "Trak-Ball"}});
      schema.add_enum("os", "ROM",
                      "Atari's ROM, or AltirraOS, a free replacement that comes with Vitrine. Automatic: Atari's if "
                      "it is there.",
                      "Auto", {{"Auto", "Automatic"}, {"Altirra", "AltirraOS"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      atari800::Screen::add_settings(schema);
      schema.add_bool("nonlinear_mixing", "POKEY output curve",
                      "Mix POKEY's four channels through its measured output curve rather than adding them plainly.",
                      true);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    using Status = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {kFourPortRom,
         "5200 ROM",
         false,
         {{"6ad7a1e8c9fad486fbec9498cb48bf5bc3adc530", kRomSize, "5200 ROM (CO19156)", Status::Ideal}}},
        {kTwoPortRom,
         "5200 ROM, the model with two sockets",
         false,
         {{"1d2a3f00109d75d2d79fecb565775eb95b7d04d5", kRomSize, "5200 ROM (CO19156A)", Status::Ideal}}},
        {kAltirraRom,
         "AltirraOS (5200)",
         true,
         {{"4d39662841c2045bd050c52bb44429b221ba9d6b", kRomSize, "AltirraOS for the 5200", Status::Acceptable}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return Controls::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Console>(params, find_model(params.sync_settings.get_string("model")));
  }
};

} // namespace

const emu::CoreFactory& atari5200_factory() {
  static const Atari5200Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
