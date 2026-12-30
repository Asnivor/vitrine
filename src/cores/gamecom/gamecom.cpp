// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (c) Wilbert Pol, Robbbert
// Derived from: MAME @ db241df3f0 src/mame/tiger/gamecom.cpp, gamecom_m.cpp (the keys' wiring, the cartridges, colours)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

// Tiger's Game.com of 1997: Sharp's SM8521, a program of 256K with a calendar, a calculator and a card game, and a
// liquid crystal display behind a panel that feels where a pen touches it.
//
//   0000h  the chip's registers and 1K of RAM
//   1000h  the chip's own ROM, until the program puts something else there
//   2000h  four windows of 8K on the console's ROM (the first 256K) and a cartridge
//   A000h  16K for the picture, which the processor can only write
//   E000h  8K that a battery keeps
//
// Time is in clocks of 11.0592 MHz. See docs/gamecom.md.

#include "cores/gamecom/gamecom.h"

#include "common/sha1.h"
#include "cores/shared/cartridge_batteries.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/slow_panel.h"
#include "cores/shared/sm8500_debug.h"
#include "devices/soc/sm8521/sm8521.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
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

struct Model {
  const char* value;
  const char* name;
  std::size_t slots;
};
constexpr std::array<Model, 2> kModels = {{{"gamecom", "Game.com", 2}, {"pocket", "Game.com Pocket Pro", 1}}};

const Model& model_of(const std::string& value) {
  const auto found =
      std::find_if(kModels.begin(), kModels.end(), [&](const Model& model) { return model.value == value; });
  return found != kModels.end() ? *found : kModels[0];
}

struct Key {
  const char* control;
  const char* binding;
};
// In the order of the ten lines that the last column's keys pull; then two that need no column.
constexpr std::array<Key, 12> kKeys = {{{"P1 Up", "Up, Pad1 Up, Pad1 LStickUp"},
                                        {"P1 Down", "Down, Pad1 Down, Pad1 LStickDown"},
                                        {"P1 Left", "Left, Pad1 Left, Pad1 LStickLeft"},
                                        {"P1 Right", "Right, Pad1 Right, Pad1 LStickRight"},
                                        {"P1 Menu", "M, Pad1 Back"},
                                        {"P1 Pause", "Return, Pad1 Start"},
                                        {"P1 Sound", "S, Pad1 LB"},
                                        {"P1 A", "Z, Pad1 A"},
                                        {"P1 B", "X, Pad1 B"},
                                        {"P1 C", "C, Pad1 X"},
                                        {"Console Power", "Backspace"},
                                        {"P1 D", "V, Pad1 Y"}}};
constexpr const char* kPen = "P1 Pen";
constexpr const char* kPenBinding = "Mouse Left, Pad1 RB";
constexpr std::size_t kMatrixKeys = 10;

constexpr int kClockHz = 11'059'200;
constexpr int kFrameClocks = 207 * 40 * 2 * 8; // as the console's program sets the display
constexpr int kWidth = 200, kHeight = 160;
constexpr std::size_t kDots = static_cast<std::size_t>(kWidth) * kHeight;
constexpr std::uint32_t kOpaque = 0xFF000000;
constexpr std::size_t kInternalSize = 0x1000, kExternalSize = 0x40000;

// A cartridge, as the 2 MB that a slot can show.
class Cartridge {
public:
  static constexpr std::size_t kSpace = 0x200000;

  static void check(std::span<const std::uint8_t> image) {
    constexpr std::array<std::size_t, 6> kSizes = {0x8000, 0x40000, 0x80000, 0x100000, kUpper, kSpace};
    if (std::ranges::find(kSizes, image.size()) == kSizes.end()) {
      throw std::runtime_error("This isn't a Game.com cartridge: they have 32K, 256K, 512K, 1 MB, 1.75 MB or 2 MB.");
    }
  }
  void insert(std::span<const std::uint8_t> image) { data_.assign(image.begin(), image.end()); }
  [[nodiscard]] std::uint8_t read(std::uint32_t address) const {
    if (data_.empty()) {
      return 0xFF;
    }
    if (data_.size() == kUpper) { // the console's own ROM hides the rest
      constexpr std::size_t kHidden = kSpace - kUpper;
      return address >= kHidden ? data_[address - kHidden] : std::uint8_t{0xFF};
    }
    return data_[address % data_.size()];
  }
  [[nodiscard]] std::span<std::uint8_t> data() { return data_; }

private:
  static constexpr std::size_t kUpper = 0x1C0000;
  std::vector<std::uint8_t> data_;
};

// The processor's 64K as it sees them.
class AddressSpace final : public MemoryDomain {
public:
  using Peek = std::function<std::uint8_t(std::uint16_t)>;
  using Poke = std::function<void(std::uint16_t, std::uint8_t)>;

  AddressSpace(Peek peek, Poke poke) : peek_(std::move(peek)), poke_(std::move(poke)) {}

  [[nodiscard]] std::string_view name() const override { return "System Bus"; }
  [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
  [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
    return peek_(static_cast<std::uint16_t>(address & 0xFFFF));
  }
  void poke(std::uint64_t address, std::uint8_t value) override {
    poke_(static_cast<std::uint16_t>(address & 0xFFFF), value);
  }

private:
  Peek peek_;
  Poke poke_;
};

class Console final : public MachineBase {
  using Chip = devices::Sm8521<Console>;

public:
  Console(const Model& model, const CoreCreateParams& params)
      : MachineBase(model.name, kClockHz, kFrameClocks), model_(model),
        internal_(rom(params, "gamecom.internal", kInternalSize)),
        external_(rom(params, "gamecom.external", kExternalSize)),
        chip_(*this, std::span<const std::uint8_t, kInternalSize>(internal_), std::span(saved_), kClockHz),
        slots_{ImageSlot{{"cartridge", model.slots > 1 ? "Cartridge 1" : "Cartridge", {"tgc", "bin"}, false},
                         check,
                         [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
                           insert(0, image, restored);
                         }},
               ImageSlot{{"cartridge2", "Cartridge 2", {"tgc", "bin"}, false},
                         check,
                         [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
                           insert(1, image, restored);
                         }}},
        debug_(chip_.cpu(), clock_, [this](std::uint16_t address) { return chip_.look(address); }),
        bus_([this](std::uint16_t address) { return chip_.look(address); },
             [this](std::uint16_t address, std::uint8_t value) { chip_.sm8500_write(address, value); }) {
    for (std::size_t index = 0; index < kKeys.size(); ++index) {
      const std::string_view name = kKeys[index].control;
      keys_[index] = controller_.add_button(kKeys[index].control, name.starts_with("P1") ? "Player 1" : "Console");
    }
    pen_ = controller_.add_button(kPen, "Player 1");
    pen_x_ = controller_.add_axis("P1 Pen X", {0, kWidth - 1, kWidth / 2}, "Player 1");
    pen_y_ = controller_.add_axis("P1 Pen Y", {0, kHeight - 1, kHeight / 2}, "Player 1");
    add_power_buttons();
    for (std::size_t index = 0; index < model.slots; ++index) {
      bay_.attach(slots_[index]);
    }
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(video_domain_);
    add_domain(saved_domain_);
    add_domain(cartridge_domain_);
    offer<MediaBay>(bay_);
    offer<SaveRam>(batteries_);
    offer_debugger(debug_);
    batteries_.add(std::string("console ") + model.value, saved_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    constexpr int kLongest = kFrameClocks * 5 / 4; // with the display off, or set otherwise
    begin_frame(input);
    pressed_ = 0;
    for (std::size_t index = 0; index < keys_.size(); ++index) {
      pressed_ = static_cast<std::uint16_t>(pressed_ | (input.pressed(keys_[index]) ? 1U << index : 0U));
    }
    // A cell of the panel is 16 dots wide and high.
    pen_column_ = input.pressed(pen_) ? static_cast<std::uint8_t>(input.axis(pen_x_) / 16) : kNoPen;
    pen_row_ = static_cast<std::uint8_t>(input.axis(pen_y_) / 16);
    look_at_keys();
    picture_done_ = false;
    while (!picture_done_ && frame_cycle_ < kLongest) {
      chip_.step();
    }
    take_picture();
    return end_frame(flags, frame_cycle_);
  }

  [[nodiscard]] VideoView video() const override { return {pixels_.data(), kWidth, kHeight, kWidth, kWidth, kHeight}; }

  void put_settings(const SettingsValues& settings) override {
    slow_ = settings.get_bool("slow_lcd");
    // From black to white; the panel's by MAME.
    constexpr std::array<std::uint32_t, 5> kPanel = {0x000000, 0x0F4F2F, 0x6F8F4F, 0x8FCF8F, 0xDFFF8F};
    constexpr std::array<std::uint32_t, 5> kGreys = {0x000000, 0x404040, 0x808080, 0xC0C0C0, 0xFFFFFF};
    colours_ = settings.get_bool("lcd_colours") ? kPanel : kGreys;
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("gamecom", 1, [&] {
      for (std::size_t index = 0; index < model_.slots; ++index) {
        slots_[index].sync_state(archive);
      }
      batteries_.sync_state(archive);
      chip_.sync_state(archive);
      archive.sync("pressed", pressed_);
      archive.sync("pen_column", pen_column_);
      archive.sync("pen_row", pen_row_);
      archive.sync("level", level_);
      archive.sync_array("pixels", std::span(pixels_));
    });
  }

  // ---- the chip's side (devices::Sm8521) ----
  std::uint8_t sm8521_rom(std::uint32_t address) {
    constexpr unsigned kFirst = 0x40, kSecond = 0x80;
    if (address < kExternalSize) {
      return external_[address];
    }
    switch (chip_.driven(3) & (kFirst | kSecond)) { // the slot whose line is low
    case kFirst:
      return cartridges_[0].read(address);
    case kSecond:
      return cartridges_[1].read(address);
    default:
      return 0xFF;
    }
  }
  std::uint8_t sm8521_pins(unsigned port) {
    if (port > 1) {
      return 0xFF;
    }
    polled_ = true;
    const unsigned lines = key_lines();
    return static_cast<std::uint8_t>(port == 0 ? lines & 0xFF : 0xFC | lines >> 8);
  }
  void sm8521_port(unsigned port) {
    if (port < 3) {
      look_at_keys();
    }
  }
  void sm8521_elapsed(int clocks) { advance_clock(clocks); }
  void sm8521_level(int level, int ago) {
    constexpr int kMiddle = 128, kLoudness = 160;
    const int wanted = (level - kMiddle) * kLoudness;
    synth_.add_delta(static_cast<std::uint32_t>(std::max(frame_cycle_ - ago, 0)), wanted - level_, wanted - level_);
    level_ = wanted;
  }
  void sm8521_picture() { picture_done_ = frame_cycle_ >= kFrameClocks / 2; }
  void sm8521_instruction(std::uint16_t pc, bool entered) { debug_.instruction(pc, entered); }

private:
  static constexpr std::uint8_t kNoPen = 0xFF;

  static void check(std::span<const std::uint8_t> image, const std::string& /*name*/) { Cartridge::check(image); }
  static std::vector<std::uint8_t> rom(const CoreCreateParams& params, const char* id, std::size_t size) {
    auto data = params.firmware ? params.firmware(id) : std::nullopt;
    if (!data || data->size() != size) {
      throw std::runtime_error("The Game.com needs its two ROMs: the chip's own of 4K and the console's of 256K.");
    }
    return std::move(*data);
  }

  void power_on() override {
    level_ = 0;
    chip_.power_on();
  }
  // The small hole at the back.
  void reset_line() override { chip_.reset(); }

  void insert(std::size_t slot, std::span<const std::uint8_t> image, bool restored) {
    cartridges_[slot].insert(image);
    if (slot == 0) {
      cartridge_domain_.rebind(cartridges_[0].data());
    }
    if (!restored) {
      power_on();
    }
  }

  // Ten lines, low where something is pressed in a column that the chip pulls low.
  [[nodiscard]] unsigned key_lines() const {
    constexpr unsigned kAll = 0x3FF, kColumns = 14, kLast = kColumns - 1;
    const unsigned columns = ~(chip_.driven(1) >> 2U | static_cast<unsigned>(chip_.driven(2)) << 6U) & 0x3FFFU;
    unsigned down = 0;
    if (columns == 0) {
      down = pressed_ >> kMatrixKeys & 3U;
    }
    if ((columns >> kLast & 1U) != 0) {
      down |= pressed_ & kAll;
    }
    if (pen_column_ < kLast && (columns >> pen_column_ & 1U) != 0) {
      down |= 1U << pen_row_;
    }
    return kAll & ~down;
  }
  // Without counting it as a look of the program's.
  void look_at_keys() {
    const bool polled = polled_;
    chip_.look_at_pins();
    polled_ = polled;
  }

  // The panel's lines stand upright in the console, the first at the left.
  void take_picture() {
    constexpr int kSpeed = 6; // sixteenths of its way that a dot goes in a picture
    const auto picture = chip_.picture();
    for (std::size_t line = 0; line < Chip::kLines; ++line) {
      for (std::size_t dot = 0; dot < Chip::kColumns; ++dot) {
        std::uint32_t& pixel = pixels_[dot * kWidth + line];
        const std::uint32_t wanted = kOpaque | colours_[picture[line * Chip::kColumns + dot]];
        pixel = slow_ ? slow_dot(pixel, wanted, kSpeed) : wanted;
      }
    }
  }

  const Model& model_;
  std::vector<std::uint8_t> internal_;
  std::vector<std::uint8_t> external_;
  std::array<std::uint8_t, Chip::kExtendedRam> saved_{};
  std::array<Cartridge, 2> cartridges_{};
  Chip chip_;

  std::array<std::size_t, kKeys.size()> keys_{};
  std::size_t pen_ = 0;
  std::size_t pen_x_ = 0;
  std::size_t pen_y_ = 0;
  std::uint16_t pressed_ = 0;
  std::uint8_t pen_column_ = kNoPen;
  std::uint8_t pen_row_ = 0;
  bool picture_done_ = false;
  std::int32_t level_ = 0;

  bool slow_ = true;
  std::array<std::uint32_t, 5> colours_{};
  std::vector<std::uint32_t> pixels_ = std::vector<std::uint32_t>(kDots, kOpaque);

  CartridgeBatteries batteries_{"GameCom"};
  std::array<ImageSlot, 2> slots_;
  SlotBay bay_;
  Sm8500Debug<Chip::Cpu> debug_;
  AddressSpace bus_;
  ByteSpanDomain ram_domain_{"RAM", chip_.ram()};
  ByteSpanDomain video_domain_{"Video RAM", chip_.video_ram()};
  ByteSpanDomain saved_domain_{"Battery RAM", std::span<std::uint8_t>(saved_)};
  ByteSpanDomain cartridge_domain_{"Cartridge", std::span<std::uint8_t>{}};
};

class GameComFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"gamecom",
                                "",
                                "Game.com",
                                "Tiger Game.com",
                                "Wilbert Pol and Robbbert (MAME); Vitrine contributors",
                                "Tiger's handheld of 1997: a screen that a pen works, a calendar and a card game built "
                                "in, and room for two cartridges.",
                                "Tiger",
                                1997};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] emu::LcdDots lcd_dots(std::string_view /*model*/) const override { return emu::LcdDots::Light; }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr const char* kCpu = "Sharp SM8521 (SM8500), 5.5 MHz";
    static constexpr const char* kVideo = "in the processor's chip; liquid crystal display of 200 by 160 dots in 4 "
                                          "shades, with a touch panel of 13 by 10 cells";
    static constexpr const char* kSound = "in the processor's chip: 2 wave channels, noise, 8-bit converter";
    static constexpr const char* kMemory = "1K, 16K for the picture, 8K that a battery keeps";
    static constexpr ModelParts kParts[] = {{"gamecom", kCpu, kVideo, kSound, kMemory, "2 cartridges"},
                                            {"pocket", kCpu, kVideo, kSound, kMemory, "cartridge"}};
    return kParts;
  }

  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      std::vector<SettingOption> models;
      for (const Model& model : kModels) {
        models.push_back({model.value, model.name});
      }
      schema.add_enum("model", "Model", "The first one has two cartridge slots, the smaller Pocket Pro has one.",
                      "gamecom", std::move(models));
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_bool("lcd_colours", "Panel's colours", "The green of the console's screen. Without it, greys.", true);
      schema.add_bool("slow_lcd", "Slow LCD", "The panel is slow: what moves leaves a trail.", true);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"gamecom.internal",
         "Game.com processor ROM",
         true,
         {{"03368237e8fed4a8724f3b4a1596cf4b17c96d33", kInternalSize, "internal.bin", KnownDump::Status::Ideal}}},
        {"gamecom.external",
         "Game.com console ROM",
         true,
         {{"97f782e72d738f4d7b861363266bf46b438d9b50", kExternalSize, "external.bin", KnownDump::Status::Ideal}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> keys;
    for (const Key& key : kKeys) {
      keys[key.control] = key.binding;
    }
    keys[kPen] = kPenBinding;
    return keys;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Console>(model_of(params.sync_settings.get_string("model")), params);
  }
};

} // namespace

const emu::CoreFactory& gamecom_factory() {
  static const GameComFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
