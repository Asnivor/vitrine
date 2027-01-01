// SPDX-License-Identifier: GPL-3.0-or-later AND GPL-2.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/handheld/gmaster.cpp (the map, the ports, the display's two drivers),
// copyright-holders Peter Trauner, hap

// Hartung's Game Master of 1990: a uPD78C11 with 4K of ROM inside, a liquid crystal display of 61 by 64 dots behind two
// SED1520s, and cartridges.
//
//   0000h  the processor's ROM
//   4000h  2K of RAM and the display's drivers, as port C selects them, up to 7FFFh again and again
//   8000h  the cartridge, up to 32K
//   FF00h  the processor's 256 bytes
//
// See docs/gamemaster.md.

#include "cores/gamemaster/gamemaster.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/upd7801_debug.h"
#include "devices/cpu/upd7810/upd7810.h"
#include "devices/cpu/upd7810/upd7810_disassembler.h"
#include "devices/video/sed1520/sed1520.h"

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

constexpr int kStatesHz = 4'000'000; // a third of the crystal
constexpr int kFrameStates = 66'667; // a sixtieth of a second: the display has no frames that a program could see

constexpr std::size_t kRomSize = 0x1000;
constexpr std::size_t kLargestCartridge = 0x8000;
constexpr std::uint16_t kSharedBase = 0x4000;
constexpr std::uint16_t kCartridgeBase = 0x8000;
constexpr std::uint16_t kInnerRamBase = 0xFF00;
constexpr std::uint8_t kFloating = 0xFF;
constexpr const char* kRom = "gamemaster.rom";

constexpr int kColumns = 61;
constexpr int kRows = 64;
constexpr int kDotSize = 7;
constexpr int kGap = 1; // between two of them
constexpr int kMargin = 14;
constexpr int kWidth = kColumns * kDotSize + 2 * kMargin;
constexpr int kHeight = kRows * kDotSize + 2 * kMargin;

// Port A reads the controls, low for what is pressed.
struct Contact {
  const char* control;
  unsigned bit;
};
constexpr std::array<Contact, 8> kContacts = {{{"P1 Up", 0x08},
                                               {"P1 Down", 0x04},
                                               {"P1 Left", 0x02},
                                               {"P1 Right", 0x01},
                                               {"P1 B", 0x10},
                                               {"P1 A", 0x20},
                                               {"P1 Select", 0x40},
                                               {"P1 Start", 0x80}}};

// Port C: what answers at 4000h, and the loudspeaker.
constexpr unsigned kSelectsRam = 0x01;
constexpr unsigned kSelectsDriver = 0x02; // the first; the second by the next bit
constexpr unsigned kSpeaker = 0x10;

class Console final : public MachineBase {
  using Cpu = devices::Upd7810<Console>;
  using Driver = devices::Sed1520;

public:
  explicit Console(const CoreCreateParams& params)
      : MachineBase("Game Master", kStatesHz, kFrameStates), rom_(firmware(params)), cpu_(*this),
        pixels_(static_cast<std::size_t>(kWidth) * kHeight, kPaper),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"bin", "rom"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) {
              if (image.empty() || image.size() > kLargestCartridge) {
                throw std::runtime_error("a Game Master cartridge has at most 32K");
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
            cpu_, clock_, [this](std::uint16_t address) { return peek(address); }, "uPD78C11"),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    if (rom_.size() != kRomSize) {
      throw std::runtime_error("the Game Master's ROM has 4K");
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
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    held_ = 0;
    for (std::size_t index = 0; index < kContacts.size(); ++index) {
      if (input.pressed(contacts_[index])) {
        held_ |= kContacts[index].bit;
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
    archive.section("gamemaster", 1, [&] {
      cartridge_slot_.sync_state(archive);
      cpu_.sync_state(archive);
      for (Driver& driver : drivers_) {
        driver.sync_state(archive);
      }
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("inner_ram", std::span(inner_ram_));
      archive.sync_array("darkness", std::span(darkness_));
      archive.sync("selected", selected_);
      archive.sync("level", level_);
    });
    if (archive.is_reading()) {
      draw();
    }
  }

  // ---- the processor's side (devices::Upd7810) ----
  std::uint8_t read(std::uint16_t address) {
    if (is_shared(address)) {
      return read_shared(address);
    }
    if (is_inner(address)) {
      debug_.ram_access(address, false);
    }
    return peek(address);
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (is_shared(address)) {
      write_shared(address, value);
    } else if (is_inner(address)) {
      debug_.ram_access(address, true);
      inner_ram_[address - kInnerRamBase] = value;
    }
  }
  std::uint8_t read_port(Cpu::Port port) {
    if (port != Cpu::kPortA) {
      return kFloating;
    }
    polled_ = true;
    return static_cast<std::uint8_t>(~held_);
  }
  void write_port(Cpu::Port port, std::uint8_t value) {
    debug_.port_write(port, value);
    if (port == Cpu::kPortC) {
      selected_ = value;
      play();
    }
  }

private:
  static constexpr std::uint32_t kPaper = 0xFFB4BCA4;
  static constexpr std::uint32_t kInk = 0xFF20242C;
  static constexpr int kDark = 1024; // of a dot
  static constexpr int kFaint = 40;  // of one that isn't lit

  static std::vector<std::uint8_t> firmware(const CoreCreateParams& params) {
    auto rom = params.firmware ? params.firmware(kRom) : std::nullopt;
    if (!rom) {
      throw std::runtime_error("The Game Master needs its processor's ROM (" + std::string(kRom) +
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
    cpu_.reset();
    play();
  }

  // ---- memory ----
  [[nodiscard]] static bool is_shared(std::uint16_t address) {
    return address >= kSharedBase && address < kCartridgeBase;
  }
  [[nodiscard]] bool is_inner(std::uint16_t address) const { return address >= kInnerRamBase && cpu_.has_inner_ram(); }
  // Whatever port C selects answers, all of it at once.
  std::uint8_t read_shared(std::uint16_t address) {
    unsigned value = 0;
    if ((selected_ & kSelectsRam) != 0) {
      debug_.ram_access(address, false);
      value |= ram_[address % ram_.size()];
    }
    for (std::size_t index = 0; index < drivers_.size(); ++index) {
      if ((selected_ & (kSelectsDriver << index)) != 0) {
        value |= (address & 1) != 0 ? drivers_[index].read_data() : drivers_[index].status();
      }
    }
    return static_cast<std::uint8_t>(value);
  }
  void write_shared(std::uint16_t address, std::uint8_t value) {
    if ((selected_ & kSelectsRam) != 0) {
      debug_.ram_access(address, true);
      ram_[address % ram_.size()] = value;
    }
    for (std::size_t index = 0; index < drivers_.size(); ++index) {
      if ((selected_ & (kSelectsDriver << index)) == 0) {
        continue;
      }
      if ((address & 1) != 0) {
        drivers_[index].write_data(value);
      } else {
        drivers_[index].write_command(value);
      }
    }
  }
  // Without disturbing the drivers.
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < kRomSize) {
      return rom_[address];
    }
    if (is_shared(address)) {
      return (selected_ & kSelectsRam) != 0 ? ram_[address % ram_.size()] : kFloating;
    }
    if (is_inner(address)) {
      return inner_ram_[address - kInnerRamBase];
    }
    return address >= kCartridgeBase && address - kCartridgeBase < static_cast<int>(cartridge_.size())
               ? cartridge_[address - kCartridgeBase]
               : kFloating;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (is_inner(address)) {
      inner_ram_[address - kInnerRamBase] = value;
    } else if (is_shared(address) && (selected_ & kSelectsRam) != 0) {
      ram_[address % ram_.size()] = value;
    }
  }

  // ---- the display: the first driver has the upper half ----
  [[nodiscard]] bool lit(int x, int y) const {
    return drivers_[static_cast<std::size_t>(y / Driver::kRows)].lit(x, y % Driver::kRows);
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

  // ---- the sound: a pin of port C, which a timer can turn within an instruction ----
  void play() {
    constexpr int kLoudest = 9000;
    const int level = (selected_ & kSpeaker) != 0 ? kLoudest * volume_ / 100 : 0;
    if (level != level_) {
      const int time = std::min(frame_cycle_ + cpu_.offset(), kFrameStates - 1);
      synth_.add_delta(static_cast<std::uint32_t>(time), level - level_, level - level_);
      level_ = level;
    }
  }

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> cartridge_; // empty without one
  std::array<std::uint8_t, 0x800> ram_{};
  std::array<std::uint8_t, 0x100> inner_ram_{};
  Cpu cpu_;
  std::array<Driver, 2> drivers_{};
  std::array<std::int32_t, static_cast<std::size_t>(kColumns) * kRows> darkness_{};
  std::vector<std::uint32_t> pixels_;
  std::array<std::size_t, kContacts.size()> contacts_{};
  unsigned held_ = 0; // the controls, as port A's bits

  std::uint8_t selected_ = 0; // port C
  int volume_ = 75;
  int contrast_ = 100;
  int level_ = 0;

  ImageSlot cartridge_slot_;
  SlotBay bay_;
  Upd7801Debug<Cpu, &devices::disassemble_upd7810> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain inner_ram_domain_{"Processor RAM", std::span<std::uint8_t>(inner_ram_)};
  ByteSpanDomain cartridge_domain_{"Cartridge", std::span<std::uint8_t>{}, false};
};

class GamemasterFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "gamemaster",
        "",
        "Game Master",
        "Hartung Game Master",
        "Vitrine contributors",
        "Hartung's handheld of 1990 with a dot display and cartridges, sold under several names.",
        "Hartung",
        1990};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] emu::LcdDots lcd_dots(std::string_view /*model*/) const override { return emu::LcdDots::Light; }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "NEC uPD78C11, 12 MHz", "liquid crystal display of 61 by 64 dots", "beeper", "2K", "cartridge"}};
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
         "Processor ROM (uPD78C11)",
         true,
         {{"05d73638dea9657ccc2791c0202d9074a4782c1e", kRomSize, "uPD78C11AG E19", KnownDump::Status::Ideal}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return {{"P1 Up", "Up, Pad1 Up, Pad1 LStickUp"},
            {"P1 Down", "Down, Pad1 Down, Pad1 LStickDown"},
            {"P1 Left", "Left, Pad1 Left, Pad1 LStickLeft"},
            {"P1 Right", "Right, Pad1 Right, Pad1 LStickRight"},
            {"P1 B", "Z, Pad1 X, Pad1 A"},
            {"P1 A", "X, Pad1 B"},
            {"P1 Select", "Backspace, Pad1 Back"},
            {"P1 Start", "Return, Pad1 Start"}};
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Console>(params);
  }
};

} // namespace

const emu::CoreFactory& gamemaster_factory() {
  static const GamemasterFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
