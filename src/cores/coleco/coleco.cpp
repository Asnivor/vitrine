// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/coleco/coleco.cpp (copyright-holders Mike Balfour, Ben Bruscella, Sean
// Young, Frank Palazzolo) and src/devices/bus/coleco/expansion/sgm.cpp (copyright-holders Dirk Best)

// Coleco's ColecoVision of 1982: a Z80A, a TMS9928A with 16K of its own, an SN76489A, 8K of ROM and 1K of RAM. The
// European one has a TMS9929A.
//
//   0000  the ROM, 8K             or, once port 7F has said so, 8K of the Super Game Module's RAM
//   2000  open                    or, once port 53 has, 24K of it to 7FFF
//   6000  the 1K of RAM, eight times over
//   8000  the cartridge, 32K
//
//   ports, decoded by A5 to A7
//   80  write: the controllers' keypads     A0  the video chip, A0 its MODE
//   C0  write: the controllers' sticks      E0  write: the SN76489A   read: a controller, A1 choosing which
//   50 to 53 and 7F are the Super Game Module's
//
// The video chip's interrupt is the Z80's NMI. The steering wheel, the ball and the Super Action Controllers' rollers
// have the ordinary one, a pulse for each step. See docs/coleco.md.

#include "cores/coleco/coleco.h"

#include "common/sha1.h"
#include "cores/coleco/controls.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cartridge_batteries.h"
#include "cores/shared/coleco_cartridge.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "devices/cpu/z80/z80.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/sn76489/sn76489.h"
#include "devices/video/tms9918/tms9918.h"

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

using namespace vitrine::emu;
using devices::Tms9918;

constexpr int kClockHz = 10'738'635 / 3; // the picture's crystal over three
constexpr int kSoundTick = 16;
constexpr int kSoundWait = 32; // cycles the SN76489A holds the CPU to take a byte

constexpr std::size_t kRomSize = 0x2000;
constexpr std::size_t kRamSize = 0x400;
constexpr std::uint16_t kRamBase = 0x6000;
constexpr std::uint16_t kCartridgeBase = 0x8000;
constexpr std::size_t kLowerSize = 0x2000; // the Super Game Module's RAM, in the ROM's place
constexpr std::size_t kUpperSize = 0x6000; // and from 2000h
constexpr std::uint8_t kFloating = 0xFF;

struct Model {
  const char* value;
  const char* label;
  bool pal;
  const char* rom;
  const char* rom_label;
  const char* sha1;
  bool with_game = false; // 16K of ROM, whose second half is a game in the cartridge's place, and no expansion socket
};
constexpr std::array<Model, 6> kModels = {
    {{"coleco", "ColecoVision", false, "coleco.bios", "ColecoVision ROM", "45bedc4cbdeac66c7df59e9e599195c778d86a92"},
     {"coleco_pal", "ColecoVision (Europe)", true, "coleco.bios_pal", "European ColecoVision ROM",
      "160077afb139943725c634d6539898db59f33657"},
     {"splice", "Splice Vision", false, "coleco.bios_splice", "Splice Vision ROM",
      "faffd3f2a42d38e13638c2d69d8e06f83de267c7"},
     {"onyx", "Microdigital Onyx (prototype)", false, "coleco.bios_onyx", "Onyx ROM",
      "f44263221e330b2590dffc1a6f43ed2591fe19be"},
     {"arcade", "Telegames Personal Arcade (Bit Corp. CZZ-50)", false, "coleco.bios_dina", "Dina ROM",
      "96aecec3712c94517103d894405bc98a7dafa440", true},
     {"dina", "Telegames Dina", true, "coleco.bios_dina", "Dina ROM", "96aecec3712c94517103d894405bc98a7dafa440",
      true}}};
constexpr std::size_t rom_size(const Model& model) { return model.with_game ? 2 * kRomSize : kRomSize; }

const Model& find_model(std::string_view value) {
  const auto found = std::ranges::find(kModels, value, &Model::value);
  return found != kModels.end() ? *found : kModels.front();
}

constexpr Tms9918::Model video_chip(const Model& model) {
  return model.pal ? Tms9918::Model::Tms9929A : Tms9918::Model::Tms9928A;
}
constexpr int frame_cycles(const Model& model) {
  return (model.pal ? 313 : 262) * Tms9918::kLineDots * 2 / 3; // three of the video chip's dots to two cycles
}

class Console;

struct Link {
  Console* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return kFloating; }
  void OnExecFetch(std::uint16_t /*address*/) {}
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

class Console final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  Console(const Model& model, const CoreCreateParams& params)
      : MachineBase("ColecoVision", kClockHz, frame_cycles(model)), model_(model), cpu_(Link{this}),
        vdp_(video_chip(model)),
        controls_(controller_, coleco::plugged_by_name(params.sync_settings.get_string("controllers"))),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"col", "rom", "bin"}, true},
            [](std::span<const std::uint8_t> image, const std::string&) { ColecoCartridge::check(image); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              batteries_.remove();
              cartridge_.insert(image);
              if (const auto kept = cartridge_.kept(); !kept.empty()) {
                const std::vector<std::uint8_t> erased(kept.size(), 0xFF);
                batteries_.add(sha1_hex(std::as_bytes(image)), kept, erased);
              }
              cartridge_domain_.rebind(std::span<std::uint8_t>(cartridge_.image()));
              if (!restored && running_) {
                power_on(); // it goes in with the power off
              }
            }),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto rom = params.firmware ? params.firmware(model.rom) : std::nullopt;
    if (!rom || rom->size() != rom_size(model)) {
      throw std::runtime_error(std::string("The ") + model.label + " needs its ROM (" + model.rom +
                               "): see the firmware manager.");
    }
    std::copy(rom->begin(), rom->end(), rom_.begin());
    if (params.sync_settings.get_bool("super_game_module") && !model.with_game) {
      module_ram_.resize(kLowerSize + kUpperSize);
    }
    sound_.set_variant(0x0009, 16, false); // an SN76489A
    module_sound_.set_variant(devices::Ay3891x::Variant::AY_3_8910);
    module_sound_.set_pan(devices::Ay3891x::Pan::Mono);
    module_sound_.init(kClockHz / 2, kClockHz, frame_cycles_);

    add_power_buttons();
    bay_.attach(cartridge_slot_);
    add_domain(ram_domain_);
    add_domain(bus_);
    if (module()) {
      module_domain_.rebind(std::span<std::uint8_t>(module_ram_));
      add_domain(module_domain_);
    }
    add_domain(picture_domain_);
    add_domain(cartridge_domain_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<SaveRam>(batteries_);
    offer<OnScreenKeyboard>(*this);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
    running_ = true;
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    controls_.begin_frame(input, clock_, frame_cycles_);
    if (controls_.turning()) {
      run_cpu<true>();
    } else {
      run_cpu<false>();
    }
    vdp_.run_to(dot());
    run_sound();
    sound_done_ -= frame_cycles_;
    if (module()) {
      module_sound_.end_frame(synth_);
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    constexpr int kWidth = Tms9918::kVisibleWidth;
    const int height = vdp_.visible_lines();
    // A dot's shape against a square one at 6.136 MHz and at 7.375 MHz, with the lines doubled
    const int width = model_.pal ? kWidth * 11 / 4 : kWidth * 16 / 7;
    return {vdp_.pixels(), kWidth, height, kWidth, width, height * 2};
  }

  void put_settings(const SettingsValues& settings) override {
    sound_.set_volume(static_cast<int>(settings.get_int("volume")));
    module_sound_.set_volume(static_cast<int>(settings.get_int("module_volume")));
    vdp_.set_palette(settings.get_string("palette") == "Datasheet" ? Tms9918::Palette::Datasheet
                                                                   : Tms9918::Palette::Memu);
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("coleco", 2, [&] {
      cartridge_slot_.sync_state(archive);
      if (archive.section_version() >= 2) {
        batteries_.sync_state(archive);
      }
      cartridge_.sync_state(archive);
      cpu_.sync_state(archive);
      vdp_.sync_state(archive);
      sound_.sync_state(archive);
      controls_.sync_state(archive);
      archive.sync_array("ram", std::span(ram_));
      if (module()) {
        module_sound_.sync_state(archive);
        archive.sync_array("module_ram", std::span(module_ram_));
      }
      archive.sync("lower_on", lower_on_);
      archive.sync("upper_on", upper_on_);
      archive.sync("sticks", sticks_);
      archive.sync("interrupt", interrupt_);
      archive.sync("stall", stall_);
      archive.sync("sound_done", sound_done_);
    });
    if (archive.is_reading()) {
      next_picture_event_ = vdp_.next_event();
    }
  }

private:
  [[nodiscard]] bool module() const { return !module_ram_.empty(); }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    std::fill(module_ram_.begin(), module_ram_.end(), std::uint8_t{0});
    vdp_.run_to(dot());
    vdp_.power_on();
    run_sound();
    sound_.reset(false);
    reset_line();
  }
  void reset_line() override {
    vdp_.run_to(dot());
    vdp_.reset();
    if (module()) {
      module_sound_.update(synth_, frame_cycle_);
      module_sound_.reset();
    }
    lower_on_ = false;
    upper_on_ = false;
    stall_ = 0;
    cartridge_.reset();
    cpu_.ResetLine();
    picture_changed();
  }

  // ---- time ----
  [[nodiscard]] std::int64_t dot() const { return clock_ * 3 / 2; }

  template <bool Turning>
  void run_cpu() {
    while (frame_cycle_ < frame_cycles_) {
      if (stall_ > 0) {
        --stall_;
      } else {
        cpu_.ExecuteOne();
      }
      advance_clock(1);
      if (dot() >= next_picture_event_) {
        vdp_.run_to(dot());
        picture_changed();
      }
      if constexpr (Turning) {
        controls_.run(clock_);
        cpu_.FlagI = controls_.interrupt(clock_);
      }
    }
  }

  void picture_changed() {
    next_picture_event_ = vdp_.next_event();
    const bool interrupt = vdp_.interrupt();
    if (interrupt != interrupt_) {
      interrupt_ = interrupt;
      cpu_.SetNonMaskableInterrupt(interrupt);
    }
  }

  void run_sound() {
    for (; sound_done_ + kSoundTick <= frame_cycle_; sound_done_ += kSoundTick) {
      const int at = std::clamp(sound_done_ + kSoundTick, 0, frame_cycles_ - 1);
      sound_.tick(false, 0, synth_, static_cast<std::uint32_t>(at));
    }
  }

  // ---- memory ----
  // Below the cartridge.
  [[nodiscard]] const std::uint8_t* own_memory(std::uint16_t address) const {
    if (address < kRomSize) {
      return lower_on_ ? &module_ram_[address] : &rom_[address];
    }
    if (upper_on_) {
      return &module_ram_[address];
    }
    return address >= kRamBase ? &ram_[address % kRamSize] : nullptr;
  }
  [[nodiscard]] bool plays_own_game(std::uint16_t address) const {
    return model_.with_game && cartridge_.size() == 0 && address >= kCartridgeBase &&
           address < kCartridgeBase + kRomSize;
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (plays_own_game(address)) {
      return rom_[kRomSize + address - kCartridgeBase];
    }
    if (address >= kCartridgeBase) {
      return cartridge_.peek(address - kCartridgeBase);
    }
    const std::uint8_t* byte = own_memory(address);
    return byte != nullptr ? *byte : kFloating;
  }
  std::uint8_t read(std::uint16_t address) {
    return address >= kCartridgeBase && !plays_own_game(address) ? cartridge_.read(address - kCartridgeBase)
                                                                 : peek(address);
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address < kRomSize) {
      if (lower_on_) {
        module_ram_[address] = value;
      }
    } else if (address < kCartridgeBase) {
      if (upper_on_) {
        module_ram_[address] = value;
      } else if (address >= kRamBase) {
        ram_[address % kRamSize] = value;
      }
    } else {
      cartridge_.write(address - kCartridgeBase, value);
    }
  }
  [[nodiscard]] bool is_ram(std::uint16_t address) const {
    return address < kRomSize ? lower_on_ : address < kCartridgeBase && (upper_on_ || address >= kRamBase);
  }

  // ---- ports ----
  std::uint8_t read_port(std::uint8_t port) {
    switch (port & 0xE0) {
    case 0x40:
      return module() && port == 0x52 ? static_cast<std::uint8_t>(module_sound_.read()) : kFloating;
    case 0xA0: {
      const std::uint8_t value = (port & 1) != 0 ? vdp_.read_status(dot()) : vdp_.read_data(dot());
      picture_changed();
      return value;
    }
    case 0xE0:
      polled_ = true;
      return controls_.read((port >> 1) & 1u, sticks_, clock_);
    default:
      return kFloating;
    }
  }

  void write_port(std::uint8_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    switch (port & 0xE0) {
    case 0x40:
    case 0x60:
      if (module()) {
        write_module(port, value);
      }
      break;
    case 0x80:
      sticks_ = false;
      break;
    case 0xA0:
      if ((port & 1) != 0) {
        vdp_.write_control(value, dot());
      } else {
        vdp_.write_data(value, dot());
      }
      picture_changed();
      break;
    case 0xC0:
      sticks_ = true;
      break;
    case 0xE0:
      run_sound();
      sound_.write_byte(value);
      stall_ += kSoundWait;
      break;
    default:
      break;
    }
  }

  void write_module(std::uint8_t port, std::uint8_t value) {
    constexpr std::uint8_t kUpperOn = 0x01;
    constexpr std::uint8_t kRomStays = 0x02;
    switch (port) {
    case 0x50:
      module_sound_.select_register(value & 0x0F);
      break;
    case 0x51:
      module_sound_.update(synth_, frame_cycle_);
      module_sound_.write(value);
      break;
    case 0x53:
      upper_on_ = (value & kUpperOn) != 0;
      break;
    case 0x7F:
      lower_on_ = (value & kRomStays) == 0;
      break;
    default:
      break;
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return controls_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"coleco"}; }

  const Model& model_;
  Cpu cpu_;
  Tms9918 vdp_;
  coleco::Controls controls_;
  ColecoCartridge cartridge_;
  CartridgeBatteries batteries_{"ColecoVision-cartridges"}; // the EEPROMs of the cartridges that have one
  ImageSlot cartridge_slot_;
  SlotBay bay_;
  devices::Sn76489 sound_;
  devices::Ay3891x module_sound_;

  std::array<std::uint8_t, 2 * kRomSize> rom_{};
  std::array<std::uint8_t, kRamSize> ram_{};
  std::vector<std::uint8_t> module_ram_; // the Super Game Module's, by its addresses; empty without one

  bool lower_on_ = false;  // its RAM in the ROM's place
  bool upper_on_ = false;  // and from 2000h
  bool sticks_ = false;    // the controllers show their sticks, not their keypads
  bool interrupt_ = false; // follows the video chip's
  bool running_ = false;   // a cartridge put in now switches the power
  int stall_ = 0;          // cycles the CPU still waits
  int sound_done_ = 0;     // cycles of this frame the SN76489A has run
  std::int64_t next_picture_event_ = 0;

  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain module_domain_{"Super Game Module", std::span<std::uint8_t>{}};
  ByteSpanDomain picture_domain_{"VRAM", std::span<std::uint8_t>(vdp_.vram())};
  ByteSpanDomain cartridge_domain_{"Cartridge", std::span<std::uint8_t>{}, false};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>(rom_), false};
};

// Every opcode fetch waits a cycle.
std::uint8_t Link::FetchMemory(std::uint16_t address) {
  ++machine_->stall_;
  return machine_->read(address);
}
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  if (machine_->is_ram(address)) {
    machine_->debug_.ram_access(address, false);
  }
  return machine_->read(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  if (machine_->is_ram(address)) {
    machine_->debug_.ram_access(address, true);
  }
  machine_->poke(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(static_cast<std::uint8_t>(port)); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  machine_->write_port(static_cast<std::uint8_t>(port), value);
}

class ColecoFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"coleco",
                                "",
                                "ColecoVision",
                                "Coleco ColecoVision",
                                "Vitrine contributors",
                                "Coleco's console of 1982, which came with Donkey Kong, with its steering wheel, ball "
                                "and Super Action Controllers and the later Super Game Module.",
                                "Coleco",
                                1982};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"coleco", "Zilog Z80A, 3.58 MHz", "TI TMS9928A", "SN76489A, AY-3-8910 in the Super Game Module",
         "1K (33K with the Super Game Module)", "cartridge"},
        {"coleco_pal", "Zilog Z80A, 3.58 MHz", "TI TMS9929A", "SN76489A, AY-3-8910 in the Super Game Module",
         "1K (33K with the Super Game Module)", "cartridge"},
        {"splice", "Zilog Z80A, 3.58 MHz", "TI TMS9928A", "SN76489A, AY-3-8910 in the Super Game Module",
         "1K (33K with the Super Game Module)", "cartridge"},
        {"onyx", "Zilog Z80A, 3.58 MHz", "TI TMS9928A", "SN76489A, AY-3-8910 in the Super Game Module",
         "1K (33K with the Super Game Module)", "cartridge"},
        {"arcade", "Zilog Z80A, 3.58 MHz", "TI TMS9928A", "SN76489A", "1K", "cartridge, a game built in"},
        {"dina", "Zilog Z80A, 3.58 MHz", "TI TMS9929A", "SN76489A", "1K", "cartridge, a game built in"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      std::vector<SettingOption> models;
      for (const Model& model : kModels) {
        models.push_back({model.value, model.label});
      }
      schema.add_enum(
          "model", "Model",
          "The American console, the European one that CBS sold, whose games run a sixth slower, "
          "Splice's and Microdigital's from Brazil, and Bit Corporation's of 1986 to 1988 with a game built "
          "in, which Telegames sold as the Personal Arcade and the Dina.",
          "coleco", std::move(models));
      schema.add_enum("controllers", "Controllers",
                      "Turbo, Dukes of Hazzard and Destructor want the steering wheel, Slither the Roller Controller, "
                      "Rocky and the sports games the Super Action Controllers.",
                      "hand",
                      {{"hand", "Hand controllers"},
                       {"super_action", "Super Action Controllers"},
                       {"driving", "Steering wheel and hand controller"},
                       {"roller", "Roller Controller"}});
      schema.add_bool(
          "super_game_module", "Super Game Module",
          "Opcode's module of 2012, 32K of memory and a second sound chip that many new games need. The old "
          "ones don't notice it. It doesn't fit the Personal Arcade and the Dina.",
          true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_enum("palette", "Colours", "The chip's colours as measured, or as its data manual gives them.", "Memu",
                      {{"Memu", "Measured"}, {"Datasheet", "Data manual"}});
      schema.add_int("volume", "Sound volume", "The console's SN76489A.", 75, 0, 100);
      schema.add_int("module_volume", "Super Game Module volume", "The module's AY-3-8910.", 75, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const Model& model : kModels) {
        if (list.empty() || list.back().id != model.rom) { // the last two have the same
          list.push_back({model.rom, model.rom_label, list.empty(), {{model.sha1, rom_size(model), model.rom_label}}});
        }
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return coleco::Controls::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Console>(find_model(params.sync_settings.get_string("model")), params);
  }
};

} // namespace

const emu::CoreFactory& coleco_factory() {
  static const ColecoFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
