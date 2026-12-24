// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Micro-80 (Микро-80), which the magazine Radio published in 1982 and 1983 for its readers to build, and its
// descendants: the UT-88 (ЮТ-88) of the magazine Yunyi Tekhnik, the Radio-99DM and the Kristall-2. An 8080 with a page
// of characters in a memory of its own, one bit of which inverts a character, a monitor in ROM and a tape recorder.
//
//   &0000  RAM (the monitor's ROM after a reset, until the CPU first reads from &F800)
//   &E000  the inversion bits: one in each byte's bit 7. On the UT-88 the picture again
//   &E800  the picture's characters. On the UT-88 bit 7 is the inversion bit
//   &F000  RAM; on the UT-88 only from &F400
//   &F800  ROM: the monitor
//
// The designs were published in Radio 1983 No. 7 and 8 and in "ЮТ" для умелых рук 1989 No. 2 to 1990 No. 1. MAME's
// drivers (src/mame/ussr/mikro80.cpp, ut88.cpp, BSD-3-Clause, Miodrag Milanovic) document the ports of all four; the
// place of the cursor's bit, the quasi-disk and the ROM disk are also as Emu80 has them (GPL-3.0-or-later, Viktor
// Pykhonin). See docs/ut88.md.

#include "cores/ut88/text_machine.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/i8080_debug.h"
#include "cores/shared/i8080_tape_skip.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/ut88/keyboard.h"
#include "cores/ut88/models.h"
#include "cores/ut88/quasi_disk.h"
#include "cores/ut88/tape.h"
#include "devices/cpu/i8080/i8080.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/sound/beeper/one_bit_beeper.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::ut88 {
namespace {

using namespace vitrine::emu;

constexpr int kClockHz = 16'000'000;
constexpr int kDotClocks = 2;
constexpr int kCellDots = 6;
constexpr int kCellClocks = kCellDots * kDotClocks;
constexpr int kColumns = 64;
constexpr int kGlyphLines = 8;
constexpr int kRowLines = 10; // two blank lines follow each row of characters
constexpr int kLines = 32 * kRowLines;
constexpr int kPictureDots = kColumns * kCellDots;
// What a television shows of a line: 52 us, in as many square pixels of a 7.375 MHz PAL line.
constexpr int kVisibleDots = 416;
constexpr int kVirtualWidth = 384;
constexpr int kLeftBorder = (kVisibleDots - kPictureDots) / 2;
constexpr int kMostLines = 328;
constexpr std::uint32_t kBlack = 0xFF000000u;
constexpr std::uint32_t kWhite = 0xFFFFFFFFu;

constexpr std::uint16_t kPageBase = 0xE000; // the picture's 4K
constexpr std::uint16_t kCharacters = 0xE800;
constexpr std::uint16_t kSystemBase = 0xF000;
constexpr std::uint16_t kUt88SystemRam = 0xF400;
constexpr std::uint16_t kRomBase = 0xF800;
constexpr std::size_t kRomSize = 0x800;
constexpr std::size_t kFontSize = 0x800;
constexpr std::size_t kCharacterSet = 0x400;
constexpr std::uint8_t kInverted = 0x80;

constexpr std::uint8_t kTapeBit = 0x01;
constexpr std::uint8_t kKristallTapeOut = 0x80;
constexpr std::uint8_t kRadio99Speaker = 0x02;
constexpr std::uint8_t kSpareKeyInput = 0x80; // port B's bit 7, which no key uses

constexpr std::size_t kLargestRomDisk = 0x10000;

// The monitors' delays between a bit's edges are under two milliseconds.
constexpr std::int64_t kLoaderWindow = kClockHz / 25;

class TextMachine;

struct Link {
  TextMachine* machine_;
  std::uint8_t fetch(std::uint16_t address);
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t read_stack(std::uint16_t address);
  void write_stack(std::uint16_t address, std::uint8_t value);
  std::uint8_t input(std::uint8_t port);
  void output(std::uint8_t port, std::uint8_t value);
  void instruction_start(std::uint16_t pc, bool interrupt);
};
using Cpu = devices::I8080<Link>;

const TextModel& chosen_model(const CoreCreateParams& params) {
  const std::string id = params.sync_settings.get_string("model");
  const TextModel* model = find_text_model(id);
  if (model == nullptr) {
    throw std::runtime_error("UT-88: no such model: " + id);
  }
  return *model;
}

std::size_t quasi_disk_banks(const CoreCreateParams& params, Model model) {
  if (model != Model::Ut88 && model != Model::Micro80) {
    return 0;
  }
  constexpr int kBankKilobytes = 64;
  return static_cast<std::size_t>(std::stoi(params.sync_settings.get_string("quasi_disk")) / kBankKilobytes);
}

class TextMachine final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit TextMachine(const CoreCreateParams& params)
      : MachineBase(chosen_model(params).name, kClockHz, chosen_model(params).line_dots * kDotClocks * kLines),
        traits_(chosen_model(params)), model_(traits_.model), line_clocks_(traits_.line_dots * kDotClocks),
        top_border_((traits_.visible_lines - traits_.rows * kRowLines) / 2), link_{this}, cpu_(link_),
        keyboard_ppi_(keyboard_lines_), rom_disk_ppi_(rom_disk_lines_), keyboard_(controller_),
        cassette_(
            tape_extensions(),
            [kind = find_monitor(chosen_model(params).id, params.sync_settings.get_string("monitor")).tape](
                std::span<const std::uint8_t> image, std::string_view name) { return read_tape(image, name, kind); },
            clock_, kClockHz),
        quasi_disk_(quasi_disk_banks(params, model_)),
        rom_disk_slot_({"romdisk", "ROM disk", {"rom", "bin"}, false}, check_rom_disk,
                       [this](std::span<const std::uint8_t> image, const std::string&, bool /*restored*/) {
                         rom_disk_.assign(image.begin(), image.end());
                       }),
        tape_skip_(kLoaderWindow, traits_.cpu_divider),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    const auto rom = load_firmware(params, find_monitor(traits_.id, sync.get_string("monitor")).firmware, kRomSize);
    std::copy(rom.begin(), rom.end(), rom_.begin());
    const char* font_id = model_ == Model::Ut88        ? kUt88Font
                          : model_ == Model::Kristall2 ? kKristallFont
                                                       : kMicro80Font;
    const auto font = load_firmware(params, font_id, kFontSize);
    const std::size_t set = sync.get_string("characters") == "second" ? kCharacterSet : 0;
    std::copy_n(font.begin() + static_cast<std::ptrdiff_t>(set), kCharacterSet, font_.begin());
    accelerate_ = sync.get_bool("accelerate");
    if (model_ == Model::Ut88) {
      separate_attributes_ = sync.get_string("picture_memory") == "4";
      seconds_ = sync.get_bool("seconds");
      rom_switch_ = controller_.add_button("ROM Switch", "Switches");
    }

    cassette_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));
    if (has_rom_disk()) {
      bay_.attach(rom_disk_slot_);
    }
    if (quasi_disk_.fitted()) {
      bay_.attach(quasi_disk_);
    }

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(picture_domain_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(cassette_);
    offer_debugger(debug_);
    framebuffer_.fill(kBlack);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    cassette_.sample(input);
    if (model_ == Model::Ut88) {
      const bool down = input.pressed(rom_switch_);
      roms_off_ = down && !rom_switch_held_ ? !roms_off_ : roms_off_;
      rom_switch_held_ = down;
    }
    next_line_ = 0;
    next_column_ = 0;
    while (frame_cycle_ < frame_cycles_) {
      constexpr int kIdleStates = 4;
      const int states = reset_held_ ? kIdleStates : static_cast<int>(cpu_.step());
      advance_clock(states * traits_.cpu_divider);
      if (seconds_ && clock_ >= next_second_) {
        next_second_ += kClockHz;
        cpu_.set_interrupt(true); // RST 7: nothing drives the bus, and its lines are pulled up
      }
    }
    draw_until(frame_cycles_);
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {framebuffer_.data(), kVisibleDots, traits_.visible_lines, kVisibleDots, kVirtualWidth,
            traits_.visible_lines, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    const int volume = static_cast<int>(settings.get_int("volume"));
    tape_sound_.set_volume(volume);
    speaker_.set_volume(volume);
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("ut88", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("starting", starting_);
      archive.sync("roms_off", roms_off_);
      archive.sync("rom_switch_held", rom_switch_held_);
      archive.sync("next_second", next_second_);
      archive.sync("columns", columns_);
      cpu_.sync_state(archive);
      keyboard_ppi_.sync_state(archive);
      rom_disk_ppi_.sync_state(archive);
      tape_sound_.sync_state(archive);
      speaker_.sync_state(archive);
      cassette_.sync_state(archive);
      tape_skip_.sync_state(archive);
      rom_disk_slot_.sync_state(archive);
      quasi_disk_.sync_state(archive);
    });
  }

private:
  struct KeyboardLines {
    TextMachine& machine;
    void ppi_port_a_output(int /*value*/) {}
    void ppi_port_c_output(int /*latch*/, bool /*lower_out*/, bool /*upper_out*/) {}
    [[nodiscard]] int ppi_port_a_input() { return 0xFF; }
    [[nodiscard]] int ppi_port_b_input() {
      return machine.keys(static_cast<std::uint8_t>(machine.keyboard_ppi_.port_a_bus()));
    }
    [[nodiscard]] int ppi_port_c_pins() { return machine.shifts(); }
  };
  struct RomDiskLines {
    TextMachine& machine;
    void ppi_port_a_output(int /*value*/) {}
    void ppi_port_c_output(int /*latch*/, bool /*lower_out*/, bool /*upper_out*/) {}
    [[nodiscard]] int ppi_port_a_input() { return machine.rom_disk_byte(); }
    [[nodiscard]] int ppi_port_b_input() { return 0xFF; }
    [[nodiscard]] int ppi_port_c_pins() { return 0xFF; }
  };

  static void check_rom_disk(std::span<const std::uint8_t> image, const std::string& /*name*/) {
    if (image.empty() || image.size() > kLargestRomDisk) {
      throw std::runtime_error("Not a ROM disk: it is larger than the 64K its port can address");
    }
  }

  [[nodiscard]] bool has_rom_disk() const { return model_ == Model::Micro80; }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    quasi_disk_.power_on();
    roms_off_ = false;
    next_second_ = clock_ + kClockHz;
    reset_line();
  }
  void reset_line() override {
    starting_ = !roms_off_;
    keyboard_ppi_.reset();
    rom_disk_ppi_.reset();
    quasi_disk_.reset();
    columns_ = 0xFF;
    cpu_.reset();
  }

  // ---- memory ----
  // Where an address of the picture's 4K is kept: the UT-88's chips are 2K, and answer in both halves.
  [[nodiscard]] std::uint16_t picture_address(std::uint16_t address) const {
    const bool one_memory = model_ == Model::Ut88 && !separate_attributes_;
    return one_memory ? static_cast<std::uint16_t>(address | (kCharacters - kPageBase)) : address;
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < kPageBase) {
      return starting_ && address < kRomSize ? rom_[address] : ram_[address];
    }
    if (address < kSystemBase) {
      return ram_[picture_address(address)];
    }
    if (roms_off_) {
      return ram_[address];
    }
    if (address >= kRomBase) {
      return rom_[address - kRomBase];
    }
    return model_ == Model::Ut88 && address < kUt88SystemRam ? 0xFF : ram_[address];
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address < kPageBase) {
      ram_[address] = value;
    } else if (address < kSystemBase) {
      ram_[picture_address(address)] = value;
    } else if (roms_off_ || (address < kRomBase && (model_ != Model::Ut88 || address >= kUt88SystemRam))) {
      ram_[address] = value;
    }
  }

  void count_access() { state_ += state_ == 0 ? 4 : 3; } // the opcode's takes four states and the others three

  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) {
    count_access();
    if (address >= kRomBase) {
      starting_ = false;
    }
    return peek(address);
  }
  void write_memory(std::uint16_t address, std::uint8_t value) {
    if (address >= kPageBase && address < kSystemBase) {
      draw_until(frame_cycle_ + state_ * traits_.cpu_divider);
    }
    count_access();
    poke(address, value);
  }

  // ---- ports ----
  [[nodiscard]] std::uint8_t read_port(std::uint8_t port) {
    switch (model_) {
    case Model::Ut88:
      if (port >= 0x04 && port <= 0x07) {
        return static_cast<std::uint8_t>(keyboard_ppi_.read(~port & 3));
      }
      if (port == 0xA1) {
        return tape_input();
      }
      break;
    case Model::Micro80:
      if (port >= 0x04 && port <= 0x07) {
        return static_cast<std::uint8_t>(keyboard_ppi_.read(~port & 3));
      }
      if (port == 0x01) {
        return tape_input();
      }
      if (port >= 0xA0 && port <= 0xA3) {
        return static_cast<std::uint8_t>(rom_disk_ppi_.read(port & 3));
      }
      break;
    case Model::Radio99:
      // plain latches and buffers where the Micro-80 has its PPI
      if (port == 0x01) {
        return tape_input();
      }
      if (port == 0x05) {
        return shifts();
      }
      if (port == 0x06) {
        return keys(columns_);
      }
      break;
    case Model::Kristall2:
      if (port <= 0x03) {
        return static_cast<std::uint8_t>(keyboard_ppi_.read(port));
      }
      break;
    case Model::Ut88Board:
      break;
    }
    return 0xFF;
  }

  void write_port(std::uint8_t port, std::uint8_t value) {
    constexpr std::uint8_t kPageMask = 0xF0;
    constexpr std::uint8_t kQuasiDiskPort = 0x40;
    debug_.port_write(port, value);
    switch (model_) {
    case Model::Ut88:
    case Model::Micro80:
      if (port >= 0x04 && port <= 0x07) {
        keyboard_ppi_.write(~port & 3, value);
      } else if ((port & kPageMask) == kQuasiDiskPort) {
        quasi_disk_.write_port(value);
      } else if (port == (model_ == Model::Ut88 ? 0xA1 : 0x01)) {
        tape_output((value & kTapeBit) != 0);
      } else if (has_rom_disk() && (port & 0xFC) == 0xA0) {
        rom_disk_ppi_.write(port & 3, value);
      }
      break;
    case Model::Radio99:
      if (port == 0x01) {
        tape_output((value & kTapeBit) != 0);
      } else if (port == 0x04) {
        speaker_.set_level(synth_, sound_time(), (value & kRadio99Speaker) != 0);
      } else if (port == 0x07) {
        columns_ = value;
      }
      break;
    case Model::Kristall2:
      if (port <= 0x03) {
        keyboard_ppi_.write(port, value);
      }
      if (port == 0x02) {
        // the monitor sets the whole of port C to input and still writes the tape's signal to it: a latch is beside it
        tape_output((value & kKristallTapeOut) != 0);
      }
      break;
    case Model::Ut88Board:
      break;
    }
  }

  void tape_output(bool level) {
    cassette_.output(level);
    tape_sound_.set_level(synth_, sound_time(), level);
  }
  [[nodiscard]] bool tape_level() {
    if (!cassette_.playing()) {
      return false;
    }
    if (accelerate_) {
      tape_skip_.at_read(cpu_, cassette_.deck(), clock_);
    }
    return cassette_.playing() && cassette_.ear();
  }
  [[nodiscard]] std::uint8_t tape_input() {
    return static_cast<std::uint8_t>(~kTapeBit | (tape_level() ? kTapeBit : 0));
  }

  [[nodiscard]] std::uint8_t keys(std::uint8_t driven) {
    polled_ = true;
    const std::uint8_t inputs = keyboard_.inputs(driven);
    return model_ == Model::Radio99 ? inputs : static_cast<std::uint8_t>(inputs & ~kSpareKeyInput);
  }
  [[nodiscard]] std::uint8_t shifts() {
    polled_ = true;
    const std::uint8_t held = keyboard_.shifts();
    if (model_ != Model::Kristall2) {
      return held;
    }
    // its one Cyrillic and symbol shift is СС, and the tape has the bit the others' РУС is on
    return static_cast<std::uint8_t>((held & ~kTapeBit) | (tape_level() ? kTapeBit : 0));
  }

  [[nodiscard]] std::uint8_t rom_disk_byte() const {
    const std::size_t address = rom_disk_ppi_.port_b_latch() | (std::size_t{rom_disk_ppi_.port_c_latch()} << 8);
    return address < rom_disk_.size() ? rom_disk_[address] : 0xFF;
  }

  // ---- the picture ----
  // Draws every cell of the rows shown that begins before `clock`, a line of dots at a time.
  void draw_until(int clock) {
    const int lines = traits_.rows * kRowLines;
    while (next_line_ < lines && next_line_ * line_clocks_ + next_column_ * kCellClocks < clock) {
      draw_cell(next_line_, next_column_);
      ++next_column_;
      if (next_column_ == kColumns) {
        next_column_ = 0;
        ++next_line_;
      }
    }
  }
  void draw_cell(int line, int column) {
    const int row_line = line % kRowLines;
    const auto cell = static_cast<std::size_t>((line / kRowLines) * kColumns + column);
    const std::uint8_t character = ram_[kCharacters + cell];
    int dots = 0;
    if (row_line < kGlyphLines) {
      dots = font_[static_cast<std::size_t>((character & 0x7F) * kGlyphLines + row_line)];
    }
    if (column < kColumns - 1 && inverted(cell + 1)) {
      dots = ~dots;
    }
    std::uint32_t* out = framebuffer_.data() + static_cast<std::ptrdiff_t>(line + top_border_) * kVisibleDots +
                         kLeftBorder + column * kCellDots;
    for (int dot = 0; dot < kCellDots; ++dot) {
      out[dot] = ((dots >> (kCellDots - 1 - dot)) & 1) != 0 ? kWhite : kBlack;
    }
  }
  // A character is on the screen while the memories already give the next one, and the inversion bit is not kept for it
  // as the character's dots are: the bit that inverts a character is the next cell's.
  [[nodiscard]] bool inverted(std::size_t cell) const {
    if (model_ == Model::Ut88 && (ram_[kCharacters + cell] & kInverted) != 0) {
      return true;
    }
    return (model_ != Model::Ut88 || separate_attributes_) && (ram_[kPageBase + cell] & kInverted) != 0;
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"ut88"}; }

  const TextModel& traits_;
  const Model model_;
  const int line_clocks_;
  const int top_border_;
  Link link_;
  Cpu cpu_;
  KeyboardLines keyboard_lines_{*this};
  RomDiskLines rom_disk_lines_{*this};
  devices::Ppi8255<KeyboardLines> keyboard_ppi_;
  devices::Ppi8255<RomDiskLines> rom_disk_ppi_;
  Keyboard keyboard_;
  Cassette cassette_;
  QuasiDisk quasi_disk_;
  std::vector<std::uint8_t> rom_disk_;
  ImageSlot rom_disk_slot_;
  SlotBay bay_;
  devices::OneBitBeeper tape_sound_{"tape_out"};
  devices::OneBitBeeper speaker_{"speaker"};

  std::array<std::uint8_t, 0x10000> ram_{};
  std::array<std::uint8_t, kRomSize> rom_{};
  std::array<std::uint8_t, kCharacterSet> font_{};
  std::array<std::uint32_t, static_cast<std::size_t>(kVisibleDots) * kMostLines> framebuffer_{};
  int next_line_ = 0; // the next cell to draw
  int next_column_ = 0;

  bool accelerate_ = true;
  bool separate_attributes_ = false; // the UT-88 with a second memory for the inversion bits
  bool seconds_ = false;             // the UT-88's interrupt every second is connected
  bool starting_ = true;             // since the reset, the ROM is at 0000 too
  bool roms_off_ = false;            // the UT-88's switch has given the ROM's addresses to the RAM
  bool rom_switch_held_ = false;
  std::size_t rom_switch_ = 0;
  std::int64_t next_second_ = 0;
  std::uint8_t columns_ = 0xFF; // the Radio-99DM's keyboard latch
  int state_ = 0;               // T-states into the instruction

  I8080TapeSkip tape_skip_;
  I8080Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain picture_domain_{"Video RAM", std::span(ram_).subspan(kPageBase, kSystemBase - kPageBase)};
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
std::uint8_t Link::read_stack(std::uint16_t address) {
  if (machine_->quasi_disk_.selected()) {
    machine_->count_access();
    return machine_->quasi_disk_.read(address);
  }
  return read(address);
}
void Link::write_stack(std::uint16_t address, std::uint8_t value) {
  if (machine_->quasi_disk_.selected()) {
    machine_->count_access();
    machine_->quasi_disk_.write(address, value);
    return;
  }
  write(address, value);
}
std::uint8_t Link::input(std::uint8_t port) { return machine_->read_port(port); }
void Link::output(std::uint8_t port, std::uint8_t value) {
  machine_->tape_skip_.wrote(port, value);
  machine_->write_port(port, value);
}
void Link::instruction_start(std::uint16_t pc, bool interrupt) {
  machine_->state_ = 0;
  if (machine_->accelerate_ && machine_->cassette_.playing()) {
    const auto peek = [this](std::uint16_t at) { return machine_->peek(at); };
    auto& deck = machine_->cassette_.deck();
    machine_->tape_skip_.at_instruction(machine_->cpu_, deck, machine_->clock_, pc, peek);
    machine_->tape_skip_.at_refreshing_instruction(machine_->cpu_, deck, machine_->clock_, pc, peek);
  }
  machine_->debug_.instruction(pc, interrupt);
}

} // namespace

std::unique_ptr<emu::Core> make_text_machine(const emu::CoreCreateParams& params) {
  return std::make_unique<TextMachine>(params);
}

} // namespace vitrine::cores::ut88
