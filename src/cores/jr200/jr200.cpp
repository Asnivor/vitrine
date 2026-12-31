// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The National JR-200 (Matsushita, 1982) and its export model, the Panasonic JR-200U: the MN1800A, a 6802, 32K of RAM,
// 16K of ROM with BASIC and eight colours. The MN1271 has the timers, the three voices, the cassette and the lines to
// the MN1544, the keyboard's own processor, which also holds the character set.
//
//   0000  RAM, 32K, four bits wide: each access takes the processor a cycle more
//   A000  BASIC
//   C000  32 characters of the user's
//   C100  the screen, 32x24 characters
//   C400  32 more of the user's
//   C500  the colours
//   C800  the MN1271
//   CA00  the border's colour; read, the colours now being shown
//   D000  the character set, in RAM
//   E000  ROM
//
// Written from Enri's circuit diagrams and notes (cmpslv3.stars.ne.jp), the JR-200U's manual, the measurements at
// kameli.net/marq, what the ROMs do and facts in MAME's driver (src/mame/matsushita/jr200.cpp, BSD-3-Clause). See
// docs/jr200.md.

#include "cores/jr200/jr200.h"

#include "common/least.h"
#include "cores/jr200/keyboard.h"
#include "cores/jr200/keyboard_processor.h"
#include "cores/jr200/tape_loader.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/m6800_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/m6801/m6801.h"
#include "devices/io/mn1271/mn1271.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/cjr/cjr.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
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
using devices::Mn1271;

constexpr const char* kJapaneseModel = "jr200";
constexpr const char* kExportModel = "jr200u";

// The crystal's 14.31818 MHz by 3/32. A line is 910 of the crystal's periods, 85 5/16 cycles.
constexpr int kClockHz = 1'342'330;
constexpr int kLineSixteenths = 1365;
constexpr int kLines = 262;
constexpr int kFrameCycles = 22'352;

constexpr int line_start(int line) { return (line * kLineSixteenths + 15) / 16; }

constexpr int kColumns = 32;
constexpr int kRows = 24;
constexpr int kCharacterSize = 8;
constexpr int kDotsPerCycle = 4; // an estimate, as the borders are
constexpr int kLeftBorder = 24;
constexpr int kTopBorder = 24;
constexpr int kVisibleDots = 304;
constexpr int kVisibleLines = 240;
constexpr int kVirtualWidth = 347; // of dots an eighth wider than high

constexpr std::size_t kRamSize = 0x8000;
constexpr std::size_t kRomSize = 0x2000;
constexpr std::size_t kPageSize = 0x800; // of the screen's memory and of the character set
constexpr std::size_t kScreen = 0x100;
constexpr std::size_t kColours = 0x500;
constexpr std::size_t kUserCharacters = 0x000; // for the codes from 20h
constexpr std::size_t kMoreUserCharacters = 0x400;

constexpr std::uint16_t kBasicBase = 0xA000;
constexpr std::uint16_t kScreenBase = 0xC000;
constexpr std::uint16_t kChipBase = 0xC800;
constexpr std::uint16_t kBorderBase = 0xCA00;
constexpr std::uint16_t kExpansionBase = 0xCC00;
constexpr std::uint16_t kCharacterBase = 0xD000;
constexpr std::uint16_t kExtraRomBase = 0xD800;
constexpr std::uint16_t kSystemBase = 0xE000;

// The colours of a character.
constexpr int kColourMask = 0x07;
constexpr int kPaperShift = 3;
constexpr std::uint8_t kUserSet = 0x40;
constexpr std::uint8_t kBlocks = 0x80;

// The MN1271's ports. Port A has the keyboard processor's byte, and the interrupt line 0 says that it is there.
constexpr int kPortDData = 0x07;
constexpr int kTimerAControl = 0x0E;
constexpr std::uint8_t kTimerARestart = 0x09;
constexpr std::uint8_t kClickGate = 0x40;       // of port B
constexpr std::uint8_t kPortBPullUps = 0xCF;    // the printer's two lines are low: there is none
constexpr std::uint8_t kSerialToOption = 0x20;  // of port D: not to the cassette
constexpr std::uint8_t kMotor = 0x40;
constexpr std::uint8_t kTapeInput = 0x80;
constexpr std::uint8_t kPortDPullUps = 0x1F;
constexpr std::size_t kKeyboardLine = 0;

constexpr const char* kBreakKey = "Key Break";
constexpr int kAcceleratedByteCycles = 100; // what a byte costs the machine when the tape is hurried

// Red, green and blue from the three bits, of which the highest is green.
constexpr std::array<std::uint32_t, 8> kPalette = {0xFF000000, 0xFF0000FF, 0xFFFF0000, 0xFFFF00FF,
                                                   0xFF00FF00, 0xFF00FFFF, 0xFFFFFF00, 0xFFFFFFFF};

struct RomPart {
  const char* firmware;
  const char* label;
  std::size_t size;
  const char* sha1;
  bool required;
};
constexpr RomPart kJapaneseBasic{"jr200.basic", "National JR-200 BASIC", kRomSize,
                                 "551823e7ca63f459eb46eb4c7a3e1e169fba2ca2", true};
constexpr RomPart kJapaneseSystem{"jr200.system", "National JR-200 system ROM", kRomSize,
                                  "5da98d4ce9cba8096d98e6f2de60baa1673406d0", true};
constexpr RomPart kExportBasic{"jr200.export_basic", "Panasonic JR-200U BASIC", kRomSize,
                               "910927b98a8338ba072173d79613422a8cb796da", false};
constexpr RomPart kExportSystem{"jr200.export_system", "Panasonic JR-200U system ROM", kRomSize,
                                "17d3fdedb4de521da7b10417407fa2b61f01a77a", false};
constexpr RomPart kCharacters{"jr200.characters", "National JR-200 characters", kPageSize,
                              "6fe890757ebc65bbde67227f9c7c490d8edd84f2", true};

std::vector<devices::TapeBlock> read_tape(std::span<const std::uint8_t> image, std::string_view /*name*/) {
  return devices::read_cjr(image);
}

// 6800 instructions of one byte take a cycle to look at the next one, which they don't use.
bool one_byte_instruction(std::uint8_t opcode) {
  return opcode < 0x20 || (opcode >= 0x30 && opcode < 0x60);
}

class Jr200 final : public MachineBase, private OnScreenKeyboard {
  using Cpu = devices::M6800<Jr200>;
  friend Cpu;

public:
  explicit Jr200(const CoreCreateParams& params)
      : MachineBase("National JR-200", kClockHz, kFrameCycles),
        export_model_(params.sync_settings.get_string("model") == kExportModel),
        basic_(load_rom(params, export_model_ ? kExportBasic : kJapaneseBasic)),
        system_(load_rom(params, export_model_ ? kExportSystem : kJapaneseSystem)),
        character_rom_(load_rom(params, kCharacters)), loader_(system_), cpu_(*this),
        keyboard_(controller_, jr200::keyboard_rows(export_model_)), cassette_({"cjr"}, read_tape, clock_, kClockHz),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    accelerate_ = params.sync_settings.get_bool("accelerate");
    slow_tape_ = params.sync_settings.get_string("tape_speed") == "600";
    break_ = keyboard_.key_index(kBreakKey);

    for (std::size_t player = 0; player < joystick_buttons_.size(); ++player) {
      for (std::size_t line = 0; line < kJoystickLines; ++line) {
        const std::string name = "P" + std::to_string(player + 1) + " " + kJoystickNames[line];
        joystick_buttons_[player][line] = controller_.add_button(name, "Joystick " + std::to_string(player + 1));
      }
    }
    cassette_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(video_ram_domain_);
    add_domain(character_domain_);
    add_domain(basic_domain_);
    add_domain(system_domain_);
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
    line_ = 0;
    keyboard_.sample(input);
    cassette_.sample(input);
    scan_keys(input);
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
    const auto volume = static_cast<int>(settings.get_int("volume"));
    for (devices::OneBitBeeper& voice : voices_) {
      voice.set_volume(volume);
    }
    click_.set_volume(volume / 2);
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("jr200", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("video_ram", std::span(video_ram_));
      archive.sync_array("characters", std::span(characters_));
      archive.sync("border", border_);
      cpu_.sync_state(archive);
      chip_.sync_state(archive);
      keyboard_processor_.sync_state(archive);
      for (devices::OneBitBeeper& voice : voices_) {
        voice.sync_state(archive);
      }
      click_.sync_state(archive);
      tape_sound_.sync_state(archive);
      cassette_.sync_state(archive);
    });
  }

private:
  static constexpr std::size_t kJoystickLines = 6;
  static constexpr std::array<const char*, kJoystickLines> kJoystickNames = {"Up", "Down", "Left", "Right", "A", "B"};
  static constexpr std::array<Mn1271::Timer, 3> kVoices = {Mn1271::kTimerC, Mn1271::kTimerD, Mn1271::kTimerF};

  [[nodiscard]] static std::vector<std::uint8_t> load_rom(const CoreCreateParams& params, const RomPart& part) {
    auto data = params.firmware ? params.firmware(part.firmware) : std::nullopt;
    if (!data || data->size() != part.size) {
      throw std::runtime_error(std::string("The National JR-200 needs its firmware (") + part.label +
                               "): see the firmware manager.");
    }
    return {data->begin(), data->end()};
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    video_ram_.fill(0);
    characters_.fill(0);
    border_ = 0;
    reset_line();
    cpu_.power_on();
  }
  // The keyboard processor starts again too: only then does it send the character set, which the ROM waits for.
  void reset_line() override {
    chip_.reset();
    chip_.set_port(Mn1271::kPortB, kPortBPullUps);
    chip_.set_port(Mn1271::kPortD, kPortDPullUps);
    keyboard_processor_.power_on(character_rom_, slow_tape_);
    cassette_.motor(false);
    connect();
    cpu_.reset();
  }

  void scan_keys(const InputFrame& input) {
    std::array<std::uint32_t, jr200::kKeyLines> lines{};
    for (std::size_t line = 0; line < lines.size(); ++line) {
      lines[line] = keyboard_.line(line);
    }
    std::array<std::uint8_t, 2> sticks{};
    for (std::size_t player = 0; player < sticks.size(); ++player) {
      for (std::size_t line = 0; line < kJoystickLines; ++line) {
        if (input.pressed(joystick_buttons_[player][line])) {
          sticks[player] = static_cast<std::uint8_t>(sticks[player] | (1u << line));
        }
      }
    }
    keyboard_processor_.scan(lines, sticks[0], sticks[1]);
    cpu_.set_nmi(keyboard_.pressed(break_));
    polled_ = true; // the keyboard processor always looks
  }

  // ---- time ----
  void step() {
    if (accelerate_ && cassette_.playing() && hurry_tape()) {
      return;
    }
    caught_up_ = 0;
    waits_ = 0;
    const int cycles = cpu_.step();
    run_devices(cycles + waits_ - caught_up_);
  }

  void run_devices(int cycles) {
    while (cycles > 0) {
      draw_lines();
      const int to_line = line_ < kLines ? line_start(line_) - frame_cycle_ : std::numeric_limits<int>::max();
      const int part = least(cycles, chip_.cycles_to_event(), keyboard_processor_.cycles_to_event(), to_line);
      chip_.run(part);
      keyboard_processor_.run(part);
      advance_clock(part);
      connect();
      cycles -= part;
    }
  }

  // Brings the devices to the instruction's last cycle, where its access to one of them is.
  void catch_up() {
    const int cycles = cpu_.instruction_cycles() - 1 + waits_ - caught_up_;
    if (cycles > 0) {
      run_devices(cycles);
      caught_up_ += cycles;
    }
  }

  // What the chips' outputs drive.
  void connect() {
    const std::uint8_t control = chip_.port(Mn1271::kPortB);
    keyboard_processor_.set_control(control);
    chip_.set_port(Mn1271::kPortA, keyboard_processor_.data());
    chip_.set_interrupt_input(kKeyboardLine, !keyboard_processor_.data_ready());

    const std::uint8_t cassette = chip_.port(Mn1271::kPortD);
    cassette_.motor((cassette & kMotor) != 0);
    const bool written = (cassette & kSerialToOption) == 0 && chip_.serial_out();
    cassette_.output(written);

    for (std::size_t voice = 0; voice < voices_.size(); ++voice) {
      voices_[voice].set_level(synth_, sound_time(), chip_.wave(kVoices[voice]));
    }
    click_.set_level(synth_, sound_time(), (control & kClickGate) != 0 && keyboard_processor_.click());
    tape_sound_.set_level(synth_, sound_time(), written);
    cpu_.set_irq(chip_.irq());
  }

  // ---- the cassette in a hurry ----
  // Where the ROM has found a byte's start bit, takes the byte off the tape at once.
  [[nodiscard]] bool hurry_tape() {
    if (!loader_.is_start_bit(cpu_.PC)) {
      return false;
    }
    std::uint8_t value = 0;
    if (!loader_.read_byte(cassette_.deck(), clock_, ram_, value)) {
      return false;
    }
    cpu_.A = value;
    cpu_.PC = loader_.byte_read();
    chip_.write(kTimerAControl, kTimerARestart); // it times the half waves
    run_devices(kAcceleratedByteCycles);
    return true;
  }

  // ---- the processor's bus ----
  void count_wait(std::uint16_t address) { waits_ += address < kRamSize ? 1 : 0; }

  [[nodiscard]] std::uint8_t read(std::uint16_t address) {
    count_wait(address);
    if (address >= kChipBase && address < kExpansionBase) {
      catch_up();
      if (address >= kBorderBase) {
        return colours_shown();
      }
      const int reg = address & 0x1F;
      if (reg == kPortDData) {
        listen_to_tape();
      }
      const std::uint8_t value = chip_.read(reg);
      cpu_.set_irq(chip_.irq());
      return value;
    }
    const std::uint8_t value = peek(address);
    if (cpu_.opcode_fetch()) {
      if (one_byte_instruction(value)) {
        count_wait(address);
      } else if (value == kJumpToSubroutine) { // measured: it looks behind its address's first byte
        count_wait(static_cast<std::uint16_t>(address + 2));
        count_wait(static_cast<std::uint16_t>((peek(static_cast<std::uint16_t>(address + 1)) << 8) |
                                              peek(static_cast<std::uint16_t>(address + 2))));
      }
    } else {
      debug_.ram_access(address, false);
    }
    return value;
  }
  void write(std::uint16_t address, std::uint8_t value) {
    count_wait(address);
    if (address >= kChipBase && address < kExpansionBase) {
      catch_up();
      debug_.port_write(address, value);
      if (address >= kBorderBase) {
        border_ = value & kColourMask;
      } else {
        chip_.write(address & 0x1F, value);
        connect();
      }
      return;
    }
    debug_.ram_access(address, true);
    poke(address, value);
  }
  void instruction_start(std::uint16_t address) { debug_.instruction(address); }
  void interrupt_taken(std::uint16_t /*vector*/) { debug_.interrupt(); }

  void listen_to_tape() {
    const bool high = cassette_.playing() && cassette_.ear();
    chip_.set_port(Mn1271::kPortD, static_cast<std::uint8_t>(kPortDPullUps | (high ? kTapeInput : 0)));
  }

  // Without the effects that reading has.
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < kRamSize) {
      return ram_[address];
    }
    if (address >= kSystemBase) {
      return system_[address - kSystemBase];
    }
    if (address >= kBasicBase && address < kScreenBase) {
      return basic_[address - kBasicBase];
    }
    if (address >= kScreenBase && address < kChipBase) {
      return video_ram_[address - kScreenBase];
    }
    if (address >= kChipBase && address < kBorderBase) {
      return chip_.peek(address & 0x1F);
    }
    if (address >= kCharacterBase && address < kExtraRomBase) {
      return characters_[address - kCharacterBase];
    }
    return 0xFF;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address < kRamSize) {
      ram_[address] = value;
    } else if (address >= kScreenBase && address < kChipBase) {
      video_ram_[address - kScreenBase] = value;
    } else if (address >= kCharacterBase && address < kExtraRomBase) {
      characters_[address - kCharacterBase] = value;
    }
  }

  // ---- the picture ----
  void draw_lines() {
    while (line_ < kLines && frame_cycle_ >= line_start(line_)) {
      if (line_ < kVisibleLines) {
        draw_line(line_);
      }
      ++line_;
    }
  }

  // The colours of the character that the picture is at, as the bus has them. In the border: nothing.
  [[nodiscard]] std::uint8_t colours_shown() const {
    const int line = std::min(frame_cycle_ * 16 / kLineSixteenths, kLines - 1);
    const int row = (line - kTopBorder) / kCharacterSize;
    const int dot = (frame_cycle_ - line_start(line)) * kDotsPerCycle - kLeftBorder;
    if (line < kTopBorder || row >= kRows || dot < 0 || dot >= kColumns * kCharacterSize) {
      return 0xFF;
    }
    return video_ram_[kColours + static_cast<std::size_t>(row * kColumns + dot / kCharacterSize)];
  }

  // The eight dots of a character in which a set bit is ink.
  [[nodiscard]] int pattern(std::uint8_t code, bool user_set, std::size_t row) const {
    constexpr int kFirst = 0x20, kSecond = 0x40, kEnd = 0x60;
    if (user_set && code >= kFirst && code < kEnd) {
      const std::size_t set = code < kSecond ? kUserCharacters : kMoreUserCharacters;
      return video_ram_[set + static_cast<std::size_t>(code & 0x1F) * kCharacterSize + row];
    }
    return characters_[static_cast<std::size_t>(code) * kCharacterSize + row];
  }

  void draw_line(int line) {
    std::uint32_t* out = framebuffer_.data() + static_cast<std::ptrdiff_t>(line) * kVisibleDots;
    std::fill_n(out, kVisibleDots, kPalette[border_]);
    const int picture_line = line - kTopBorder;
    if (picture_line < 0 || picture_line >= kRows * kCharacterSize) {
      return;
    }
    out += kLeftBorder;
    const auto first = static_cast<std::size_t>(picture_line / kCharacterSize * kColumns);
    const auto row = static_cast<std::size_t>(picture_line % kCharacterSize);
    for (std::size_t column = 0; column < kColumns; ++column) {
      const std::uint8_t code = video_ram_[kScreen + first + column];
      const std::uint8_t colours = video_ram_[kColours + first + column];
      if ((colours & kBlocks) != 0) { // four blocks, the upper two in the code's low bits
        const int blocks = row < kCharacterSize / 2 ? code : colours;
        std::fill_n(out, kCharacterSize / 2, kPalette[static_cast<std::size_t>(blocks & kColourMask)]);
        std::fill_n(out + kCharacterSize / 2, kCharacterSize / 2,
                    kPalette[static_cast<std::size_t>((blocks >> kPaperShift) & kColourMask)]);
      } else {
        const std::uint32_t ink = kPalette[colours & kColourMask];
        const std::uint32_t paper = kPalette[(colours >> kPaperShift) & kColourMask];
        const int bits = pattern(code, (colours & kUserSet) != 0, row);
        for (int dot = 0; dot < kCharacterSize; ++dot) {
          out[dot] = ((bits << dot) & 0x80) != 0 ? ink : paper;
        }
      }
      out += kCharacterSize;
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"jr200"}; }

  static constexpr std::uint8_t kJumpToSubroutine = 0xBD;

  bool export_model_;
  std::vector<std::uint8_t> basic_;
  std::vector<std::uint8_t> system_;
  std::vector<std::uint8_t> character_rom_; // inside the keyboard processor
  jr200::TapeLoader loader_;
  Cpu cpu_;
  Mn1271 chip_;
  jr200::KeyboardProcessor keyboard_processor_{kClockHz};
  MatrixKeyboard keyboard_;
  Cassette cassette_;
  SlotBay bay_;
  std::array<devices::OneBitBeeper, 3> voices_ = {devices::OneBitBeeper("voice1"), devices::OneBitBeeper("voice2"),
                                                  devices::OneBitBeeper("voice3")};
  devices::OneBitBeeper click_{"click"};
  devices::OneBitBeeper tape_sound_{"tape_out"};

  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint8_t, kPageSize> video_ram_{};
  std::array<std::uint8_t, kPageSize> characters_{};
  std::uint8_t border_ = 0;
  std::vector<std::uint32_t> framebuffer_ =
      std::vector<std::uint32_t>(static_cast<std::size_t>(kVisibleDots) * kVisibleLines, kPalette[0]);

  bool accelerate_ = true;
  bool slow_tape_ = false;
  std::size_t break_ = 0;
  std::array<std::array<std::size_t, kJoystickLines>, 2> joystick_buttons_{};
  int line_ = 0;      // the picture's next, in this frame
  int waits_ = 0;     // of the instruction being run
  int caught_up_ = 0; // cycles of it that the devices have had

  M6800Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain video_ram_domain_{"Video RAM", std::span<std::uint8_t>(video_ram_)};
  ByteSpanDomain character_domain_{"Character RAM", std::span<std::uint8_t>(characters_)};
  ByteSpanDomain basic_domain_{"BASIC ROM", std::span<std::uint8_t>(basic_), false};
  ByteSpanDomain system_domain_{"System ROM", std::span<std::uint8_t>(system_), false};
};

class Jr200Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"jr200",
                                "",
                                "National JR-200",
                                "National JR-200",
                                "Vitrine contributors",
                                "Matsushita's colour home computer, sold abroad as the Panasonic JR-200U: eight "
                                "colours, three voices, and a second processor for its rubber keys.",
                                "National",
                                1982};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Matsushita MN1800A (Motorola 6802), 1.34 MHz", "gate array, 32x24 characters, 8 colours",
         "Matsushita MN1271, 3 square waves", "32K", "cassette"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The machine sold in Japan, or the one for export without the kana key.",
                      kJapaneseModel, {{kJapaneseModel, "National JR-200"}, {kExportModel, "Panasonic JR-200U"}});
      schema.add_enum("tape_speed", "Cassette speed",
                      "The switch under the machine, for the tapes it writes. It reads both.", "2400",
                      {{"600", "600 baud"}, {"2400", "2400 baud"}});
      schema.add_bool("accelerate", "Accelerate cassette loading",
                      "The ROM takes each byte off a playing tape at once; the memory loaded is identical. The pauses "
                      "between a program's blocks still pass, as some games start themselves in one. Off, a tape loads "
                      "in real time.",
                      true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The three voices and the keys' click.", 50, 0, 100);
      schema.add_int("tape_volume", "Tape output volume", "The signal sent to the cassette recorder.", 0, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const RomPart& part : {kJapaneseBasic, kJapaneseSystem, kCharacters, kExportBasic, kExportSystem}) {
        list.push_back({part.firmware, part.label, part.required, {{part.sha1, part.size, part.label}}});
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = MatrixKeyboard::bindings(jr200::keyboard_rows(false));
    for (int player = 1; player <= 2; ++player) {
      const std::string stick = "P" + std::to_string(player) + " ";
      const std::string pad = "Pad" + std::to_string(player) + " ";
      for (const char* direction : {"Up", "Down", "Left", "Right"}) {
        bindings[stick + direction] = pad + direction + ", " + pad + "LStick" + direction;
      }
      bindings[stick + "A"] = pad + "A";
      bindings[stick + "B"] = pad + "B";
    }
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Jr200>(params);
  }
};

} // namespace

const emu::CoreFactory& jr200_factory() {
  static const Jr200Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
