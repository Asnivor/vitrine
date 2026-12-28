// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME src/mame/nichibutsu/myvision.cpp (the map, the ports, the keys' lines), copyright-holders Wilbert
// Pol

// Nichibutsu's My Vision of 1983: a console for board games, with its keys on the case itself, fourteen in a row as for
// a mahjong hand and a stick above them.
//
//   0000h  the cartridge, 16K or 24K; there is no ROM in the console
//   A000h  2K of RAM
//   E000h  a TMS9918A, its data
//   E002h  and its registers; its interrupt is the Z80's
//
// An AY-3-8910 at the ports 0 to 2 reads the keys: port B chooses a line of them, port A gives it. See
// docs/myvision.md.

#include "cores/myvision/myvision.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "devices/cpu/z80/z80.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/video/tms9918/tms9918.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using devices::Tms9918;

constexpr int kClockHz = 10'738'635 / 3; // the picture's crystal over three
constexpr int kFrameCycles = 262 * Tms9918::kLineDots * 2 / 3;
constexpr std::size_t kCartridgeSize = 0x6000;
constexpr std::uint16_t kRamBase = 0xA000;
constexpr std::size_t kRamSize = 0x800;
constexpr std::uint16_t kPictureData = 0xE000;
constexpr std::uint16_t kPictureControl = 0xE002;
constexpr std::uint8_t kFloating = 0xFF;
constexpr std::size_t kKeyLines = 4;

// The lines are numbered as port B's bits 7 to 4 choose them.
std::vector<MatrixRow> key_rows() {
  return {{{{"P1 Up", "B", "", "", 1, 3, "Up, Pad1 D-Pad Up, Pad1 Left Stick Up"}}, 7.0f},
          {{{"P1 Left", "A", "", "", 3, 3, "Left, Pad1 D-Pad Left, Pad1 Left Stick Left"},
            {},
            {"P1 Right", "D", "", "", 2, 4, "Right, Pad1 D-Pad Right, Pad1 Left Stick Right"},
            {},
            {"P1 Fire", "E", "", "", 3, 4, "Space, Pad1 A"}},
           6.0f},
          {{{"P1 Down", "C", "", "", 0, 4, "Down, Pad1 D-Pad Down, Pad1 Left Stick Down"}}, 7.0f},
          {{{"Key 1", "1", "", "", 0, 7, "1, Pad1 X"},
            {"Key 2", "2", "", "", 2, 7, "2, Pad1 Y"},
            {"Key 3", "3", "", "", 3, 7, "3, Pad1 B"},
            {"Key 4", "4", "", "", 1, 7, "4, Pad1 LB"},
            {"Key 5", "5", "", "", 0, 6, "5, Pad1 RB"},
            {"Key 6", "6", "", "", 2, 6, "6"},
            {"Key 7", "7", "", "", 3, 6, "7"},
            {"Key 8", "8", "", "", 1, 6, "8"},
            {"Key 9", "9", "", "", 0, 5, "9"},
            {"Key 10", "10", "", "", 2, 5, "0"},
            {"Key 11", "11", "", "", 3, 5, "-"},
            {"Key 12", "12", "", "", 1, 5, "="},
            {"Key 13", "13", "", "", 0, 3, "Backspace, Pad1 Back"},
            {"Key 14", "14", "", "", 2, 3, "Return, Pad1 Start", 1.5f, MatrixKey::kAccent}}}};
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
      : MachineBase("My Vision", kClockHz, kFrameCycles), cpu_(Link{this}), vdp_(Tms9918::Model::Tms9918A),
        keys_(controller_, key_rows()),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"bin", "rom"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) {
              if (image.empty() || image.size() > kCartridgeSize) {
                throw std::runtime_error("a My Vision cartridge has at most 24K");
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
    cartridge_.fill(kFloating);
    sound_.set_variant(devices::Ay3891x::Variant::AY_3_8910);
    sound_.set_pan(devices::Ay3891x::Pan::Mono);
    sound_.init(kClockHz / 2, kClockHz, frame_cycles_);
    sound_.port_a_input = [this] { return key_lines(); };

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
    sound_.end_frame(synth_);
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    constexpr int kWidth = Tms9918::kVisibleWidth;
    const int height = vdp_.visible_lines();
    return {vdp_.pixels(), kWidth, height, kWidth, kWidth * 16 / 7, height * 2};
  }

  void put_settings(const SettingsValues& settings) override {
    sound_.set_volume(static_cast<int>(settings.get_int("volume")));
    vdp_.set_palette(settings.get_string("palette") == "Datasheet" ? Tms9918::Palette::Datasheet
                                                                   : Tms9918::Palette::Memu);
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("myvision", 1, [&] {
      cartridge_slot_.sync_state(archive);
      cpu_.sync_state(archive);
      vdp_.sync_state(archive);
      sound_.sync_state(archive);
      archive.sync_array("ram", std::span(ram_));
    });
    if (archive.is_reading()) {
      next_picture_event_ = vdp_.next_event();
    }
  }

private:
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
    sound_.update(synth_, frame_cycle_);
    sound_.reset();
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
  // The picture's registers change when they are read: a debugger doesn't see them here.
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < kCartridgeSize) {
      return cartridge_[address];
    }
    return is_ram(address) ? ram_[address % kRamSize] : kFloating;
  }
  std::uint8_t read(std::uint16_t address) {
    if (address != kPictureData && address != kPictureControl) {
      return peek(address);
    }
    const std::uint8_t value = address == kPictureData ? vdp_.read_data(dot()) : vdp_.read_status(dot());
    picture_changed();
    return value;
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (is_ram(address)) {
      debug_.ram_access(address, true);
      ram_[address % kRamSize] = value;
      return;
    }
    if (address != kPictureData && address != kPictureControl) {
      return;
    }
    debug_.port_write(address, value);
    if (address == kPictureData) {
      vdp_.write_data(value, dot());
    } else {
      vdp_.write_control(value, dot());
    }
    picture_changed();
  }

  // ---- ports ----
  [[nodiscard]] std::uint8_t key_lines() {
    constexpr std::size_t kPortB = 15;
    constexpr unsigned kFirstLine = 0x80;
    polled_ = true;
    const auto chosen = static_cast<unsigned>(sound_.registers()[kPortB]);
    std::uint32_t down = 0;
    for (std::size_t line = 0; line < kKeyLines; ++line) {
      if ((chosen & (kFirstLine >> line)) == 0) {
        down |= keys_.line(line);
      }
    }
    return static_cast<std::uint8_t>(~down);
  }

  std::uint8_t read_port(std::uint8_t port) { return port == 2 ? static_cast<std::uint8_t>(sound_.read()) : kFloating; }
  void write_port(std::uint8_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    if (port == 0) {
      sound_.select_register(value & 0x0F);
    } else if (port == 1) {
      sound_.update(synth_, frame_cycle_);
      sound_.write(value);
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keys_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"myvision"}; }

  Cpu cpu_;
  Tms9918 vdp_;
  MatrixKeyboard keys_;
  devices::Ay3891x sound_;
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

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->read(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  if (Console::is_ram(address)) {
    machine_->debug_.ram_access(address, false);
  }
  return machine_->read(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) { machine_->write(address, value); }
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(static_cast<std::uint8_t>(port)); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  machine_->write_port(static_cast<std::uint8_t>(port), value);
}

class MyVisionFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"myvision",
                                "",
                                "My Vision",
                                "Nichibutsu My Vision (KH-1000)",
                                "Vitrine contributors",
                                "A Japanese console of 1983 for board games: mahjong, hanafuda, gomoku and shogi "
                                "problems, with a row of fourteen keys on its case.",
                                "Nichibutsu",
                                1983};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "Zilog Z80A, 3.58 MHz", "TI TMS9918A", "AY-3-8910", "2K, 16K for the picture", "cartridge"}};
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
      schema.add_int("volume", "Volume", "", 75, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override { return {}; }

  std::map<std::string, std::string> default_bindings() const override { return MatrixKeyboard::bindings(key_rows()); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Console>(params);
  }
};

} // namespace

const emu::CoreFactory& myvision_factory() {
  static const MyVisionFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
