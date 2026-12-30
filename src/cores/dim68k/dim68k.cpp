// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/microcraft/dim68k.cpp (BSD-3-Clause, R. Belmont), for the memory map, the ports, the
// video control register's bits, the colours and how the picture is read from memory
// Modifications: written anew as a machine of Vitrine's

// The Micro Craft Dimension 68000 (Dallas, 1983): a 68000 at 7.16 MHz with 256K to 16M of RAM, a 6845 with text of 40
// or 80 columns and colour graphics, two 5.25-inch drives of 400K on a uPD765, a keyboard with a processor of its own
// on a serial line (keyboard.h), and six
// slots for cards with another processor on each (a 6512, a Z80, an 8086), by which it ran the Apple II's, the Kaypro's
// and the IBM PC's programs. Its own system is CP/M-68K, which needs none of the cards.
//
//   &000000  RAM. After a reset the first 64K is the ROM and the devices instead, until &DC00 is touched.
//   &FF0000  the ROM, 8K: it starts the picture, counts the memory and loads the system
//   &FF2000  24K of RAM for graphics
//   &FF8001  6845: address, data (&FF8003); &FF8005 the picture's place in memory, high byte; &FF8009 video control
//   &FFC401  MC68681: the keyboard (channel A), the serial port (B), the printer's data (the output pins)
//   &FFC800  the speaker: any access moves its cone
//   &FFCC00  the game port
//   &FFD000  bit 7 low while the uPD765 asks for attention; &FFD001 its status, &FFD003 its data
//   &FFD005  the drives: bit 0 the motors, bit 5 the controller's terminal count
//   &FFD801  the printer's strobe
//   &FFDC00  the switch that takes the ROM out of the first 64K
//
// The text is read from the main memory at the 6845's address, two characters a word; a character with bit 7 set is
// shown reversed. See docs/dim68k.md.

#include "cores/dim68k/dim68k.h"

#include "Moira.h"
#include "cores/dim68k/keyboard.h"
#include "cores/shared/disk_station.h"
#include "cores/shared/m68000_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/parallel_printer.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/text_crtc.h"
#include "devices/io/mc68681/mc68681.h"
#include "devices/sound/beeper/one_bit_beeper.h"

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
namespace dim68k {

using namespace vitrine::emu;
using devices::Mc68681;

constexpr int kClockHz = 7'159'090;  // the 14.31818 MHz crystal, halved
constexpr int kLineCycles = 448;     // 112 characters of 8 dots at 14.3 MHz, as the ROM sets the 6845
constexpr int kFrameLines = 279;
constexpr int kFrameCycles = kFrameLines * kLineCycles; // 57.3 a second
constexpr int kDuartCycles = kLineCycles;               // how often the DUART is brought up to date

constexpr std::uint32_t kAddressMask = 0xFFFFFF;
constexpr std::uint32_t kBootSpace = 0x010000;    // where the ROM and the devices are after a reset
constexpr std::uint32_t kHighSpace = 0xFF0000;
constexpr std::uint32_t kRomSize = 0x2000;
constexpr std::size_t kRomHalf = 0x1000;
constexpr std::size_t kCharacterRomSize = 0x1000;
constexpr std::uint32_t kGraphicsRam = 0xFF2000;
constexpr std::uint32_t kGraphicsRamSize = 0x6000;
constexpr std::uint32_t kDevices = 0xFF8000;
constexpr std::size_t kKilobyte = 1024;

// The devices, by bits 15 to 10 and then 3 to 1 of their addresses.
constexpr std::uint32_t kVideoBlock = 0xFF8000;
constexpr std::uint32_t kDuartBlock = 0xFFC400;
constexpr std::uint32_t kSpeakerBlock = 0xFFC800;
constexpr std::uint32_t kGameBlock = 0xFFCC00;
constexpr std::uint32_t kFloppyBlock = 0xFFD000;
constexpr std::uint32_t kPrinterBlock = 0xFFD800;
constexpr std::uint32_t kSwitchBlock = 0xFFDC00;
constexpr std::uint32_t kBlockMask = 0xFFFC00;

// The video control register.
constexpr std::uint8_t kText = 0x80;        // else dots, a bit each
constexpr std::uint8_t kSevenDots = 0x40;   // to a character, else eight
constexpr std::uint8_t kDotClock = 0x18;    // 14, 3.58, 7 or 1.79 MHz
constexpr std::uint8_t kScreenOff = 0x04;
constexpr std::uint8_t kColour = 0x01; // the dots make a television's colours, and text can follow them

// The drives' register.
constexpr std::uint8_t kMotors = 0x01;
constexpr std::uint8_t kTerminalCount = 0x20;
constexpr std::uint8_t kNoFloppyRequest = 0x80; // read at &FFD000

// The picture: 80 characters of 8 dots, and room for 27 rows of 9 lines, in a dark border.
constexpr int kPictureWidth = 640;
constexpr int kPictureHeight = 243;
constexpr int kBorderX = 24;
constexpr int kBorderY = 10;
constexpr int kWidth = kPictureWidth + 2 * kBorderX;
constexpr int kHeight = kPictureHeight + 2 * kBorderY;
constexpr int kCharacterLines = 16; // of the character ROM

constexpr std::uint32_t kBlack = 0xFF000000;
// The sixteen colours of four dots in a row, which take one wave of the television's colour carrier, as MAME's driver
// has them from the machine's COLORDEM.BAS.
constexpr std::array<std::uint32_t, 16> kColours = {
    0xFF000000, 0xFF401CF7, 0xFFA70B40, 0xFFE628FF, 0xFF406300, 0xFF808080, 0xFFE66F00, 0xFFFF8BBF,
    0xFF007440, 0xFF1990FF, 0xFF808080, 0xFFBF9CFF, 0xFF19D700, 0xFF58F4BF, 0xFFBFE308, 0xFFFFFFFF,
};
constexpr std::uint32_t kWhite = 0xFFFFFFFF;

constexpr const char* kRomHigh = "dim68k.boot_high";
constexpr const char* kRomLow = "dim68k.boot_low";
constexpr const char* kCharacterRom = "dim68k.chargen";
constexpr const char* kKeyboardProgram = "dim68k.keyboard";
constexpr const char* kKeyboardTable = "dim68k.keyboard_table";

// 40 tracks on each of two sides, ten sectors of 512 bytes numbered from 0.
constexpr devices::DiskGeometry kDiskGeometry{40, 2, 10, 512, 0, 24};
// The drives have 80 tracks, and the system steps twice for each of a disk's 40 (the loader seeks to 8 for cylinder 4).
constexpr DiskMechanism kDiskMechanism = {devices::FloppyDriveProfile::kFloppy525, "5.25inch", true};

std::vector<std::uint8_t> firmware_data(const CoreCreateParams& params, const char* id, std::size_t size) {
  auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (!data || data->size() != size) {
    throw std::runtime_error(std::string("The Dimension 68000 needs its firmware (") + id +
                             "): see the firmware manager.");
  }
  return std::move(*data);
}

std::vector<std::uint8_t> system_rom(const CoreCreateParams& params) {
  const auto high = firmware_data(params, kRomHigh, kRomHalf);
  const auto low = firmware_data(params, kRomLow, kRomHalf);
  std::vector<std::uint8_t> rom(high.size() + low.size());
  for (std::size_t index = 0; index < high.size(); ++index) {
    rom[2 * index] = high[index];
    rom[2 * index + 1] = low[index];
  }
  return rom;
}

class Machine;

class Processor final : public Moira {
public:
  explicit Processor(Machine& machine) : machine_(machine) {}

  using Moira::sync;

  void execute_instruction() {
    try {
      execute();
    } catch (const BusError&) {
      // A second fault while the first is taken stops a 68000 (MC68000 User's Manual, "Double Bus Fault").
      flags |= State::HALTED;
      setPC(getPC0());
    }
  }

  Machine& machine_;
};

struct CpuArchive {
  StateArchive& archive;

  template <class T>
  CpuArchive& operator<<(T& value) {
    archive.sync("CPU", value);
    return *this;
  }
};

// The board. Time is the 68000's clock: Moira reports each step of a bus cycle; the DUART is brought up to it once a
// line of the picture and when it is looked at, the disk controller when it is looked at. The picture is drawn a whole
// frame at once. The class is in this file because Moira is built in a private namespace for this core.
class Machine final : public MachineBase, private OnScreenKeyboard {
public:
  explicit Machine(const CoreCreateParams& params)
      : MachineBase("Dimension 68000", kClockHz, kFrameCycles), rom_(system_rom(params)),
        characters_(firmware_data(params, kCharacterRom, kCharacterRomSize)),
        ram_(static_cast<std::size_t>(std::stoi(std::string(params.sync_settings.get_string("ram")))) * kKilobyte),
        graphics_ram_(kGraphicsRamSize), disks_(kDiskGeometry, {"img", "imd", "td0", "dsk"}, kClockHz, kDiskMechanism),
        keyboard_(controller_, firmware_data(params, kKeyboardProgram, Keyboard::kProgramSize),
                  firmware_data(params, kKeyboardTable, Keyboard::kTableSize), kClockHz),
        framebuffer_(static_cast<std::size_t>(kWidth) * kHeight, kBlack) {
    add_power_buttons();
    disks_.attach(bay_);

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
    add_domain(graphics_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<DriveActivity>(disks_);
    offer<DiskInfo>(disks_);
    offer<DriveLight>(light_);
    offer<Printer>(printer_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    printer_.begin_frame();
    keyboard_.sample(input);
    while (frame_cycle_ < kFrameCycles) {
      debug_.instruction(cpu_.getPC(), false);
      cpu_.execute_instruction();
    }
    disks_.catch_up(clock_);
    crtc_.end_frame();
    draw();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {framebuffer_.data(), kWidth, kHeight, kWidth, kPictureWidth, 480, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    speaker_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("dim68k", 1, [&] {
      CpuArchive adapter{archive};
      cpu_.serialize(adapter);
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("graphics_ram", std::span(graphics_ram_));
      archive.sync("boot", boot_);
      archive.sync("video_control", video_control_);
      archive.sync("video_high", video_high_);
      archive.sync("drives", drives_register_);
      archive.sync("count_after_byte", count_after_byte_);
      archive.sync("speaker_level", speaker_level_);
      archive.sync("next_duart", next_duart_);
      crtc_.sync_state(archive);
      duart_.sync_state(archive);
      disks_.sync_state(archive);
      keyboard_.sync_state(archive);
      printer_.sync_state(archive);
      speaker_.sync_state(archive);
    });
  }

  // ---- the bus ----
  // One bus cycle: `lanes` has a bit for each byte strobed (2 the even, high one; 1 the odd).
  std::uint16_t bus_read(std::uint32_t address, int lanes) {
    address &= kAddressMask;
    if (boot_ && address < kBootSpace) {
      if (address < kRomSize) {
        return rom_word(address);
      }
      if (is_device(address | kHighSpace)) {
        return read_device(address | kHighSpace, lanes);
      }
    }
    if (address < ram_.size()) {
      debug_.ram_access(address, false);
      const std::uint8_t* memory = &ram_[address & ~1u];
      return static_cast<std::uint16_t>((memory[0] << 8) | memory[1]);
    }
    if (address < kHighSpace) {
      return 0xFFFF;
    }
    if (address < kHighSpace + kRomSize) {
      return rom_word(address);
    }
    if (address >= kGraphicsRam && address < kGraphicsRam + kGraphicsRamSize) {
      const std::uint8_t* memory = &graphics_ram_[(address - kGraphicsRam) & ~1u];
      return static_cast<std::uint16_t>((memory[0] << 8) | memory[1]);
    }
    return is_device(address) ? read_device(address, lanes) : std::uint16_t{0xFFFF};
  }

  void bus_write(std::uint32_t address, std::uint16_t value, int lanes) {
    address &= kAddressMask;
    if (boot_ && address < kBootSpace) {
      if (address < kRomSize) {
        return;
      }
      if (is_device(address | kHighSpace)) {
        write_device(address | kHighSpace, value, lanes);
        return;
      }
    }
    std::uint8_t* memory = nullptr;
    if (address < ram_.size()) {
      debug_.ram_access(address, true);
      memory = &ram_[address & ~1u];
    } else if (address >= kGraphicsRam && address < kGraphicsRam + kGraphicsRamSize) {
      memory = &graphics_ram_[(address - kGraphicsRam) & ~1u];
    } else {
      if (is_device(address)) {
        write_device(address, value, lanes);
      }
      return;
    }
    if ((lanes & 2) != 0) {
      memory[0] = static_cast<std::uint8_t>(value >> 8);
    }
    if ((lanes & 1) != 0) {
      memory[1] = static_cast<std::uint8_t>(value & 0xFF);
    }
  }

  // Without side effects, for the tools.
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    address &= kAddressMask;
    if (boot_ && address < kRomSize) {
      return rom_[address];
    }
    if (address < ram_.size()) {
      return ram_[address];
    }
    if (address >= kHighSpace && address < kHighSpace + kRomSize) {
      return rom_[address - kHighSpace];
    }
    if (address >= kGraphicsRam && address < kGraphicsRam + kGraphicsRamSize) {
      return graphics_ram_[address - kGraphicsRam];
    }
    return 0xFF;
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    address &= kAddressMask;
    if (address < ram_.size()) {
      ram_[address] = value;
    } else if (address >= kGraphicsRam && address < kGraphicsRam + kGraphicsRamSize) {
      graphics_ram_[address - kGraphicsRam] = value;
    }
  }

  void advance(int cycles) {
    advance_clock(cycles);
    while (clock_ >= next_duart_) {
      next_duart_ += kDuartCycles;
      run_duart();
    }
  }

private:
  class SystemBus final : public MemoryDomain {
  public:
    explicit SystemBus(Machine& machine) : machine_(machine) {}
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return kAddressMask + 1ULL; }
    [[nodiscard]] Endian endian() const override { return Endian::Big; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return machine_.peek(static_cast<std::uint32_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      machine_.poke(static_cast<std::uint32_t>(address), value);
    }

  private:
    Machine& machine_;
  };

  // ---- power and reset ----
  void power_on() override {
    std::ranges::fill(ram_, std::uint8_t{0});
    std::ranges::fill(graphics_ram_, std::uint8_t{0});
    keyboard_.reset(clock_);
    next_duart_ = clock_ + kDuartCycles;
    reset_line();
  }

  void reset_line() override {
    boot_ = true;
    video_control_ = kScreenOff;
    video_high_ = 0;
    drives_register_ = 0;
    count_after_byte_ = false;
    crtc_.reset();
    duart_.reset();
    duart_.set_input(0, false); // the printer is ready
    disks_.reset(clock_);
    cpu_.setIPL(0);
    cpu_.reset();
  }

  // ---- memory ----
  [[nodiscard]] std::uint16_t rom_word(std::uint32_t address) const {
    const std::size_t offset = address & (kRomSize - 2);
    return static_cast<std::uint16_t>((rom_[offset] << 8) | rom_[offset + 1]);
  }

  [[nodiscard]] static bool is_device(std::uint32_t address) { return address >= kDevices; }

  // ---- the devices ----
  [[nodiscard]] std::uint16_t read_device(std::uint32_t address, int lanes) {
    const int reg = static_cast<int>(address >> 1);
    const bool low = (lanes & 1) != 0;
    switch (address & kBlockMask) {
    case kVideoBlock:
      if (low && (reg & 7) == 1) {
        return static_cast<std::uint16_t>(0xFF00 | crtc_.read());
      }
      return 0xFFFF;
    case kDuartBlock:
      if (!low) {
        return 0xFFFF;
      }
      polled_ = true;
      duart_.run_to(clock_);
      return static_cast<std::uint16_t>(0xFF00 | duart_.read(reg & 15));
    case kSpeakerBlock:
      move_speaker();
      return 0;
    case kFloppyBlock: {
      disks_.catch_up(clock_);
      devices::Upd765& controller = disks_.controller();
      switch (reg & 3) {
      case 0: {
        // the high byte says whether the controller asks; the low one is its status
        const int request = controller.int_line() ? 0 : kNoFloppyRequest;
        return static_cast<std::uint16_t>((request << 8) | (low ? controller.read_status() : 0xFF));
      }
      case 1: {
        if (!low) {
          return 0xFF;
        }
        const std::uint8_t value = controller.read_data();
        end_transfer();
        return value;
      }
      default:
        return 0;
      }
    }
    case kPrinterBlock:
      strobe_printer();
      return 0xFFFF;
    case kSwitchBlock:
      boot_ = false;
      return 0xFFFF;
    default: // the game port, with nothing in it, and the cards' places
      return address >= kGameBlock && address < kFloppyBlock ? std::uint16_t{0} : std::uint16_t{0xFFFF};
    }
  }

  void write_device(std::uint32_t address, std::uint16_t value, int lanes) {
    const int reg = static_cast<int>(address >> 1);
    const auto data = static_cast<std::uint8_t>(value & 0xFF);
    const bool low = (lanes & 1) != 0;
    switch (address & kBlockMask) {
    case kVideoBlock:
      if (!low) {
        break;
      }
      switch (reg & 7) {
      case 0:
        crtc_.select(data);
        break;
      case 1:
        crtc_.write(data);
        break;
      case 2:
        video_high_ = data;
        break;
      case 4:
        video_control_ = data;
        break;
      default: // the video reset
        break;
      }
      break;
    case kDuartBlock:
      if (low) {
        duart_.run_to(clock_);
        duart_.write(reg & 15, data);
      }
      break;
    case kSpeakerBlock:
      move_speaker();
      break;
    case kFloppyBlock:
      if (!low) {
        break;
      }
      disks_.catch_up(clock_);
      if ((reg & 3) == 1) {
        disks_.controller().write_data(data);
        end_transfer();
      } else if ((reg & 3) == 2) {
        if ((data & kTerminalCount) != 0 && (drives_register_ & kTerminalCount) == 0) {
          // The ROM waits for the sector's last byte, gives the pulse and only then takes the byte (&FF0D54) or
          // gives it (&FF0D88): the count ends the transfer after that byte, not before it.
          constexpr std::uint8_t kByteWaits = 0xA0; // RQM and EXM
          if ((disks_.controller().read_status() & kByteWaits) == kByteWaits) {
            count_after_byte_ = true;
          } else {
            disks_.controller().terminal_count();
          }
        }
        drives_register_ = data;
        disks_.set_motors((data & kMotors) != 0);
      }
      break;
    case kPrinterBlock:
      strobe_printer();
      break;
    case kSwitchBlock:
      boot_ = false;
      break;
    default:
      break;
    }
  }

  void end_transfer() {
    if (count_after_byte_) {
      count_after_byte_ = false;
      disks_.controller().terminal_count();
    }
  }

  void move_speaker() {
    speaker_level_ = !speaker_level_;
    speaker_.set_level(synth_, sound_time(), speaker_level_);
  }

  // The printer's data are the DUART's output register; an access here makes the strobe's pulse.
  void strobe_printer() {
    printer_.data(static_cast<std::uint8_t>(~duart_.outputs()));
    printer_.strobe(true);
    printer_.strobe(false);
  }

  // ---- the DUART and the keyboard ----
  void run_duart() {
    duart_.run_to(clock_);
    duart_.take_sent(Mc68681::kChannelA); // to the keyboard, which doesn't listen
    duart_.take_sent(Mc68681::kChannelB); // nothing is on the serial port
    // the keyboard's processor, and what its line has brought to channel A
    keyboard_.run_to(clock_);
    while (const auto byte = keyboard_.take()) {
      duart_.receive(Mc68681::kChannelA, *byte);
    }
  }

  // ---- the picture ----
  void draw() {
    std::ranges::fill(framebuffer_, kBlack);
    if ((video_control_ & kScreenOff) != 0) {
      return;
    }
    const int dots = (video_control_ & kSevenDots) != 0 ? 7 : 8;
    const int columns = std::min(crtc_.columns(), kPictureWidth / dots);
    const int lines = std::min(crtc_.lines(), kCharacterLines);
    const int rows = std::min(crtc_.rows(), kPictureHeight / std::max(lines, 1));
    if (columns <= 0 || rows <= 0) {
      return;
    }
    // a slower dot clock makes wider dots: as many times wider as fit
    constexpr std::array<int, 4> kDotWidths = {1, 4, 2, 8};
    const int clock_width = kDotWidths[static_cast<std::size_t>((video_control_ & kDotClock) >> 3)];
    const int width = std::min(clock_width, kPictureWidth / (columns * dots));
    const int left = kBorderX + (kPictureWidth - columns * dots * width) / 2;
    const int top = kBorderY + (kPictureHeight - rows * lines) / 2;
    // The colours stop where the 6845 finds its cursor's address, so that the lines of text below a picture are white.
    // The cursor itself isn't shown: the ROM reverses a character.
    bool colour = (video_control_ & kColour) != 0;
    const bool text = (video_control_ & kText) != 0;
    const int white_from = crtc_.cursor();
    for (int row = 0; row < rows; ++row) {
      for (int line = 0; line < lines; ++line) {
        std::array<bool, kPictureWidth> lit{};
        std::size_t colour_until = 0;
        std::size_t at = 0;
        for (int column = 0; column < columns; ++column) {
          const int place = (crtc_.start() + row * crtc_.columns() + column) & 0x3FFF;
          colour = colour && !(place == white_from && crtc_.cursor_on_line(line));
          const int bits = text ? character_dots(place, line) : graphics_dots(place, line);
          for (int dot = 0; dot < dots * width; ++dot, ++at) {
            lit[at] = (bits & (0x80 >> (dot / width))) != 0;
          }
          colour_until = colour ? at : colour_until;
        }
        draw_line(std::span(lit).first(at), colour_until,
                  &framebuffer_[static_cast<std::size_t>(top + row * lines + line) * kWidth +
                                static_cast<std::size_t>(left)]);
      }
    }
  }

  [[nodiscard]] std::uint8_t shown_byte(std::size_t address) const {
    address += static_cast<std::size_t>(video_high_) << 16;
    return address < ram_.size() ? ram_[address] : std::uint8_t{0};
  }

  [[nodiscard]] int character_dots(int place, int line) const {
    const std::uint8_t character = shown_byte(static_cast<std::size_t>(place));
    const int bits =
        characters_[static_cast<std::size_t>(character) * kCharacterLines + static_cast<std::size_t>(line)];
    return (character & 0x80) != 0 ? bits ^ 0xFF : bits;
  }

  // The lines of a row are 16K apart, four at the most, as the boot ROM plots them.
  [[nodiscard]] int graphics_dots(int place, int line) const {
    return shown_byte(static_cast<std::size_t>((line & 3) << 14 | place));
  }

  // A dot's colour comes from the four at 14 MHz around it, by their places in the carrier's wave.
  static void draw_line(std::span<const bool> lit, std::size_t colour_until, std::uint32_t* out) {
    for (std::size_t x = 0; x < lit.size(); ++x) {
      if (x >= colour_until) {
        out[x] = lit[x] ? kWhite : kBlack;
        continue;
      }
      std::size_t wave = 0;
      const std::size_t first = x == 0 ? 0 : x - 1;
      for (std::size_t near = first; near < first + 4; ++near) {
        if (near < lit.size() && lit[near]) {
          wave |= std::size_t{8} >> (near % 4);
        }
      }
      out[x] = kColours[wave];
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"terminal"}; }

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> characters_;
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> graphics_ram_;
  Processor cpu_{*this};
  TextCrtc crtc_;
  Mc68681 duart_{kClockHz};
  Upd765Station disks_;
  DiskLight light_{disks_};
  Keyboard keyboard_;
  ParallelPrinter printer_;
  devices::OneBitBeeper speaker_{"speaker"};
  SlotBay bay_;
  std::vector<std::uint32_t> framebuffer_;

  bool boot_ = true; // the ROM and the devices are in the first 64K
  std::uint8_t video_control_ = kScreenOff;
  std::uint8_t video_high_ = 0;
  std::uint8_t drives_register_ = 0;
  bool count_after_byte_ = false; // the terminal count waits for the byte that the controller has ready
  bool speaker_level_ = false;
  std::int64_t next_duart_ = 0;

  M68000Debug<Processor> debug_{cpu_, clock_};
  SystemBus bus_{*this};
  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain rom_domain_{"ROM", rom_, false};
  ByteSpanDomain graphics_domain_{"Graphics RAM", graphics_ram_};
};

Machine& board(const Moira& cpu) { return static_cast<const Processor&>(cpu).machine_; }

void Moira::sync(int cycles) {
  clock += cycles;
  board(*this).advance(cycles);
}

std::uint8_t Moira::read8(std::uint32_t address) const {
  const bool odd = (address & 1) != 0;
  const std::uint16_t word = board(*this).bus_read(address, odd ? 1 : 2);
  return static_cast<std::uint8_t>(odd ? word & 0xFF : word >> 8);
}
std::uint16_t Moira::read16(std::uint32_t address) const { return board(*this).bus_read(address, 3); }
std::uint32_t Moira::read32(std::uint32_t address) const {
  const std::uint32_t high = read16(address);
  return (high << 16) | read16(address + 2);
}
void Moira::write8(std::uint32_t address, std::uint8_t value) const {
  // a byte goes out on both halves of the bus
  board(*this).bus_write(address, static_cast<std::uint16_t>((value << 8) | value), (address & 1) != 0 ? 1 : 2);
}
void Moira::write16(std::uint32_t address, std::uint16_t value) const { board(*this).bus_write(address, value, 3); }
void Moira::write32(std::uint32_t address, std::uint32_t value) const {
  write16(address, static_cast<std::uint16_t>(value >> 16));
  write16(address + 2, static_cast<std::uint16_t>(value & 0xFFFF));
}
std::uint16_t Moira::read16Dasm(std::uint32_t address) const {
  return static_cast<std::uint16_t>((board(*this).peek(address) << 8) | board(*this).peek(address + 1));
}

#define VITRINE_MOIRA_HOST_SYNC
#define VITRINE_MOIRA_HOST_READ16_DASM
#include "moira_hooks.h"

class Dim68kFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"dim68k",
                                "",
                                "Micro Craft Dimension 68000",
                                "Dimension 68000",
                                "R. Belmont, Vitrine contributors",
                                "A 68000 computer that was meant to imitate other computers by adding cards with their "
                                "processors. Vitrine runs its own CP/M-68K from 5.25-inch disks.",
                                "Micro Craft",
                                1983};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"dim68k", "Motorola 68000, 7.16 MHz", "Motorola 6845: text of 40 or 80 columns, 640 x 240 dots, 16 colours",
         "a speaker moved by the program", "256K to 2M", "two 5.25\" floppy disks of 400K (uPD765)"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The one machine there was, without its processor cards.", "dim68k",
                      {{"dim68k", "Dimension 68000"}});
      schema.add_enum("ram", "Memory", "The RAM on the board and its expansion.", "512",
                      {{"256", "256K"}, {"512", "512K"}, {"1024", "1M"}, {"2048", "2M"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The speaker.", 50, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {kRomHigh,
         "Dimension 68000 boot ROM, high bytes (MC104)",
         true,
         {{"43e15d9ebe1c9c1bf1bcfc1be3899a49e6748200", kRomHalf, "mc104"}}},
        {kRomLow,
         "Dimension 68000 boot ROM, low bytes (MC103E)",
         true,
         {{"5c4bb79ad22def721a22eb63dd05e0391c8082be", kRomHalf, "mc103e"}}},
        {kCharacterRom,
         "Dimension 68000 characters (MC105E)",
         true,
         {{"844bfa579293d7c3442fcbfa21bda75fff930394", kCharacterRomSize, "mc105e"}}},
        {kKeyboardProgram,
         "Dimension 68000 keyboard: the 8048's program",
         true,
         {{"a0a356e355b4df6c9565d186e2c878a6302de1b8", Keyboard::kProgramSize, "20-08048-399"}}},
        {kKeyboardTable,
         "Dimension 68000 keyboard: the codes' EPROM (MC114)",
         true,
         {{"d1e87c8ccd17e4e2249fe89f13111ec881b7ebae", Keyboard::kTableSize, "mc114 rev A"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return Keyboard::bindings(); }

  std::unique_ptr<emu::Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Machine>(params);
  }
};

} // namespace dim68k

const emu::CoreFactory& dim68k_factory() {
  static const dim68k::Dim68kFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
