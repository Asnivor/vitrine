// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/misc/videoart.cpp (what is connected to what, the colours), copyright-holders
// hap

// LJN's Video Art of 1987, with which children draw on the television. The program is in the 6805R2's own ROM; a
// cartridge has only outlines to colour. An EF9367 draws them, and a chip of LJN's own makes 128 dots with four bits of
// colour out of its 512 with one.
//
//   port A   the data of the EF9367, of the cartridge, and two bits for LJN's chip
//   port B   0 strobe of the EF9367, 1 the upper half of the cartridge's address, 2 LJN's chip, 3 a light, 4 the
//            cartridge, 5 to 7 which of three pairs of buttons to read
//   port C   the lower half of the cartridge's address; the register of the EF9367, and with bit 4 that it is read
//   port D   the stick and the colour slider as voltages, two buttons
//
// See docs/videoart.md.

#include "cores/videoart/videoart.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/m6805_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/m6805/mc6805r2.h"
#include "devices/video/ef9367/ef9367.h"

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
using devices::Ef9367;

constexpr const char* kRom = "videoart.rom";
constexpr std::size_t kLargestCartridge = 0x4000;

// The clock here is twice the crystal's 14.318 MHz: the processor has a sixteenth of the crystal, and LJN's chip makes
// two nineteenths of it for the EF9367.
constexpr int kClockHz = 28'636'364;
constexpr int kPerCycle = 32;
constexpr int kPerDraw = 19;
constexpr int kFrame = Ef9367::kClocksPerLine * Ef9367::k60Hz.all * kPerDraw;

constexpr int kWidth = 128;
constexpr int kLines = 256; // of the memory
constexpr int kShown = Ef9367::k60Hz.shown;

// By the slider, from the left.
struct Colour {
  const char* control;
  const char* label;
  std::uint8_t number; // LJN's chip's
};
constexpr std::array<Colour, 16> kSlider = {{{"Colour White", "WHITE", 3},
                                             {"Colour Gray", "GRAY", 8},
                                             {"Colour Black", "BLACK", 0},
                                             {"Colour Dark Green", "DARK GREEN", 2},
                                             {"Colour Lime", "LIME", 10},
                                             {"Colour Green", "GREEN", 11},
                                             {"Colour Cyan", "CYAN", 9},
                                             {"Colour Blue", "BLUE", 1},
                                             {"Colour Purple", "PURPLE", 5},
                                             {"Colour Lilac", "LILAC", 13},
                                             {"Colour Moss Green", "MOSS", 6},
                                             {"Colour Dark Red", "DARK RED", 4},
                                             {"Colour Pink", "PINK", 12},
                                             {"Colour Brown", "BROWN", 7},
                                             {"Colour Light Red", "LIGHT RED", 15},
                                             {"Colour Orange", "ORANGE", 14}}};
constexpr std::array<std::uint32_t, 16> kColours = {
    0xFF000000, 0xFF4030BC, 0xFF146814, 0xFFFFFFFF, 0xFF782038, 0xFF702078, 0xFF3C5000, 0xFF583400,
    0xFF808080, 0xFF98E8FF, 0xFFB4FF38, 0xFF84FF68, 0xFFFF90FF, 0xFFE0A8FF, 0xFFFFC440, 0xFFFFA080};

// Which bits of port D a button pulls low, while one of port B's upper three is low.
struct Contact {
  const char* control;
  const char* label;
  std::size_t line;
  std::uint8_t bit;
};
constexpr std::array<Contact, 6> kContacts = {{{"P1 Draw", "DRAW", 2, 0x40},
                                               {"P1 Erase", "ERASE", 2, 0x80},
                                               {"P1 Horizontal", "HORIZONTAL", 1, 0x40},
                                               {"P1 Vertical", "VERTICAL", 1, 0x80},
                                               {"Page", "PAGE", 0, 0x40},
                                               {"Clear", "CLEAR", 0, 0x80}}};

// The stick and the slider stay where they are left. Their voltages, of the supply's 255 parts.
constexpr std::int32_t kMostAcross = 255;
constexpr std::int32_t kMostUp = 212;
constexpr std::int32_t kMostColour = 246;

class Console final : public MachineBase, private OnScreenKeyboard {
  using Cpu = devices::Mc6805r2<Console>;

public:
  explicit Console(const CoreCreateParams& params)
      : MachineBase("Video Art", kClockHz, kFrame), cpu_(*this, firmware(params)),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"bin", "rom"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) {
              if (image.empty() || image.size() > kLargestCartridge) {
                throw std::runtime_error("a Video Art cartridge has at most 16K");
              }
            },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              cartridge_.assign(image.begin(), image.end());
              cartridge_domain_.rebind(std::span(cartridge_));
              if (!restored) {
                power_on(); // it goes in with the power off
              }
            }),
        debug_(cpu_, cycles_, "MC6805R2"),
        bus_([this](std::uint16_t address) { return cpu_.peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const std::string player = "Player 1";
    constexpr std::array<const char*, 4> kWays = {"P1 Up", "P1 Down", "P1 Left", "P1 Right"};
    for (std::size_t way = 0; way < kWays.size(); ++way) {
      ways_[way] = controller_.add_button(kWays[way], player);
    }
    for (std::size_t index = 0; index < kContacts.size(); ++index) {
      contacts_[index] = controller_.add_button(kContacts[index].control, index < 4 ? player : "Console");
    }
    next_colour_ = controller_.add_button("Next Colour", "Console");
    last_colour_ = controller_.add_button("Previous Colour", "Console");
    for (std::size_t index = 0; index < kSlider.size(); ++index) {
      colours_[index] = controller_.add_button(kSlider[index].control, "Console");
    }
    // Axes whose names end in " X" and " Y" follow the host's pointer over the picture
    across_axis_ = controller_.add_axis("P1 Stick X", {0, kMostAcross, kMostAcross / 2 + 1}, player);
    down_axis_ = controller_.add_axis("P1 Stick Y", {0, kMostUp, kMostUp / 2}, player);
    add_power_buttons();
    picture_.assign(static_cast<std::size_t>(kWidth) * kShown, kColours[0]);
    bay_.attach(cartridge_slot_);
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(dots_domain_);
    add_domain(cartridge_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer_debugger(debug_);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    sample(input);
    while (frame_cycle_ < frame_cycles_) {
      debug_.instruction(cpu_.pc(), cpu_.interrupted());
      const int cycles = cpu_.step();
      cycles_ += cycles;
      advance_clock(cycles * kPerCycle);
      gdp_.run_to(clock_ / kPerDraw);
      cpu_.set_interrupt(!gdp_.interrupt());
    }
    if (flags.render_video) {
      paint();
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    // The memory's 208 lines are nearly all that a television shows, and its 512 dots at 14.3 MHz four fifths of a line
    constexpr int kShapeWidth = 4 * kWidth;
    constexpr int kShapeHeight = 2 * kShown;
    return {picture_.data(), kWidth, kShown, kWidth, kShapeWidth, kShapeHeight, 1};
  }

  void put_settings(const SettingsValues& /*settings*/) override {}

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    cartridge_slot_.sync_state(archive);
    archive.section("videoart", 1, [&] {
      cpu_.sync_state(archive);
      gdp_.sync_state(archive);
      archive.sync("cycles", cycles_);
      archive.sync_array("dots", std::span(dots_));
      archive.sync_array("ports", std::span(ports_));
      archive.sync("drawer_data", drawer_data_);
      archive.sync("page", page_);
      archive.sync("command", command_);
      archive.sync("command_place", command_place_);
      archive.sync("seen_dot", seen_dot_);
      archive.sync("across", across_);
      archive.sync("down", down_);
      archive.sync("colour", colour_);
      archive.sync("across_at", across_at_);
      archive.sync("down_at", down_at_);
    });
    if (archive.is_reading()) {
      command_place_ &= 6;
      across_ = std::clamp(across_, std::int32_t{0}, kMostAcross);
      down_ = std::clamp(down_, std::int32_t{0}, kMostUp);
      colour_ = std::clamp(colour_, std::int32_t{0}, kMostColour);
      paint();
    }
  }

  // ---- the processor's pins (devices::Mc6805r2) ----
  std::uint8_t mcu_port_in(int port) {
    constexpr unsigned kFloating = 0xFF;
    unsigned pins = kFloating;
    const unsigned strobes = ports_[kB];
    if (port == 0) {
      if ((strobes & kDrawer) == 0) {
        pins &= drawer_data_;
      }
      if ((strobes & kChip) == 0 && (command_ & kReadDots) != 0) {
        pins &= static_cast<unsigned>(seen_dot_ >> (command_place_ & 2)) | 0xFCU;
      }
      if ((strobes & kCartridgeEnable) == 0 && !cartridge_.empty()) {
        pins &= cartridge_[static_cast<std::size_t>(page_ << 8 | ports_[kC]) % cartridge_.size()];
      }
    } else if (port == 3) {
      polled_ = true;
      constexpr unsigned kFirstLine = 0x20;
      for (std::size_t line = 0; line < lines_.size(); ++line) {
        if ((strobes & (kFirstLine << line)) == 0) {
          pins &= ~static_cast<unsigned>(lines_[line]);
        }
      }
    }
    return static_cast<std::uint8_t>(pins);
  }
  void mcu_port_out(int port, std::uint8_t value, std::uint8_t /*driven*/) {
    const std::uint8_t before = std::exchange(ports_[static_cast<std::size_t>(port)], value);
    debug_.port_write(static_cast<std::uint32_t>(port), value);
    if (port != static_cast<int>(kB)) {
      return;
    }
    const unsigned fallen = static_cast<unsigned>(before) & ~static_cast<unsigned>(value);
    const unsigned risen = static_cast<unsigned>(value) & ~static_cast<unsigned>(before);
    if ((fallen & kDrawer) != 0) {
      constexpr std::uint8_t kReading = 0x10;
      gdp_.run_to(clock_ / kPerDraw);
      if ((ports_[kC] & kReading) != 0) {
        drawer_data_ = gdp_.read(ports_[kC] & 15);
      } else {
        gdp_.write(ports_[kC] & 15, ports_[0], *this);
      }
    }
    if ((risen & kPageLatch) != 0) {
      page_ = ports_[kC];
    }
    if ((fallen & kChip) != 0) { // two bits at a time, of which the first begins with the latch's line low
      command_place_ =
          (value & kPageLatch) == 0 ? std::uint8_t{0} : static_cast<std::uint8_t>((command_place_ + 2) & 6);
      const unsigned mask = 3U << command_place_;
      command_ =
          static_cast<std::uint8_t>((command_ & ~mask) | (static_cast<unsigned>(ports_[0]) << command_place_ & mask));
    }
  }
  std::uint8_t mcu_analogue(int channel) {
    polled_ = true;
    constexpr std::uint8_t kNothing = 0xFF;
    switch (channel) {
    case 0:
      return static_cast<std::uint8_t>(kMostColour - colour_);
    case 1:
      return static_cast<std::uint8_t>(across_);
    case 2:
      return static_cast<std::uint8_t>(kMostUp - down_);
    default:
      return kNothing;
    }
  }

  // ---- the EF9367's memory, by way of LJN's chip: its eraser puts the colour down, its pen turns what is there over
  // ----
  void gdp_plot(int x, int y, bool pen) {
    constexpr int kFine = 4; // of its dots make one
    if (x >= kWidth * kFine) {
      return;
    }
    std::uint8_t& dot = dots_[place(x / kFine, y)];
    dot = pen ? dot ^ 0x0F : command_ >> 4;
  }
  void gdp_fill(bool pen) {
    if (!pen) { // turned over four times, each is as it was
      dots_.fill(command_ >> 4);
    }
  }
  void gdp_access(int x, int y) { seen_dot_ = dots_[place((x & 511) / 4, y)]; }

private:
  static constexpr std::size_t kB = 1;
  static constexpr std::size_t kC = 2;
  // Port B.
  static constexpr unsigned kDrawer = 0x01;
  static constexpr unsigned kPageLatch = 0x02;
  static constexpr unsigned kChip = 0x04;
  static constexpr unsigned kEraseLight = 0x08;
  static constexpr unsigned kCartridgeEnable = 0x10;
  // LJN's chip's command, under the colour.
  static constexpr unsigned kReadDots = 0x01;
  static constexpr unsigned kDark = 0x02;

  static std::vector<std::uint8_t> firmware(const CoreCreateParams& params) {
    auto rom = params.firmware ? params.firmware(kRom) : std::nullopt;
    if (!rom || rom->size() != Cpu::kRomSize) {
      throw std::runtime_error("The Video Art needs its processor's ROM (" + std::string(kRom) +
                               "): see the firmware manager.");
    }
    return std::move(*rom);
  }

  // ---- power and reset ----
  void power_on() override {
    dots_.fill(0);
    ports_.fill(0xFF);
    drawer_data_ = 0xFF;
    page_ = 0;
    command_ = 0;
    command_place_ = 0;
    seen_dot_ = 0;
    gdp_.reset();
    cpu_.power_on();
  }
  void reset_line() override {
    gdp_.reset();
    cpu_.reset();
  }

  void poke(std::uint16_t address, std::uint8_t value) {
    if (address >= Cpu::kRamStart && address < Cpu::kRamStart + Cpu::kRamSize) {
      cpu_.ram()[address - Cpu::kRamStart] = value;
    }
  }

  // ---- the controls ----
  void sample(const InputFrame& input) {
    lines_ = {};
    for (std::size_t index = 0; index < kContacts.size(); ++index) {
      if (input.pressed(contacts_[index])) {
        std::uint8_t& line = lines_[kContacts[index].line];
        line = static_cast<std::uint8_t>(line | kContacts[index].bit);
      }
    }
    // An axis has the last word only when it moves
    const auto move = [&](std::int32_t& position, std::int32_t& at, std::size_t axis, std::size_t less,
                          std::size_t more, std::int32_t most) {
      constexpr std::int32_t kPerFrame = 2;
      if (const std::int32_t value = input.axis(axis); value != at) {
        position = at = value;
      }
      const std::int32_t way = (input.pressed(more) ? 1 : 0) - (input.pressed(less) ? 1 : 0);
      position = std::clamp(position + way * kPerFrame, std::int32_t{0}, most);
    };
    move(across_, across_at_, across_axis_, ways_[2], ways_[3], kMostAcross);
    move(down_, down_at_, down_axis_, ways_[0], ways_[1], kMostUp);
    constexpr std::int32_t kSlide = 3;
    const std::int32_t way = (input.pressed(next_colour_) ? 1 : 0) - (input.pressed(last_colour_) ? 1 : 0);
    colour_ = std::clamp(colour_ + way * kSlide, std::int32_t{0}, kMostColour);
    for (std::size_t index = 0; index < colours_.size(); ++index) {
      if (input.pressed(colours_[index])) {
        colour_ = middle(index);
      }
    }
  }
  // Of a colour's part of the slider's way.
  [[nodiscard]] static std::int32_t middle(std::size_t colour) {
    constexpr std::int32_t kPart = (kMostColour + 1) / static_cast<std::int32_t>(kSlider.size());
    return static_cast<std::int32_t>(colour) * kPart + kPart / 2;
  }

  // ---- the picture ----
  [[nodiscard]] static std::size_t place(int x, int y) { // the EF9367 counts the lines from below
    return static_cast<std::size_t>(kLines - 1 - y % kLines) * kWidth + static_cast<std::size_t>(x);
  }
  void paint() {
    const auto shown = std::span(dots_).subspan(static_cast<std::size_t>(kLines - kShown) * kWidth);
    const bool dark = (command_ & kDark) != 0;
    std::ranges::transform(shown, picture_.begin(), [&](std::uint8_t dot) { return kColours[dark ? 0 : dot & 15]; });
  }

  // ---- emu::OnScreenKeyboard: the console's buttons and its slider's colours ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override {
    std::vector<KeyboardRow> rows(3);
    for (const Contact& contact : kContacts) {
      KeyCap key;
      key.control = contact.control;
      key.label = contact.label;
      key.width = 2.0f;
      key.accent = true;
      rows[0].keys.push_back(key);
    }
    for (std::size_t index = 0; index < kSlider.size(); ++index) {
      KeyCap key;
      key.control = kSlider[index].control;
      key.label = kSlider[index].label;
      key.width = 1.5f;
      rows[index < kSlider.size() / 2 ? 1 : 2].keys.push_back(key);
    }
    return rows;
  }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"videoart"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override {
    std::vector<std::string> lit;
    if ((ports_[kB] & kEraseLight) == 0) {
      lit.emplace_back("P1 Erase");
    }
    return lit;
  }

  Cpu cpu_;
  Ef9367 gdp_{{}, Ef9367::k60Hz};
  std::vector<std::uint8_t> cartridge_; // empty without one
  std::array<std::uint8_t, static_cast<std::size_t>(kWidth) * kLines> dots_{};
  std::vector<std::uint32_t> picture_;
  std::int64_t cycles_ = 0;

  std::array<std::uint8_t, 3> ports_{}; // A to C, what the processor puts out
  std::uint8_t drawer_data_ = 0xFF;     // what the EF9367 gave last
  std::uint8_t page_ = 0;               // of the cartridge
  std::uint8_t command_ = 0;            // LJN's chip's
  std::uint8_t command_place_ = 0;      // of the two bits that it took last
  std::uint8_t seen_dot_ = 0;           // what it read for the processor

  std::array<std::size_t, 4> ways_{};
  std::array<std::size_t, kContacts.size()> contacts_{};
  std::array<std::size_t, kSlider.size()> colours_{};
  std::size_t next_colour_ = 0;
  std::size_t last_colour_ = 0;
  std::size_t across_axis_ = 0;
  std::size_t down_axis_ = 0;
  std::array<std::uint8_t, 3> lines_{}; // the buttons that are held
  std::int32_t across_ = kMostAcross / 2 + 1;
  std::int32_t down_ = kMostUp / 2;
  std::int32_t colour_ = middle(7); // blue
  std::int32_t across_at_ = kMostAcross / 2 + 1;
  std::int32_t down_at_ = kMostUp / 2;

  SlotBay bay_;
  ImageSlot cartridge_slot_;
  M6805Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", cpu_.ram()};
  ByteSpanDomain dots_domain_{"Video RAM", std::span<std::uint8_t>(dots_)};
  ByteSpanDomain cartridge_domain_{"Cartridge", std::span<std::uint8_t>{}, false};
};

class VideoArtFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "videoart",
        "",
        "Video Art",
        "LJN Video Art",
        "Vitrine contributors",
        "LJN's console of 1987 to draw on the television with, and to colour the pictures of its "
        "cartridges.",
        "LJN",
        1987};
    return kInfo;
  }

  std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {{"", "Thomson EF6805R2, 895 kHz",
                                             "Thomson EF9367, 128 by 208 dots in 16 colours", "none",
                                             "64 bytes, 16K for the picture", "cartridge"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync;
    return kSync;
  }
  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings;
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {kRom,
         "Processor's ROM",
         true,
         {{"dec751069a6713ec2e033aed5657378ccfcddebb", kRomSize, "ljd091.u6", KnownDump::Status::Ideal}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> all = {{"P1 Up", "Up, Pad1 Up, Pad1 LStickUp"},
                                              {"P1 Down", "Down, Pad1 Down, Pad1 LStickDown"},
                                              {"P1 Left", "Left, Pad1 Left, Pad1 LStickLeft"},
                                              {"P1 Right", "Right, Pad1 Right, Pad1 LStickRight"},
                                              {"P1 Draw", "Space, Pad1 A, Mouse Left"},
                                              {"P1 Erase", "E, Pad1 B, Mouse Right"},
                                              {"P1 Horizontal", "H, Pad1 X"},
                                              {"P1 Vertical", "V, Pad1 Y"},
                                              {"Page", "P, Pad1 Back"},
                                              {"Clear", "Return, Pad1 Start"},
                                              {"Next Colour", "W, Pad1 RB"},
                                              {"Previous Colour", "Q, Pad1 LB"}};
    constexpr std::array<const char*, kSlider.size()> kKeys = {"1", "2", "3", "4", "5", "6", "7", "8",
                                                               "9", "0", "A", "S", "D", "F", "G", "J"};
    for (std::size_t index = 0; index < kSlider.size(); ++index) {
      all[kSlider[index].control] = kKeys[index];
    }
    return all;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Console>(params);
  }

private:
  static constexpr std::size_t kRomSize = 0x1000;
};

} // namespace

const emu::CoreFactory& videoart_factory() {
  static const VideoArtFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
