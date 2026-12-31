// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The PK-01 Lviv (ПК-01 «Львів»), designed at the Lviv Polytechnic in 1986 and made there from 1987: an 8080
// (KR580VM80A) with BASIC in 16K of ROM, 48K of RAM and a 256x256 picture of four colours in 16K of its own, which the
// CPU sees only while a page bit is low.
//
//   page bit high                 page bit low
//   &0000  RAM, 48K               &0000  the RAM of &8000 again
//                                 &4000  the picture
//                                 &8000  RAM
//   &C000  ROM                    &C000  ROM
//
// The CPU and the picture share the memories in turns: a RAM access waits for the CPU's turn, so programs in RAM run
// at two thirds of the speed of those in ROM.
//
// The wiring is documented by MAME's Lviv driver (src/mame/ussr/lviv.cpp, BSD-3-Clause, Krzysztof Strzecha); the CPU's
// clock and the lengths of its waits were measured by Emu80's author (GPL-3.0-or-later, Viktor Pykhonin). See
// docs/lviv.md.

#include "cores/lviv/lviv.h"

#include "cores/lviv/keyboard.h"
#include "cores/lviv/lvt.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/i8080_debug.h"
#include "cores/shared/i8080_tape_skip.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/parallel_printer.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/i8080/i8080.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;

// Everything runs from one 20 MHz crystal: the CPU takes a ninth of it, a dot of the picture a quarter.
constexpr int kClockHz = 20'000'000;
constexpr int kCpuDivider = 9;
constexpr int kDotDivider = 4;
constexpr int kLineDots = 320;
constexpr int kLineClocks = kLineDots * kDotDivider;
constexpr int kLines = 320;
constexpr int kFrameClocks = kLineClocks * kLines;
constexpr int kPictureDots = 256;
constexpr int kPictureLines = 256;
constexpr int kCellDots = 4;
constexpr int kCellClocks = kCellDots * kDotDivider;
// What a television shows of it: 52 us of the line and 288 lines.
constexpr int kVisibleDots = 260;
constexpr int kVisibleLines = 288;
constexpr int kLeftBorder = (kVisibleDots - kPictureDots) / 2;
constexpr int kTopBorder = (kVisibleLines - kPictureLines) / 2;
constexpr int kVirtualWidth = 384; // 52 us in the square pixels of a 7.375 MHz PAL line

constexpr std::size_t kPageSize = 0x4000;
constexpr std::uint16_t kPicturePage = 0x4000;
constexpr std::uint16_t kUpperRam = 0x8000;
constexpr std::uint16_t kRomBase = 0xC000;
constexpr std::size_t kRamSize = 0xC000;

// The first PPI's lines.
constexpr std::uint8_t kPaletteBits = 0x7F;
constexpr std::uint8_t kSoundOn = 0x80; // port B
constexpr std::uint8_t kTapeOut = 0x01; // port C, and the speaker
constexpr std::uint8_t kRamPage = 0x02;
constexpr std::uint8_t kTapeIn = 0x10;
constexpr std::uint8_t kPrinterBusy = 0x40;
constexpr std::uint8_t kJoystick = 0x80;

// The loader's delays between a bit's edges are under a millisecond.
constexpr std::int64_t kLoaderWindow = kClockHz / 50;

constexpr const char* kDefaultModel = "pk-01";

struct RomVersion {
  const char* id;    // the setting's value
  const char* model; // the model it is for
  const char* label;
  const char* firmware;
  const char* sha1;
};
constexpr std::array<RomVersion, 3> kRomVersions = {{
    {"1", "pk-01", "Production, first version", "lviv.rom", "74e067493b2b7d9ab17333202009a1a4f5e460fd"},
    {"2", "pk-01", "Production, second version", "lviv.rom2", "b225f3542b029d767b7db9dce562e8a3f77f92a2"},
    {"p", "prototype", "Prototype", "lviv.prototype", "c7dc2bdb02400e6b5cdcc50040eb06f506a7ed84"},
}};

const RomVersion& rom_version(std::string_view model, std::string_view id) {
  const RomVersion* first = nullptr;
  for (const RomVersion& version : kRomVersions) {
    if (version.model == model) {
      if (version.id == id) {
        return version;
      }
      first = first == nullptr ? &version : first;
    }
  }
  if (first == nullptr) {
    throw std::runtime_error("PK-01 Lviv: no such model: " + std::string(model));
  }
  return *first;
}

// The four colours of a palette register, by the gates between it and the television.
std::array<std::uint32_t, 4> palette_of(std::uint8_t value) {
  const auto bit = [&](int number) { return ((value >> number) & 1) != 0; };
  const auto colour = [](bool red, bool green, bool blue) {
    return 0xFF000000u | (red ? 0xFF0000u : 0) | (green ? 0x00FF00u : 0) | (blue ? 0x0000FFu : 0);
  };
  return {colour(bit(3) == bit(4), bit(5), bit(2) == bit(6)), colour(bit(0) == bit(4), bit(5), !bit(6)),
          colour(bit(4), !bit(5), bit(6)), colour(!bit(4), bit(1) == bit(5), bit(6))};
}

std::vector<devices::TapeBlock> read_tape(std::span<const std::uint8_t> image, std::string_view /*name*/) {
  std::vector<devices::TapeBlock> blocks;
  for (const auto& recording : lviv::read_lvt(image)) {
    std::ranges::move(lviv::tape_blocks(recording), std::back_inserter(blocks));
  }
  return blocks;
}

class Lviv;

struct Link {
  Lviv* machine_;
  std::uint8_t fetch(std::uint16_t address);
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t input(std::uint8_t port);
  void output(std::uint8_t port, std::uint8_t value);
  void instruction_start(std::uint16_t pc, bool interrupt);
};
using Cpu = devices::I8080<Link>;

class Lviv final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit Lviv(const CoreCreateParams& params)
      : MachineBase("PK-01 Lviv", kClockHz, kFrameClocks), link_{this}, cpu_(link_), system_ppi_(system_lines_),
        keyboard_ppi_(keyboard_lines_), keyboard_(controller_),
        cassette_({"lvt", "lvr", "lv0", "lv1", "lv2", "lv3", "lv4", "lv5"}, read_tape, clock_, kClockHz),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    load_rom(params, rom_version(sync.get_string("model"), sync.get_string("rom")));
    accelerate_ = sync.get_bool("accelerate");
    if (sync.get_bool("joystick")) {
      constexpr std::array<const char*, 5> kNames = {"P1 Right", "P1 Up", "P1 Left", "P1 Down", "P1 Fire"};
      for (const char* name : kNames) {
        joystick_buttons_.push_back(controller_.add_button(name, "Joystick"));
      }
    }
    cassette_.merge_with(lviv::join_parts);
    cassette_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));
    offer<Printer>(printer_);

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(picture_domain_);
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
    printer_.begin_frame();
    keyboard_.sample(input);
    cassette_.sample(input);
    joystick_ = 0;
    for (std::size_t index = 0; index < joystick_buttons_.size(); ++index) {
      joystick_ |= input.pressed(joystick_buttons_[index]) ? 1 << index : 0;
    }
    next_cell_ = 0;
    while (frame_cycle_ < kFrameClocks) {
      waits_ = 0;
      const int states = reset_held_ ? kCellClocks : static_cast<int>(cpu_.step());
      advance_clock((states + waits_) * kCpuDivider);
    }
    draw_until(kFrameClocks);
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {framebuffer_.data(), kVisibleDots, kVisibleLines, kVisibleDots, kVirtualWidth, kVisibleLines, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    beeper_.set_volume(static_cast<int>(settings.get_int("volume")));
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("lviv", 2, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("picture", std::span(picture_));
      archive.sync("starting", starting_);
      cpu_.sync_state(archive);
      system_ppi_.sync_state(archive);
      keyboard_ppi_.sync_state(archive);
      beeper_.sync_state(archive);
      tape_sound_.sync_state(archive);
      cassette_.sync_state(archive);
      tape_skip_.sync_state(archive);
      if (archive.section_version() >= 2) {
        printer_.sync_state(archive);
      }
      palette_ = palette_of(port_b_output() & kPaletteBits);
    });
  }

private:
  // The two PPIs' wiring.
  struct SystemLines {
    Lviv& machine;
    void ppi_port_a_output(int value) { machine.printer_.data(static_cast<std::uint8_t>(value)); }
    void ppi_port_b_output(int /*value*/) {}
    void ppi_port_c_output(int /*latch*/, bool /*lower_out*/, bool /*upper_out*/) {}
    [[nodiscard]] int ppi_port_a_input() { return 0xFF; }
    [[nodiscard]] int ppi_port_b_input() { return 0xFF; }
    [[nodiscard]] int ppi_port_c_pins() { return machine.system_pins(); }
  };
  struct KeyboardLines {
    Lviv& machine;
    void ppi_port_a_output(int /*value*/) {}
    void ppi_port_c_output(int /*latch*/, bool /*lower_out*/, bool /*upper_out*/) {}
    [[nodiscard]] int ppi_port_a_input() { return 0xFF; }
    [[nodiscard]] int ppi_port_b_input() { return machine.main_keys(); }
    [[nodiscard]] int ppi_port_c_pins() { return machine.function_keys(); }
  };

  void load_rom(const CoreCreateParams& params, const RomVersion& version) {
    const auto data = params.firmware ? params.firmware(version.firmware) : std::nullopt;
    if (!data || data->size() != rom_.size()) {
      throw std::runtime_error(std::string("The PK-01 Lviv needs its firmware (") + version.firmware +
                               "): see the firmware manager.");
    }
    std::copy(data->begin(), data->end(), rom_.begin());
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    picture_.fill(0);
    reset_line();
  }
  void reset_line() override {
    starting_ = true;
    system_ppi_.reset();
    keyboard_ppi_.reset();
    cpu_.reset();
    ports_changed();
  }

  // ---- memory ----
  [[nodiscard]] bool ram_paged() const { return (port_c_output() & kRamPage) != 0; }
  [[nodiscard]] std::uint8_t port_b_output() const {
    return static_cast<std::uint8_t>(system_ppi_.dir_b_input() ? 0xFF : system_ppi_.port_b_latch());
  }
  [[nodiscard]] std::uint8_t port_c_output() const {
    // an input floats high
    return static_cast<std::uint8_t>(system_ppi_.port_c_latch() | (system_ppi_.dir_cl_input() ? 0x0F : 0));
  }

  // The memory behind an address below the ROM.
  [[nodiscard]] std::uint8_t& ram_at(std::uint16_t address) {
    if (address >= kUpperRam || ram_paged()) {
      return ram_[address];
    }
    return address >= kPicturePage ? picture_[address - kPicturePage] : ram_[kUpperRam + address];
  }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) {
    return starting_ || address >= kRomBase ? rom_[address % kPageSize] : ram_at(address);
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (!starting_ && address < kRomBase) {
      ram_at(address) = value;
    }
  }

  // A RAM access at this T-state of the instruction waits for the CPU's turn. Turns come every 16 clocks, and the
  // memory's answer 10 to 25 clocks after the CPU asked; the CPU, which looks every ninth clock, loses two or three
  // states to a read. A write is later in its cycle and loses up to four.
  void wait_for_ram(bool write) {
    constexpr int kTurn = 16;
    constexpr int kFastestAnswer = 10;
    constexpr int kReadLimit = 20;
    constexpr int kWriteDelay = 7;
    const auto phase = static_cast<int>((clock_ + std::int64_t{state_ + waits_} * kCpuDivider) % kTurn);
    const int answer = kFastestAnswer + (kTurn - phase) % kTurn + (write ? kWriteDelay : 0);
    waits_ += 2 + (answer > kReadLimit ? 1 : 0) + (answer > kReadLimit + kCpuDivider ? 1 : 0);
  }
  // Each access of an instruction, in order: the opcode's takes four states and the others three.
  void access(std::uint16_t address, bool write) {
    if (!starting_ && address < kRomBase) {
      wait_for_ram(write);
    }
    state_ += state_ == 0 ? 4 : 3;
  }

  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) {
    access(address, false);
    return peek(address);
  }
  void write_memory(std::uint16_t address, std::uint8_t value) {
    if (address >= kPicturePage && address < kUpperRam && !ram_paged()) {
      draw_until(frame_cycle_ + state_ * kCpuDivider);
    }
    access(address, true);
    poke(address, value);
  }

  // ---- ports: only A4 and the two lowest address lines choose one ----
  [[nodiscard]] std::uint8_t read_port(std::uint8_t port) {
    ++waits_;
    const int reg = port & 3;
    switch ((port >> 4) & 3) {
    case 0:
      return static_cast<std::uint8_t>(system_ppi_.read(reg));
    case 1:
      return static_cast<std::uint8_t>(keyboard_ppi_.read(reg));
    default:
      return 0xFF; // the extension slot
    }
  }
  void write_port(std::uint8_t port, std::uint8_t value) {
    ++waits_;
    debug_.port_write(port, value);
    if (starting_) {
      // the first write to any port ends the start-up map, in which the ROM answers everywhere, and does no more
      starting_ = false;
      return;
    }
    const int reg = port & 3;
    switch ((port >> 4) & 3) {
    case 0:
      draw_until(frame_cycle_);
      system_ppi_.write(reg, value);
      ports_changed();
      break;
    case 1:
      keyboard_ppi_.write(reg, value);
      break;
    default:
      break;
    }
  }

  void ports_changed() {
    const std::uint8_t port_b = port_b_output();
    const bool output = (port_c_output() & kTapeOut) != 0;
    printer_.strobe((port_c_output() & 0x04) != 0); // MAME's PPI port C bit 2: SC/strobe
    palette_ = palette_of(port_b & kPaletteBits);
    cassette_.output(output);
    beeper_.set_level(synth_, sound_time(), output || (port_b & kSoundOn) == 0);
    tape_sound_.set_level(synth_, sound_time(), output);
  }

  [[nodiscard]] int system_pins() {
    if (accelerate_ && cassette_.playing()) {
      tape_skip_.at_read(cpu_, cassette_.deck(), clock_);
    }
    const bool tape = cassette_.playing() && cassette_.ear();
    // The stick's contacts join port A's lines, through diodes, to one wire with a pull-up: a line driven low pulls it
    // down where its contact is closed. (Storm shows the circuit before it starts.)
    const bool stick = !joystick_buttons_.empty() && (~system_ppi_.port_a_bus() & joystick_) == 0;
    return 0x0F | (tape ? kTapeIn : 0) | kPrinterBusy | (stick ? kJoystick : 0);
  }
  [[nodiscard]] int main_keys() {
    polled_ = true;
    return keyboard_.main_inputs(static_cast<std::uint8_t>(keyboard_ppi_.port_a_bus()));
  }
  [[nodiscard]] int function_keys() {
    polled_ = true;
    const int driven = keyboard_ppi_.dir_cl_input() ? 0x0F : keyboard_ppi_.port_c_latch() & 0x0F;
    return (keyboard_.function_inputs(static_cast<std::uint8_t>(driven)) << 4) | driven;
  }

  // ---- the picture ----
  // Draws every byte of four dots that begins before `clock`.
  void draw_until(int clock) {
    constexpr int kCellsPerLine = kLineClocks / kCellClocks;
    constexpr int kColumns = kPictureDots / kCellDots;
    const int end = std::min(clock, kPictureLines * kLineClocks);
    while (next_cell_ * kCellClocks < end) {
      const int line = next_cell_ / kCellsPerLine;
      const int column = next_cell_ % kCellsPerLine;
      if (column >= kColumns) {
        next_cell_ += kCellsPerLine - column;
        continue;
      }
      draw_cell(line, column, picture_[static_cast<std::size_t>(line * kColumns + column)]);
      ++next_cell_;
    }
  }
  void draw_cell(int line, int column, std::uint8_t dots) {
    std::uint32_t* out = framebuffer_.data() + static_cast<std::ptrdiff_t>(line + kTopBorder) * kVisibleDots +
                         kLeftBorder + column * kCellDots;
    for (int dot = 0; dot < kCellDots; ++dot) {
      // a dot's two bits are at the same place in the byte's two halves
      const int shifted = dots << dot;
      out[dot] = palette_[static_cast<std::size_t>(((shifted >> 6) & 2) | ((shifted >> 3) & 1))];
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"lviv"}; }

  Link link_;
  Cpu cpu_;
  SystemLines system_lines_{*this};
  KeyboardLines keyboard_lines_{*this};
  devices::Ppi8255<SystemLines> system_ppi_;
  devices::Ppi8255<KeyboardLines> keyboard_ppi_;
  lviv::Keyboard keyboard_;
  Cassette cassette_;
  SlotBay bay_;
  devices::OneBitBeeper beeper_{"beeper"};
  devices::OneBitBeeper tape_sound_{"tape_out"};
  ParallelPrinter printer_;

  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint8_t, kPageSize> picture_{};
  std::array<std::uint8_t, kPageSize> rom_{};
  std::array<std::uint32_t, static_cast<std::size_t>(kVisibleDots) * kVisibleLines> framebuffer_ = [] {
    std::array<std::uint32_t, static_cast<std::size_t>(kVisibleDots) * kVisibleLines> black{};
    black.fill(0xFF000000u);
    return black;
  }();
  std::array<std::uint32_t, 4> palette_{};
  int next_cell_ = 0; // the next cell to draw, counting every cell of the frame

  bool accelerate_ = true;
  bool starting_ = true; // since the reset, the ROM has answered at every address
  int state_ = 0;        // T-states into the instruction, without the waits
  int waits_ = 0;        // and the wait states so far
  std::vector<std::size_t> joystick_buttons_;
  int joystick_ = 0;

  I8080TapeSkip tape_skip_{kLoaderWindow, kCpuDivider};
  I8080Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain picture_domain_{"Video RAM", std::span(picture_)};
  ByteSpanDomain rom_domain_{"ROM", std::span(rom_), false};
};

std::uint8_t Link::fetch(std::uint16_t address) { return machine_->read_memory(address); }
std::uint8_t Link::read(std::uint16_t address) {
  if (address < kRomBase) {
    machine_->debug_.ram_access(address, false);
  }
  return machine_->read_memory(address);
}
void Link::write(std::uint16_t address, std::uint8_t value) {
  if (address < kRomBase) {
    machine_->debug_.ram_access(address, true);
  }
  machine_->tape_skip_.wrote(address, value);
  machine_->write_memory(address, value);
}
std::uint8_t Link::input(std::uint8_t port) { return machine_->read_port(port); }
void Link::output(std::uint8_t port, std::uint8_t value) {
  machine_->tape_skip_.wrote(port, value);
  machine_->write_port(port, value);
}
void Link::instruction_start(std::uint16_t pc, bool interrupt) {
  machine_->state_ = 0;
  if (machine_->accelerate_ && machine_->cassette_.playing()) {
    machine_->tape_skip_.at_instruction(machine_->cpu_, machine_->cassette_.deck(), machine_->clock_, pc,
                                        [this](std::uint16_t at) { return machine_->peek(at); });
  }
  machine_->debug_.instruction(pc, interrupt);
}

class LvivFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"lviv",
                                "",
                                "PK-01 Lviv",
                                "PK-01 Lviv",
                                "Vitrine contributors",
                                "The PK-01 Lviv, a home computer of the Lviv Polytechnic: an 8080 with BASIC and a "
                                "256x256 picture of four colours.",
                                "USSR",
                                1987};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Soviet KR580VM80A (an Intel 8080), 2.22 MHz", "discrete logic, 256x256 bitmap in four colours", "beeper",
         "48K and 16K for the picture", "cassette"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The machine as it was made, or the first one of 1986.", kDefaultModel,
                      {{"pk-01", "PK-01 Lviv"}, {"prototype", "PK-01 Lviv prototype"}});
      std::vector<SettingOption> options;
      for (const RomVersion& version : kRomVersions) {
        options.push_back({version.id, version.label});
      }
      schema.add_enum("rom", "ROM", "The version of its BASIC. The prototype has only its own.", "1",
                      std::move(options));
      schema.add_bool("joystick", "Joystick", "A stick on the extension slot, as games read it.", true);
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
      schema.add_int("volume", "Sound volume", "The speaker.", 50, 0, 100);
      schema.add_int("tape_volume", "Tape output volume", "The signal sent to the cassette recorder.", 0, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const RomVersion& version : kRomVersions) {
        const std::string label = std::string("PK-01 Lviv BASIC: ") + version.label;
        const bool required = list.empty();
        list.push_back({version.firmware, label, required, {{version.sha1, kPageSize, label}}});
      }
      return list;
    }();
    return kFirmware;
  }

  std::vector<std::string> per_model_sync_keys() const override { return {"rom"}; }
  std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    return {{"rom", std::string(rom_version(model, {}).id)}};
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = lviv::Keyboard::bindings();
    bindings.insert({{"P1 Up", "Pad1 Up"},
                     {"P1 Down", "Pad1 Down"},
                     {"P1 Left", "Pad1 Left"},
                     {"P1 Right", "Pad1 Right"},
                     {"P1 Fire", "Pad1 A"}});
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Lviv>(params); }
};

} // namespace

const emu::CoreFactory& lviv_factory() {
  static const LvivFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
