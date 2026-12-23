// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Telercas's Telmac TMC-600 of Finland (1982): a CDP1802 with RCA's CDP1869 and CDP1870 for picture and sound, a
// character ROM, and a colour for every character on the screen.
//
//   0000-4FFF  BASIC, and its extension from 4000
//   6000-      RAM: 8K, up to F3FF with an expansion
//   F800-FFFF  page memory (1K); a write puts the colour latch beside the byte
//
//   OUT 3    the key to look at                        EF1  predisplay
//   OUT 4    the printer                               EF2  cassette in
//   OUT 5    the video register that OUT 7 chose       EF3  that key is down
//   OUT 7    bits 4-6 the video register, 7 the clock  Q    cassette out
//   INP 5    takes bit 7: the clock interrupt on       INT  every sixteenth frame
//
// Video register 2 is the colour latch: bits 2 to 0 red, blue and green, and 3 makes the character blink, its colour
// turned to the opposite every sixteen frames.
//
// The CPU has the PAL colour carrier's 3.579545 MHz crystal and the picture its own of 5.626 MHz, so the two don't
// divide: here a frame is 8933 machine cycles, and the dots are spread evenly over them.
//
// The wiring is documented by MAME's driver (src/mame/telercas/tmc600.cpp, BSD-3-Clause, Curt Coder), and the size of
// the memory by the machine descriptions of the Emma 02 emulator. See docs/tmc600.md.

#include "cores/tmc600/tmc600.h"

#include "cores/shared/comx_programs.h"
#include "cores/shared/cosmac_machine.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/vis_screen.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/cdp1869/cdp1869.h"
#include "devices/video/cdp1869/cdp1869_sound.h"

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

constexpr int kClockHz = 3'579'545;
constexpr int kCyclesPerFrame = 8'933;
constexpr int kDotsPerFrame = 312 * 360;

constexpr std::size_t kKilobyte = 1024;
constexpr std::size_t kRomSize = 16 * kKilobyte;
constexpr std::size_t kExtensionSize = 4 * kKilobyte;
constexpr std::size_t kCharacterRomSize = 4 * kKilobyte;
constexpr std::size_t kPageRamSize = kKilobyte;

constexpr std::uint16_t kRamStart = 0x6000;
constexpr std::uint16_t kPageStart = 0xF800;

std::size_t ram_size(const SettingsValues& sync) {
  const std::string size = std::string(sync.get_string("ram"));
  return (size == "8" ? 8 : size == "16" ? 16 : size == "24" ? 24 : 37) * kKilobyte;
}

constexpr int kKeyLines = 8; // of eight keys each

std::vector<MatrixRow> keyboard_rows() {
  using Key = MatrixKey;
  const auto letter = [](const char* control, const char* label) {
    constexpr int kFirstLetter = 0x11;
    const int code = kFirstLetter + (label[0] - 'A');
    Key key;
    key.control = control;
    key.label = label;
    key.line = code / kKeyLines;
    key.bit = code % kKeyLines;
    key.host = label;
    return key;
  };
  // The number pad's keys are the same contacts as the main ones. Which of E1 and E2 is ALT MODE, and which the key
  // without a legend, is a guess.
  const auto pad = [](const char* control, const char* label, int line, int bit) {
    return Key{control, label, "", "", line, bit, ""};
  };
  const Key gap{"", "", "", "", -1, 0, "", 0.5f};
  return {
      {{{"Key Del", "DEL", "", "", 6, 1, "Backspace", 1.0f, Key::kModifier},
        {"Key 1", "1", "!", "", 0, 1, "1, Keypad 1"},
        {"Key 2", "2", "\"", "", 0, 2, "2, Keypad 2"},
        {"Key 3", "3", "#", "", 0, 3, "3, Keypad 3"},
        {"Key 4", "4", "$", "", 0, 4, "4, Keypad 4"},
        {"Key 5", "5", "%", "", 0, 5, "5, Keypad 5"},
        {"Key 6", "6", "&", "", 0, 6, "6, Keypad 6"},
        {"Key 7", "7", "'", "", 0, 7, "7, Keypad 7"},
        {"Key 8", "8", "(", "", 1, 0, "8, Keypad 8"},
        {"Key 9", "9", ")", "", 1, 1, "9, Keypad 9"},
        {"Key 0", "0", "", "", 0, 0, "0, Keypad 0"},
        {"Key -", "-", "=", "", 1, 5, "-"},
        {"Key ^", "^", "~", "", 5, 6, "="},
        {"Key @", "@", "`", "", 2, 0, "`"},
        {"Key Break", "BREAK", "", "", 5, 7, "End", 1.0f, Key::kModifier},
        gap,
        pad("Key 7", "7", 0, 7),
        pad("Key 8", "8", 1, 0),
        pad("Key 9", "9", 1, 1),
        {"Key Up", "\u2191", "", "", 7, 3, "Up"},
        {"Key Esc", "ESC", "", "", 6, 2, "Escape", 1.0f, Key::kModifier}},
       0.0f},
      {{{"Key Control", "CTRL", "", "", 6, 4, "Left Ctrl", 1.0f, Key::kShift},
        letter("Key Q", "Q"),
        letter("Key W", "W"),
        letter("Key E", "E"),
        letter("Key R", "R"),
        letter("Key T", "T"),
        letter("Key Y", "Y"),
        letter("Key U", "U"),
        letter("Key I", "I"),
        letter("Key O", "O"),
        letter("Key P", "P"),
        {"Key A Ring", "\u00C5", "", "", 5, 3, "["},
        {"Key ;", ";", "+", "", 1, 3, "]"},
        {"Key Enter", "RETURN", "", "", 7, 5, "Return, Keypad Enter", 1.5f, Key::kModifier},
        gap,
        pad("Key 4", "4", 0, 4),
        pad("Key 5", "5", 0, 5),
        pad("Key 6", "6", 0, 6),
        {"Key Right", "\u2192", "", "", 7, 4, "Right"},
        {"Key E2", "E2", "", "", 6, 3, "Right Alt", 1.0f, Key::kModifier}},
       0.5f},
      {{{"Key Shift Lock", "LOCK", "", "", 7, 0, "Caps Lock", 1.0f, Key::kModifier},
        letter("Key A", "A"),
        letter("Key S", "S"),
        letter("Key D", "D"),
        letter("Key F", "F"),
        letter("Key G", "G"),
        letter("Key H", "H"),
        letter("Key J", "J"),
        letter("Key K", "K"),
        letter("Key L", "L"),
        {"Key O Umlaut", "\u00D6", "", "", 5, 5, ";"},
        {"Key A Umlaut", "\u00C4", "", "", 5, 4, "'"},
        {"Key :", ":", "*", "", 1, 2, "\\"},
        {"Key Line Feed", "LF", "", "", 7, 2, "Home", 1.0f, Key::kModifier},
        gap,
        pad("Key 1", "1", 0, 1),
        pad("Key 2", "2", 0, 2),
        pad("Key 3", "3", 0, 3),
        {"Key Down", "\u2193", "", "", 7, 6, "Down"},
        {"Key Control 2", "CTRL", "", "", 6, 5, "Right Ctrl", 1.0f, Key::kModifier}},
       1.0f},
      {{{"Key Shift", "SHIFT", "", "", 6, 7, "Left Shift, Right Shift", 1.5f, Key::kShift},
        letter("Key Z", "Z"),
        letter("Key X", "X"),
        letter("Key C", "C"),
        letter("Key V", "V"),
        letter("Key B", "B"),
        letter("Key N", "N"),
        letter("Key M", "M"),
        {"Key ,", ",", "<", "", 1, 4, ","},
        {"Key .", ".", ">", "", 1, 6, "., Keypad ."},
        {"Key /", "/", "?", "", 1, 7, "/"},
        {"Key Shift", "SHIFT", "", "", 6, 7, "", 1.5f, Key::kShift},
        gap,
        gap,
        pad("Key ,", ",", 1, 4),
        pad("Key 0", "0", 0, 0),
        pad("Key .", ".", 1, 6),
        {"Key Left", "\u2190", "", "", 7, 7, "Left"},
        {"Key E1", "ALT", "", "", 6, 6, "Left Alt", 1.0f, Key::kModifier}},
       1.0f},
      {{{"Key Space", "", "", "", 6, 0, "Space", 8.0f}}, 3.25f},
  };
}

class Tmc600 final : public CosmacMachine<Tmc600>, private OnScreenKeyboard, private Printer {
public:
  explicit Tmc600(const CoreCreateParams& params)
      : CosmacMachine(*this, "Telmac TMC-600", kClockHz, kCyclesPerFrame * kClocksPerCycle, {}, no_other_tapes),
        ram_(ram_size(params.sync_settings)), keyboard_(controller_, keyboard_rows()),
        vis_(memories_, devices::kCdp1869Pal), programs_(devices::kTmc600Format, kRamStart + ram_.size()) {
    accelerate_ = params.sync_settings.get_bool("accelerate");
    load_firmware(params);
    cassette_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));
    bay_.attach(program_slot_);

    ram_domain_.rebind(ram_);
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(page_domain_);
    add_domain(colour_domain_);
    add_domain(rom_domain_);
    offer_common();
    offer<OnScreenKeyboard>(*this);
    offer<Printer>(*this);
    printed_.reserve(kPrinterRoom);
    put_settings(params.settings);
    vis_.restart();
    screen_.draw(vis_);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    keyboard_.sample(input);
    printed_.clear();
    begin_frame(input);
    cassette_.sample(input);
    cpu_.set_mode(reset_held_ ? devices::Cdp1802Mode::Reset : devices::Cdp1802Mode::Run);
    run_cpu();
    programs_.end_frame([this](std::uint16_t address) { return peek(address); },
                        [this](std::uint16_t address, std::uint8_t value) { poke(address, value); });
    screen_.draw(vis_);
    sound_.end_frame(synth_, static_cast<std::uint32_t>(frame_cycles_));
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return screen_.view(); }

  void put_settings(const SettingsValues& settings) override {
    constexpr int kPerPercent = 7;
    sound_.set_amplitude(static_cast<int>(settings.get_int("volume")) * kPerPercent);
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_common(archive);
    archive.section("tmc600", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("page_ram", std::span(memories_.page_ram));
      archive.sync_array("colour_ram", std::span(memories_.colour_ram));
      archive.sync("blink", memories_.blink);
      archive.sync("dot_fraction", dot_fraction_);
      archive.sync("key_select", key_select_);
      archive.sync("video_register", video_register_);
      archive.sync("colour_latch", colour_latch_);
      archive.sync("clock_enabled", clock_enabled_);
      archive.sync("clock_interrupt", clock_interrupt_);
      archive.sync("clock_frames", clock_frames_);
      vis_.sync_state(archive);
      sound_.sync_state(archive);
      tape_sound_.sync_state(archive);
      program_slot_.sync_state(archive);
      programs_.sync_state(archive);
    });
  }

  // ---- what CosmacMachine calls ----
  static constexpr int kTapeFlag = 1;

  void bus_cycle(devices::Cdp1802State state) {
    const bool displaying = vis_.predisplay();
    dot_fraction_ += kDotsPerFrame;
    vis_.advance(dot_fraction_ / kCyclesPerFrame);
    dot_fraction_ %= kCyclesPerFrame;
    if (displaying && !vis_.predisplay()) {
      count_frame();
    }
    if (state == devices::Cdp1802State::Interrupt) {
      clock_interrupt_ = false;
    }
  }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < rom_.size()) {
      return rom_[address];
    }
    if (address >= kPageStart) {
      return memories_.page_ram[page_index(address)];
    }
    return address >= kRamStart && address - kRamStart < ram_end() ? ram_[address - kRamStart] : 0xFF;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address >= kPageStart) {
      memories_.page_ram[page_index(address)] = value;
    } else if (address >= kRamStart && address - kRamStart < ram_end()) {
      ram_[address - kRamStart] = value;
    }
  }
  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) const {
    return address >= kPageStart && vis_.predisplay() ? 0xFF : peek(address);
  }
  void write_memory(std::uint16_t address, std::uint8_t value) {
    if (address < kPageStart) {
      poke(address, value);
    } else if (!vis_.predisplay()) {
      poke(address, value);
      memories_.colour_ram[page_index(address)] = colour_latch_;
    }
  }

  std::uint8_t read_port(int port) {
    constexpr int kClockPort = 5;
    if (port == kClockPort) {
      clock_enabled_ = (video_register_ & kClockBit) != 0;
      return 0;
    }
    return 0xFF;
  }
  void write_port(int port, std::uint8_t value) {
    constexpr std::uint8_t kKeyBits = 0x3F;
    switch (port) {
    case 3:
      key_select_ = static_cast<std::uint8_t>(value & kKeyBits);
      break;
    case 4:
      if (printed_.size() < kPrinterRoom) {
        printed_.push_back(value);
      }
      break;
    case 5:
      write_video(video_register_ & 7, value, cpu_.R[cpu_.X]);
      break;
    case 7:
      video_register_ = static_cast<std::uint8_t>(value >> 4);
      break;
    default:
      break;
    }
  }

  [[nodiscard]] std::uint8_t dma_in() const { return 0xFF; }
  void dma_out(std::uint8_t /*value*/) {}
  [[nodiscard]] bool dma_in_request() const { return false; }
  [[nodiscard]] bool dma_out_request() const { return false; }
  [[nodiscard]] bool interrupt_request() const { return clock_interrupt_; }

  [[nodiscard]] bool read_flag(int line) {
    switch (line) {
    case 0:
      return vis_.predisplay();
    case kTapeFlag:
      return tape_low();
    case 2:
      polled_ = true;
      return ((keyboard_.line(static_cast<std::size_t>(key_select_ / kKeyLines)) >> (key_select_ % kKeyLines)) & 1) !=
             0;
    default:
      return false;
    }
  }

  void q_changed(bool level) {
    cassette_.output(level);
    tape_sound_.set_level(synth_, sound_time(), level);
  }

private:
  static constexpr std::uint16_t kPageOffset = 0x7FF;
  static constexpr std::uint8_t kClockBit = 8;
  static constexpr std::size_t kPrinterRoom = 4096; // more than a frame's OUT instructions can send

  // The video system's memories, and how it reads them.
  struct Memories {
    std::array<std::uint8_t, kPageRamSize> page_ram{};
    std::array<std::uint8_t, kPageRamSize> colour_ram{};
    std::array<std::uint8_t, kCharacterRomSize> character_rom{};
    bool blink = false; // the blinking characters show their other colour

    [[nodiscard]] std::uint8_t page(std::uint16_t address) const { return page_ram[address % kPageRamSize]; }
    [[nodiscard]] std::uint8_t character(std::uint16_t address, int line, std::uint8_t code) const {
      constexpr std::uint8_t kDots = 0x3F;
      const std::size_t index = (static_cast<std::size_t>(line & 8) << 8) | (static_cast<std::size_t>(code) << 3) |
                                static_cast<std::size_t>(line & 7);
      const std::uint8_t colour = colour_of(address);
      return static_cast<std::uint8_t>((character_rom[index] & kDots) | ((colour & 4) << 4) | ((colour & 2) << 6));
    }
    [[nodiscard]] bool page_colour(std::uint16_t address, int /*line*/, std::uint8_t /*code*/) const {
      return (colour_of(address) & 1) != 0;
    }
    [[nodiscard]] std::uint8_t colour_of(std::uint16_t address) const {
      const std::uint8_t colour = colour_ram[address % kPageRamSize];
      return static_cast<std::uint8_t>((colour & 8) != 0 && blink ? colour ^ 7 : colour);
    }
  };

  static std::vector<devices::TapeBlock> no_other_tapes(std::span<const std::uint8_t> /*image*/,
                                                        std::string_view /*name*/) {
    throw devices::TapeFormatError("The TMC-600 takes tapes as WAV or CSW recordings.");
  }

  void load_firmware(const CoreCreateParams& params) {
    const auto load = [&](const char* id, std::span<std::uint8_t> to) {
      const auto rom = params.firmware ? params.firmware(id) : std::nullopt;
      if (!rom || rom->size() != to.size()) {
        throw std::runtime_error(std::string("The TMC-600 needs its firmware (") + id + "): see the firmware manager.");
      }
      std::copy(rom->begin(), rom->end(), to.begin());
    };
    load("tmc600.rom", std::span(rom_).first(kRomSize));
    load("tmc600-extension.rom", std::span(rom_).subspan(kRomSize));
    load("tmc600-characters.rom", memories_.character_rom);
  }

  [[nodiscard]] int ram_end() const { return static_cast<int>(ram_.size()); }
  [[nodiscard]] std::size_t page_index(std::uint16_t address) const {
    return vis_.page_access(static_cast<std::uint16_t>(address & kPageOffset)) % kPageRamSize;
  }

  void write_video(int number, std::uint8_t value, std::uint16_t address) {
    constexpr int kColourLatch = 2;
    constexpr std::uint8_t kColourBits = 0x0F;
    if (number == kColourLatch) {
      colour_latch_ = static_cast<std::uint8_t>(value & kColourBits);
      return;
    }
    if (number == 4 || number == 5) {
      sound_.run_until(synth_, sound_time());
      if (number == 4) {
        sound_.write_tone(address);
      } else {
        sound_.write_noise(address);
      }
    }
    vis_.write(number, value, address);
  }

  // At the end of each display: the counter behind the clock interrupt and the blinking.
  void count_frame() {
    constexpr int kHalf = 8;
    constexpr int kWhole = 16;
    ++clock_frames_;
    if (clock_frames_ == kHalf) {
      clock_interrupt_ = false;
    } else if (clock_frames_ == kWhole) {
      clock_interrupt_ = clock_enabled_;
      memories_.blink = !memories_.blink;
      clock_frames_ = 0;
    }
  }

  // ---- power and reset ----
  void power_on() override {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    memories_.page_ram.fill(0);
    memories_.colour_ram.fill(0);
    memories_.blink = false;
    clock_frames_ = 0;
    vis_.reset();
    cpu_.power_on();
    programs_.power_on();
    reset_line();
  }
  void reset_line() override {
    key_select_ = 0;
    video_register_ = 0;
    colour_latch_ = 0;
    clock_enabled_ = false;
    clock_interrupt_ = false;
    cpu_.set_mode(devices::Cdp1802Mode::Reset);
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"tmc600"}; }

  // ---- emu::Printer ----
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }

  std::array<std::uint8_t, kRomSize + kExtensionSize> rom_{};
  std::vector<std::uint8_t> ram_;
  Memories memories_;
  MatrixKeyboard keyboard_;
  devices::Cdp1869<Memories> vis_;
  devices::Cdp1869Sound sound_;
  devices::OneBitBeeper tape_sound_{"tape_out"};
  VisScreen screen_;

  int dot_fraction_ = 0;
  std::uint8_t key_select_ = 0;
  std::uint8_t video_register_ = 0;
  std::uint8_t colour_latch_ = 0;
  bool clock_enabled_ = false;
  bool clock_interrupt_ = false;
  int clock_frames_ = 0;
  std::vector<std::uint8_t> printed_; // this frame

  ComxPrograms programs_;
  ImageSlot program_slot_{
      {"program", "Program", {"tmc600", "hex"}, false},
      [this](std::span<const std::uint8_t> image, const std::string& /*name*/) { programs_.check(image); },
      [this](std::span<const std::uint8_t> image, const std::string& /*name*/, bool restored) {
        programs_.insert(image, restored);
      }};
  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain page_domain_{"Page RAM", std::span(memories_.page_ram)};
  ByteSpanDomain colour_domain_{"Colour RAM", std::span(memories_.colour_ram)};
  ByteSpanDomain rom_domain_{"ROM", std::span(rom_), false};
};

class Tmc600Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"tmc600",
                                "",
                                "TMC-600",
                                "Telmac TMC-600",
                                "Vitrine contributors",
                                "A Finnish home computer with RCA's CDP1802 and colour video system, a proper "
                                "keyboard and BASIC.",
                                "Telercas",
                                1982};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"tmc600", "RCA CDP1802, 3.58 MHz", "RCA CDP1869 and CDP1870, 40x24 characters in eight colours",
         "RCA CDP1869, a tone and noise", "10K to 39K", "cassette"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "", "tmc600", {{"tmc600", "Telmac TMC-600"}});
      schema.add_enum("ram", "Memory", "The TMC-600 came with 8K; most games are for one with its memory expanded.",
                      "37", {{"8", "8K"}, {"16", "16K"}, {"24", "24K"}, {"37", "37K"}});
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
      schema.add_int("volume", "Sound volume", "The tone and the noise.", 50, 0, 100);
      schema.add_int("tape_volume", "Tape output volume", "The signal sent to the cassette recorder.", 0, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"tmc600.rom",
         "TMC-600 BASIC",
         true,
         {{"4e8ee752c062f3e8f71e07ce652a52e7b12f3f11", kRomSize, "TMC-600 BASIC, version 3 (SB30 to SB33)"}}},
        {"tmc600-extension.rom",
         "TMC-600 BASIC extension",
         true,
         {{"4552e1f06d0e338ba7b0f1c3a20b8a51c27dafde", kExtensionSize, "TMC-600 extension 151182"}}},
        {"tmc600-characters.rom",
         "TMC-600 characters",
         true,
         {{"371156fb38fa5319c6fde537ccf14eed94e7adfb", kCharacterRomSize, "TMC-600 character ROM"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(keyboard_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Tmc600>(params);
  }
};

} // namespace

const emu::CoreFactory& tmc600_factory() {
  static const Tmc600Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
