// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Wilbert Pol, Robbbert
// Derived from: MAME @ db241df3f0 src/mame/bandai/sv8000.cpp (the memory and port maps, the wiring and the colours)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Vitrine's own machine.

// Bandai's Super Vision 8000 of 1979, also called TV Jack 8000: Japan's first console with a processor and cartridges.
// A Z80, AMI's S68047 for the picture, an AY-3-8910, and two keypads with a direction disc on the console. It has no
// program of its own.
//
//   0000h  cartridge, 4K
//   8000h  RAM, 1K
//   C000h  video RAM, 4K, of which the picture chip sees 3K
//
//   80h-83h  8255: A the two discs, B the keypads' row that C picks
//   C0h      AY-3-8910, data
//   C1h      AY-3-8910, address; its port A sets the picture's mode
//
// See docs/sv8000.md.

#include "cores/sv8000/sv8000.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/vdg_screen.h"
#include "cores/shared/z80_debug.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/sound/ay3891x/ay3891x.h"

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

class Sv8000;
using Screen = VdgScreen<Sv8000, devices::VdgKind::S68047>;

// One crystal, the television's: the CPU and the sound have half of it.
constexpr int kClockHz = Screen::kClockHz;
constexpr int kCpuTicks = 8;
constexpr int kSoundHz = kClockHz / kCpuTicks;

constexpr std::size_t kCartridgeSize = 0x1000;
constexpr std::uint16_t kRam = 0x8000;
constexpr std::size_t kRamSize = 0x400;
constexpr std::uint16_t kVideo = 0xC000;
constexpr std::size_t kVideoSize = 0x1000;
constexpr std::size_t kSeenSize = 0xC00; // by the picture chip

// The AY's port A.
constexpr int kPortA = 14;
constexpr int kColourSet = 0x02;
constexpr int kGraphics = 0x08;
constexpr int kModeShift = 4;

// MAME's colours, in the S68047's order. Where the chip has black, the games' pictures want a dark green or a blue.
constexpr Screen::Colours kColours = {0xFF30D200u, 0xFFC1E500u, 0xFF41AF71u, 0xFF9A3236u, 0xFF4C3AB4u,
                                      0xFF20D8E0u, 0xFFC84EF0u, 0xFFD47F00u, 0xFF000000u, 0xFFFFF870u,
                                      0xFFF0FFFFu, 0xFF204000u, 0xFF1830B0u};

// What the 8255 reads: three rows of both keypads, and the discs. The right-hand player, whom the games for one want,
// is in the low half of each.
constexpr int kDiscs = 3;
constexpr int kLeftPlayer = 4;

std::vector<MatrixRow> pad_rows() {
  struct Cap {
    const char* control;
    const char* label;
    int line;
    int bit;
    const char* host;
  };
  constexpr int kColumns = 7; // the left player's three, a gap, and the right one's
  static constexpr std::array<std::array<Cap, kColumns>, 7> kCaps = {{
      {{{"P2 1", "1", 0, 7, "1, Pad2 Start"},
        {"P2 2", "2", 1, 7, "2, Pad2 Back"},
        {"P2 3", "3", 2, 7, "3, Pad2 Y"},
        {"", "", -1, 0, ""},
        {"P1 1", "1", 0, 3, "Keypad 7, 7, Pad1 Start"},
        {"P1 2", "2", 1, 3, "Keypad 8, 8, Pad1 Back"},
        {"P1 3", "3", 2, 3, "Keypad 9, 9, Pad1 Y"}}},
      {{{"P2 4", "4", 0, 6, "Q"},
        {"P2 5", "5", 1, 6, "W"},
        {"P2 6", "6", 2, 6, "E"},
        {"", "", -1, 0, ""},
        {"P1 4", "4", 0, 2, "Keypad 4, U"},
        {"P1 5", "5", 1, 2, "Keypad 5, I"},
        {"P1 6", "6", 2, 2, "Keypad 6, O"}}},
      {{{"P2 7", "7", 0, 5, "A"},
        {"P2 8", "8", 1, 5, "S"},
        {"P2 9", "9", 2, 5, "D"},
        {"", "", -1, 0, ""},
        {"P1 7", "7", 0, 1, "Keypad 1, J"},
        {"P1 8", "8", 1, 1, "Keypad 2, K"},
        {"P1 9", "9", 2, 1, "Keypad 3, L"}}},
      {{{"P2 Star", "*", 0, 4, "Z, Pad2 A"},
        {"P2 0", "0", 1, 4, "X, Pad2 X"},
        {"P2 Hash", "#", 2, 4, "C, Pad2 B"},
        {"", "", -1, 0, ""},
        {"P1 Star", "*", 0, 0, "Keypad *, M, Space, Pad1 A"},
        {"P1 0", "0", 1, 0, "Keypad 0, N, Pad1 X"},
        {"P1 Hash", "#", 2, 0, "Keypad Enter, Return, Pad1 B"}}},
      {{{"", "", -1, 0, ""},
        {"P2 Up", "↑", kDiscs, kLeftPlayer, "T, Pad2 Up, Pad2 LStickUp"},
        {"", "", -1, 0, ""},
        {"", "", -1, 0, ""},
        {"", "", -1, 0, ""},
        {"P1 Up", "↑", kDiscs, 0, "Up, Pad1 Up, Pad1 LStickUp"},
        {"", "", -1, 0, ""}}},
      {{{"P2 Left", "←", kDiscs, kLeftPlayer + 2, "F, Pad2 Left, Pad2 LStickLeft"},
        {"", "", -1, 0, ""},
        {"P2 Right", "→", kDiscs, kLeftPlayer + 3, "H, Pad2 Right, Pad2 LStickRight"},
        {"", "", -1, 0, ""},
        {"P1 Left", "←", kDiscs, 2, "Left, Pad1 Left, Pad1 LStickLeft"},
        {"", "", -1, 0, ""},
        {"P1 Right", "→", kDiscs, 3, "Right, Pad1 Right, Pad1 LStickRight"}}},
      {{{"", "", -1, 0, ""},
        {"P2 Down", "↓", kDiscs, kLeftPlayer + 1, "G, Pad2 Down, Pad2 LStickDown"},
        {"", "", -1, 0, ""},
        {"", "", -1, 0, ""},
        {"", "", -1, 0, ""},
        {"P1 Down", "↓", kDiscs, 1, "Down, Pad1 Down, Pad1 LStickDown"},
        {"", "", -1, 0, ""}}},
  }};
  std::vector<MatrixRow> rows;
  for (const auto& caps : kCaps) {
    MatrixRow row;
    for (const Cap& cap : caps) {
      MatrixKey key;
      key.control = cap.control;
      key.label = cap.label;
      key.line = cap.line;
      key.bit = cap.bit;
      key.host = cap.host;
      row.keys.push_back(key);
    }
    rows.push_back(std::move(row));
  }
  return rows;
}

void check_cartridge(std::span<const std::uint8_t> image) {
  if (image.empty() || image.size() > kCartridgeSize) {
    throw std::runtime_error("This isn't a cartridge for the Super Vision 8000: they hold 4K at most.");
  }
}

struct Link {
  Sv8000* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t /*address*/) {}
  void IRQCallback();
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

class Sv8000 final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;
  friend class VdgScreen<Sv8000, devices::VdgKind::S68047>;
  friend class devices::Ppi8255<Sv8000>;

public:
  explicit Sv8000(const CoreCreateParams& params)
      : MachineBase("Super Vision 8000", kClockHz, Screen::kFrameTicks), cpu_(Link{this}), screen_(*this), ppi_(*this),
        pads_(controller_, pad_rows()),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"bin", "rom"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) { check_cartridge(image); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              rom_.fill(0xFF);
              std::copy(image.begin(), image.end(), rom_.begin());
              if (!restored) {
                power_on(); // nobody changed one with the machine on
              }
            }),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    rom_.fill(0xFF);
    add_power_buttons();
    bay_.attach(cartridge_slot_);
    screen_.set_colours(kColours);

    sound_.set_variant(devices::Ay3891x::Variant::AY_3_8910);
    sound_.set_pan(devices::Ay3891x::Pan::Mono);
    sound_.init(kSoundHz, kClockHz, Screen::kFrameTicks);
    sound_.port_a_input = [] { return std::uint8_t{0xFF}; };
    sound_.port_b_input = [] { return std::uint8_t{0xFF}; };

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(video_domain_);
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
    pads_.sample(input);
    while (frame_cycle_ < frame_cycles_) {
      if (!reset_held_) {
        cpu_.FlagI = interrupt_;
        cpu_.ExecuteOne();
      }
      advance_clock(kCpuTicks);
      screen_.run_to(clock_);
    }
    sound_.end_frame(synth_);
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return screen_.video(); }

  void put_settings(const SettingsValues& settings) override {
    sound_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("sv8000", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("video", std::span(video_));
      archive.sync("interrupt", interrupt_);
      archive.sync("graphics", graphics_);
      archive.sync("rows", rows_);
      cpu_.sync_state(archive);
      ppi_.sync_state(archive);
      screen_.sync_state(archive);
      sound_.sync_state(archive);
      cartridge_slot_.sync_state(archive);
    });
  }

private:
  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    video_.fill(0);
    screen_.power_on(clock_ - frame_cycle_);
    reset_line();
  }
  void reset_line() override {
    cpu_.ResetLine();
    interrupt_ = false;
    ppi_.reset();
    sound_.update(synth_, static_cast<int>(sound_time()));
    sound_.reset();
    set_mode(0);
  }

  // ---- memory ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < rom_.size()) {
      return rom_[address];
    }
    if (address >= kVideo && address < kVideo + kVideoSize) {
      return video_[address - kVideo];
    }
    return address >= kRam && address < kRam + kRamSize ? ram_[address - kRam] : 0xFF;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address >= kVideo && address < kVideo + kVideoSize) {
      screen_.touch(clock_);
      video_[address - kVideo] = value;
    } else if (address >= kRam && address < kRam + kRamSize) {
      ram_[address - kRam] = value;
    }
  }

  // ---- ports ----
  [[nodiscard]] std::uint8_t read_port(std::uint8_t port) {
    return (port & 0xFC) == 0x80 ? static_cast<std::uint8_t>(ppi_.read(port & 3)) : 0xFF;
  }
  void write_port(std::uint8_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    if ((port & 0xFC) == 0x80) {
      ppi_.write(port & 3, value);
    } else if (port == 0xC1) {
      sound_.select_register(value & 0x0F);
    } else if (port == 0xC0) {
      sound_.update(synth_, static_cast<int>(sound_time()));
      sound_.write(value);
      if (sound_.selected_register() == kPortA) {
        set_mode(value);
      }
    }
  }
  void set_mode(int value) {
    graphics_ = (value & kGraphics) != 0;
    screen_.set_mode(graphics_, static_cast<unsigned>(value >> kModeShift) & 7u, (value & kColourSet) != 0, clock_);
  }

  // ---- the 8255's listener ----
  void ppi_port_a_output(int /*value*/) {}
  int ppi_port_a_input() {
    polled_ = true;
    return static_cast<int>(~pads_.line(kDiscs) & 0xFF);
  }
  int ppi_port_b_input() {
    polled_ = true;
    std::uint32_t down = 0;
    for (std::size_t row = 0; row < kDiscs; ++row) {
      if (((rows_ >> row) & 1) == 0) {
        down |= pads_.line(row);
      }
    }
    return static_cast<int>(~down & 0xFF);
  }
  void ppi_port_c_output(int latch, bool lower_out, bool /*upper_out*/) {
    rows_ = static_cast<std::uint8_t>(lower_out ? latch : 0xFF);
  }
  int ppi_port_c_pins() { return 0xFF; }

  // ---- VdgScreen's host ----
  [[nodiscard]] std::uint16_t vdg_data(unsigned address, unsigned /*row*/) const {
    constexpr std::uint8_t kSpace = 0x20;
    constexpr std::uint16_t kInvert = 0x100;
    const std::uint8_t value = address < kSeenSize ? video_[address] : std::uint8_t{0xFF};
    if (graphics_) {
      return value;
    }
    // Games clear the text's page with zeroes, which MAME shows as spaces, and so do we
    return static_cast<std::uint16_t>((value == 0 ? kSpace : value) | ((value & 0x80) != 0 ? kInvert : 0));
  }
  // The picture's end is what interrupts.
  void vdg_field_sync(bool level) { interrupt_ = interrupt_ || !level; }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return pads_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"sv8000"}; }

  Cpu cpu_;
  Screen screen_;
  devices::Ppi8255<Sv8000> ppi_;
  MatrixKeyboard pads_;
  devices::Ay3891x sound_;
  SlotBay bay_;
  ImageSlot cartridge_slot_;

  std::array<std::uint8_t, kCartridgeSize> rom_{};
  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint8_t, kVideoSize> video_{};
  std::uint8_t rows_ = 0xFF; // the keypads' rows, a low bit for each being read
  bool interrupt_ = false;
  bool graphics_ = false;

  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain video_domain_{"Video RAM", std::span<std::uint8_t>(video_)};
  ByteSpanDomain rom_domain_{"Cartridge", std::span<std::uint8_t>(rom_), false};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->peek(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  if (address >= kRam) {
    machine_->debug_.ram_access(address, false);
  }
  return machine_->peek(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  if (address >= kRam) {
    machine_->debug_.ram_access(address, true);
  }
  machine_->poke(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(static_cast<std::uint8_t>(port)); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  machine_->write_port(static_cast<std::uint8_t>(port), value);
}
void Link::IRQCallback() { machine_->interrupt_ = false; }

class Sv8000Factory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"sv8000",
                                "",
                                "Super Vision 8000",
                                "Bandai Super Vision 8000",
                                "Vitrine contributors",
                                "Bandai's TV Jack 8000, Japan's first console with a processor and cartridges: a Z80 "
                                "and seven games.",
                                "Bandai",
                                1979};
    return kInfo;
  }

  std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "NEC D780C (Z80), 1.79 MHz", "AMI S68047", "AY-3-8910", "1K, 4K video", "cartridge"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync;
    return kSync;
  }
  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The AY-3-8910.", 75, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::map<std::string, std::string> default_bindings() const override { return MatrixKeyboard::bindings(pad_rows()); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Sv8000>(params);
  }
};

} // namespace

const emu::CoreFactory& sv8000_factory() {
  static const Sv8000Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
