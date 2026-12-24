// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The PK8000 (ПК8000) of 1987, sold as the Vesta, the Hobby and the Sura: an 8080 (KR580VM80A) at 2.5 MHz with 64K of
// RAM, 16K of ROM with a BASIC near the MSX's, and a picture near the TMS9918's made of discrete logic.
//
// Two bits of port &80 choose what is read in each quarter of the memory; a write goes to the RAM below as well:
//
//   0  the ROM      1  the first slot      2  the second slot      3  the RAM
//
//   ports
//   &14, &15  a sound card's AY-3-8910         &88       the colours
//   &50-&53   a drive interface's 8255         &8C, &8D  the joysticks, and the tape's signal in bit 7 of both
//   &80-&83   8255: memory, keyboard, tape     &90-&93   where the picture's parts are
//   &84-&87   8255: the picture, the printer   &A0-&BF   the colours of mode 1
//
// The wiring is documented by MAME's PK8000 driver (src/mame/ussr/pk8000.cpp, BSD-3-Clause, Miodrag Milanovic) and by
// Emu80's (src/Pk8000.cpp, GPL-3.0-or-later, Viktor Pykhonin), whose author measured the picture's timing and the
// CPU's waits for it. See docs/pk8000.md.

#include "cores/pk8000/pk8000.h"

#include "cores/pk8000/ide_card.h"
#include "cores/pk8000/keyboard.h"
#include "cores/pk8000/picture.h"
#include "cores/pk8000/waits.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/flux_station.h"
#include "cores/shared/i8080_debug.h"
#include "cores/shared/i8080_tape_skip.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/parallel_printer.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/i8080/i8080.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/pc/pc_formats.h"
#include "devices/storage/tape/formats/tape_formats.h"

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
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using pk8000::Picture;

constexpr int kClockHz = 2'500'000;
constexpr int kFrameCycles = Picture::kFrameStates;
constexpr int kInterruptLine = 263; // the first below the picture; the interrupt comes as its border ends
constexpr int kSoundCardHz = 1'750'000;
constexpr int kVirtualWidth = 384; // 52 us in the square pixels of a 7.375 MHz PAL line
constexpr std::uint8_t kFloating = 0xFF;

constexpr std::size_t kRomSize = 0x4000;
constexpr std::size_t kDiskRomSize = 0x2000;
constexpr std::size_t kLargestDriveRom = 0x4000;
constexpr int kPageBits = 14;
constexpr std::uint16_t kPageMask = 0x3FFF;

// What a quarter of the memory can be.
constexpr int kRomPage = 0;
constexpr int kFirstSlot = 1;
constexpr int kRamPage = 3;

// The first PPI's port C.
constexpr std::uint8_t kKeyboardLine = 0x0F;
constexpr std::uint8_t kTapeMotor = 0x10;
constexpr std::uint8_t kShiftLamp = 0x20;
constexpr std::uint8_t kTapeOut = 0x40;
constexpr std::uint8_t kSpeaker = 0x80;
// The second's.
constexpr std::uint8_t kPrinterReady = 0x07; // where port B is strobed: it is empty, and interrupts for the next
constexpr std::uint8_t kPrinterBusy = 0x04;
constexpr std::uint8_t kPictureOn = 0x10;
constexpr std::uint8_t kCyrillicLamp = 0x20;
constexpr std::uint8_t kPrinterStrobe = 0x80; // low when active

constexpr std::uint8_t kTapeIn = 0x80; // of the joysticks' ports

// The disk interface's registers, at the top of its quarter.
constexpr std::uint16_t kDriveLatch = 0x3FF7;
constexpr std::uint16_t kDiskChip = 0x3FF8;
constexpr std::uint16_t kDiskCode = 0x3FFC;
constexpr std::uint8_t kDriveA = 0x21; // its motor, and the drive itself
constexpr std::uint8_t kDriveB = 0x42;
constexpr std::uint8_t kSecondSide = 0x10;
constexpr std::uint8_t kDiskReset = 0x80;

// The loader's waits for an edge follow one another within a character.
constexpr std::int64_t kLoaderWindow = kClockHz / 50;

constexpr devices::DiskGeometry kGeometry{80, 2, 5, 1024, 1, 84};
constexpr std::size_t kDiskSize = 819200;

constexpr std::size_t kSticks = 2;
constexpr std::array<const char*, 6> kStickContacts = {"Up", "Down", "Left", "Right", "Fire 1", "Fire 2"};

struct Model {
  const char* id; // the setting's value
  const char* label;
  const char* firmware;
  const char* sha1;
};
constexpr std::array<Model, 2> kModels = {{
    {"hobby", "PK8000 Hobby", "pk8000.hobby", "0d86e6e4be8d1aa389bfa9dd79e3604a356729f7"},
    {"vesta", "PK8000 Vesta", "pk8000.vesta", "4bc5873066124bd926c3c6aa2fd1a062c87af339"},
}};

const Model& find_model(std::string_view id) {
  const auto found = std::ranges::find_if(kModels, [&](const Model& model) { return model.id == id; });
  if (found == kModels.end()) {
    throw std::runtime_error("PK8000: no such model: " + std::string(id));
  }
  return *found;
}

std::vector<devices::TapeBlock> read_cassette(std::span<const std::uint8_t> image, std::string_view /*name*/) {
  return devices::read_msx_cas(image); // the ROM's tapes are written as an MSX's
}

FluxStationSetup disk_setup(bool has_rom) {
  FluxStationSetup setup;
  setup.clock_hz = kClockHz;
  setup.extensions = {"fdd", "img", "dsk", "td0", "imd", "hfe"};
  setup.load = [has_rom](std::span<const std::uint8_t> image, std::string_view /*name*/) {
    if (!has_rom) {
      throw std::runtime_error("The PK8000's disks need the disk interface's firmware (pk8000.fdc).");
    }
    return image.size() == kDiskSize ? devices::flux_from_raw_sectors(image, kGeometry)
                                     : devices::load_disk_image(image);
  };
  setup.profile = [](const devices::FluxDisk* /*disk*/) { return devices::FloppyDriveProfile::kFloppy35; };
  setup.save = [](const devices::FluxDisk& disk, std::string_view /*name*/) {
    return std::optional(devices::checked_disk(
        disk, devices::pc_sectors_from_flux(disk, kGeometry), "fdd",
        [](std::span<const std::uint8_t> image) { return devices::flux_from_raw_sectors(image, kGeometry); }));
  };
  return setup;
}

class Pk8000;

struct Link {
  Pk8000* machine_;
  std::uint8_t fetch(std::uint16_t address);
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t input(std::uint8_t port);
  void output(std::uint8_t port, std::uint8_t value);
  void instruction_start(std::uint16_t pc, bool interrupt);
};
using Cpu = devices::I8080<Link>;

std::vector<std::uint8_t> find_rom(const CoreCreateParams& params, const std::string& id) {
  auto rom = params.firmware ? params.firmware(id) : std::nullopt;
  return rom ? std::move(*rom) : std::vector<std::uint8_t>{};
}

class Pk8000 final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit Pk8000(const CoreCreateParams& params)
      : MachineBase("PK8000", kClockHz, kFrameCycles), disk_rom_(find_rom(params, "pk8000.fdc")),
        drive_rom_(find_rom(params, "pk8000.ide")), link_{this}, cpu_(link_), system_ppi_(system_lines_),
        picture_ppi_(picture_lines_), keyboard_(controller_), cassette_({"cas"}, read_cassette, clock_, kClockHz),
        disks_(disk_setup(disk_rom_.size() == kDiskRomSize)),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { ram_[address] = value; }) {
    const auto& sync = params.sync_settings;
    load_rom(params, find_model(sync.get_string("model")));
    choose_interface(sync.get_string("interface"));
    accelerate_ = sync.get_bool("accelerate");
    sound_card_ = sync.get_bool("ay");
    add_sticks();
    cassette_.add_buttons(controller_);
    add_power_buttons();

    disks_.controller().set_1793(true);
    sound_.set_variant(devices::Ay3891x::Variant::AY_3_8910);
    sound_.init_variable(kSoundCardHz, kClockHz);
    sound_.set_pan(devices::Ay3891x::Pan::Mono);

    cassette_.set_slot_number(bay_.attach(cassette_));
    disks_.attach(bay_);
    bay_.attach(ide_);

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(cassette_);
    offer<DriveActivity>(disks_);
    offer<DiskInfo>(disks_);
    offer<Printer>(printer_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    if (clock_ == 0) {
      choose_card(); // a disk may have been put in before the machine is first on
    }
    begin_frame(input);
    keyboard_.sample(input);
    cassette_.sample(input);
    for (std::size_t stick = 0; stick < kSticks; ++stick) {
      int closed = 0;
      for (std::size_t contact = 0; contact < kStickContacts.size(); ++contact) {
        closed |= input.pressed(stick_buttons_[stick][contact]) ? 1 << contact : 0;
      }
      sticks_[stick] = static_cast<std::uint8_t>(closed);
    }
    printer_.begin_frame();
    picture_.begin_frame();
    int next_line = Picture::kLineStates;
    bool interrupted = false;
    while (frame_cycle_ < kFrameCycles) {
      run_instruction();
      if (!interrupted && frame_cycle_ >= kInterruptLine * Picture::kLineStates + picture_.border_states()) {
        cpu_.set_interrupt(true); // kept until it is taken
        interrupted = true;
      }
      if (frame_cycle_ >= next_line) {
        picture_.run_to(frame_cycle_);
        next_line = (frame_cycle_ / Picture::kLineStates + 1) * Picture::kLineStates;
        if (card_ == Card::Disks) {
          disks_.catch_up(clock_);
        }
      }
    }
    disks_.catch_up(clock_);
    if (sound_card_) {
      sound_.end_frame(synth_, frame_cycles_);
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {picture_.pixels(), Picture::kWidth, Picture::kHeight, Picture::kWidth, kVirtualWidth, Picture::kHeight};
  }

  void put_settings(const SettingsValues& settings) override {
    beeper_.set_volume(static_cast<int>(settings.get_int("volume")));
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
    sound_.set_volume(static_cast<int>(settings.get_int("ay_volume")));
    picture_.set_monochrome(settings.get_string("monitor") == "monochrome");
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("pk8000", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("card", card_);
      archive.sync("drive_latch", drive_latch_);
      archive.sync_array("disk_code", std::span(disk_code_));
      cpu_.sync_state(archive);
      system_ppi_.sync_state(archive);
      picture_ppi_.sync_state(archive);
      archive.sync("picture_control", picture_control_);
      picture_.sync_state(archive);
      beeper_.sync_state(archive);
      tape_sound_.sync_state(archive);
      sound_.sync_state(archive);
      printer_.sync_state(archive);
      cassette_.sync_state(archive);
      tape_skip_.sync_state(archive);
      disks_.sync_state(archive);
      ide_.sync_state(archive);
    });
    if (archive.is_reading()) {
      update_pages();
    }
  }

private:
  enum class Card : std::uint8_t { None, Disks, Ide };

  // The two PPIs' wiring. Their outputs are taken from the latches after each write, as a control word clears them.
  struct SystemLines {
    Pk8000& machine;
    void ppi_port_a_output(int /*value*/) {}
    void ppi_port_c_output(int /*latch*/, bool /*lower_out*/, bool /*upper_out*/) {}
    [[nodiscard]] int ppi_port_a_input() { return 0xFF; }
    [[nodiscard]] int ppi_port_b_input() { return machine.keys(); }
    [[nodiscard]] int ppi_port_c_pins() { return 0xFF; }
  };
  struct PictureLines {
    void ppi_port_a_output(int /*value*/) {}
    void ppi_port_c_output(int /*latch*/, bool /*lower_out*/, bool /*upper_out*/) {}
    [[nodiscard]] int ppi_port_a_input() { return 0xFF; }
    [[nodiscard]] int ppi_port_b_input() { return 0xFF; }
    [[nodiscard]] int ppi_port_c_pins() { return 0xFF & ~kPrinterBusy; }
  };

  void load_rom(const CoreCreateParams& params, const Model& model) {
    const std::vector<std::uint8_t> rom = find_rom(params, model.firmware);
    if (rom.size() != kRomSize) {
      throw std::runtime_error(std::string("The ") + model.label + " needs its firmware (" + model.firmware +
                               "): see the firmware manager.");
    }
    std::ranges::copy(rom, rom_.begin());
  }

  void choose_interface(std::string_view setting) {
    if (setting == "auto") {
      return;
    }
    wanted_card_ = Card::None;
    if (setting == "disks") {
      wanted_card_ = Card::Disks;
      if (disk_rom_.size() != kDiskRomSize) {
        throw std::runtime_error("The PK8000's disk interface needs its firmware (pk8000.fdc): see the firmware "
                                 "manager.");
      }
    } else if (setting == "ide") {
      wanted_card_ = Card::Ide;
      if (!has_drive_rom()) {
        throw std::runtime_error("The PK8000's IDE interface needs its firmware (pk8000.ide): see the firmware "
                                 "manager.");
      }
    }
  }
  [[nodiscard]] bool has_drive_rom() const { return !drive_rom_.empty() && drive_rom_.size() <= kLargestDriveRom; }

  void add_sticks() {
    for (std::size_t stick = 0; stick < kSticks; ++stick) {
      const std::string player = "P" + std::to_string(stick + 1) + " ";
      for (std::size_t contact = 0; contact < kStickContacts.size(); ++contact) {
        stick_buttons_[stick][contact] = controller_.add_button(player + kStickContacts[contact], "Joysticks");
      }
    }
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    reset_line();
  }
  void reset_line() override {
    choose_card();
    system_ppi_.reset();
    picture_ppi_.reset();
    picture_control_ = 0;
    cpu_.reset();
    picture_.reset();
    if (sound_card_) {
      sound_.update(synth_, frame_cycle_);
    }
    sound_.reset();
    ide_.reset();
    disks_.catch_up(clock_);
    disks_.controller().reset();
    disk_code_.fill(0);
    write_drive_latch(0);
    update_pages();
    system_lines_changed();
  }

  // The first slot's card: the one that was asked for, or the one whose medium is in.
  void choose_card() {
    if (wanted_card_) {
      card_ = *wanted_card_;
    } else if (ide_.current() && has_drive_rom()) {
      card_ = Card::Ide;
    } else if (disks_.disk(0) != nullptr) {
      card_ = Card::Disks;
    } else {
      card_ = Card::None;
    }
  }

  // ---- time ----
  void run_instruction() {
    if (reset_held_) {
      constexpr int kIdle = 4;
      advance_clock(kIdle);
      return;
    }
    const bool busy = picture_.wide_borders() && frame_cycle_ % Picture::kLineStates >= picture_.border_states();
    fetched_ = false;
    int states = static_cast<int>(cpu_.step());
    if (fetched_) {
      states += pk8000::wait_states(opcode_, states, code_in_ram_, busy);
    }
    advance_clock(states);
  }

  // ---- memory ----
  void update_pages() {
    const int select = system_ppi_.dir_a_input() ? 0 : system_ppi_.port_a_bus(); // nothing drives it after a reset
    for (std::size_t quarter = 0; quarter < pages_.size(); ++quarter) {
      pages_[quarter] = static_cast<std::uint8_t>((select >> (2 * quarter)) & 3);
    }
  }
  [[nodiscard]] int page_at(std::uint16_t address) const { return pages_[address >> kPageBits]; }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    const auto offset = static_cast<std::uint16_t>(address & kPageMask);
    switch (page_at(address)) {
    case kRomPage:
      return rom_[offset];
    case kFirstSlot:
      return peek_card(offset);
    case kRamPage:
      return ram_[address];
    default:
      return kFloating; // the second slot is empty
    }
  }
  [[nodiscard]] std::uint8_t peek_card(std::uint16_t offset) const {
    if (card_ == Card::Ide) {
      return offset < drive_rom_.size() ? drive_rom_[offset] : kFloating;
    }
    if (card_ != Card::Disks) {
      return kFloating;
    }
    if (offset < disk_rom_.size()) {
      return disk_rom_[offset];
    }
    if (offset >= kDiskCode) {
      return disk_code_[disk_code_at()];
    }
    return kFloating;
  }

  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) {
    if (card_ == Card::Disks && page_at(address) == kFirstSlot) {
      const auto offset = static_cast<std::uint16_t>(address & kPageMask);
      if (offset >= kDiskChip) {
        disks_.catch_up(clock_);
        if (offset < kDiskCode) {
          return disks_.controller().read(offset - kDiskChip);
        }
      }
    }
    return peek(address);
  }
  void write_memory(std::uint16_t address, std::uint8_t value) {
    ram_[address] = value;
    if (card_ != Card::Disks || page_at(address) != kFirstSlot) {
      return;
    }
    const auto offset = static_cast<std::uint16_t>(address & kPageMask);
    if (offset < kDriveLatch) {
      return;
    }
    disks_.catch_up(clock_);
    if (offset == kDriveLatch) {
      write_drive_latch(value);
    } else if (offset < kDiskCode) {
      disks_.controller().write(offset - kDiskChip, value);
    } else {
      disk_code_[offset - kDiskCode] = value;
    }
  }

  // ---- the disk interface ----
  // Four bytes of memory, of which the CPU gets the one that the chip's interrupt and data requests choose. The ROM
  // puts instructions there and runs them: a jump to itself while there is nothing to do, the way into the transfer
  // for a byte, and a return at the end.
  [[nodiscard]] std::size_t disk_code_at() const {
    return (disks_.controller().intrq() ? 1u : 0u) | (disks_.controller().drq() ? 2u : 0u);
  }

  void write_drive_latch(std::uint8_t value) {
    if ((value & kDiskReset) != 0 && (drive_latch_ & kDiskReset) == 0) {
      disks_.controller().reset();
    }
    drive_latch_ = value;
    int drive = -1;
    if ((value & kDriveB) != 0) {
      drive = 1;
    } else if ((value & kDriveA) != 0) {
      drive = 0;
    }
    disks_.controller().select(drive, (value & kSecondSide) != 0 ? 1 : 0);
    for (int index = 0; index < FluxStation::kDrives; ++index) {
      disks_.drive(index).motor_on = index == drive;
    }
  }

  // ---- ports ----
  std::uint8_t read_port(std::uint8_t port) {
    if (port >= 0xA0 && port <= 0xBF) {
      return picture_.group_colours(port & 0x1F);
    }
    switch (port & 0xFC) {
    case 0x14:
      return sound_card_ && port == 0x14 ? static_cast<std::uint8_t>(sound_.read()) : kFloating;
    case 0x50:
      return card_ == Card::Ide ? ide_.read(port & 3) : kFloating;
    case 0x80:
      return static_cast<std::uint8_t>(system_ppi_.read(port & 3));
    case 0x84:
      return read_picture_ppi(port & 3);
    case 0x8C:
      return port <= 0x8D ? read_stick(port & 1) : kFloating;
    default:
      return kFloating;
    }
  }

  void write_port(std::uint8_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    const int state = frame_cycle_;
    if (port >= 0xA0 && port <= 0xBF) {
      picture_.write_group_colours(port & 0x1F, value, state);
      return;
    }
    switch (port) {
    case 0x14:
    case 0x15:
      write_sound_card(port, value);
      break;
    case 0x50:
    case 0x51:
    case 0x52:
    case 0x53:
      if (card_ == Card::Ide) {
        ide_.write(port & 3, value);
      }
      break;
    case 0x80:
    case 0x81:
    case 0x82:
    case 0x83:
      system_ppi_.write(port & 3, value);
      update_pages();
      system_lines_changed();
      break;
    case 0x84:
    case 0x85:
    case 0x86:
    case 0x87:
      write_picture_ppi(port & 3, value);
      break;
    case 0x88:
      picture_.write_colours(value, state);
      break;
    case 0x90:
      picture_.write_text_base(value, state);
      break;
    case 0x91:
      picture_.write_glyph_base(value, state);
      break;
    case 0x92:
      picture_.write_pattern_base(value, state);
      break;
    case 0x93:
      picture_.write_colour_base(value, state);
      break;
    default:
      break;
    }
  }

  void write_sound_card(std::uint8_t port, std::uint8_t value) {
    if (!sound_card_) {
      return;
    }
    if (port == 0x15) {
      sound_.select_register(value);
    } else {
      sound_.update(synth_, frame_cycle_);
      sound_.write(value);
    }
  }

  [[nodiscard]] std::uint8_t system_port_c() const {
    int lines = system_ppi_.port_c_latch();
    if (system_ppi_.dir_cl_input()) {
      lines &= ~kKeyboardLine;
    }
    if (system_ppi_.dir_cu_input()) {
      lines &= kKeyboardLine;
    }
    return static_cast<std::uint8_t>(lines);
  }
  [[nodiscard]] std::uint8_t picture_port_c() const {
    return static_cast<std::uint8_t>(picture_ppi_.dir_cu_input() ? 0 : picture_ppi_.port_c_latch());
  }

  void system_lines_changed() {
    const std::uint8_t lines = system_port_c();
    cassette_.motor((lines & kTapeMotor) != 0);
    cassette_.output((lines & kTapeOut) != 0);
    tape_sound_.set_level(synth_, sound_time(), (lines & kTapeOut) != 0);
    beeper_.set_level(synth_, sound_time(), (lines & kSpeaker) != 0);
  }

  // The Vesta's ROM has the PPI strobe its port B itself (mode 1); the Hobby's works a line of port C.
  [[nodiscard]] bool printer_strobed() const {
    constexpr int kModeOneB = 0x04;
    return (picture_control_ & kModeOneB) != 0;
  }
  std::uint8_t read_picture_ppi(int reg) {
    auto value = static_cast<std::uint8_t>(picture_ppi_.read(reg));
    if (reg == 2 && printer_strobed()) {
      value = static_cast<std::uint8_t>(value | kPrinterReady); // the character has been taken
    }
    return value;
  }
  void write_picture_ppi(int reg, std::uint8_t value) {
    constexpr int kControl = 3;
    const bool mode_word = reg == kControl && (value & 0x80) != 0;
    picture_ppi_.write(reg, value);
    if (mode_word) {
      picture_control_ = value;
    }
    const std::uint8_t lines = picture_port_c();
    if (reg == 1) {
      printer_.data(value);
      if (printer_strobed()) {
        printer_.strobe(true);
        printer_.strobe(false);
      }
    } else if (reg >= 2 && !mode_word && !printer_strobed()) {
      printer_.strobe((lines & kPrinterStrobe) == 0 && !picture_ppi_.dir_cu_input());
    }
    if (reg == 0 || reg == kControl) {
      const int mode = picture_ppi_.dir_a_input() ? 0 : picture_ppi_.port_a_bus();
      picture_.write_mode(static_cast<std::uint8_t>(mode), frame_cycle_);
    }
    if (reg >= 2) {
      picture_.write_enable((lines & kPictureOn) != 0, frame_cycle_);
    }
  }

  [[nodiscard]] int keys() {
    polled_ = true;
    return keyboard_.line(system_port_c() & kKeyboardLine);
  }

  [[nodiscard]] std::uint8_t read_stick(int stick) {
    if (accelerate_ && cassette_.playing()) {
      tape_skip_.at_read(cpu_, cassette_.deck(), clock_);
    }
    polled_ = true;
    const bool tape = cassette_.playing() && cassette_.ear();
    return static_cast<std::uint8_t>(sticks_[static_cast<std::size_t>(stick)] | (tape ? kTapeIn : 0));
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"pk8000"}; }
  // The lamps above the keys: capitals and Cyrillic.
  [[nodiscard]] std::vector<std::string> lit_keys() const override {
    std::vector<std::string> lit;
    if ((system_port_c() & kShiftLamp) != 0) {
      lit.emplace_back("Key Shift");
    }
    if ((picture_port_c() & kCyrillicLamp) != 0) {
      lit.emplace_back("Key Alf");
    }
    return lit;
  }

  std::array<std::uint8_t, kRomSize> rom_{};
  std::vector<std::uint8_t> disk_rom_;
  std::vector<std::uint8_t> drive_rom_;
  std::array<std::uint8_t, 0x10000> ram_{};

  Link link_;
  Cpu cpu_;
  SystemLines system_lines_{*this};
  PictureLines picture_lines_;
  devices::Ppi8255<SystemLines> system_ppi_;
  devices::Ppi8255<PictureLines> picture_ppi_;
  std::uint8_t picture_control_ = 0; // the second PPI's last control word
  Picture picture_{ram_};
  pk8000::Keyboard keyboard_;
  Cassette cassette_;
  FluxStation disks_;
  pk8000::IdeCard ide_;
  ParallelPrinter printer_;
  SlotBay bay_;
  devices::OneBitBeeper beeper_{"beeper"};
  devices::OneBitBeeper tape_sound_{"tape_out"};
  devices::Ay3891x sound_;

  std::optional<Card> wanted_card_; // none: by the media
  Card card_ = Card::None;
  std::array<std::uint8_t, 4> pages_{};
  std::array<std::uint8_t, 4> disk_code_{};
  std::uint8_t drive_latch_ = 0;

  std::array<std::array<std::size_t, kStickContacts.size()>, kSticks> stick_buttons_{};
  std::array<std::uint8_t, kSticks> sticks_{};
  bool accelerate_ = true;
  bool sound_card_ = false;

  // The instruction being run.
  std::uint8_t opcode_ = 0;
  bool fetched_ = false; // it came from memory, not from the interrupt
  bool code_in_ram_ = false;

  I8080TapeSkip tape_skip_{kLoaderWindow};
  I8080Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>(rom_), false};
};

std::uint8_t Link::fetch(std::uint16_t address) {
  const std::uint8_t opcode = machine_->read_memory(address);
  machine_->opcode_ = opcode;
  machine_->fetched_ = true;
  machine_->code_in_ram_ = machine_->page_at(address) == kRamPage;
  return opcode;
}
std::uint8_t Link::read(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->read_memory(address);
}
void Link::write(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->tape_skip_.wrote(address, value);
  machine_->write_memory(address, value);
}
std::uint8_t Link::input(std::uint8_t port) { return machine_->read_port(port); }
void Link::output(std::uint8_t port, std::uint8_t value) {
  machine_->tape_skip_.wrote(port, value);
  machine_->write_port(port, value);
}
void Link::instruction_start(std::uint16_t pc, bool interrupt) {
  if (machine_->accelerate_ && machine_->cassette_.playing()) {
    machine_->tape_skip_.at_instruction(machine_->cpu_, machine_->cassette_.deck(), machine_->clock_, pc,
                                        [this](std::uint16_t at) { return machine_->peek(at); });
  }
  machine_->debug_.instruction(pc, interrupt);
}

class Pk8000Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"pk8000",
                                "",
                                "PK8000",
                                "PK8000 (Vesta, Hobby, Sura)",
                                "Vitrine contributors",
                                "Penza's home computer: an 8080 with a BASIC, a picture and a tape near the MSX's, "
                                "disks, and a card for today's drives with most of its programs.",
                                "USSR",
                                1987};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Soviet KR580VM80A (an Intel 8080), 2.5 MHz",
         "discrete logic near a TMS9918, 256x192, 15 colours, no sprites", "beeper", "64K, 16K ROM",
         "cassette, 5.25-inch disks, CompactFlash"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      std::vector<SettingOption> models;
      for (const Model& model : kModels) {
        models.push_back({model.id, model.label});
      }
      schema.add_enum("model", "Model",
                      "The Hobby, with BASIC 1.2 (the Sura is the same machine), or the Vesta with an earlier ROM.",
                      "hobby", std::move(models));
      schema.add_enum(
          "interface", "First slot",
          "Automatic: the IDE interface when a hard disk or card is in at power-on or reset, the disk "
          "interface when drive A has a disk, and else nothing.",
          "auto", {{"auto", "Automatic"}, {"none", "Nothing"}, {"disks", "Disk interface"}, {"ide", "IDE interface"}});
      schema.add_bool("ay", "Sound card", "An AY-3-8910 at ports &14 and &15, which later programs play.", true);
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
      schema.add_int("ay_volume", "Sound card volume", "The AY-3-8910.", 75, 0, 100);
      schema.add_int("tape_volume", "Tape output volume", "The signal sent to the cassette recorder.", 0, 0, 100);
      schema.add_enum("monitor", "Monitor", "In colour, or in black and white (the luminance).", "colour",
                      {{"colour", "Colour"}, {"monochrome", "Black and white"}});
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const Model& model : kModels) {
        const std::string label = std::string(model.label) + " ROM";
        const bool required = list.empty();
        list.push_back({model.firmware, label, required, {{model.sha1, kRomSize, label}}});
      }
      list.push_back({"pk8000.fdc",
                      "PK8000 disk interface ROM",
                      false,
                      {{"fab73251b85857aaa08d3730f228312103e7e11b", kDiskRomSize, "PK8000 disk interface ROM"}}});
      constexpr std::size_t kDriveRomSize = 9322;
      list.push_back({"pk8000.ide",
                      "PK8000 IDE interface ROM, with CP/M",
                      false,
                      {{"31aefc70f539a05b3c94190a934b4708343ddb9c", kDriveRomSize, "PK8000 IDE BIOS 1.5"}}});
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> bindings = pk8000::Keyboard::bindings();
    constexpr std::array<const char*, kStickContacts.size()> kPad = {"Up", "Down", "Left", "Right", "A", "B"};
    for (std::size_t stick = 0; stick < kSticks; ++stick) {
      const std::string number = std::to_string(stick + 1);
      for (std::size_t contact = 0; contact < kPad.size(); ++contact) {
        bindings["P" + number + " " + kStickContacts[contact]] = "Pad" + number + " " + kPad[contact];
      }
    }
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Pk8000>(params);
  }
};

} // namespace

const emu::CoreFactory& pk8000_factory() {
  static const Pk8000Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
