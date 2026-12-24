// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Elektronska Industrija Niš's Pecom 32 (1985) and Pecom 64 (1987), home and school computers of Yugoslavia: a CDP1802
// with RCA's CDP1869 and CDP1870 for picture and sound.
//
//   0000-7FFF  RAM; after a reset the ROM, until OUT 1
//   8000-FFFF  the ROM of 32K (Pecom 64), or of 16K up to BFFF (Pecom 32)
//   F000-F7FF  character memory, and F800-FFFF page memory (1K), while OUT 1's bit 1 is set
//
//   OUT 1    the memories above                        EF1  predisplay, or CTRL
//   OUT 3-7  the video system                          EF2  cassette in, or SHIFT
//   INP 3    two keys, by the address on the bus       EF3  CAPS is up
//   Q        cassette out                              EF4  BREAK
//
// Once OUT 1 has been used, a DMA cycle follows every instruction to refresh the memory. That makes the CPU a third
// slower than it looks. MAME has it only during the display with twice the clock; the machine's own tapes, recorded on
// real ones, load only with a refresh each instruction at 2.813 MHz. See docs/pecom.md.
//
// The wiring is documented by MAME's driver (src/mame/sfrj/pecom.cpp, BSD-3-Clause, Miodrag Milanovic) and by the
// machine descriptions of the Emma 02 emulator.

#include "cores/pecom/pecom.h"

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

constexpr int kClockHz = 2'813'000;
constexpr int kClocksPerLine = 180; // half the dots
constexpr int kDotsPerCycle = 16;

constexpr std::size_t kKilobyte = 1024;
constexpr std::size_t kRamSize = 32 * kKilobyte;
constexpr std::size_t kRomSpace = 32 * kKilobyte;
constexpr std::size_t kPageRamSize = kKilobyte;
constexpr std::size_t kCharacterRamSize = 2 * kKilobyte;

constexpr std::uint16_t kRomStart = 0x8000;
constexpr std::uint16_t kCharacterStart = 0xF000;
constexpr std::uint16_t kPageStart = 0xF800;

struct ModelFacts {
  const char* id;
  const char* name;
  std::size_t rom_size;
};
constexpr std::array<ModelFacts, 2> kModels = {{
    {"pecom32", "Pecom 32", 16 * kKilobyte},
    {"pecom64", "Pecom 64", 32 * kKilobyte},
}};

const ModelFacts& facts_of(const SettingsValues& sync) {
  const std::string id = std::string(sync.get_string("model"));
  for (const ModelFacts& facts : kModels) {
    if (id == facts.id) {
      return facts;
    }
  }
  throw std::runtime_error("Pecom: no such model: " + id);
}

// The keyboard's 26 lines of two keys: a line's number is the low six bits of its address, less this.
constexpr int kFirstKeyAddress = 0x0A;
constexpr int kKeyLines = 26;

std::vector<MatrixRow> keyboard_rows() {
  using Key = MatrixKey;
  constexpr int kLetters = 0x0B * 2 - 1; // A is the second key of line 10, and the other letters follow
  const auto letter = [](const char* control, const char* label) {
    const int place = kLetters + (label[0] - 'A');
    Key key;
    key.control = control;
    key.label = label;
    key.line = place / 2;
    key.bit = place % 2;
    key.host = label;
    return key;
  };
  return {
      {{{"Key 1", "1", "!", "", 2, 1, "1"},
        {"Key 2", "2", "\"", "", 3, 0, "2"},
        {"Key 3", "3", "#", "", 3, 1, "3"},
        {"Key 4", "4", "$", "", 4, 0, "4"},
        {"Key 5", "5", "%", "", 4, 1, "5"},
        {"Key 6", "6", "&", "", 5, 0, "6"},
        {"Key 7", "7", "'", "", 5, 1, "7"},
        {"Key 8", "8", "(", "", 6, 0, "8"},
        {"Key 9", "9", ")", "", 6, 1, "9"},
        {"Key 0", "0", "", "", 2, 0, "0"},
        {"Key Break", "BREAK", "", "", -1, 0, "End", 1.5f, Key::kModifier}},
       0.75f},
      {{{"Key Del", "DEL", "", "", 25, 1, "Backspace", 1.0f, Key::kModifier},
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
        {"Key Esc", "ESC", "", "", 1, 0, "Escape", 1.0f, Key::kModifier}},
       0.25f},
      {{{"Key Caps", "CAPS", "", "", -1, 0, "CapsLock", 1.5f, Key::kModifier},
        letter("Key A", "A"),
        letter("Key S", "S"),
        letter("Key D", "D"),
        letter("Key F", "F"),
        letter("Key G", "G"),
        letter("Key H", "H"),
        letter("Key J", "J"),
        letter("Key K", "K"),
        letter("Key L", "L"),
        {"Key Enter", "RETURN", "", "", 0, 0, "Return", 1.75f, Key::kModifier}},
       0.0f},
      {{{"Key Control", "CTRL", "", "", -1, 0, "Left Ctrl", 1.0f, Key::kShift},
        {"Key ,", ",", "<", "", 8, 0, ","},
        letter("Key Z", "Z"),
        letter("Key X", "X"),
        letter("Key C", "C"),
        letter("Key V", "V"),
        letter("Key B", "B"),
        letter("Key N", "N"),
        letter("Key M", "M"),
        {"Key :", ":", "*", "", 7, 0, "'"},
        {"Key /", "/", "?", "", 9, 1, "/"},
        {"Key Line Feed", "LF", "", "", 0, 1, "Home", 1.0f, Key::kModifier}},
       0.25f},
      {{{"Key Shift", "SHIFT", "", "", -1, 0, "Left Shift, Right Shift", 1.25f, Key::kShift},
        {"Key .", ".", ">", "", 9, 0, "."},
        {"Key Down", "\u2193", "\u0160", "", 23, 1, "Down"},
        {"Key Left", "\u2190", "\u0110", "", 24, 0, "Left"},
        {"Key Space", "", "", "", 10, 0, "Space", 3.5f},
        {"Key Right", "\u2192", "\u0106", "", 24, 1, "Right"},
        {"Key Up", "\u2191", "\u010C", "", 25, 0, "Up"},
        {"Key ;", ";", "+", "", 7, 1, ";"},
        {"Key =", "=", "-", "", 8, 1, "="}},
       0.5f},
  };
}

class Pecom final : public CosmacMachine<Pecom>, private OnScreenKeyboard {
public:
  explicit Pecom(const CoreCreateParams& params)
      : CosmacMachine(*this, facts_of(params.sync_settings).name, kClockHz, devices::kCdp1869Pal.lines * kClocksPerLine,
                      {}, no_other_tapes),
        facts_(facts_of(params.sync_settings)), keyboard_(controller_, keyboard_rows()),
        shift_key_(keyboard_.key_index("Key Shift")), control_key_(keyboard_.key_index("Key Control")),
        caps_key_(keyboard_.key_index("Key Caps")), break_key_(keyboard_.key_index("Key Break")),
        vis_(memories_, devices::kCdp1869Pal) {
    accelerate_ = params.sync_settings.get_bool("accelerate");
    load_firmware(params);
    cassette_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));
    bay_.attach(program_slot_);

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(page_domain_);
    add_domain(character_domain_);
    rom_domain_.rebind(std::span(rom_).first(facts_.rom_size));
    add_domain(rom_domain_);
    offer_common();
    offer<OnScreenKeyboard>(*this);
    put_settings(params.settings);
    vis_.restart();
    screen_.draw(vis_);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    keyboard_.sample(input);
    const bool caps = keyboard_.pressed(caps_key_);
    if (caps && !caps_held_) {
      small_letters_ = !small_letters_; // the key locks down
    }
    caps_held_ = caps;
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
    archive.section("pecom", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("page_ram", std::span(memories_.page_ram));
      archive.sync_array("character_ram", std::span(memories_.character_ram));
      archive.sync("starting", starting_);
      archive.sync("video_mapped", video_mapped_);
      archive.sync("refresh_request", refresh_request_);
      archive.sync("small_letters", small_letters_);
      archive.sync("caps_held", caps_held_);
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
    vis_.advance(kDotsPerCycle);
    if (state == devices::Cdp1802State::Execute) {
      refresh_request_ = !starting_;
    } else if (state == devices::Cdp1802State::Dma) {
      refresh_request_ = false;
    }
  }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < kRomStart) {
      return starting_ ? rom_[address] : ram_[address];
    }
    if (video_mapped_ && address >= kPageStart) {
      return memories_.page_ram[page_index(address)];
    }
    if (video_mapped_ && address >= kCharacterStart) {
      return memories_.character_ram[character_index(address)];
    }
    return rom_[address - kRomStart];
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address < kRomStart) {
      ram_[address] = value;
    } else if (video_mapped_ && address >= kPageStart) {
      memories_.page_ram[page_index(address)] = value;
    } else if (video_mapped_ && address >= kCharacterStart) {
      memories_.character_ram[character_index(address)] = value;
    }
  }
  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) const {
    return video_hidden(address) ? 0xFF : peek(address);
  }
  void write_memory(std::uint16_t address, std::uint8_t value) {
    if (!video_hidden(address)) {
      poke(address, value);
    }
  }

  std::uint8_t read_port(int port) {
    constexpr int kKeyboardPort = 3;
    if (port != kKeyboardPort) {
      return 0xFF;
    }
    polled_ = true;
    constexpr int kAddressBits = 0x3F;
    const int line = (cpu_.R[cpu_.X] & kAddressBits) - kFirstKeyAddress;
    return line >= 0 && line < kKeyLines ? static_cast<std::uint8_t>(keyboard_.line(static_cast<std::size_t>(line)))
                                         : std::uint8_t{0};
  }
  void write_port(int port, std::uint8_t value) {
    const std::uint16_t address = cpu_.R[cpu_.X]; // what is on the address bus
    switch (port) {
    case 1:
      starting_ = false;
      video_mapped_ = (value & 2) != 0;
      break;
    case 4:
      sound_.run_until(synth_, sound_time());
      sound_.write_tone(address);
      break;
    case 5:
      sound_.run_until(synth_, sound_time());
      sound_.write_noise(address);
      vis_.write(port, value, address);
      break;
    default:
      vis_.write(port, value, address);
      break;
    }
  }

  [[nodiscard]] std::uint8_t dma_in() const { return 0xFF; }
  void dma_out(std::uint8_t /*value*/) {} // a refresh
  [[nodiscard]] bool dma_in_request() const { return false; }
  [[nodiscard]] bool dma_out_request() const { return refresh_request_; }
  [[nodiscard]] bool interrupt_request() const { return false; }

  [[nodiscard]] bool read_flag(int line) {
    switch (line) {
    case 0:
      return vis_.predisplay() || keyboard_.pressed(control_key_);
    case kTapeFlag:
      // Down while the recorded output was high. The loader times that half of a wave, whose lengths are far apart; the
      // other's differ with the program's own work, and a tape saved here then loads with errors.
      return (cassette_.playing() && cassette_.ear()) || keyboard_.pressed(shift_key_);
    case 2:
      return !small_letters_;
    default:
      return keyboard_.pressed(break_key_);
    }
  }

  void q_changed(bool level) {
    cassette_.output(level);
    tape_sound_.set_level(synth_, sound_time(), level);
  }

private:
  static constexpr std::uint16_t kPageOffset = 0x7FF;
  static constexpr std::uint16_t kCharacterOffset = 0x3FF;

  // The video system's memories, and how it reads them. A code's bit 7 is its character's colour.
  struct Memories {
    std::array<std::uint8_t, kPageRamSize> page_ram{};
    std::array<std::uint8_t, kCharacterRamSize> character_ram{};

    [[nodiscard]] std::uint8_t page(std::uint16_t address) const { return page_ram[address % kPageRamSize]; }
    [[nodiscard]] std::uint8_t character(std::uint16_t /*address*/, int line, std::uint8_t code) const {
      return character_ram[index(code, line)];
    }
    [[nodiscard]] static bool page_colour(std::uint16_t /*address*/, int /*line*/, std::uint8_t code) {
      return (code & 0x80) != 0;
    }
    [[nodiscard]] static std::size_t index(std::uint8_t code, int line) {
      return (static_cast<std::size_t>(code & 0x7F) << 4) | static_cast<std::size_t>(line);
    }
  };

  static std::vector<devices::TapeBlock> no_other_tapes(std::span<const std::uint8_t> /*image*/,
                                                        std::string_view /*name*/) {
    throw devices::TapeFormatError("The Pecom takes tapes as WAV or CSW recordings.");
  }

  void load_firmware(const CoreCreateParams& params) {
    const bool small = facts_.rom_size < kRomSpace;
    const bool fourth = std::string(params.sync_settings.get_string("rom")) == "4";
    const char* id = small ? "pecom32.rom" : fourth ? "pecom64-4.rom" : "pecom64-1.rom";
    const auto rom = params.firmware ? params.firmware(id) : std::nullopt;
    if (!rom || rom->size() != facts_.rom_size) {
      throw std::runtime_error(std::string("The ") + facts_.name + " needs its firmware (" + id +
                               "): see the firmware manager.");
    }
    rom_.fill(0xFF);
    std::copy(rom->begin(), rom->end(), rom_.begin());
  }

  // ---- memory ----
  [[nodiscard]] bool video_hidden(std::uint16_t address) const {
    return video_mapped_ && address >= kCharacterStart && vis_.displaying();
  }
  [[nodiscard]] std::size_t page_index(std::uint16_t address) const {
    return vis_.page_access(static_cast<std::uint16_t>(address & kPageOffset)) % kPageRamSize;
  }
  [[nodiscard]] std::size_t character_index(std::uint16_t address) const {
    const auto offset = static_cast<std::uint16_t>(address & kCharacterOffset);
    return Memories::index(memories_.page(vis_.character_access(offset)), vis_.character_access_line(offset));
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    memories_.page_ram.fill(0);
    memories_.character_ram.fill(0);
    vis_.reset();
    cpu_.power_on();
    programs_.power_on();
    reset_line();
  }
  void reset_line() override {
    starting_ = true;
    video_mapped_ = false;
    refresh_request_ = false;
    cpu_.set_mode(devices::Cdp1802Mode::Reset);
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"pecom"}; }

  const ModelFacts& facts_;
  std::array<std::uint8_t, kRomSpace> rom_{};
  std::array<std::uint8_t, kRamSize> ram_{};
  Memories memories_;
  MatrixKeyboard keyboard_;
  std::size_t shift_key_;
  std::size_t control_key_;
  std::size_t caps_key_;
  std::size_t break_key_;
  devices::Cdp1869<Memories> vis_;
  devices::Cdp1869Sound sound_;
  devices::OneBitBeeper tape_sound_{"tape_out"};
  VisScreen screen_;

  bool starting_ = true; // since the reset, OUT 1 has not been used
  bool video_mapped_ = false;
  bool refresh_request_ = false;
  bool small_letters_ = false; // CAPS is down
  bool caps_held_ = false;

  ComxPrograms programs_{devices::kPecomFormat, kRamSize};
  ImageSlot program_slot_{
      {"program", "Program", {"pecom", "hex"}, false},
      [this](std::span<const std::uint8_t> image, const std::string& /*name*/) { programs_.check(image); },
      [this](std::span<const std::uint8_t> image, const std::string& /*name*/, bool restored) {
        programs_.insert(image, restored);
      }};
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain page_domain_{"Page RAM", std::span(memories_.page_ram)};
  ByteSpanDomain character_domain_{"Character RAM", std::span(memories_.character_ram)};
  ByteSpanDomain rom_domain_{"ROM", {}, false};
};

class PecomFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"pecom",
                                "",
                                "Pecom",
                                "Pecom 32 and 64",
                                "Vitrine contributors",
                                "Yugoslav school and home computers with RCA's CDP1802 and colour video system, and an "
                                "assembler beside BASIC.",
                                "Ei Ni\u0161",
                                1985};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr const char* kProcessor = "RCA CDP1802, 2.81 MHz";
    static constexpr const char* kVideo = "RCA CDP1869 and CDP1870, 40x24 redefinable characters in eight colours";
    static constexpr const char* kSound = "RCA CDP1869, a tone and noise";
    static constexpr emu::ModelParts kParts[] = {
        {"pecom32", kProcessor, kVideo, kSound, "35K", "cassette"},
        {"pecom64", kProcessor, kVideo, kSound, "35K", "cassette"},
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
      schema.add_enum("model", "Model", "", "pecom64", std::move(models));
      schema.add_enum("rom", "ROM", "The Pecom 64's version.", "4", {{"1", "Version 1"}, {"4", "Version 4"}});
      schema.for_models({"pecom64"});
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
        {"pecom64-4.rom",
         "Pecom 64, version 4",
         true,
         {{"6746449531bbd9e2301041e644c702779a91dab4", 32 * kKilobyte, "Pecom 64 ROM version 4"}}},
        {"pecom64-1.rom",
         "Pecom 64, version 1",
         false,
         {{"2738a02c69cc390a00bd38f767534de9c74db34d", 32 * kKilobyte, "Pecom 64 ROM version 1"}}},
        {"pecom32.rom",
         "Pecom 32",
         false,
         {{"de69f22568161ced801973345fa39d6d207b9e8c", 16 * kKilobyte, "Pecom 32 ROM"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(keyboard_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Pecom>(params);
  }
};

} // namespace

const emu::CoreFactory& pecom_factory() {
  static const PecomFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
