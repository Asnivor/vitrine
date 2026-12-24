// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Telercas's kits of Finland, close relatives of the COSMAC VIP: the Telmac 1800 (1977) with a CDP1861, the Telmac 2000
// (1980) with the CDP1864's PAL picture, colour and tone, and the Oscom Nano (1980), a small one with a keypad.
//
//   0000-7FFF  RAM: 2K or 4K (1800), 4K, 16K or 32K (2000), 4K (Nano), repeated
//   8000-FFFF  the ROM of 512 bytes, repeated; on the 2000 the colour memory instead while OUT 4's bit 0 is set
//
// After a reset the ROM answers at every address until the program uses OUT 4.
//
//   INP 1  display on                        EF1  the video chip's EFX
//   INP 4  display off (CDP1864)             EF2  cassette in
//   OUT 1  display off (CDP1861), or the     EF3  the key looked at is down
//          next background (CDP1864)         EF4  the Nano was started by RUN, not MONITOR
//   OUT 2  the key to look at                Q    tone, and cassette out
//   OUT 4  the CDP1864's tone
//
// The wiring is documented by MAME's driver (src/mame/telercas/tmc1800.cpp, BSD-3-Clause, Curt Coder). See
// docs/telmac.md.

#include "cores/telmac/telmac.h"

#include "cores/shared/cosmac_machine.h"
#include "cores/shared/cosmac_programs.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/pixie_screen.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/cdp1863/cdp1863.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/cdp1861/cdp1862.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;

constexpr int kClockHz = 1'750'000;
constexpr int kLineClocks = devices::Cdp1861::kCyclesPerLine * devices::Cdp1861::kDotsPerCycle;

constexpr std::size_t kKilobyte = 1024;
constexpr std::size_t kRomSize = 512;
constexpr std::size_t kColourRamSize = 512;
constexpr std::uint16_t kRomSelect = 0x8000;

constexpr int kKeyLines = 8; // of eight keys each
constexpr int kPadLines = 2; // the Nano's
constexpr int kStartKeyFrames = 10;
constexpr std::uint8_t kMonitorKey = 0x0C;

// The CDP1864's tone: the clock by 8, by 4, by the latch plus one, and by 2.
constexpr int kTonePrescaler = 32;
constexpr std::uint8_t kToneReset = 0x35;
// What the Telmac 1800's Q sounds: a guess, about the VIP's.
constexpr int kPlainToneHz = 1500;

enum class Model : std::uint8_t { Telmac1800, Telmac2000, Nano };

struct ModelFacts {
  Model model;
  const char* id;
  const char* name;
  const char* firmware;
  devices::Cdp1861Timing timing;
  PixieScreen::Window window;
  bool colour_chip; // a CDP1864
};
constexpr std::array<ModelFacts, 3> kModels = {{
    {Model::Telmac1800, "telmac1800", "Telmac 1800", "telmac.rom", devices::kCdp1861Timing, PixieScreen::kNtsc, false},
    {Model::Telmac2000, "telmac2000", "Telmac 2000", "telmac.rom", devices::kCdp1864Timing, PixieScreen::kPal, true},
    {Model::Nano, "nano", "Oscom Nano", "nano.rom", devices::kCdp1864Timing, PixieScreen::kPal, true},
}};

const ModelFacts& facts_of(const SettingsValues& sync) {
  const std::string id = std::string(sync.get_string("model"));
  for (const ModelFacts& facts : kModels) {
    if (id == facts.id) {
      return facts;
    }
  }
  throw std::runtime_error("Telmac: no such model: " + id);
}

std::size_t ram_size(const SettingsValues& sync) {
  const std::string size = std::string(sync.get_string("ram"));
  const std::size_t asked = size == "2" ? 2 : size == "16" ? 16 : size == "32" ? 32 : 4;
  const bool board_only = facts_of(sync).model != Model::Telmac2000;
  return (board_only ? std::min<std::size_t>(asked, 4) : asked) * kKilobyte;
}

MatrixKey digit(const char* control, const char* label, int code, const char* host, const char* command = "") {
  MatrixKey key;
  key.control = control;
  key.label = label;
  key.shifted = command;
  key.line = code / 8;
  key.bit = code % 8;
  key.host = host;
  return key;
}

// The Nano's keypad.
std::vector<MatrixRow> pad_rows() {
  return {
      {{digit("Pad 1", "1", 0x1, "1"), digit("Pad 2", "2", 0x2, "2"), digit("Pad 3", "3", 0x3, "3"),
        digit("Pad C", "C", 0xC, "4")},
       0.0f},
      {{digit("Pad 4", "4", 0x4, "Q"), digit("Pad 5", "5", 0x5, "W"), digit("Pad 6", "6", 0x6, "E"),
        digit("Pad D", "D", 0xD, "R")},
       0.0f},
      {{digit("Pad 7", "7", 0x7, "A"), digit("Pad 8", "8", 0x8, "S"), digit("Pad 9", "9", 0x9, "D"),
        digit("Pad E", "E", 0xE, "F")},
       0.0f},
      {{digit("Pad A", "A", 0xA, "Z", "MR"), digit("Pad 0", "0", 0x0, "X", "MW"), digit("Pad B", "B", 0xB, "C", "TR"),
        digit("Pad F", "F", 0xF, "V", "TW")},
       0.0f},
  };
}

// The Telmacs' keyboard: the sixteen digits have the codes 0 to F, and the other letters follow.
std::vector<MatrixRow> keyboard_rows() {
  return {
      {{digit("Key 1", "1", 0x01, "1"), digit("Key 2", "2", 0x02, "2"), digit("Key 3", "3", 0x03, "3"),
        digit("Key 4", "4", 0x04, "4"), digit("Key 5", "5", 0x05, "5"), digit("Key 6", "6", 0x06, "6"),
        digit("Key 7", "7", 0x07, "7"), digit("Key 8", "8", 0x08, "8"), digit("Key 9", "9", 0x09, "9"),
        digit("Key 0", "0", 0x00, "0", "MW")},
       0.0f},
      {{digit("Key Q", "Q", 0x1A, "Q"), digit("Key W", "W", 0x20, "W"), digit("Key E", "E", 0x0E, "E"),
        digit("Key R", "R", 0x1B, "R"), digit("Key T", "T", 0x1D, "T"), digit("Key Y", "Y", 0x22, "Y"),
        digit("Key U", "U", 0x1E, "U"), digit("Key I", "I", 0x12, "I"), digit("Key O", "O", 0x18, "O"),
        digit("Key P", "P", 0x19, "P")},
       0.5f},
      {{digit("Key A", "A", 0x0A, "A", "MR"), digit("Key S", "S", 0x1C, "S"), digit("Key D", "D", 0x0D, "D"),
        digit("Key F", "F", 0x0F, "F", "TW"), digit("Key G", "G", 0x10, "G"), digit("Key H", "H", 0x11, "H"),
        digit("Key J", "J", 0x13, "J"), digit("Key K", "K", 0x14, "K"), digit("Key L", "L", 0x15, "L")},
       0.75f},
      {{digit("Key Z", "Z", 0x23, "Z"), digit("Key X", "X", 0x21, "X"), digit("Key C", "C", 0x0C, "C"),
        digit("Key V", "V", 0x1F, "V"), digit("Key B", "B", 0x0B, "B", "TR"), digit("Key N", "N", 0x17, "N"),
        digit("Key M", "M", 0x16, "M")},
       1.25f},
  };
}

class Telmac final : public CosmacMachine<Telmac>, private OnScreenKeyboard {
public:
  explicit Telmac(const CoreCreateParams& params)
      : CosmacMachine(*this, facts_of(params.sync_settings).name, kClockHz,
                      facts_of(params.sync_settings).timing.lines * kLineClocks, {}, no_other_tapes),
        facts_(facts_of(params.sync_settings)), ram_(ram_size(params.sync_settings)),
        keyboard_(controller_, facts_.model == Model::Nano ? pad_rows() : keyboard_rows()),
        screen_(facts_.timing, facts_.window) {
    accelerate_ = params.sync_settings.get_bool("accelerate");
    load_firmware(params);
    if (facts_.model == Model::Nano) {
      monitor_button_ = controller_.add_button("Monitor", "Power");
    }
    cassette_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));
    bay_.attach(program_slot_);

    ram_domain_.rebind(ram_);
    add_domain(ram_domain_);
    add_domain(bus_);
    if (facts_.model == Model::Telmac2000) {
      add_domain(colour_domain_);
    }
    add_domain(rom_domain_);
    offer_common();
    offer<OnScreenKeyboard>(*this);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    keyboard_.sample(input);
    begin_frame(input);
    cassette_.sample(input);
    const bool monitor = facts_.model == Model::Nano && input.pressed(monitor_button_);
    if (monitor && !monitor_held_) {
      reset_line();
    }
    monitor_held_ = monitor;
    if (monitor || reset_held_) {
      from_monitor_key_ = monitor;
    }
    cpu_.set_mode(reset_held_ || monitor ? devices::Cdp1802Mode::Reset : devices::Cdp1802Mode::Run);
    run_cpu();
    start_key_frames_ = std::max(start_key_frames_ - 1, 0);
    tone_.end_frame(synth_, static_cast<std::uint32_t>(frame_cycles_));
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return screen_.view(); }

  void put_settings(const SettingsValues& settings) override {
    constexpr int kPerPercent = 100;
    tone_.set_amplitude(static_cast<int>(settings.get_int("volume")) * kPerPercent);
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_common(archive);
    archive.section("telmac", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("colour_ram", std::span(colour_ram_));
      archive.sync("starting", starting_);
      archive.sync("start_key_frames", start_key_frames_);
      archive.sync("colour_page", colour_page_);
      archive.sync("key_latch", key_latch_);
      archive.sync("monitor_held", monitor_held_);
      archive.sync("from_monitor_key", from_monitor_key_);
      screen_.chip().sync_state(archive);
      colours_.sync_state(archive);
      tone_.sync_state(archive);
      tape_sound_.sync_state(archive);
      program_slot_.sync_state(archive);
    });
  }

  // ---- what CosmacMachine calls ----
  static constexpr int kTapeFlag = 1;

  void bus_cycle(devices::Cdp1802State state) { screen_.machine_cycle(state); }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    const bool upper = (address & kRomSelect) != 0;
    if (!starting_ && !upper) {
      return ram_[address % ram_.size()];
    }
    return colour_page_ && upper ? colour_ram_[address % kColourRamSize] : rom_[address % kRomSize];
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    const bool upper = (address & kRomSelect) != 0;
    if (!starting_ && !upper) {
      ram_[address % ram_.size()] = value;
    } else if (colour_page_ && upper) {
      colour_ram_[address % kColourRamSize] = value;
    }
  }
  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) const {
    // the colour memory can only be written
    return colour_page_ && (address & kRomSelect) != 0 ? 0xFF : peek(address);
  }
  void write_memory(std::uint16_t address, std::uint8_t value) { poke(address, value); }

  std::uint8_t read_port(int port) {
    if (port == 1) {
      screen_.chip().display_on();
    } else if (port == 4 && facts_.colour_chip) {
      screen_.chip().display_off();
    }
    return 0xFF;
  }
  void write_port(int port, std::uint8_t value) {
    constexpr std::uint8_t kKeyBits = 0x3F;
    switch (port) {
    case 1:
      if (facts_.colour_chip) {
        if (facts_.model == Model::Telmac2000) {
          colours_.step_background();
          screen_.chip().set_background(colours_.background());
        }
      } else {
        screen_.chip().display_off();
      }
      break;
    case 2:
      key_latch_ = value & kKeyBits;
      break;
    case 4:
      starting_ = false;
      if (facts_.model == Model::Telmac2000) {
        colour_page_ = (value & 1) != 0;
      }
      if (facts_.colour_chip) {
        tone_.run_until(synth_, sound_time());
        tone_.set_latch(value);
      }
      break;
    default:
      break;
    }
  }

  [[nodiscard]] std::uint8_t dma_in() const { return 0xFF; }
  void dma_out(std::uint8_t value) {
    if (facts_.model != Model::Telmac2000) {
      screen_.chip().dma(value);
      return;
    }
    // a clear bit is a colour on, so a colour memory never written shows white
    const std::uint8_t colour = colour_ram_[cpu_.R[0] % kColourRamSize];
    screen_.chip().dma(value, colours_.dot((colour & 4) == 0, (colour & 1) == 0, (colour & 2) == 0));
  }
  [[nodiscard]] bool dma_in_request() const { return false; }
  [[nodiscard]] bool dma_out_request() { return screen_.chip().dma_request(); }
  [[nodiscard]] bool interrupt_request() { return screen_.chip().interrupt_request(); }

  [[nodiscard]] bool read_flag(int line) {
    switch (line) {
    case 0:
      return screen_.chip().efx();
    case kTapeFlag:
      return tape_low();
    case 2:
      polled_ = true;
      return key_down();
    default:
      return facts_.model == Model::Nano && !from_monitor_key_;
    }
  }

  void q_changed(bool level) {
    cassette_.output(level);
    tape_sound_.set_level(synth_, sound_time(), level);
    tone_.run_until(synth_, sound_time());
    tone_.set_output_enabled(level);
    if (!level && facts_.colour_chip) {
      tone_.set_latch(kToneReset);
    }
  }

private:
  static std::vector<devices::TapeBlock> no_other_tapes(std::span<const std::uint8_t> /*image*/,
                                                        std::string_view /*name*/) {
    throw devices::TapeFormatError("These machines take tapes as WAV or CSW recordings.");
  }

  void load_firmware(const CoreCreateParams& params) {
    const auto rom = params.firmware ? params.firmware(facts_.firmware) : std::nullopt;
    if (!rom || rom->size() != rom_.size()) {
      throw std::runtime_error(std::string("The ") + facts_.name + " needs its firmware (" + facts_.firmware +
                               "): see the firmware manager.");
    }
    std::copy(rom->begin(), rom->end(), rom_.begin());
    if (const auto chip8 = params.firmware("chip8")) {
      programs_.set_interpreter(devices::CosmacProgramKind::Chip8, std::vector{devices::CosmacBlock{0, *chip8}});
    }
  }

  // ---- power and reset ----
  void power_on() override {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    colour_ram_.fill(0);
    cpu_.power_on();
    programs_.write_to(ram_);
    reset_line();
    // Memory without a program would stop the CPU at once, so then the machine starts in its monitor: the Nano as if by
    // its MONITOR key, the others with key C held.
    const bool monitor = !programs_.loaded();
    from_monitor_key_ = monitor;
    start_key_frames_ = monitor && facts_.model != Model::Nano ? kStartKeyFrames : 0;
  }
  void reset_line() override {
    start_key_frames_ = 0;
    starting_ = true;
    colour_page_ = false;
    key_latch_ = 0;
    colours_.reset();
    colours_.enable_colour();
    screen_.chip().reset();
    screen_.chip().set_background(facts_.model == Model::Telmac2000 ? colours_.background() : devices::Cdp1861::kBlack);
    cpu_.set_mode(devices::Cdp1802Mode::Reset);
    tone_.run_until(synth_, sound_time());
    tone_.reset();
    if (facts_.colour_chip) {
      tone_.set_clock(kClockHz, kTonePrescaler);
      tone_.set_latch(kToneReset);
    } else {
      constexpr int kDivider = 8;
      tone_.set_clock(kPlainToneHz * kDivider * 2, kDivider);
    }
  }

  void insert_program(std::span<const std::uint8_t> image, const std::string& name, bool restored) {
    programs_.insert(image, name);
    if (!restored && programs_.loaded()) {
      from_monitor_key_ = false;
      programs_.write_to(ram_);
      reset_line();
    }
  }

  [[nodiscard]] bool key_down() const {
    if (start_key_frames_ > 0 && key_latch_ == kMonitorKey) {
      return true;
    }
    // The Nano's pad: bit 3 alone chooses its half. MAME enables each half with a bit of its own, 3 and 4; but the
    // monitor and CHIP-8 leave bit 4 low while they look at 0 to 7, and would then take 8 to F for keys eight lower.
    const int contact = key_latch_ & 7;
    const int lines = facts_.model == Model::Nano ? kPadLines : kKeyLines;
    return ((keyboard_.line(static_cast<std::size_t>((key_latch_ >> 3) % lines)) >> contact) & 1) != 0;
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override {
    return {facts_.model == Model::Nano ? "nano" : "telmac"};
  }

  const ModelFacts& facts_;
  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, kRomSize> rom_{};
  std::array<std::uint8_t, kColourRamSize> colour_ram_{};
  MatrixKeyboard keyboard_;
  PixieScreen screen_;
  devices::Cdp1862 colours_;
  devices::Cdp1863 tone_{"tone", kClockHz};
  devices::OneBitBeeper tape_sound_{"tape_out"};

  int start_key_frames_ = 0; // for how long key C is still held after switching on
  bool starting_ = true;     // since the reset, the ROM has answered at every address
  bool colour_page_ = false;
  std::uint8_t key_latch_ = 0;
  std::size_t monitor_button_ = 0;
  bool monitor_held_ = false;
  bool from_monitor_key_ = false;

  CosmacPrograms programs_;
  ImageSlot program_slot_{{"program", "Program", {"ch8", "c8", "hex", "ram", "bin"}, false},
                          [this](std::span<const std::uint8_t> image, const std::string& name) {
                            programs_.check(image, name, ram_.size());
                          },
                          [this](std::span<const std::uint8_t> image, const std::string& name, bool restored) {
                            insert_program(image, name, restored);
                          }};
  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain colour_domain_{"Colour RAM", std::span(colour_ram_)};
  ByteSpanDomain rom_domain_{"ROM", std::span(rom_), false};
};

class TelmacFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"telmac",
                                "",
                                "Telmac",
                                "Telmac",
                                "Vitrine contributors",
                                "Finnish kits after RCA's COSMAC VIP, which run its CHIP-8 programs; the Telmac 2000 "
                                "has colour.",
                                "Telercas",
                                1977};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"telmac1800", "RCA CDP1802, 1.75 MHz", "RCA CDP1861, 64x128", "one tone", "2K or 4K", "cassette"},
        {"telmac2000", "RCA CDP1802, 1.75 MHz", "RCA CDP1864, 64x192 in eight colours", "RCA CDP1864", "4K to 32K",
         "cassette"},
        {"nano", "RCA CDP1802, 1.75 MHz", "RCA CDP1864, 64x192", "RCA CDP1864", "4K", "cassette"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      std::vector<SettingOption> models;
      for (const ModelFacts& facts : kModels) {
        models.push_back({facts.id, facts.name});
      }
      schema.add_enum("model", "Model", "", "telmac2000", std::move(models));
      schema.add_enum("ram", "Memory", "What is on the board. The Telmac 2000 came with 4K, 16K or 32K.", "4",
                      {{"2", "2K"}, {"4", "4K"}, {"16", "16K"}, {"32", "32K"}});
      schema.option_models("ram", "2", {"telmac1800"});
      schema.option_models("ram", "16", {"telmac2000"});
      schema.option_models("ram", "32", {"telmac2000"});
      schema.add_bool("accelerate", "Accelerate cassette loading",
                      "The loader's waiting loops are cut short while a tape plays; the memory loaded is identical. "
                      "Off, a tape loads in real time.",
                      true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The tone.", 50, 0, 100);
      schema.add_int("tape_volume", "Tape output volume", "The signal sent to the cassette recorder.", 0, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"telmac.rom",
         "Telmac 1800 and 2000 monitor",
         true,
         {{"008da3ef4f69ab1a493362dfca856375b19c94bd", kRomSize, "Telmac 2000 monitor"}}},
        {"nano.rom",
         "Oscom Nano monitor",
         false,
         {{"ac41f5e38bcd4b80bd7a5b277a2c600899fd5fb8", kRomSize, "Oscom Nano monitor"}}},
        {"chip8",
         "CHIP-8 interpreter, for .ch8 programs",
         false,
         {{"8aa634c239004ff041c9adbf9144bd315ab5fc77", 512, "RCA CHIP-8 interpreter"}}},
    };
    return kFirmware;
  }

  std::vector<std::string> per_model_sync_keys() const override { return {"ram"}; }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = MatrixKeyboard::bindings(keyboard_rows());
    bindings.merge(MatrixKeyboard::bindings(pad_rows()));
    bindings["Monitor"] = "End";
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Telmac>(params);
  }
};

} // namespace

const emu::CoreFactory& telmac_factory() {
  static const TelmacFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
