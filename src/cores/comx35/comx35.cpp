// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The COMX-35 (Comx World Operations, Hong Kong, 1983): a CDP1802 with RCA's CDP1869 and CDP1870 for picture and sound,
// a CDP1871 for the keyboard, and 35K of memory.
//
//   0000-3FFF  BASIC                          C000-DFFF  the expansion card selected
//   4000-BFFF  RAM                            E000-EFFF  the expansion box's ROM, its first 2K at 1000-17FF too
//   F400-F7FF  character memory               F800-FFFF  page memory, 1K, which can only be written
//
//   OUT 1    the expansion box's slot             EF1  predisplay
//   OUT 2    the disk card                        EF2  the keyboard's repeat; before Q first goes up, NTSC
//   OUT 3-7  the video system                     EF3  the keyboard has a code
//   INP 2    the disk card, or joystick 1         EF4  cassette in, or the disk card's DRQ
//   INP 3    the keyboard                         Q    cassette out, and it starts interrupts and refresh
//   INP 4    joystick 2 and both fire buttons     INT  the end of the display
//
// The dynamic memory is refreshed by a DMA cycle after every second instruction or so: every other S1 cycle asks for
// one. It slows the CPU by a sixth, and the cassette's timing counts on it.
//
// The wiring is documented by MAME's driver (src/mame/comx/comx35.cpp and src/devices/bus/comx35, BSD-3-Clause, Curt
// Coder); the size of the page memory and the box's slots by the machine descriptions of the Emma 02 emulator. See
// docs/comx35.md.

#include "cores/comx35/comx35.h"

#include "cores/comx35/disk_card.h"
#include "cores/shared/comx_programs.h"
#include "cores/shared/cosmac_machine.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/vis_screen.h"
#include "devices/io/cdp1871/cdp1871.h"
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
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;

constexpr std::size_t kKilobyte = 1024;
constexpr std::size_t kRomSize = 16 * kKilobyte;
constexpr std::size_t kRamSize = 32 * kKilobyte;
constexpr std::size_t kPageRamSize = kKilobyte;
constexpr std::size_t kCharacterRamSize = 2 * kKilobyte;
constexpr std::size_t kBoxRomSize = 4 * kKilobyte;
constexpr std::size_t kCardSize = 8 * kKilobyte; // what a card has at C000
constexpr std::size_t kRamCardSize = 4 * kCardSize;

constexpr int kClocksPerLine = 180; // half the dots
constexpr int kDotsPerCycle = 16;
constexpr int kResetMilliseconds = 27; // 27 kohm and 1 uF

struct ModelFacts {
  const char* id;
  const char* name;
  int clock_hz;
  const devices::Cdp1869Timing& timing;
  bool ntsc;
};
constexpr std::array<ModelFacts, 2> kModels = {{
    {"comx35p", "COMX-35 (PAL)", 2'813'000, devices::kCdp1869Pal, false},
    {"comx35n", "COMX-35 (NTSC)", 2'835'000, devices::kCdp1869Ntsc, true},
}};

const ModelFacts& facts_of(const SettingsValues& sync) {
  const std::string id = std::string(sync.get_string("model"));
  for (const ModelFacts& facts : kModels) {
    if (id == facts.id) {
      return facts;
    }
  }
  throw std::runtime_error("COMX-35: no such model: " + id);
}

enum class Expansion : std::uint8_t { None, Joysticks, Box };

Expansion expansion_of(const SettingsValues& sync) {
  const std::string value = std::string(sync.get_string("expansion"));
  return value == "box" ? Expansion::Box : value == "joysticks" ? Expansion::Joysticks : Expansion::None;
}

// The box's slots, by the bit of OUT 1 that selects each: disks, the RAM card and the joystick card.
constexpr std::uint8_t kSlotDisks = 0x02;
constexpr std::uint8_t kSlotRam = 0x08;
constexpr std::uint8_t kSlotJoysticks = 0x10;
constexpr int kRamBankShift = 5;

constexpr int kKeyLines = devices::Cdp1871::kLines;
constexpr int kCursorLine = 7; // the CDP1871's D8, whose keys give 80 to 87

std::vector<MatrixRow> keyboard_rows() {
  using Key = MatrixKey;
  const auto gap = [](float width) { return Key{"", "", "", "", -1, 0, "", width}; };
  return {
      {{gap(1.0f), // RT, the reset key
        {"Key 1", "1", "!", "", 0, 1, "1"},
        {"Key 2", "2", "\"", "", 0, 2, "2"},
        {"Key 3", "3", "#", "", 0, 3, "3"},
        {"Key 4", "4", "$", "", 0, 4, "4"},
        {"Key 5", "5", "%", "", 0, 5, "5"},
        {"Key 6", "6", "&", "", 0, 6, "6"},
        {"Key 7", "7", "'", "", 0, 7, "7"},
        {"Key 8", "8", "[", "", 1, 0, "8"},
        {"Key 9", "9", "]", "", 1, 1, "9"},
        {"Key 0", "0", "\u25A0", "", 0, 0, "0"},
        {"Key <", "<", "(", "", 1, 4, "-"},
        {"Key =", "=", "^", "", 1, 5, "="},
        {"Key >", ">", ")", "", 1, 6, "]"}},
       0.0f},
      {{{"Key Esc", "ESC", "", "", kCursorLine, 1, "Escape", 1.5f, Key::kModifier},
        {"Key Q", "Q", "", "", 4, 1, "Q"},
        {"Key W", "W", "", "", 4, 7, "W"},
        {"Key E", "E", "", "", 2, 5, "E"},
        {"Key R", "R", "", "", 4, 2, "R"},
        {"Key T", "T", "", "", 4, 4, "T"},
        {"Key Y", "Y", "", "", 5, 1, "Y"},
        {"Key U", "U", "", "", 4, 5, "U"},
        {"Key I", "I", "", "", 3, 1, "I"},
        {"Key O", "O", "", "", 3, 7, "O"},
        {"Key P", "P", "", "", 4, 0, "P"},
        {"Key \\", "\\", "_", "", 1, 7, "["},
        {"Key Enter", "CR", "", "", kCursorLine, 0, "Return", 1.5f, Key::kModifier},
        gap(1.0f),
        {"Key Up", "\u2191", "", "", kCursorLine, 2, "Up"}},
       0.0f},
      {{{"Key Control", "CNTL", "", "", -1, 0, "Left Ctrl", 1.0f, Key::kShift},
        {"Key ?", "?", "", "", 2, 0, "`"},
        {"Key A", "A", "", "", 2, 1, "A"},
        {"Key S", "S", "", "", 4, 3, "S"},
        {"Key D", "D", "", "", 2, 4, "D"},
        {"Key F", "F", "", "", 2, 6, "F"},
        {"Key G", "G", "", "", 2, 7, "G"},
        {"Key H", "H", "", "", 3, 0, "H"},
        {"Key J", "J", "", "", 3, 2, "J"},
        {"Key K", "K", "", "", 3, 3, "K"},
        {"Key L", "L", "", "", 3, 4, "L"},
        {"Key +", "+", "", "", 5, 3, ";"},
        {"Key -", "-", "", "", 5, 4, "'"},
        {"Key *", "*", "", "", 5, 5, "\\"},
        gap(0.5f),
        {"Key Left", "\u2190", "", "", kCursorLine, 4, "Left"},
        {"Key Right", "\u2192", "", "", kCursorLine, 3, "Right"}},
       0.0f},
      {{{"Key Del", "DEL", "", "", kCursorLine, 6, "Backspace", 1.0f, Key::kModifier},
        {"Key Shift", "SHIFT", "", "", -1, 0, "Left Shift, Right Shift", 1.5f, Key::kShift},
        {"Key Z", "Z", "", "", 5, 2, "Z"},
        {"Key X", "X", "", "", 5, 0, "X"},
        {"Key C", "C", "", "", 2, 3, "C"},
        {"Key V", "V", "", "", 4, 6, "V"},
        {"Key B", "B", "", "", 2, 2, "B"},
        {"Key N", "N", "", "", 3, 6, "N"},
        {"Key M", "M", "", "", 3, 5, "M"},
        {"Key ,", ",", ";", "", 1, 3, ","},
        {"Key .", ".", ":", "", 1, 2, "."},
        {"Key /", "/", "", "", 5, 6, "/"},
        {"Key Shift", "SHIFT", "", "", -1, 0, "", 1.5f, Key::kShift},
        gap(1.0f),
        {"Key Down", "\u2193", "", "", kCursorLine, 5, "Down"}},
       0.0f},
      {{{"Key Space", "", "", "", 5, 7, "Space", 7.0f}}, 3.5f},
  };
}

// The drive light: the disks' while they turn, else the tape's.
class ComxLight final : public DriveLight {
public:
  ComxLight(const DriveLight& tape, const std::optional<ComxDiskCard>& disks) : tape_(tape), disks_(disks) {}
  [[nodiscard]] bool light_on() const override { return disk_on() || tape_.light_on(); }
  [[nodiscard]] std::string light_label() const override { return disk_on() ? "Disk" : tape_.light_label(); }

private:
  [[nodiscard]] bool disk_on() const { return disks_ && disks_->busy(); }

  const DriveLight& tape_;
  const std::optional<ComxDiskCard>& disks_;
};

class Comx35 final : public CosmacMachine<Comx35>, private OnScreenKeyboard {
public:
  explicit Comx35(const CoreCreateParams& params)
      : CosmacMachine(*this, facts_of(params.sync_settings).name, facts_of(params.sync_settings).clock_hz,
                      facts_of(params.sync_settings).timing.lines * kClocksPerLine, {}, no_other_tapes),
        facts_(facts_of(params.sync_settings)), expansion_(expansion_of(params.sync_settings)),
        keyboard_(controller_, keyboard_rows()), shift_key_(keyboard_.key_index("Key Shift")),
        control_key_(keyboard_.key_index("Key Control")), vis_(memories_, facts_.timing) {
    accelerate_ = params.sync_settings.get_bool("accelerate");
    load_firmware(params);
    if (expansion_ != Expansion::None) {
      add_joysticks();
    }
    cassette_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));
    bay_.attach(program_slot_);
    if (expansion_ == Expansion::Box) {
      disks_.emplace(clock_hz_);
      disks_->attach(bay_);
      ram_card_.resize(kRamCardSize);
      ram_card_domain_.rebind(ram_card_);
    }

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(page_domain_);
    add_domain(character_domain_);
    if (disks_) {
      add_domain(ram_card_domain_);
      offer<DriveActivity>(*disks_);
      offer<DiskInfo>(*disks_);
    }
    add_domain(rom_domain_);
    offer<DriveLight>(light_);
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
    for (int line = 0; line < kKeyLines; ++line) {
      const auto index = static_cast<std::size_t>(line);
      key_lines_[index] = static_cast<std::uint8_t>(keyboard_.line(index));
    }
    encoder_.set_shift(keyboard_.pressed(shift_key_));
    encoder_.set_control(keyboard_.pressed(control_key_));
    sample_joysticks(input);
    begin_frame(input);
    cassette_.sample(input);
    if (reset_held_) {
      hold_reset();
    }
    while (clock_ < reset_ends_ && frame_cycle_ < frame_cycles_) {
      cpu_.cycle();
      advance_clock(kClocksPerCycle);
    }
    if (clock_ >= reset_ends_) {
      cpu_.set_mode(devices::Cdp1802Mode::Run);
      run_cpu();
    }
    if (disks_) {
      disks_->catch_up(clock_);
    }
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
    archive.section("comx35", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("page_ram", std::span(memories_.page_ram));
      archive.sync_array("character_ram", std::span(memories_.character_ram));
      archive.sync("start_up", start_up_);
      archive.sync("refresh_phase", refresh_phase_);
      archive.sync("refresh_request", refresh_request_);
      archive.sync("display_interrupt", display_interrupt_);
      archive.sync("reset_ends", reset_ends_);
      archive.sync("slots", slots_);
      vis_.sync_state(archive);
      sound_.sync_state(archive);
      encoder_.sync_state(archive);
      tape_sound_.sync_state(archive);
      program_slot_.sync_state(archive);
      programs_.sync_state(archive);
      if (disks_) {
        archive.sync_array("ram_card", std::span(ram_card_));
        disks_->sync_state(archive);
      }
    });
  }

  // ---- what CosmacMachine calls ----
  static constexpr int kTapeFlag = 3;

  void bus_cycle(devices::Cdp1802State state) {
    const bool displaying = vis_.predisplay();
    vis_.advance(kDotsPerCycle);
    if (displaying && !vis_.predisplay()) {
      display_interrupt_ = !start_up_;
    }
    encoder_.clock(key_lines_);
    switch (state) {
    case devices::Cdp1802State::Execute:
      refresh_phase_ = !refresh_phase_;
      if (!refresh_phase_ && !start_up_) {
        refresh_request_ = true;
      }
      break;
    case devices::Cdp1802State::Dma:
      refresh_request_ = false;
      break;
    case devices::Cdp1802State::Interrupt:
      display_interrupt_ = false;
      break;
    default:
      break;
    }
  }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (disks_) {
      if (const auto value = box_memory(address)) {
        return *value;
      }
    }
    if (address < kRamStart) {
      return rom_[address];
    }
    if (address < kCardStart) {
      return ram_[address - kRamStart];
    }
    if (address >= kPageStart) {
      return memories_.page_ram[page_index(address)];
    }
    return address >= kCharacterStart ? memories_.character_ram[character_index(address)] : 0xFF;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address >= kRamStart && address < kCardStart) {
      ram_[address - kRamStart] = value;
    } else if (address >= kPageStart) {
      memories_.page_ram[page_index(address)] = value;
    } else if (address >= kCharacterStart) {
      memories_.character_ram[character_index(address)] = value;
    } else if (ram_card_at(address)) {
      ram_card_[ram_card_index(address)] = value;
    }
  }
  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) const {
    const bool hidden = address >= kPageStart || (address >= kCharacterStart && vis_.predisplay());
    return hidden ? 0xFF : peek(address);
  }
  void write_memory(std::uint16_t address, std::uint8_t value) {
    if (address < kCharacterStart || !vis_.predisplay()) {
      poke(address, value);
    }
  }

  std::uint8_t read_port(int port) {
    constexpr int kKeyboardPort = 3;
    if (port == kKeyboardPort) {
      polled_ = true;
      return encoder_.read();
    }
    if (port == 2 && disks_ && (slots_ & kSlotDisks) != 0) {
      return disks_->read(cpu_.Q, clock_);
    }
    const bool joysticks = expansion_ == Expansion::Joysticks || (disks_ && (slots_ & kSlotJoysticks) != 0);
    if (joysticks && (port == 2 || port == 4)) {
      polled_ = true;
      return joysticks_[port == 2 ? 0 : 1];
    }
    return 0xFF;
  }
  void write_port(int port, std::uint8_t value) {
    const std::uint16_t address = cpu_.R[cpu_.X]; // what is on the address bus
    switch (port) {
    case 1:
      if ((value & 1) == 0) {
        slots_ = value;
      }
      break;
    case 2:
      if (disks_ && (slots_ & kSlotDisks) != 0) {
        disks_->write(value, cpu_.Q, clock_);
      }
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
  [[nodiscard]] bool interrupt_request() const { return display_interrupt_; }

  [[nodiscard]] bool read_flag(int line) {
    switch (line) {
    case 0:
      return vis_.predisplay();
    case 1:
      return start_up_ ? facts_.ntsc : encoder_.repeat();
    case 2:
      polled_ = true;
      return encoder_.data_available();
    default:
      return (disks_ && (slots_ & kSlotDisks) != 0 && disks_->flag_low(clock_)) ||
             (cassette_.playing() && cassette_.ear());
    }
  }

  void q_changed(bool level) {
    if (level) {
      start_up_ = false;
    }
    cassette_.output(level);
    tape_sound_.set_level(synth_, sound_time(), level);
  }

private:
  static constexpr std::uint16_t kRamStart = 0x4000;
  static constexpr std::uint16_t kCardStart = 0xC000;
  static constexpr std::uint16_t kBoxRomStart = 0xE000;
  static constexpr std::uint16_t kBoxRomEnd = 0xF000;
  static constexpr std::uint16_t kCharacterStart = 0xF400;
  static constexpr std::uint16_t kPageStart = 0xF800;
  static constexpr std::uint16_t kPageOffset = 0x7FF;
  static constexpr std::uint16_t kCharacterOffset = 0x3FF;
  static constexpr std::uint8_t kCodeBits = 0x7F; // bit 7 is the character's colour

  // The video system's memories, and how it reads them.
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
      return (static_cast<std::size_t>(code & kCodeBits) << 4) | static_cast<std::size_t>(line);
    }
  };

  static std::vector<devices::TapeBlock> no_other_tapes(std::span<const std::uint8_t> /*image*/,
                                                        std::string_view /*name*/) {
    throw devices::TapeFormatError("The COMX-35 takes tapes as WAV or CSW recordings.");
  }

  void load_firmware(const CoreCreateParams& params) {
    const auto load = [&](const char* id, std::span<std::uint8_t> to) {
      const auto rom = params.firmware ? params.firmware(id) : std::nullopt;
      if (!rom || rom->size() != to.size()) {
        throw std::runtime_error(std::string("The COMX-35 needs its firmware (") + id + "): see the firmware manager.");
      }
      std::copy(rom->begin(), rom->end(), to.begin());
    };
    load(std::string(params.sync_settings.get_string("basic")) == "1.00" ? "comx35-1.00.rom" : "comx35-1.01.rom", rom_);
    if (expansion_ == Expansion::Box) {
      load("comx35-box.rom", box_rom_);
      load("comx35-dos.rom", disk_rom_);
    }
  }

  void add_joysticks() {
    constexpr std::array<const char*, 5> kControls = {"Up", "Down", "Left", "Right", "Fire"};
    for (std::size_t player = 0; player < joystick_buttons_.size(); ++player) {
      for (std::size_t control = 0; control < kControls.size(); ++control) {
        const std::string prefix = "P" + std::to_string(player + 1) + " ";
        joystick_buttons_[player][control] =
            controller_.add_button(prefix + kControls[control], "Joystick " + std::to_string(player + 1));
      }
    }
  }
  void sample_joysticks(const InputFrame& input) {
    joysticks_ = {};
    if (expansion_ == Expansion::None) {
      return;
    }
    constexpr std::size_t kDirections = 4;
    for (std::size_t player = 0; player < joystick_buttons_.size(); ++player) {
      for (std::size_t control = 0; control < kDirections; ++control) {
        if (input.pressed(joystick_buttons_[player][control])) {
          joysticks_[player] = static_cast<std::uint8_t>(joysticks_[player] | (1u << control));
        }
      }
      if (input.pressed(joystick_buttons_[player][kDirections])) {
        joysticks_[1] = static_cast<std::uint8_t>(joysticks_[1] | (0x10u << player));
      }
    }
  }

  // ---- memory ----
  [[nodiscard]] std::size_t page_index(std::uint16_t address) const {
    return vis_.page_access(static_cast<std::uint16_t>(address & kPageOffset)) % kPageRamSize;
  }
  [[nodiscard]] std::size_t character_index(std::uint16_t address) const {
    const auto offset = static_cast<std::uint16_t>(address & kCharacterOffset);
    const std::uint8_t code = memories_.page(vis_.character_access(offset));
    return Memories::index(code, vis_.character_access_line(offset));
  }
  [[nodiscard]] bool ram_card_at(std::uint16_t address) const {
    return disks_ && (slots_ & kSlotRam) != 0 && address >= kCardStart && address < kBoxRomStart;
  }
  [[nodiscard]] std::size_t ram_card_index(std::uint16_t address) const {
    return static_cast<std::size_t>(slots_ >> kRamBankShift) % (kRamCardSize / kCardSize) * kCardSize +
           address % kCardSize;
  }
  // What the expansion box answers.
  [[nodiscard]] std::optional<std::uint8_t> box_memory(std::uint16_t address) const {
    constexpr std::uint16_t kPatchStart = 0x0DD0; // sixteen bytes of BASIC that the disk card's ROM replaces
    constexpr std::uint16_t kPatchEnd = 0x0DE0;
    constexpr std::uint16_t kLowStart = 0x1000;
    constexpr std::uint16_t kLowEnd = 0x1800;
    if ((address >= kLowStart && address < kLowEnd) || (address >= kBoxRomStart && address < kBoxRomEnd)) {
      return box_rom_[address % kBoxRomSize];
    }
    const bool card = address >= kCardStart && address < kBoxRomStart;
    if ((slots_ & kSlotDisks) != 0 && (card || (address >= kPatchStart && address < kPatchEnd))) {
      return disk_rom_[address % kCardSize];
    }
    if (ram_card_at(address)) {
      return ram_card_[ram_card_index(address)];
    }
    return std::nullopt;
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0); // the disk system goes wrong with anything else in it
    memories_.page_ram.fill(0);
    memories_.character_ram.fill(0);
    std::fill(ram_card_.begin(), ram_card_.end(), std::uint8_t{0});
    vis_.reset();
    cpu_.power_on();
    programs_.power_on();
    reset_line();
  }
  void reset_line() override {
    start_up_ = true;
    refresh_request_ = false;
    refresh_phase_ = false;
    display_interrupt_ = true;
    slots_ = 0;
    if (disks_) {
      disks_->reset(clock_);
    }
    hold_reset();
  }
  void hold_reset() {
    constexpr int kThousand = 1000;
    cpu_.set_mode(devices::Cdp1802Mode::Reset);
    reset_ends_ = clock_ + std::int64_t{clock_hz_} * kResetMilliseconds / kThousand;
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"comx35"}; }

  const ModelFacts& facts_;
  const Expansion expansion_;
  std::array<std::uint8_t, kRomSize> rom_{};
  std::array<std::uint8_t, kBoxRomSize> box_rom_{};
  std::array<std::uint8_t, kCardSize> disk_rom_{};
  std::array<std::uint8_t, kRamSize> ram_{};
  std::vector<std::uint8_t> ram_card_;
  Memories memories_;
  MatrixKeyboard keyboard_;
  std::size_t shift_key_;
  std::size_t control_key_;
  devices::Cdp1869<Memories> vis_;
  devices::Cdp1869Sound sound_;
  devices::Cdp1871 encoder_;
  devices::OneBitBeeper tape_sound_{"tape_out"};
  VisScreen screen_;
  std::optional<ComxDiskCard> disks_;
  ComxLight light_{cassette_, disks_};

  bool start_up_ = true; // Q has not been high since the reset
  bool refresh_phase_ = false;
  bool refresh_request_ = false;
  bool display_interrupt_ = true;
  std::int64_t reset_ends_ = 0;
  std::uint8_t slots_ = 0; // OUT 1

  std::array<std::uint8_t, devices::Cdp1871::kLines> key_lines_{};
  std::array<std::array<std::size_t, 5>, 2> joystick_buttons_{};
  std::array<std::uint8_t, 2> joysticks_{};

  ComxPrograms programs_{devices::kComxFormat, kCardStart};
  ImageSlot program_slot_{
      {"program", "Program", {"comx", "hex"}, false},
      [this](std::span<const std::uint8_t> image, const std::string& /*name*/) { programs_.check(image); },
      [this](std::span<const std::uint8_t> image, const std::string& /*name*/, bool restored) {
        programs_.insert(image, restored);
      }};
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain page_domain_{"Page RAM", std::span(memories_.page_ram)};
  ByteSpanDomain character_domain_{"Character RAM", std::span(memories_.character_ram)};
  ByteSpanDomain ram_card_domain_{"RAM card", {}};
  ByteSpanDomain rom_domain_{"ROM", std::span(rom_), false};
};

class Comx35Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    auto list = model_presets(sync_schema(), "model", "");
    list.push_back({"comx35p-box",
                    "COMX-35 with the expansion box",
                    "Two disk drives, a 32K RAM card and the joystick card.",
                    {{"model", std::string("comx35p")}, {"expansion", std::string("box")}}});
    return list;
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"comx35",
                                "",
                                "COMX-35",
                                "COMX-35",
                                "Vitrine contributors",
                                "A Hong Kong home computer with RCA's CDP1802 and colour video system, BASIC and a "
                                "joystick beside the keys.",
                                "Comx World Operations",
                                1983};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr const char* kVideo = "RCA CDP1869 and CDP1870, 40x24 redefinable characters in eight colours";
    static constexpr const char* kSound = "RCA CDP1869, a tone and noise";
    static constexpr const char* kMedia = "cassette, 5.25\" disk";
    static constexpr emu::ModelParts kParts[] = {
        {"comx35p", "RCA CDP1802, 2.81 MHz", kVideo, kSound, "35K", kMedia},
        {"comx35n", "RCA CDP1802, 2.84 MHz", kVideo, kSound, "35K", kMedia},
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
      schema.add_enum("model", "Model", "", "comx35p", std::move(models));
      schema.add_enum("basic", "BASIC", "The version of the ROM.", "1.01", {{"1.00", "V1.00"}, {"1.01", "V1.01"}});
      schema.add_enum("expansion", "Expansion",
                      "What is in the socket at the back. The box holds the floppy disk card, a 32K RAM card and the "
                      "joystick card.",
                      "none",
                      {{"none", "None"}, {"joysticks", "Joystick card"}, {"box", "Expansion box, two disk drives"}});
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
        {"comx35-1.01.rom",
         "COMX-35 BASIC V1.01",
         true,
         {{"799646810510d8236fbfafaff7a73d5170990f16", kRomSize, "COMX BASIC V1.01"}}},
        {"comx35-1.00.rom",
         "COMX-35 BASIC V1.00",
         false,
         {{"062328361629019ceed9375afac18e2b7849ce47", kRomSize, "COMX BASIC V1.00"}}},
        {"comx35-box.rom",
         "Expansion box",
         false,
         {{"3f9a3d9940b36d4fee5eca9f1359c99d7ed545b9", kBoxRomSize, "COMX expansion box"}}},
        {"comx35-dos.rom",
         "Floppy disk card, DOS V1.2",
         false,
         {{"290e19bdc89e3c8059e63d5ae3cca4daa194e1fe", kCardSize, "COMX DOS V1.2"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = MatrixKeyboard::bindings(keyboard_rows());
    bindings.insert({{"P1 Up", "Pad1 DPad Up"},
                     {"P1 Down", "Pad1 DPad Down"},
                     {"P1 Left", "Pad1 DPad Left"},
                     {"P1 Right", "Pad1 DPad Right"},
                     {"P1 Fire", "Pad1 A"},
                     {"P2 Up", "Pad2 DPad Up"},
                     {"P2 Down", "Pad2 DPad Down"},
                     {"P2 Left", "Pad2 DPad Left"},
                     {"P2 Right", "Pad2 DPad Right"},
                     {"P2 Fire", "Pad2 A"}});
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Comx35>(params);
  }
};

} // namespace

const emu::CoreFactory& comx35_factory() {
  static const Comx35Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
