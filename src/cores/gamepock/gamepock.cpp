// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/epoch/gamepock.cpp (the map, the ports, the display's three drivers),
// copyright-holders Wilbert Pol, hap

// Epoch's Game Pocket Computer of 1984: a uPD78C06 with 4K of ROM inside, a liquid crystal display of 75 by 64 dots
// behind three HD44102s, and cartridges.
//
//   0000h  the processor's ROM
//   4000h  the cartridge, up to 32K
//   C000h  2K of RAM, twice
//   FF80h  the processor's 128 bytes
//
// See docs/gamepock.md.

#include "cores/gamepock/gamepock.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/upd7801_debug.h"
#include "devices/cpu/upd7801/upd7801.h"
#include "devices/video/hd44102/hd44102.h"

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

constexpr int kStatesHz = 1'500'000; // a quarter of the crystal
constexpr int kFramesHz = 60;        // the display has no frames that a program could see
constexpr int kFrameStates = kStatesHz / kFramesHz;

constexpr std::size_t kRomSize = 0x1000;
constexpr std::size_t kLargestCartridge = 0x8000;
constexpr std::uint16_t kCartridgeBase = 0x4000;
constexpr std::uint16_t kRamBase = 0xC000;
constexpr std::uint16_t kRamEnd = 0xD000;
constexpr std::uint16_t kInnerRamBase = 0xFF80;
constexpr std::uint8_t kFloating = 0xFF;
constexpr const char* kRom = "gamepock.rom";

constexpr int kColumns = 75;
constexpr int kRows = 64;
constexpr int kDotSize = 7;
constexpr int kGap = 1; // between two of them
constexpr int kMargin = 14;
constexpr int kWidth = kColumns * kDotSize + 2 * kMargin;
constexpr int kHeight = kRows * kDotSize + 2 * kMargin;

// Port A's upper two bits choose a line, port C reads it, low for what is pressed.
struct Contact {
  const char* control;
  std::size_t line;
  unsigned bit;
};
constexpr std::array<Contact, 10> kContacts = {{{"P1 Up", 0, 0x01},
                                                {"P1 Down", 1, 0x01},
                                                {"P1 Left", 0, 0x02},
                                                {"P1 Right", 1, 0x02},
                                                {"P1 B1", 0, 0x08},
                                                {"P1 B2", 1, 0x08},
                                                {"P1 B3", 0, 0x10},
                                                {"P1 B4", 1, 0x10},
                                                {"P1 Select", 0, 0x04},
                                                {"P1 Start", 1, 0x04}}};

class Console final : public MachineBase {
  using Cpu = devices::Upd78c06<Console>;
  using Driver = devices::Hd44102;

public:
  explicit Console(const CoreCreateParams& params)
      : MachineBase("Game Pocket Computer", kStatesHz, kFrameStates), rom_(firmware(params)), cpu_(*this),
        pixels_(static_cast<std::size_t>(kWidth) * kHeight, kPaper),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"bin", "rom"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) {
              if (image.empty() || image.size() > kLargestCartridge) {
                throw std::runtime_error("a Game Pocket Computer cartridge has at most 32K");
              }
            },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              cartridge_.assign(image.begin(), image.end());
              cartridge_domain_.rebind(std::span(cartridge_));
              if (!restored) {
                power_on(); // it goes in with the power off
              }
            }),
        debug_(
            cpu_, clock_, [this](std::uint16_t address) { return peek(address); }, "uPD78C06"),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    if (rom_.size() != kRomSize) {
      throw std::runtime_error("the Game Pocket Computer's ROM has 4K");
    }
    for (std::size_t index = 0; index < kContacts.size(); ++index) {
      contacts_[index] = controller_.add_button(kContacts[index].control, "Controls");
    }
    add_power_buttons();
    bay_.attach(cartridge_slot_);
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(inner_ram_domain_);
    add_domain(cartridge_domain_);
    offer<MediaBay>(bay_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  [[nodiscard]] Rational refresh_rate() const override { return {kFramesHz, 1}; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    lines_ = {};
    for (std::size_t index = 0; index < kContacts.size(); ++index) {
      const Contact& contact = kContacts[index];
      if (input.pressed(contacts_[index])) {
        lines_[contact.line] = static_cast<std::uint8_t>(lines_[contact.line] | contact.bit);
      }
    }
    while (frame_cycle_ < kFrameStates) {
      debug_.instruction(cpu_.pc, cpu_.interrupted());
      advance_clock(cpu_.execute());
    }
    settle();
    draw();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return {pixels_.data(), kWidth, kHeight, kWidth, kWidth, kHeight}; }

  void put_settings(const SettingsValues& settings) override {
    volume_ = static_cast<int>(settings.get_int("volume"));
    contrast_ = static_cast<int>(settings.get_int("contrast"));
    draw();
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("gamepock", 1, [&] {
      cartridge_slot_.sync_state(archive);
      cpu_.sync_state(archive);
      for (Driver& driver : drivers_) {
        driver.sync_state(archive);
      }
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("inner_ram", std::span(inner_ram_));
      archive.sync_array("darkness", std::span(darkness_));
      archive.sync("control", control_);
      archive.sync("data", data_);
      archive.sync("tone", tone_);
      archive.sync("level", level_);
    });
    if (archive.is_reading()) {
      draw();
    }
  }

  // ---- the processor's side (devices::Upd7801) ----
  std::uint8_t read(std::uint16_t address) {
    if (is_ram(address)) {
      debug_.ram_access(address, false);
    }
    return peek(address);
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (is_ram(address)) {
      debug_.ram_access(address, true);
    }
    poke(address, value);
  }
  std::uint8_t read_port(Cpu::Port port) {
    if (port != Cpu::kPortC) {
      return kFloating;
    }
    polled_ = true;
    const unsigned held = ((control_ & 0x80) != 0 ? lines_[0] : 0U) | ((control_ & 0x40) != 0 ? lines_[1] : 0U);
    return static_cast<std::uint8_t>(~held);
  }
  void write_port(Cpu::Port port, std::uint8_t value) {
    debug_.port_write(port, value);
    if (port == Cpu::kPortA) {
      control(value);
    } else if (port == Cpu::kPortB) {
      data_ = value;
    }
  }
  void serial_out(bool /*level*/) {}
  void timer_out(bool level) {
    tone_ = level;
    play();
  }

private:
  static constexpr std::uint32_t kPaper = 0xFFB4BCA4;
  static constexpr std::uint32_t kInk = 0xFF20242C;
  static constexpr int kDark = 1024; // of a dot
  static constexpr int kFaint = 40;  // of one that isn't lit

  static std::vector<std::uint8_t> firmware(const CoreCreateParams& params) {
    auto rom = params.firmware ? params.firmware(kRom) : std::nullopt;
    if (!rom) {
      throw std::runtime_error("The Game Pocket Computer needs its processor's ROM (" + std::string(kRom) +
                               "): see the firmware manager.");
    }
    return std::move(*rom);
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    inner_ram_.fill(0);
    darkness_.fill(0);
    reset_line();
  }
  void reset_line() override {
    for (Driver& driver : drivers_) {
      driver.reset();
    }
    control_ = 0;
    data_ = 0;
    tone_ = false;
    cpu_.reset();
    play();
  }

  // ---- memory ----
  [[nodiscard]] static bool is_ram(std::uint16_t address) {
    return (address >= kRamBase && address < kRamEnd) || address >= kInnerRamBase;
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < kRomSize) {
      return rom_[address];
    }
    if (address >= kInnerRamBase) {
      return inner_ram_[address - kInnerRamBase];
    }
    if (address >= kRamBase) {
      return address < kRamEnd ? ram_[address % ram_.size()] : kFloating;
    }
    return address >= kCartridgeBase && address - kCartridgeBase < static_cast<int>(cartridge_.size())
               ? cartridge_[address - kCartridgeBase]
               : kFloating;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address >= kInnerRamBase) {
      inner_ram_[address - kInnerRamBase] = value;
    } else if (address >= kRamBase && address < kRamEnd) {
      ram_[address % ram_.size()] = value;
    }
  }

  // ---- the display ----
  // Port A: the drivers take port B's byte as bit 1 falls, those of bits 3 to 5, as data or by bit 2 low as a command.
  void control(std::uint8_t value) {
    constexpr std::uint8_t kClock = 0x02;
    constexpr std::uint8_t kIsData = 0x04;
    constexpr unsigned kFirstDriver = 0x08;
    if ((control_ & kClock) != 0 && (value & kClock) == 0) {
      for (std::size_t index = 0; index < drivers_.size(); ++index) {
        if ((value & (kFirstDriver << index)) == 0) {
          continue;
        }
        if ((value & kIsData) != 0) {
          drivers_[index].write_data(data_);
        } else {
          drivers_[index].write_control(data_);
        }
      }
    }
    control_ = value;
  }
  // The first driver has the upper left 50 columns, from the right; the second the lower left; the third the 25 columns
  // on the right, first the upper and then the lower.
  [[nodiscard]] bool lit(int x, int y) const {
    constexpr int kUpper = Driver::kRows;
    constexpr int kLeft = Driver::kColumns;
    const int row = y % kUpper;
    if (x >= kLeft) {
      return drivers_[2].lit(x - kLeft + (y < kUpper ? 0 : kLeft / 2), row);
    }
    return y < kUpper ? drivers_[0].lit(kLeft - 1 - x, row) : drivers_[1].lit(x, row);
  }
  // The liquid takes some hundredths of a second to follow.
  void settle() {
    constexpr int kSlowness = 3;
    for (int y = 0; y < kRows; ++y) {
      for (int x = 0; x < kColumns; ++x) {
        std::int32_t& dot = darkness_[static_cast<std::size_t>(y) * kColumns + static_cast<std::size_t>(x)];
        const std::int32_t way = (lit(x, y) ? kDark : 0) - dot;
        dot += way / kSlowness != 0 ? way / kSlowness : way;
      }
    }
  }
  [[nodiscard]] static std::uint32_t colour_of(int darkness, int contrast) {
    const int part = std::clamp(kFaint + (kDark - kFaint) * contrast * darkness / (100 * kDark), 0, kDark);
    std::uint32_t colour = 0xFF000000;
    for (const int shift : {0, 8, 16}) {
      const int paper = static_cast<int>(kPaper >> shift & 0xFF);
      const int ink = static_cast<int>(kInk >> shift & 0xFF);
      colour |= static_cast<std::uint32_t>(paper + (ink - paper) * part / kDark) << shift;
    }
    return colour;
  }
  void draw() {
    for (int y = 0; y < kRows * kDotSize; ++y) {
      if (y % kDotSize >= kDotSize - kGap) {
        continue;
      }
      auto* out = &pixels_[static_cast<std::size_t>(y + kMargin) * kWidth + kMargin];
      for (int x = 0; x < kColumns; ++x, out += kDotSize) {
        const std::size_t dot = static_cast<std::size_t>(y / kDotSize) * kColumns + static_cast<std::size_t>(x);
        std::fill(out, out + kDotSize - kGap, colour_of(darkness_[dot], contrast_));
      }
    }
  }

  // ---- the sound: the timer's pin ----
  void play() {
    constexpr int kLoudest = 9000;
    const int level = tone_ ? kLoudest * volume_ / 100 : 0;
    if (level != level_) {
      synth_.add_delta(sound_time(), level - level_, level - level_);
      level_ = level;
    }
  }

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> cartridge_; // empty without one
  std::array<std::uint8_t, 0x800> ram_{};
  std::array<std::uint8_t, 0x80> inner_ram_{};
  Cpu cpu_;
  std::array<Driver, 3> drivers_{};
  std::array<std::int32_t, static_cast<std::size_t>(kColumns) * kRows> darkness_{};
  std::vector<std::uint32_t> pixels_;
  std::array<std::size_t, kContacts.size()> contacts_{};
  std::array<std::uint8_t, 2> lines_{};

  std::uint8_t control_ = 0; // port A
  std::uint8_t data_ = 0;    // port B
  bool tone_ = false;
  int volume_ = 75;
  int contrast_ = 100;
  int level_ = 0;

  ImageSlot cartridge_slot_;
  SlotBay bay_;
  Upd7801Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain inner_ram_domain_{"Processor RAM", std::span<std::uint8_t>(inner_ram_)};
  ByteSpanDomain cartridge_domain_{"Cartridge", std::span<std::uint8_t>{}, false};
};

class GamepockFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "gamepock",
        "",
        "Game Pocket",
        "Epoch Game Pocket Computer",
        "Vitrine contributors",
        "Epoch's handheld of 1984 with a dot display and cartridges, with a drawing program and "
        "a puzzle inside.",
        "Epoch",
        1984};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] emu::LcdDots lcd_dots(std::string_view /*model*/) const override { return emu::LcdDots::Light; }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "NEC uPD78C06, 6 MHz", "liquid crystal display of 75 by 64 dots", "beeper", "2K", "cartridge"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync;
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Volume", "", 75, 0, 100);
      schema.add_int("contrast", "Contrast", "The display's, in percent: 100 is the usual picture.", 100, 50, 200);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {kRom,
         "Processor ROM (uPD78C06)",
         true,
         {{"9c7731b5ead721d2cc7f7e2655c5fed9e56db8b0", kRomSize, "uPD78C06AG", KnownDump::Status::Ideal}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return {{"P1 Up", "Up, Pad1 Up, Pad1 LStickUp"},
            {"P1 Down", "Down, Pad1 Down, Pad1 LStickDown"},
            {"P1 Left", "Left, Pad1 Left, Pad1 LStickLeft"},
            {"P1 Right", "Right, Pad1 Right, Pad1 LStickRight"},
            {"P1 B1", "A, Pad1 X"},
            {"P1 B2", "S, Pad1 Y"},
            {"P1 B3", "Z, Pad1 A"},
            {"P1 B4", "X, Pad1 B"},
            {"P1 Select", "Backspace, Pad1 Back"},
            {"P1 Start", "Return, Pad1 Start"}};
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Console>(params);
  }
};

} // namespace

const emu::CoreFactory& gamepock_factory() {
  static const GamepockFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
