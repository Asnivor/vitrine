// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/unicard/bbcbc.cpp (the map, the ports, the buttons' lines), copyright-holders
// Incog, Robbbert

// The BBC Bridge Companion of 1985: a console that teaches bridge, made by Unicard, with twelve buttons and cartridges
// of lessons.
//
//   0000h  its ROM, 16K
//   4000h  the cartridge, up to 32K
//   E000h  2K of RAM
//
// The ports 00h to 7Fh are a Z80 PIO, whose port B chooses a line of buttons and reads it; 80h and 81h a TMS9129, whose
// interrupt is the Z80's. It makes no sound. See docs/bbcbc.md.

#include "cores/bbcbc/bbcbc.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/z80pio/z80pio.h"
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
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using devices::Tms9918;

constexpr int kClockHz = 10'687'500 / 3; // the picture's crystal over three
constexpr int kFrameCycles = 313 * Tms9918::kLineDots * 2 / 3;
constexpr std::size_t kRomSize = 0x4000;
constexpr std::size_t kCartridgeSize = 0x8000;
constexpr std::uint16_t kRamBase = 0xE000;
constexpr std::size_t kRamSize = 0x800;
constexpr std::uint8_t kPictureData = 0x80;
constexpr std::uint8_t kPictureControl = 0x81;
constexpr const char* kRom = "bbcbc.rom";
constexpr std::uint8_t kFloating = 0xFF;
constexpr std::size_t kKeyLines = 3;

// The lines are numbered as port B's bits 4 to 6 choose them.
std::vector<MatrixRow> key_rows() {
  return {{{{"Pass", "PASS", "", "", 0, 0, "A, Pad1 LB", 1.5f},
            {"No Trumps", "NT", "", "", 1, 0, "S, Pad1 LT", 1.5f},
            {"Double", "DBL", "", "", 2, 0, "D, Pad1 RT", 1.5f},
            {"Redouble", "RDBL", "", "", 0, 3, "F, Pad1 RB", 1.5f}}},
          {{{"Spades", "\u2660", "", "", 0, 1, "Z, Left, Pad1 Left", 1.5f},
            {"Hearts", "\u2665", "UP", "", 1, 1, "X, Up, Pad1 Up", 1.5f},
            {"Diamonds", "\u2666", "DOWN", "", 2, 1, "C, Down, Pad1 Down", 1.5f},
            {"Clubs", "\u2663", "", "", 0, 2, "V, Right, Pad1 Right", 1.5f}}},
          {{{"Start", "START", "", "", 2, 2, "Return, Pad1 Start", 1.5f, MatrixKey::kAccent},
            {"Back", "BACK", "", "", 1, 3, "Backspace, Pad1 Back", 1.5f, MatrixKey::kAccent},
            {"Play Yes", "PLAY", "YES", "", 1, 2, "Space, Y, Pad1 A", 1.5f},
            {"Play No", "PLAY", "NO", "", 2, 3, "N, Pad1 B", 1.5f}}}};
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
  explicit Console(const CoreCreateParams& params)
      : MachineBase("Bridge Companion", kClockHz, kFrameCycles), rom_(firmware(params)), cpu_(Link{this}),
        vdp_(Tms9918::Model::Tms9929A), keys_(controller_, key_rows()),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"bin", "rom"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) {
              if (image.empty() || image.size() > kCartridgeSize) {
                throw std::runtime_error("a Bridge Companion cartridge has at most 32K");
              }
            },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              cartridge_.fill(kFloating);
              std::copy(image.begin(), image.end(), cartridge_.begin());
              if (!restored) {
                power_on(); // it goes in with the power off
              }
            }),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) {
               if (is_ram(address)) {
                 ram_[address % kRamSize] = value;
               }
             }) {
    if (rom_.size() != kRomSize) {
      throw std::runtime_error("the Bridge Companion's ROM has 16K");
    }
    cartridge_.fill(kFloating);
    pio_.in_pb = [this] { return key_lines(); };

    add_power_buttons();
    bay_.attach(cartridge_slot_);
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(picture_domain_);
    add_domain(cartridge_domain_);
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
    while (frame_cycle_ < frame_cycles_) {
      cpu_.ExecuteOne();
      advance_clock(1);
      if (dot() >= next_picture_event_) {
        vdp_.run_to(dot());
        picture_changed();
      }
    }
    vdp_.run_to(dot());
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    constexpr int kWidth = Tms9918::kVisibleWidth;
    const int height = vdp_.visible_lines();
    return {vdp_.pixels(), kWidth, height, kWidth, kWidth * 11 / 4, height * 2};
  }

  void put_settings(const SettingsValues& settings) override {
    vdp_.set_palette(settings.get_string("palette") == "Datasheet" ? Tms9918::Palette::Datasheet
                                                                   : Tms9918::Palette::Memu);
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("bbcbc", 1, [&] {
      cartridge_slot_.sync_state(archive);
      cpu_.sync_state(archive);
      vdp_.sync_state(archive);
      pio_.sync_state(archive);
      archive.sync_array("ram", std::span(ram_));
    });
    if (archive.is_reading()) {
      next_picture_event_ = vdp_.next_event();
    }
  }

private:
  static std::vector<std::uint8_t> firmware(const CoreCreateParams& params) {
    auto rom = params.firmware ? params.firmware(kRom) : std::nullopt;
    if (!rom) {
      throw std::runtime_error("The Bridge Companion needs its ROM (" + std::string(kRom) +
                               "): see the firmware manager.");
    }
    return std::move(*rom);
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    vdp_.run_to(dot());
    vdp_.power_on();
    reset_line();
  }
  void reset_line() override {
    vdp_.run_to(dot());
    vdp_.reset();
    pio_.reset();
    cpu_.ResetLine();
    picture_changed();
  }

  // ---- time ----
  [[nodiscard]] std::int64_t dot() const { return clock_ * 3 / 2; }

  void picture_changed() {
    next_picture_event_ = vdp_.next_event();
    cpu_.FlagI = vdp_.interrupt();
  }

  // ---- memory ----
  [[nodiscard]] static bool is_ram(std::uint16_t address) {
    return address >= kRamBase && address < kRamBase + kRamSize;
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < kRomSize) {
      return rom_[address];
    }
    if (address < kRomSize + kCartridgeSize) {
      return cartridge_[address - kRomSize];
    }
    return is_ram(address) ? ram_[address % kRamSize] : kFloating;
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (is_ram(address)) {
      debug_.ram_access(address, true);
      ram_[address % kRamSize] = value;
    }
  }

  // ---- ports ----
  // The PIO's four are at every 32.
  static constexpr int pio_register(std::uint8_t port) { return port >> 5; }

  [[nodiscard]] std::uint8_t key_lines() {
    constexpr unsigned kFirstLine = 0x10;
    polled_ = true;
    const unsigned chosen = pio_.output_b();
    std::uint32_t down = 0;
    for (std::size_t line = 0; line < kKeyLines; ++line) {
      if ((chosen & (kFirstLine << line)) == 0) {
        down |= keys_.line(line);
      }
    }
    return static_cast<std::uint8_t>(~down);
  }

  std::uint8_t read_port(std::uint8_t port) {
    if (port < kPictureData) {
      return pio_.read(pio_register(port));
    }
    if (port > kPictureControl) {
      return kFloating;
    }
    const std::uint8_t value = port == kPictureData ? vdp_.read_data(dot()) : vdp_.read_status(dot());
    picture_changed();
    return value;
  }
  void write_port(std::uint8_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    if (port < kPictureData) {
      pio_.write(pio_register(port), value);
      return;
    }
    if (port > kPictureControl) {
      return;
    }
    if (port == kPictureData) {
      vdp_.write_data(value, dot());
    } else {
      vdp_.write_control(value, dot());
    }
    picture_changed();
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keys_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"bbcbc"}; }

  std::vector<std::uint8_t> rom_;
  Cpu cpu_;
  Tms9918 vdp_;
  MatrixKeyboard keys_;
  devices::Z80Pio pio_;
  std::array<std::uint8_t, kCartridgeSize> cartridge_{};
  std::array<std::uint8_t, kRamSize> ram_{};
  std::int64_t next_picture_event_ = 0;
  ImageSlot cartridge_slot_;
  SlotBay bay_;

  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain picture_domain_{"VRAM", std::span<std::uint8_t>(vdp_.vram())};
  ByteSpanDomain cartridge_domain_{"Cartridge", std::span<std::uint8_t>(cartridge_), false};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->peek(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  if (Console::is_ram(address)) {
    machine_->debug_.ram_access(address, false);
  }
  return machine_->peek(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) { machine_->write(address, value); }
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(static_cast<std::uint8_t>(port)); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  machine_->write_port(static_cast<std::uint8_t>(port), value);
}

class BridgeFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"bbcbc",
                                "",
                                "Bridge Companion",
                                "BBC Bridge Companion",
                                "Vitrine contributors",
                                "A console of 1985 that teaches contract bridge, sold under the BBC's name, with "
                                "cartridges of lessons and hands to play.",
                                "Unicard",
                                1985};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "Zilog Z80A, 3.56 MHz", "TI TMS9129", "none", "2K, 16K for the picture", "cartridge"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync;
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_enum("palette", "Colours", "The chip's colours as measured, or as its data manual gives them.", "Memu",
                      {{"Memu", "Measured"}, {"Datasheet", "Data manual"}});
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {kRom,
         "System ROM",
         true,
         {{"3ff9578dfa8600ff74da7a585dc018cd73143eeb", kRomSize, "br_4_1.ic3 + br_4_2.ic4",
           KnownDump::Status::Ideal}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return MatrixKeyboard::bindings(key_rows()); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Console>(params);
  }
};

} // namespace

const emu::CoreFactory& bbcbc_factory() {
  static const BridgeFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
