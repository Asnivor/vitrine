// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/epoch/scv.cpp, src/devices/bus/scv/rom.cpp (the map, the ports, the
// cartridges' banks), copyright-holders Wilbert Pol

// Epoch's Super Cassette Vision of 1984, and the French one by Yeno: a uPD7801, a picture with 128 sprites (picture.h)
// and a second microcomputer for the sound.
//
//   0000h  the processor's own ROM, 4K
//   2000h  the picture's memory and registers
//   3600h  written: a byte for the sound chip
//   8000h  the cartridge
//   FF80h  the processor's own 128 bytes of RAM
//
// See docs/scv.md.

#include "cores/scv/scv.h"

#include "common/sha1.h"
#include "cores/scv/picture.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/upd7801_debug.h"
#include "devices/cpu/upd7801/upd7801.h"
#include "devices/sound/upd1771/upd1771.h"

#include <algorithm>
#include <array>
#include <bit>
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
using devices::Upd1771;
using scv::Picture;

constexpr int kClockHz = 2'000'000; // the processor's states: half of its crystal
constexpr int kSoundCrystalHz = 6'000'000;
constexpr int kSoundPerState = kSoundCrystalHz / kClockHz;

constexpr std::size_t kRomSize = 0x1000;
constexpr std::size_t kBankSize = 0x8000;
constexpr std::size_t kLargestCartridge = 0x20000;
constexpr std::size_t kInnerRamSize = 0x80;
constexpr std::uint8_t kFloating = 0xFF;

constexpr const char* kProcessorRom = "scv.rom";
constexpr const char* kCharacterRom = "scv.characters";
constexpr const char* kSoundRom = "scv.sound";

struct Model {
  std::string_view value;
  std::string_view name;
  int crystal_hz; // the picture's; a dot is two periods
  int lines;
  int width; // of the picture on a television, for twice its height
};
constexpr std::array<Model, 2> kModels = {{{"scv", "Epoch Super Cassette Vision", 14'318'181, 262, 329},
                                           {"yeno", "Yeno Super Cassette Vision (PAL)", 13'400'000, 294, 423}}};

const Model& find_model(std::string_view value) {
  const auto found = std::ranges::find(kModels, value, &Model::value);
  return found != kModels.end() ? *found : kModels.front();
}
constexpr int states_per_frame(const Model& model) {
  return static_cast<int>(std::int64_t{kClockHz} * 2 * Picture::kDotsPerLine * model.lines / model.crystal_hz) + 1;
}

// The RAM that some cartridges have besides their ROM.
enum class CartridgeRam : std::uint8_t { None, Eight, Four };

struct RamCartridge {
  std::string_view sha1;
  CartridgeRam ram;
};
constexpr std::array<RamCartridge, 5> kRamCartridges = {
    {{"c68e2b81dec2c83e2aa5626c8df4011eada45245", CartridgeRam::Eight},  // BASIC Nyuumon
     {"c6e67e05d365fa81d3d9a3ad66d41bfeb1c3dd0d", CartridgeRam::Eight},  // Dragon Slayer
     {"5979abd6051d531eafe1ea3b37c97ce2e3e97f8e", CartridgeRam::Eight},  // Pop & Chips
     {"bd6681013dbbae94c03e501932836db07943468e", CartridgeRam::Eight},  // Shougi Nyuumon
     {"472900d7b7fa6cdf30014731dcc925ef5ca65499", CartridgeRam::Four}}}; // Pole Position II

[[nodiscard]] CartridgeRam find_ram(const std::string& setting, std::span<const std::uint8_t> image) {
  if (setting == "Auto") {
    const std::string hash = sha1_hex(std::as_bytes(image));
    const auto found = std::ranges::find(kRamCartridges, hash, &RamCartridge::sha1);
    return found != kRamCartridges.end() ? found->ram : CartridgeRam::None;
  }
  return setting == "8K" ? CartridgeRam::Eight : setting == "4K" ? CartridgeRam::Four : CartridgeRam::None;
}

// The sticks' contacts, on the first two of the eight lines that port A chooses and port B reads.
struct Contact {
  const char* control;
  std::size_t line;
  int bit;
};
constexpr std::size_t kStickLines = 2;
constexpr std::array<Contact, 12> kContacts = {{{"P1 Up", 0, 1},
                                                {"P1 Down", 1, 0},
                                                {"P1 Left", 0, 0},
                                                {"P1 Right", 1, 1},
                                                {"P1 B1", 0, 2},
                                                {"P1 B2", 1, 2},
                                                {"P2 Up", 0, 4},
                                                {"P2 Down", 1, 3},
                                                {"P2 Left", 0, 3},
                                                {"P2 Right", 1, 4},
                                                {"P2 B1", 0, 5},
                                                {"P2 B2", 1, 5}}};

std::vector<MatrixRow> key_rows() {
  return {{{{"Key 1", "1", "", "", 2, 7, "1"}, {"Key 2", "2", "", "", 3, 6, "2"}, {"Key 3", "3", "", "", 3, 7, "3"}}},
          {{{"Key 4", "4", "", "", 4, 6, "4"}, {"Key 5", "5", "", "", 4, 7, "5"}, {"Key 6", "6", "", "", 5, 6, "6"}}},
          {{{"Key 7", "7", "", "", 5, 7, "7"}, {"Key 8", "8", "", "", 6, 6, "8"}, {"Key 9", "9", "", "", 6, 7, "9"}}},
          {{{"Key CL", "CL", "", "", 7, 6, "Backspace, Pad1 Back"},
            {"Key 0", "0", "", "", 2, 6, "0"},
            {"Key EN", "EN", "", "", 7, 7, "Return, Pad1 Start", 1.0f, MatrixKey::kAccent}}},
          {{{"Pause", "PAUSE", "", "", -1, 0, "P, Pad1 RB", 3.0f}}}};
}

class Console;
using Cpu = devices::Upd7801<Console>;

class Console final : public MachineBase, private OnScreenKeyboard {
  friend Cpu;

public:
  explicit Console(const CoreCreateParams& params)
      : MachineBase("Super Cassette Vision", kClockHz,
                    states_per_frame(find_model(params.sync_settings.get_string("model")))),
        model_(find_model(params.sync_settings.get_string("model"))),
        ram_setting_(params.sync_settings.get_string("cartridge_ram")), cpu_(*this),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"bin", "rom"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) {
              if (image.empty() || image.size() > kLargestCartridge) {
                throw std::runtime_error("a Super Cassette Vision cartridge has at most 128K");
              }
            },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              plug_in(image);
              if (!restored) {
                power_on(); // it goes in with the power off
              }
            }),
        debug_(cpu_, clock_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    load(params, kProcessorRom, "processor", rom_);
    load(params, kCharacterRom, "characters", picture_.character_rom());
    std::array<std::uint8_t, Upd1771::kRomSize> sound_rom{};
    load(params, kSoundRom, "sound chip", sound_rom);
    sound_.load(sound_rom);

    for (std::size_t index = 0; index < kContacts.size(); ++index) {
      contacts_[index] = controller_.add_button(kContacts[index].control, "Controllers");
    }
    keys_.emplace(controller_, key_rows());
    pause_ = keys_->key_index("Pause");
    add_power_buttons();
    bay_.attach(cartridge_slot_);
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(picture_domain_);
    add_domain(cartridge_domain_);
    add_domain(cartridge_ram_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  [[nodiscard]] Rational refresh_rate() const override {
    return {static_cast<std::uint64_t>(model_.crystal_hz),
            static_cast<std::uint64_t>(2 * Picture::kDotsPerLine * model_.lines)};
  }

  // A frame's end falls anywhere between two of the processor's states: what is over goes to the next.
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    sample(input);
    bool ended = false;
    while (!ended) {
      debug_.instruction(cpu_.pc, cpu_.interrupted());
      const int states = cpu_.execute();
      advance_clock(states);
      run_sound(states);
      beam_ += std::int64_t{states} * model_.crystal_hz;
      while (beam_ >= kLineLength) {
        beam_ -= kLineLength;
        ended = next_line() || ended;
      }
    }
    return end_frame(flags, frame_cycle_);
  }

  [[nodiscard]] VideoView video() const override {
    return {picture_.pixels(), Picture::kWidth, Picture::kHeight, Picture::kWidth, model_.width, Picture::kHeight * 2};
  }

  void put_settings(const SettingsValues& settings) override { volume_ = static_cast<int>(settings.get_int("volume")); }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("scv", 1, [&] {
      cartridge_slot_.sync_state(archive);
      cpu_.sync_state(archive);
      sound_.sync_state(archive);
      picture_.sync_state(archive);
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("cartridge_ram", std::span(cartridge_ram_));
      archive.sync("port_a", port_a_);
      archive.sync("port_c", port_c_);
      archive.sync("to_sound", to_sound_);
      archive.sync("sound_left", sound_left_);
      archive.sync("beam", beam_);
      archive.sync("line", line_);
      archive.sync("level", level_);
    });
  }

private:
  // A line, in halves of dots times the processor's states a second: as long as both crystals make it, exactly.
  static constexpr std::int64_t kLineLength = std::int64_t{2} * Picture::kDotsPerLine * kClockHz;
  // Port C.
  static constexpr unsigned kSoundRuns = 0x08;
  static constexpr unsigned kLowBank = 0x20;
  static constexpr unsigned kHighBank = 0x40;

  static void load(const CoreCreateParams& params, const char* id, const char* what, std::span<std::uint8_t> into) {
    const auto rom = params.firmware ? params.firmware(id) : std::nullopt;
    if (!rom || rom->size() != into.size()) {
      throw std::runtime_error(std::string("The Super Cassette Vision needs its ROM for the ") + what + " (" + id +
                               "): see the firmware manager.");
    }
    std::ranges::copy(*rom, into.begin());
  }

  // ---- the cartridge ----
  void plug_in(std::span<const std::uint8_t> image) {
    cartridge_ram_type_ = image.empty() ? CartridgeRam::None : find_ram(ram_setting_, image);
    cartridge_.assign(image.begin(), image.end());
    if (!image.empty()) {
      constexpr std::size_t kTwoRoms = kBankSize + 0x2000;
      if (image.size() == kTwoRoms) { // 32K, and 8K that take the place of its last 8K in the second bank
        cartridge_.insert(cartridge_.begin() + kBankSize, image.begin(), image.begin() + kBankSize - 0x2000);
      }
      cartridge_.resize(std::bit_ceil(cartridge_.size()), kFloating);
    }
    cartridge_domain_.rebind(std::span(cartridge_));
  }
  // Where in the cartridge's RAM an address is, if it is there.
  [[nodiscard]] std::optional<std::size_t> cartridge_ram_at(std::uint16_t address) const {
    constexpr std::uint16_t kEightAt = 0xE000;
    constexpr std::uint16_t kFourAt = 0xF000;
    if (cartridge_ram_type_ == CartridgeRam::Eight && (port_c_ & kLowBank) != 0 && address >= kEightAt) {
      return address - kEightAt;
    }
    if (cartridge_ram_type_ == CartridgeRam::Four && (port_c_ & kHighBank) != 0 && address >= kFourAt) {
      return address - kFourAt;
    }
    return std::nullopt;
  }
  [[nodiscard]] std::uint8_t cartridge_byte(std::uint16_t address) const {
    if (const auto at = cartridge_ram_at(address)) {
      return cartridge_ram_[*at];
    }
    const std::size_t bank = (port_c_ / kLowBank) & 3;
    return cartridge_.empty() ? kFloating : cartridge_[(bank * kBankSize + address % kBankSize) % cartridge_.size()];
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    cartridge_ram_.fill(0);
    std::ranges::fill(picture_.memory(), std::uint8_t{0});
    reset_line();
  }
  void reset_line() override {
    cpu_.reset();
    port_a_ = kFloating;
    write_port(Cpu::kPortC, cartridge_ram_type_ == CartridgeRam::Eight ? kLowBank : 0);
    to_sound_ = -1;
  }

  // ---- time ----
  // Whether the frame is over.
  bool next_line() {
    line_ = line_ + 1 < model_.lines ? line_ + 1 : 0;
    picture_.begin_line(line_);
    if (line_ == Picture::kInterruptLine) {
      cpu_.set_int2(true);
    } else if (line_ == 0) {
      cpu_.set_int2(false);
    }
    return line_ == 0;
  }

  void run_sound(int states) {
    sound_left_ += states * kSoundPerState;
    while (sound_left_ >= Upd1771::kClocksPerStep) {
      sound_left_ -= Upd1771::kClocksPerStep;
      sound_.step();
      if (to_sound_ >= 0) { // it takes an instruction's time, and wins over what the chip writes itself meanwhile
        sound_.write_port_a(static_cast<std::uint8_t>(to_sound_));
        to_sound_ = -1;
      }
      cpu_.set_int1((sound_.port_b() & 1) != 0);
      constexpr int kStep = 48;
      const int level = sound_.output() * kStep * volume_ / 100;
      if (level != level_) {
        synth_.add_delta(sound_time(), level - level_, level - level_);
        level_ = level;
      }
    }
  }

  // ---- memory ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address >= kRamBase) {
      return ram_[address - kRamBase];
    }
    if (address >= kBankSize) {
      return cartridge_byte(address);
    }
    if (address < kRomSize) {
      return rom_[address];
    }
    return is_picture(address) ? picture_.memory()[address - kPictureBase] : kFloating;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address >= kRamBase) {
      ram_[address - kRamBase] = value;
    } else if (const auto at = cartridge_ram_at(address)) {
      cartridge_ram_[*at] = value;
    } else if (is_picture(address)) {
      picture_.memory()[address - kPictureBase] = value;
    }
  }
  [[nodiscard]] static bool is_picture(std::uint16_t address) {
    return address >= kPictureBase && address < kPictureBase + Picture::kMemorySize;
  }

  std::uint8_t read(std::uint16_t address) {
    if (address >= kRamBase) {
      debug_.ram_access(address, false);
    }
    return peek(address);
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (address == kSoundAddress) {
      debug_.port_write(address, value);
      to_sound_ = value;
      return;
    }
    if (address >= kRamBase) {
      debug_.ram_access(address, true);
    }
    poke(address, value);
  }

  // ---- ports ----
  void sample(const InputFrame& input) {
    keys_->sample(input);
    sticks_ = {};
    for (std::size_t index = 0; index < kContacts.size(); ++index) {
      const Contact& contact = kContacts[index];
      if (input.pressed(contacts_[index])) {
        sticks_[contact.line] = static_cast<std::uint8_t>(sticks_[contact.line] | (1 << contact.bit));
      }
    }
  }
  std::uint8_t read_port(Cpu::Port port) {
    if (port == Cpu::kPortC) {
      return keys_->pressed(pause_) ? 0 : 1;
    }
    polled_ = true;
    unsigned down = 0;
    for (std::size_t line = 0; line < 8; ++line) {
      if (((port_a_ >> line) & 1) == 0) {
        down |= keys_->line(line) | (line < kStickLines ? sticks_[line] : 0U);
      }
    }
    return static_cast<std::uint8_t>(~down);
  }
  void write_port(Cpu::Port port, std::uint8_t value) {
    debug_.port_write(port, value);
    if (port == Cpu::kPortA) {
      port_a_ = value;
    } else if (port == Cpu::kPortC) {
      port_c_ = value;
      sound_.hold_reset((value & kSoundRuns) == 0);
    }
  }
  void serial_out(bool /*level*/) {}

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keys_->layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"scv"}; }

  static constexpr std::uint16_t kPictureBase = 0x2000;
  static constexpr std::uint16_t kSoundAddress = 0x3600;
  static constexpr std::uint16_t kRamBase = 0xFF80;

  const Model& model_;
  std::string ram_setting_;
  Cpu cpu_;
  Upd1771 sound_;
  Picture picture_;
  std::array<std::uint8_t, kRomSize> rom_{};
  std::array<std::uint8_t, kInnerRamSize> ram_{};
  std::vector<std::uint8_t> cartridge_; // empty without one, or a power of two
  std::array<std::uint8_t, 0x2000> cartridge_ram_{};
  CartridgeRam cartridge_ram_type_ = CartridgeRam::None;

  std::array<std::size_t, kContacts.size()> contacts_{};
  std::array<std::uint8_t, kStickLines> sticks_{};
  std::optional<MatrixKeyboard> keys_; // after the sticks' buttons
  std::size_t pause_ = 0;

  std::uint8_t port_a_ = kFloating; // the lines read, low
  std::uint8_t port_c_ = 0;
  std::int32_t to_sound_ = -1;  // a byte on its way to the sound chip
  std::int32_t sound_left_ = 0; // the sound chip's crystal's periods that it hasn't had
  std::int64_t beam_ = 0;       // since the line began
  std::int32_t line_ = 0;
  int volume_ = 75;
  int level_ = 0;

  ImageSlot cartridge_slot_;
  SlotBay bay_;
  Upd7801Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain picture_domain_{"VRAM", picture_.memory()};
  ByteSpanDomain cartridge_domain_{"Cartridge", std::span<std::uint8_t>{}, false};
  ByteSpanDomain cartridge_ram_domain_{"Cartridge RAM", std::span<std::uint8_t>(cartridge_ram_)};
};

class ScvFactory final : public CoreFactory {
public:
  std::vector<MachinePreset> presets() const override { return model_presets(sync_schema(), "model", ""); }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"scv",
                                "",
                                "Super Cassette Vision",
                                "Epoch Super Cassette Vision",
                                "Vitrine contributors",
                                "Epoch's console of 1984 with 128 sprites, sold in France by Yeno.",
                                "Epoch",
                                1984};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"scv", "NEC uPD7801G, 4 MHz", "Epoch TV-1", "NEC uPD1771C-017", "128 bytes, 5K of video RAM", "cartridge"},
        {"yeno", "NEC uPD7801G, 4 MHz", "Epoch TV-1A", "NEC uPD1771C-017", "128 bytes, 5K of video RAM", "cartridge"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      std::vector<SettingOption> models;
      for (const Model& model : kModels) {
        models.push_back({std::string(model.value), std::string(model.name)});
      }
      schema.add_enum("model", "Model",
                      "Epoch's for Japan, or Yeno's for France, whose picture has 50 frames a second.", "scv", models);
      schema.add_enum(
          "cartridge_ram", "RAM in the cartridge",
          "Five of the known cartridges have some, and Automatic gives it to them. A dump doesn't say so by "
          "itself, so another one needs it set here.",
          "Auto", {{"Auto", "Automatic"}, {"None", "None"}, {"8K", "8K"}, {"4K", "4K"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Volume", "", 75, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    using Status = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {kProcessorRom,
         "Processor ROM (uPD7801G)",
         true,
         {{"6e89d1227581c76441a53d605f9e324185f1da33", kRomSize, "uPD7801G", Status::Ideal}}},
        {kCharacterRom,
         "Characters of the Epoch TV-1",
         true,
         {{"40b4e44838c35191f115437a14f200f052e71509", Picture::kCharacterRomSize, "Epoch TV-1, copied from the screen",
           Status::Acceptable}}},
        {kSoundRom,
         "Sound ROM (uPD1771C-017)",
         true,
         {{"e777217c622331677ac1d6520a741d48ad9133c0", Upd1771::kRomSize, "uPD1771C-017", Status::Ideal}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> bindings = MatrixKeyboard::bindings(key_rows());
    for (const int player : {1, 2}) {
      const std::string name = "P" + std::to_string(player) + " ";
      const std::string pad = "Pad" + std::to_string(player) + " ";
      for (const std::string way : {"Up", "Down", "Left", "Right"}) {
        bindings[name + way] = pad + way + ", " + pad + "LStick" + way;
        if (player == 1) {
          bindings[name + way] = way + ", " + bindings[name + way];
        }
      }
      bindings[name + "B1"] = (player == 1 ? "Z, " : "") + pad + "A, " + pad + "X";
      bindings[name + "B2"] = (player == 1 ? "X, " : "") + pad + "B, " + pad + "Y";
    }
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Console>(params);
  }
};

} // namespace

const emu::CoreFactory& scv_factory() {
  static const ScvFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
