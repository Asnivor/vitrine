// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Bandai's Design Master Denshi Mangajuku of 1995: a drawing toy with a liquid crystal display that a pen works, and
// room for cartridges with games or with pictures to draw with. Hitachi's H8/328 at 8 MHz, a gate array, and 32K.
//
//   0000h  the processor's own ROM of 24K, or a window of 32K on a game's cartridge
//   8000h  32K of RAM, which begins with the picture; or, for one access, a window on a design cartridge
//   FB80h  the processor's 1K of RAM and its registers
//   FF80h  the gate array: the display's registers and the two windows' numbers
//
// Nobody has written the machine up: all of this comes from reading its programs. See docs/mangajuku.md.

#include "cores/mangajuku/mangajuku.h"

#include "cores/shared/cartridge_batteries.h"
#include "cores/shared/h8300_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/slow_panel.h"
#include "devices/soc/h8_328/h8_328.h"
#include "devices/storage/cartridge/mangajuku/mangajuku_cartridge.h"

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

constexpr int kClockHz = 8'000'000;
constexpr int kFrameStates = kClockHz / 50; // two ticks of the program's clock
constexpr int kWidth = 160, kHeight = 120;
constexpr std::size_t kDots = static_cast<std::size_t>(kWidth) * kHeight;
constexpr std::size_t kInternalSize = 0x6000, kMemorySize = 0x8000, kWindow = 0x8000;
constexpr std::uint32_t kOpaque = 0xFF000000;

// Seven places of the panel beside the display do what keys do: five above it and one at each side.
struct Key {
  const char* control;
  const char* binding;
  int x;
  int y;
};
constexpr std::array<Key, 7> kKeys = {{{"Key 1", "1, Pad1 X", 16, -16},
                                       {"Key 2", "2, Pad1 Y", 48, -16},
                                       {"Key 3", "3, Pad1 A", 80, -16},
                                       {"Key 4", "4, Pad1 B", 112, -16},
                                       {"Key 5", "5, Pad1 LB", 144, -16},
                                       {"Key Left", "Left, Pad1 Left", -16, 60},
                                       {"Key Right", "Right, Pad1 Right", 176, 60}}};
constexpr const char* kPen = "P1 Pen";
constexpr const char* kAdjust = "Adjust Pen";

// What the converter gives for a place of the panel.
constexpr int kPanelStart = 44;
constexpr std::uint8_t converted(int place) { return static_cast<std::uint8_t>(place + kPanelStart); }

class Console final : public MachineBase {
  using Chip = devices::H8328<Console>;

public:
  explicit Console(const CoreCreateParams& params)
      : MachineBase("Design Master Denshi Mangajuku", kClockHz, kFrameStates), internal_(rom(params)),
        chip_(*this, std::span<const std::uint8_t, kInternalSize>(internal_)),
        slots_{ImageSlot{{"cartridge", "Cartridge", {"bin"}, false},
                         check,
                         [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
                           insert(0, image, restored);
                         }},
               ImageSlot{{"design", "Design cartridge", {"bin"}, false},
                         check_design,
                         [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
                           insert(1, image, restored);
                         }}},
        debug_(chip_.cpu(), clock_, [this](std::uint16_t address) { return look(address); }) {
    battery_low_ = params.sync_settings.get_string("battery") == "low";
    pen_ = controller_.add_button(kPen, "Player 1");
    pen_x_ = controller_.add_axis("P1 Pen X", {0, kWidth - 1, kWidth / 2}, "Player 1");
    pen_y_ = controller_.add_axis("P1 Pen Y", {0, kHeight - 1, kHeight / 2}, "Player 1");
    for (std::size_t index = 0; index < kKeys.size(); ++index) {
      keys_[index] = controller_.add_button(kKeys[index].control, "Console");
    }
    adjust_ = controller_.add_button(kAdjust, "Console");
    add_power_buttons();
    for (ImageSlot& slot : slots_) {
      bay_.attach(slot);
    }
    add_domain(memory_domain_);
    add_domain(chip_domain_);
    add_domain(cartridge_domain_);
    offer<MediaBay>(bay_);
    offer<SaveRam>(batteries_);
    offer_debugger(debug_);
    batteries_.add("console", memory_, first_memory(params.sync_settings.get_bool("adjusted")));
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    look_at_pen(input);
    adjusting_ = input.pressed(adjust_);
    while (frame_cycle_ < kFrameStates) {
      chip_.step();
    }
    take_picture();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return {pixels_.data(), kWidth, kHeight, kWidth, kWidth, kHeight}; }

  void put_settings(const SettingsValues& settings) override {
    slow_ = settings.get_bool("slow_lcd");
    const bool panel = settings.get_bool("lcd_colours");
    paper_ = kOpaque | (panel ? 0xA9B08AU : 0xFFFFFFU);
    ink_ = kOpaque | (panel ? 0x2B2F3AU : 0x000000U);
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("mangajuku", 1, [&] {
      for (ImageSlot& slot : slots_) {
        slot.sync_state(archive);
      }
      batteries_.sync_state(archive);
      chip_.sync_state(archive);
      archive.sync_array("memory", std::span(memory_));
      archive.sync("has_game", has_game_);
      archive.sync("game_window", game_window_);
      archive.sync("design_window", design_window_);
      archive.sync("display_index", display_index_);
      archive.sync_array("display", std::span(display_));
      archive.sync("touched", touched_);
      archive.sync("touch_x", touch_x_);
      archive.sync("touch_y", touch_y_);
      archive.sync("adjusting", adjusting_);
      archive.sync("level", level_);
      archive.sync_array("pixels", std::span(pixels_));
    });
  }

  // ---- the chip's side (devices::H8328) ----
  std::uint8_t h8_328_read(std::uint16_t address) { return look_outside(address); }
  void h8_328_write(std::uint16_t address, std::uint8_t value) {
    if (address >= kGateArray) {
      write_gate_array(address, value);
    } else if (address >= kWindow) {
      memory_[address - kWindow] = value;
    }
  }
  std::uint8_t h8_328_pins(unsigned port) {
    constexpr unsigned kSwitch = 0x04, kBatteriesLow = 0x10, kNoDesign = 0x40;
    if (port == 5) {
      polled_ = true;
      return static_cast<std::uint8_t>(adjusting_ ? 0xFF & ~kSwitch : 0xFF);
    }
    if (port != 7) {
      return 0xFF;
    }
    // Low bits: the batteries are good, if they are, and there is a design cartridge. High ones: no light arrives (5),
    // and the gate array is ready (7).
    return static_cast<std::uint8_t>(0xFF &
                                     ~((battery_low_ ? 0U : kBatteriesLow) | (design().empty() ? 0U : kNoDesign)));
  }
  // The pen joins two films. One is put between the poles at a time, and the other feels where.
  std::uint8_t h8_328_analog(unsigned channel) {
    constexpr unsigned kAcross = 0x09, kDown = 0x06;
    polled_ = true;
    const unsigned poles = chip_.driven(6) & 0x0FU;
    if (touched_ && poles == kAcross && (channel == 2 || channel == 3)) {
      return touch_x_;
    }
    return touched_ && poles == kDown && channel < 2 ? touch_y_ : std::uint8_t{0};
  }
  // The first timer sounds; the second one is the infrared light's 38 kHz.
  void h8_328_output(unsigned timer, bool level, int ago) {
    constexpr int kLoudness = 6000;
    if (timer != 0) {
      return;
    }
    const int wanted = level ? kLoudness : 0;
    synth_.add_delta(static_cast<std::uint32_t>(std::max(frame_cycle_ - ago, 0)), wanted - level_, wanted - level_);
    level_ = wanted;
  }
  void h8_328_elapsed(int states) { advance_clock(states); }
  void h8_328_instruction(std::uint16_t pc, bool entered) { debug_.instruction(pc, entered); }

private:
  static constexpr std::uint16_t kGateArray = 0xFF80;
  static constexpr std::size_t kLineBytes = kWidth / 8;

  // The console's slot takes both kinds, and a game's cartridge has a slot of its own for the second.
  static void check(std::span<const std::uint8_t> image, const std::string& /*name*/) {
    if (devices::mangajuku_cartridge(image, image.size()) == devices::MangajukuCartridge::None) {
      throw std::runtime_error("This isn't a cartridge of the Design Master Denshi Mangajuku.");
    }
  }
  static void check_design(std::span<const std::uint8_t> image, const std::string& /*name*/) {
    if (devices::mangajuku_cartridge(image, image.size()) != devices::MangajukuCartridge::Design) {
      throw std::runtime_error("This slot takes the Denshi Mangajuku's design cartridges, which have no program.");
    }
  }
  static std::vector<std::uint8_t> rom(const CoreCreateParams& params) {
    auto data = params.firmware ? params.firmware("mangajuku.internal") : std::nullopt;
    if (!data || data->size() != kInternalSize) {
      throw std::runtime_error("The Design Master Denshi Mangajuku needs its processor's ROM of 24K.");
    }
    return std::move(*data);
  }

  // What the program leaves in the RAM once the pen has been adjusted: its sign, and where the display's edges are.
  static std::vector<std::uint8_t> first_memory(bool adjusted) {
    constexpr std::size_t kSign = 0xFB02 - kWindow, kEdges = 0xFB0C - kWindow;
    constexpr std::string_view kMaker = "BANDAI";
    std::vector<std::uint8_t> memory(kMemorySize);
    if (adjusted) {
      std::ranges::copy(kMaker, memory.begin() + kSign);
      // The program adds what two channels give.
      const std::array<int, 4> edges = {converted(0) * 2, converted(kWidth) * 2, converted(0) * 2,
                                        converted(kHeight) * 2};
      for (std::size_t index = 0; index < edges.size(); ++index) {
        memory[kEdges + index * 2] = static_cast<std::uint8_t>(edges[index] >> 8);
        memory[kEdges + index * 2 + 1] = static_cast<std::uint8_t>(edges[index] & 0xFF);
      }
    }
    return memory;
  }

  void power_on() override {
    level_ = 0;
    display_.fill(0);
    restart();
    chip_.power_on();
  }
  void reset_line() override {
    restart();
    chip_.reset();
  }
  void restart() {
    game_window_ = 0;
    design_window_ = 0;
    display_index_ = 0;
    has_game_ =
        devices::mangajuku_cartridge(cartridges_[0], cartridges_[0].size()) == devices::MangajukuCartridge::Game;
    chip_.set_rom_outside(has_game_);
  }

  void insert(std::size_t slot, std::span<const std::uint8_t> image, bool restored) {
    cartridges_[slot].assign(image.begin(), image.end());
    if (slot == 0) {
      cartridge_domain_.rebind(cartridges_[0]);
    }
    if (!restored) { // the program only looks for a design cartridge when it starts
      power_on();
    }
  }

  void look_at_pen(const InputFrame& input) {
    touched_ = input.pressed(pen_);
    int x = input.axis(pen_x_), y = input.axis(pen_y_);
    for (std::size_t index = 0; index < keys_.size(); ++index) {
      if (input.pressed(keys_[index])) {
        touched_ = true;
        x = kKeys[index].x;
        y = kKeys[index].y;
      }
    }
    touch_x_ = converted(x);
    touch_y_ = converted(y);
  }

  // The design cartridge that the program sees.
  [[nodiscard]] const std::vector<std::uint8_t>& design() const {
    return has_game_ || cartridges_[0].empty() ? cartridges_[1] : cartridges_[0];
  }
  [[nodiscard]] static std::uint8_t in_window(const std::vector<std::uint8_t>& cartridge, std::uint8_t window,
                                              std::uint16_t address) {
    const std::size_t place = (window & 3U) * kWindow + (address & (kWindow - 1));
    return place < cartridge.size() ? cartridge[place] : std::uint8_t{0xFF};
  }
  [[nodiscard]] std::uint8_t look_outside(std::uint16_t address) const {
    if (address < kWindow) {
      return has_game_ ? in_window(cartridges_[0], game_window_, address) : std::uint8_t{0xFF};
    }
    if (address >= kGateArray) {
      return address == kGateArray + 1 ? display_[display_index_ & (display_.size() - 1)] : std::uint8_t{0xFF};
    }
    const bool window = (chip_.driven(4) & 1) != 0;
    return window ? in_window(design(), design_window_, address) : memory_[address - kWindow];
  }
  [[nodiscard]] std::uint8_t look(std::uint16_t address) const {
    return chip_.has(address) || chip_.has_rom(address) ? chip_.look(address) : look_outside(address);
  }

  void write_gate_array(std::uint16_t address, std::uint8_t value) {
    switch (address & 0x7F) {
    case 0:
      display_index_ = value;
      break;
    case 1: // no program puts anything here that would change the picture
      display_[display_index_ & (display_.size() - 1)] = value;
      break;
    case 4:
      game_window_ = value;
      break;
    case 6:
      design_window_ = value;
      break;
    default:
      break;
    }
  }

  void take_picture() {
    constexpr int kSpeed = 6; // sixteenths of its way that a dot goes in a picture
    for (std::size_t dot = 0; dot < kDots; ++dot) {
      const std::size_t line = dot / kWidth, column = dot % kWidth;
      const bool dark = (memory_[line * kLineBytes + column / 8] >> (7 - column % 8) & 1) != 0;
      const std::uint32_t wanted = dark ? ink_ : paper_;
      pixels_[dot] = slow_ ? slow_dot(pixels_[dot], wanted, kSpeed) : wanted;
    }
  }

  std::vector<std::uint8_t> internal_;
  std::array<std::uint8_t, kMemorySize> memory_{};
  std::array<std::vector<std::uint8_t>, 2> cartridges_{};
  Chip chip_;
  bool has_game_ = false;
  std::uint8_t game_window_ = 0;
  std::uint8_t design_window_ = 0;
  std::uint8_t display_index_ = 0;
  std::array<std::uint8_t, 32> display_{};

  std::size_t pen_ = 0;
  std::size_t pen_x_ = 0;
  std::size_t pen_y_ = 0;
  std::array<std::size_t, kKeys.size()> keys_{};
  std::size_t adjust_ = 0;
  bool touched_ = false;
  std::uint8_t touch_x_ = 0;
  std::uint8_t touch_y_ = 0;
  bool adjusting_ = false;
  bool battery_low_ = false;
  std::int32_t level_ = 0;

  bool slow_ = true;
  std::uint32_t paper_ = 0;
  std::uint32_t ink_ = 0;
  std::vector<std::uint32_t> pixels_ = std::vector<std::uint32_t>(kDots, kOpaque);

  CartridgeBatteries batteries_{"Mangajuku"};
  std::array<ImageSlot, 2> slots_;
  SlotBay bay_;
  H8300Debug<Chip::Cpu> debug_;
  ByteSpanDomain memory_domain_{"RAM", std::span<std::uint8_t>(memory_)};
  ByteSpanDomain chip_domain_{"Processor RAM", chip_.ram()};
  ByteSpanDomain cartridge_domain_{"Cartridge", std::span<std::uint8_t>{}};
};

class MangajukuFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"mangajuku",
                                "",
                                "Denshi Mangajuku",
                                "Bandai Design Master Denshi Mangajuku",
                                "Vitrine contributors",
                                "Bandai's electronic drawing school of 1995: a screen to draw on with a pen, "
                                "cartridges with famous heroes to draw with, and a few games.",
                                "Bandai",
                                1995};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] emu::LcdDots lcd_dots(std::string_view /*model*/) const override { return emu::LcdDots::Light; }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "Hitachi H8/328 (H8/300), 8 MHz",
         "gate array; liquid crystal display of 160 by 120 dots under a touch panel",
         "a timer of the processor's, one tone", "1K, 32K that the batteries keep",
         "cartridge with a game or designs, a design cartridge on top of a game"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_bool("adjusted", "Pen adjusted",
                      "The console begins with its pen adjusted. Without it, it asks for two crosses to be touched the "
                      "first time, as a new one does.",
                      true);
      schema.add_enum("battery", "Battery", "With low batteries the console warns of them.", "full",
                      {{"full", "Full"}, {"low", "Low"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_bool("lcd_colours", "Panel's colours", "The grey-green of a panel without a light. Without it, white.",
                      true);
      schema.add_bool("slow_lcd", "Slow LCD", "The panel is slow: what moves leaves a trail.", true);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"mangajuku.internal",
         "Design Master Denshi Mangajuku processor ROM",
         true,
         {{"b958b0bc27f18b7dda4fe852b3fd070a66586edb", kInternalSize, "h8_328_hd6433288f8_l04.ic1",
           KnownDump::Status::Ideal}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> keys;
    for (const Key& key : kKeys) {
      keys[key.control] = key.binding;
    }
    keys[kPen] = "Mouse Left, Pad1 RB";
    keys[kAdjust] = "Backspace";
    return keys;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Console>(params);
  }
};

} // namespace

const emu::CoreFactory& mangajuku_factory() {
  static const MangajukuFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
