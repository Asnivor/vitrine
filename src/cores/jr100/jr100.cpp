// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The National JR-100 (Matsushita, 1981): Fujitsu's MB8861, a 6800 with six more instructions, at 0.89 MHz, 16K of RAM
// and an 8K ROM with BASIC. A 6522 is everything that isn't memory: the keyboard, the cassette and the speaker.
//
//   0000  RAM, 16K or 32K
//   C000  RAM for 32 characters of the user's
//   C100  the screen, 32x24 characters
//   C800  the 6522
//   CC02  the joystick
//   E000  ROM; its first 1K is also the character generator's
//
// Written from Enri's circuit diagrams and notes (cmpslv3.stars.ne.jp), from what the ROM does and from facts in MAME's
// driver (src/mame/matsushita/jr100.cpp, BSD-3-Clause). See docs/jr100.md.

#include "cores/jr100/jr100.h"

#include "cores/jr100/keyboard.h"
#include "cores/jr100/tape_loader.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/m6800_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/m6801/m6801.h"
#include "devices/io/via6522/via6522.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/jr100_prg/jr100_prg.h"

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
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;

constexpr const char* kJapaneseModel = "jr100";
constexpr const char* kExportModel = "jr100u";

// The colour subcarrier's crystal of 14.31818 MHz divided by 16. A character of the picture takes one cycle.
constexpr int kClockHz = 894'886;
constexpr int kCyclesPerLine = 57;
constexpr int kLines = 262;
constexpr int kFrameCycles = kCyclesPerLine * kLines;

constexpr int kColumns = 32;
constexpr int kRows = 24;
constexpr int kCharacterSize = 8;
constexpr int kLeftBorder = 60;
constexpr int kTopBorder = 24;
constexpr int kVisibleDots = 376;
constexpr int kVisibleLines = 240;
constexpr int kVirtualWidth = 320;

constexpr std::size_t kVideoRamSize = 0x400;
constexpr std::size_t kScreenOffset = 0x100;
constexpr std::size_t kRomSize = 0x2000;
constexpr std::uint16_t kVideoRamBase = 0xC000;
constexpr std::uint16_t kViaBase = 0xC800;
constexpr std::uint16_t kJoystick = 0xCC02;
constexpr std::uint16_t kRomBase = 0xE000;

// The 6522's port B.
constexpr std::uint8_t kKeyPins = 0x1F;
constexpr std::uint8_t kUserCharacters = 0x20;
constexpr std::uint8_t kPulseInput = 0x40; // wired to bit 7, timer 1's output
constexpr std::size_t kKeyLines = 9;
constexpr std::uint8_t kBreakKeys = 0x11; // CTRL and C

constexpr std::uint8_t kInverse = 0x80; // of a character on the screen
constexpr std::uint32_t kBlack = 0xFF000000;
constexpr std::uint32_t kWhite = 0xFFFFFFFF;

constexpr int kAcceleratedByteCycles = 100; // what a byte costs the machine when the tape is hurried

struct RomPart {
  const char* model;
  const char* firmware;
  const char* label;
  const char* sha1;
};
constexpr RomPart kJapaneseRom{kJapaneseModel, "jr100.rom", "National JR-100 ROM",
                               "edae3daaa94924e444bbe485ac2bcd5cb5b22ca2"};
constexpr RomPart kExportRom{kExportModel, "jr100.export", "Panasonic JR-100U ROM",
                             "78a51f2ae055bf4dc1b0887a6277f5dbbd8ba512"};

std::vector<devices::TapeBlock> read_tape(std::span<const std::uint8_t> image, std::string_view) {
  return devices::jr100_tape_blocks(devices::read_jr100_prg(image));
}

// The machine. Its one clock is the processor's, which the 6522 and the picture share.
class Jr100 final : public MachineBase, private OnScreenKeyboard {
  using Cpu = devices::Mb8861<Jr100>;
  friend Cpu;

public:
  explicit Jr100(const CoreCreateParams& params)
      : MachineBase("National JR-100", kClockHz, kFrameCycles), rom_(load_rom(params)), loader_(rom_), cpu_(*this),
        keyboard_(controller_, jr100::keyboard_rows()), cassette_({"prg"}, read_tape, clock_, kClockHz),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    ram_.resize(static_cast<std::size_t>(std::stoi(params.sync_settings.get_string("ram"))) * 1024);
    accelerate_ = params.sync_settings.get_bool("accelerate");
    via_.set_shift_register(true);

    for (std::size_t index = 0; index < kJoystickLines; ++index) {
      joystick_buttons_[index] = controller_.add_button(kJoystickNames[index], "Joystick");
    }
    cassette_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));

    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    rom_domain_.rebind(std::span<std::uint8_t>(rom_));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(video_ram_domain_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(cassette_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    cassette_.sample(input);
    joystick_ = 0;
    for (std::size_t index = 0; index < kJoystickLines; ++index) {
      if (input.pressed(joystick_buttons_[index])) {
        joystick_ = static_cast<std::uint8_t>(joystick_ | (1u << index));
      }
    }
    set_inputs();
    while (frame_cycle_ < frame_cycles_) {
      if (reset_held_) {
        run_devices(1);
      } else {
        step();
      }
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {framebuffer_.data(), kVisibleDots, kVisibleLines, kVisibleDots, kVirtualWidth, kVisibleLines, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    speaker_.set_volume(static_cast<int>(settings.get_int("volume")));
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("jr100", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("video_ram", std::span(video_ram_));
      archive.sync("joystick", joystick_);
      cpu_.sync_state(archive);
      via_.sync_state(archive);
      speaker_.sync_state(archive);
      tape_sound_.sync_state(archive);
      cassette_.sync_state(archive);
    });
  }

private:
  static constexpr std::size_t kJoystickLines = 5;
  static constexpr std::array<const char*, kJoystickLines> kJoystickNames = {"P1 Right", "P1 Left", "P1 Up", "P1 Down",
                                                                             "P1 Fire"};

  [[nodiscard]] static std::vector<std::uint8_t> load_rom(const CoreCreateParams& params) {
    const RomPart& part = params.sync_settings.get_string("model") == kExportModel ? kExportRom : kJapaneseRom;
    auto data = params.firmware ? params.firmware(part.firmware) : std::nullopt;
    if (!data || data->size() != kRomSize) {
      throw std::runtime_error(std::string("The National JR-100 needs its firmware (") + part.label +
                               "): see the firmware manager.");
    }
    return {data->begin(), data->end()};
  }

  // ---- power and reset ----
  void power_on() override {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    video_ram_.fill(0);
    via_.reset();
    begin_cycle();
    cpu_.power_on();
  }
  void reset_line() override {
    via_.reset();
    begin_cycle();
    cpu_.reset();
  }

  // ---- time ----
  void step() {
    if (accelerate_ && cassette_.playing() && hurry_tape()) {
      return;
    }
    caught_up_ = 0;
    const int cycles = cpu_.step();
    run_devices(cycles - caught_up_);
  }
  // The rest of the machine stands inside a cycle, between the 6522's two halves: where the processor's access is.
  void run_devices(int cycles) {
    for (int cycle = 0; cycle < cycles; ++cycle) {
      const std::uint8_t tape = cassette_.playing() && cassette_.ear() ? 1 : 0;
      via_.a.c1 = tape;
      via_.b.c1 = tape;
      via_.phi2_trailing();
      const bool shifted_out = via_.b.c2 != 0;
      cassette_.output(shifted_out);
      tape_sound_.set_level(synth_, sound_time(), shifted_out);
      if (frame_cycle_ % kCyclesPerLine == 0) {
        draw_line(frame_cycle_ / kCyclesPerLine);
      }
      advance_clock(1);
      begin_cycle();
      speaker_.set_level(synth_, sound_time(), via_.pb7());
    }
  }
  void begin_cycle() {
    set_inputs(); // timer 2 may count the pulses on bit 6
    via_.phi2_leading();
    set_inputs();
  }
  void set_inputs() {
    const std::size_t line = via_.a.p & 0x0F;
    const std::uint32_t down = line < kKeyLines ? keyboard_.line(line) : 0;
    int pins = via_.b.p & ~static_cast<int>(down & kKeyPins);
    pins = via_.pb7() ? pins | kPulseInput : pins & ~kPulseInput;
    via_.b.p = static_cast<std::uint8_t>(pins);
  }
  // Brings the devices to the instruction's last cycle, where its access to one of them is.
  void catch_up() {
    const int cycles = cpu_.instruction_cycles() - 1 - caught_up_;
    if (cycles > 0) {
      run_devices(cycles);
      caught_up_ += cycles;
    }
  }

  // ---- the cassette in a hurry ----
  // Where the ROM is about to read a byte or look for a leader, takes it off the tape at once and returns to the ROM's
  // caller. Not while the keys that stop a tape are down.
  [[nodiscard]] bool hurry_tape() {
    const std::uint16_t address = cpu_.PC;
    const bool reads_byte = loader_.is_byte_reader(address);
    if ((!reads_byte && !loader_.is_leader_finder(address)) || (keyboard_.line(0) & kBreakKeys) == kBreakKeys) {
      return false;
    }
    using jr100::TapeLoader;
    TapeLoader::Cells cells{ram_[TapeLoader::kHalvesLeft], ram_[TapeLoader::kBitLeft], ram_[TapeLoader::kTone]};
    if (reads_byte) {
      const auto value = loader_.read_byte(cassette_.deck(), clock_, cells);
      if (!value) {
        return false;
      }
      cpu_.A = *value;
      ram_[TapeLoader::kByte] = static_cast<std::uint8_t>(~*value);
      ram_[TapeLoader::kSum] = static_cast<std::uint8_t>(ram_[TapeLoader::kSum] + *value);
      video_ram_[TapeLoader::kByteShown - kVideoRamBase] = *value;
    } else if (!loader_.find_leader(cassette_.deck(), clock_, cpu_.B, cells)) {
      return false;
    }
    ram_[TapeLoader::kHalvesLeft] = cells.halves_left;
    ram_[TapeLoader::kBitLeft] = cells.bit_left;
    ram_[TapeLoader::kTone] = cells.tone;
    const auto high = static_cast<std::uint16_t>(cpu_.S + 1);
    const auto low = static_cast<std::uint16_t>(cpu_.S + 2);
    cpu_.PC = static_cast<std::uint16_t>((peek(high) << 8) | peek(low));
    cpu_.S = low;
    polled_ = true;
    run_devices(kAcceleratedByteCycles);
    return true;
  }

  // ---- the processor's bus ----
  [[nodiscard]] std::uint8_t read(std::uint16_t address) {
    if (address >= kViaBase && address < kViaBase + 0x10) {
      catch_up();
      polled_ = polled_ || (address & 0x0F) == 0;
      return via_.read(address & 0x0F);
    }
    if (address == kJoystick) {
      polled_ = true;
      return joystick_;
    }
    if (!cpu_.opcode_fetch()) {
      debug_.ram_access(address, false);
    }
    return peek(address);
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (address >= kViaBase && address < kViaBase + 0x10) {
      catch_up();
      debug_.port_write(address, value);
      via_.write(address & 0x0F, value);
      return;
    }
    debug_.ram_access(address, true);
    poke(address, value);
  }
  void instruction_start(std::uint16_t address) { debug_.instruction(address); }
  void interrupt_taken(std::uint16_t) { debug_.interrupt(); }

  // Without the effects that reading has.
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < ram_.size()) {
      return ram_[address];
    }
    if (address >= kRomBase) {
      return rom_[address - kRomBase];
    }
    if (address >= kVideoRamBase && address < kVideoRamBase + kVideoRamSize) {
      return video_ram_[address - kVideoRamBase];
    }
    if (address >= kViaBase && address < kViaBase + 0x10) {
      return via_.peek(address & 0x0F);
    }
    return address == kJoystick ? joystick_ : std::uint8_t{0xFF};
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address < ram_.size()) {
      ram_[address] = value;
    } else if (address >= kVideoRamBase && address < kVideoRamBase + kVideoRamSize) {
      video_ram_[address - kVideoRamBase] = value;
    }
  }

  // ---- the picture ----
  void draw_line(int line) {
    if (line >= kVisibleLines) {
      return;
    }
    std::uint32_t* out = framebuffer_.data() + static_cast<std::ptrdiff_t>(line) * kVisibleDots;
    std::fill_n(out, kVisibleDots, kBlack);
    const int picture_line = line - kTopBorder;
    if (picture_line < 0 || picture_line >= kRows * kCharacterSize) {
      return;
    }
    out += kLeftBorder;
    const std::uint8_t* codes =
        video_ram_.data() + kScreenOffset + static_cast<std::ptrdiff_t>(picture_line / kCharacterSize) * kColumns;
    const int row = picture_line % kCharacterSize;
    const bool user_characters = (via_.b.p & kUserCharacters) != 0;
    for (int column = 0; column < kColumns; ++column) {
      const std::uint8_t code = codes[column];
      const std::size_t pattern = static_cast<std::size_t>((code & 0x7F) * kCharacterSize + row);
      const bool marked = (code & kInverse) != 0;
      int bits = 0;
      if (marked && user_characters) {
        bits = video_ram_[pattern]; // above 32 characters, the screen's own codes
      } else {
        bits = marked ? ~rom_[pattern] : rom_[pattern];
      }
      for (int dot = 0; dot < kCharacterSize; ++dot) {
        *out = ((bits << dot) & 0x80) != 0 ? kWhite : kBlack;
        ++out;
      }
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"jr100"}; }

  std::vector<std::uint8_t> rom_;
  jr100::TapeLoader loader_;
  Cpu cpu_;
  devices::Via6522 via_;
  MatrixKeyboard keyboard_;
  Cassette cassette_;
  SlotBay bay_;
  devices::OneBitBeeper speaker_{"speaker"};
  devices::OneBitBeeper tape_sound_{"tape_out"};

  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, kVideoRamSize> video_ram_{};
  std::vector<std::uint32_t> framebuffer_ =
      std::vector<std::uint32_t>(static_cast<std::size_t>(kVisibleDots) * kVisibleLines, kBlack);

  bool accelerate_ = true;
  std::array<std::size_t, kJoystickLines> joystick_buttons_{};
  std::uint8_t joystick_ = 0;
  int caught_up_ = 0; // cycles of the instruction being run that the devices have had

  M6800Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain video_ram_domain_{"Video RAM", std::span<std::uint8_t>(video_ram_)};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
};

class Jr100Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"jr100",
                                "",
                                "National JR-100",
                                "National JR-100",
                                "Vitrine contributors",
                                "Matsushita's first home computer, with rubber keys and BASIC in 8K: a black and white "
                                "screen of 32x24 characters, 32 of them the user's.",
                                "National",
                                1981};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Fujitsu MB8861 (Motorola 6800), 0.89 MHz", "discrete logic, 32x24 characters",
         "beeper (MOS 6522 timer)", "16K", "cassette"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The machine sold in Japan, or the one for export with BASIC 1.1.",
                      kJapaneseModel, {{kJapaneseModel, "National JR-100"}, {kExportModel, "Panasonic JR-100U"}});
      schema.add_enum("ram", "RAM", "16K inside, and 16K more on the expansion connector.", "16",
                      {{"16", "16K"}, {"32", "32K"}});
      schema.add_bool("accelerate", "Accelerate cassette loading",
                      "The ROM takes each byte off a playing tape at once; the memory loaded is identical. Off, a tape "
                      "loads in real time.",
                      true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The speaker.", 50, 0, 100);
      schema.add_int("tape_volume", "Tape output volume", "The signal sent to the cassette recorder.", 0, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {kJapaneseRom.firmware, kJapaneseRom.label, true, {{kJapaneseRom.sha1, kRomSize, "BASIC 1.0"}}},
        {kExportRom.firmware, kExportRom.label, false, {{kExportRom.sha1, kRomSize, "BASIC 1.1"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = MatrixKeyboard::bindings(jr100::keyboard_rows());
    bindings["P1 Up"] = "Pad1 Up, Pad1 LStickUp";
    bindings["P1 Down"] = "Pad1 Down, Pad1 LStickDown";
    bindings["P1 Left"] = "Pad1 Left, Pad1 LStickLeft";
    bindings["P1 Right"] = "Pad1 Right, Pad1 LStickRight";
    bindings["P1 Fire"] = "Pad1 A";
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Jr100>(params);
  }
};

} // namespace

const emu::CoreFactory& jr100_factory() {
  static const Jr100Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
