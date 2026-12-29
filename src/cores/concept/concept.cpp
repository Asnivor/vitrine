// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Raphael Nabet, Brett Wyer
// Derived from: MAME @ db241df3f0
//               src/mame/concept/concept.cpp and concept_m.cpp (the memory map, the I/O decoding, the VIA's ports,
// the interrupt levels and where the picture is in memory), and src/devices/bus/a2bus/corvfdc01.cpp (BSD-3-Clause,
// R. Belmont: the floppy card's two registers)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The Corvus Concept (Corvus Systems, San Jose, 1982): a 68000 at 8.18 MHz with 512K of RAM, a picture of 720 by 560
// dots on a monitor that could be turned on its side, a keyboard with a processor of its own, two serial ports, a
// clock, a simple sound, and four slots of the Apple II's shape for disk controllers. It was made to work on Corvus's
// Omninet with Corvus's hard disks; its own system is CCOS, a Pascal system with windows and labelled function keys.
//
//   &000000  the boot ROM's first eight bytes, then 4K of static RAM
//   &010000  the boot ROM, 8K
//   &020000  MACSBUG, 8K, where fitted
//   &030000  input and output, on the low byte of each word, in 512 bytes each:
//     &030000  the slots' registers, 32 bytes a slot: slot 4's at &030080
//     &030200  the slots' ROMs, 512 bytes each: slot 1 to slot 4
//     &030A00  the slots' interrupt requests
//     &030C00  the clock's register, the one that &030FA1 chose
//     &030E00  the board's own: the keyboard's 6551 (&030F01), the two serial ports' (&030F21, &030F41), the 6522
//              (&030F61), the clock's address latch (&030F81), and Omninet's strobes
//   &080000  512K of RAM. The picture is its first 54K, 96 bytes a line, scanned from the far end.
//
// Interrupts, all by autovector: 6 the keyboard, 5 the 6522, 4 and 2 the serial ports, 3 Omninet (not here), 1 the
// slots.
//
// Slot 4 has Corvus's 8-inch floppy controller, a WD1793 with a register beside it for the drive and for DRQ and INT,
// which the program watches: single density, 77 tracks of 26 sectors of 128 bytes. The chip follows the disk's cells
// (cores/shared/flux_station.h), as a single density disk needs. See docs/concept.md.

#include "cores/concept/concept.h"

#include "Moira.h"
#include "cores/concept/keyboard.h"
#include "cores/cpm/mono_screen.h"
#include "cores/shared/calendar.h"
#include "cores/shared/flux_station.h"
#include "cores/shared/m68000_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/io/mos6551/mos6551.h"
#include "devices/io/via6522/via6522.h"
#include "devices/rtc/mm58174/mm58174.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "devices/storage/floppy/media/fm_format.h"
#include "devices/storage/floppy/media/mfm_format.h"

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
namespace corvus {

using namespace vitrine::emu;

constexpr int kClockHz = 8'182'000;        // the 16.364 MHz crystal, halved
constexpr int kLineCycles = 236;           // 944 dots of 32.728 MHz
constexpr int kFrameLines = 578;
constexpr int kFrameCycles = kFrameLines * kLineCycles; // 59.98 a second
constexpr int kViaHalfCycle = 4;           // the 6522's clock is an eighth of the 68000's
constexpr int kKeyboardCycles = kClockHz / 60; // a byte from the keyboard: ten bits at about 600 baud

constexpr std::uint32_t kAddressMask = 0xFFFFFF;
constexpr std::uint32_t kVectors = 8; // the ROM's, in the static RAM's first place
constexpr std::uint32_t kStaticRamSize = 0x1000;
constexpr std::uint32_t kBootRom = 0x010000;
constexpr std::uint32_t kMacsbug = 0x020000;
constexpr std::uint32_t kRomSize = 0x2000;
constexpr std::size_t kRomHalf = 0x1000;
constexpr std::uint32_t kIo = 0x030000;
constexpr std::uint32_t kIoEnd = 0x040000;
constexpr std::uint32_t kRam = 0x080000;
constexpr std::uint32_t kRamSize = 0x080000;

// The picture.
constexpr int kWidth = 720;
constexpr int kHeight = 560;
constexpr int kLineBytes = 96; // 768 dots, of which the first 48 aren't shown
constexpr int kHiddenDots = 48;
constexpr int kBorderX = 24;
constexpr int kBorderY = 20;

// The eight parts of the input and output space.
enum IoPart { kSlotRegisters = 0, kSlotRom1, kSlotRom2, kSlotRom3, kSlotRom4, kSlotRequests, kClockData, kBoard };
// The board's own devices, 32 bytes each.
enum BoardDevice { kKeyboardPort = 0, kSerial0, kSerial1, kVia, kClockAddress, kOmninet, kOmninetOff, kIoStrobe };
constexpr std::uint32_t kFloppySlot = 4;

// The clock's latch: its low four bits are the register's address, taken as bit 4 falls.
constexpr std::uint8_t kClockStrobe = 0x10;

// The 6522's port A: bit 0 says that Omninet's processor is ready, and the serial ports' lines are all low.
constexpr std::uint8_t kOmninetReady = 0x01;
// And its port B: the two boot switches are inputs.
constexpr std::uint8_t kBootSwitches = 0xC0;

// The floppy card's own register, as read...
constexpr std::uint8_t kCardDataRequest = 0x01;
constexpr std::uint8_t kCardInterrupt = 0x02;
constexpr std::uint8_t kCardEightInch = 0x20;
constexpr std::uint8_t kCardDiskNotChanged = 0x40;
// ...and as written.
constexpr std::uint8_t kCardSide = 0x01;
constexpr std::uint8_t kCardDriveLow = 0x02;
constexpr std::uint8_t kCardDriveHigh = 0x10;
constexpr std::uint8_t kCardSingleDensity = 0x80; // the boot ROM writes C0 before it reads a disk (&0116D4)
constexpr int kCardLocal = 0;      // the register's place
constexpr int kCardController = 8; // and the WD1793's four
constexpr int kControllerRegisters = 4;
constexpr std::size_t kCardRomSize = 0x20;

// The 68000's levels.
constexpr int kKeyboardLevel = 6;
constexpr int kViaLevel = 5;
constexpr int kSerial0Level = 4;
constexpr int kSerial1Level = 2;

struct RomVersion {
  const char* id;
  const char* label;
  const char* high;
  const char* high_sha1;
  const char* low;
  const char* low_sha1;
};

constexpr std::array<RomVersion, 3> kRoms = {{
    {"8", "Level 8", "concept.boot8_high", "b20ba18564672196076e46507020c6d69a640a2f", "concept.boot8_low",
     "de0c7eaacaf4c0652aa45e523cebce2b2993c437"},
    {"7", "Level 7", "concept.boot7_high", "b12e1580220242d34eafed1b486cebd89e823c8b", "concept.boot7_low",
     "0ea12ef13b0d11fcd83b306b3a1bb8014ba910c0"},
    {"6", "Level 6", "concept.boot6_high", "1199a38ef3e94f695e8da6a7c80c6432da3cb80c", "concept.boot6_low",
     "c3278bf23b3b1c35ea1e3da48a05e877862a8345"},
}};
constexpr const char* kMacsbugHigh = "concept.macsbug_high";
constexpr const char* kMacsbugLow = "concept.macsbug_low";
constexpr const char* kFloppyCardRom = "concept.fdc01";

// A disk: one side of 77 tracks in single density, 26 sectors of 128 bytes (IBM's 3740 layout).
constexpr int kDiskTracks = 77;
constexpr int kDiskSectors = 26;
constexpr std::size_t kDiskSectorSize = 128;
constexpr std::size_t kDiskBytes = kDiskTracks * kDiskSectors * kDiskSectorSize;
constexpr int kDrives = 2; // of the card's four

// The disk's sectors one after another, as the images of these disks are; or a format that says what it is.
devices::FluxDisk read_disk(std::span<const std::uint8_t> image) {
  if (image.size() != kDiskBytes) {
    return devices::load_disk_image(image);
  }
  devices::FluxDisk disk;
  std::size_t at = 0;
  for (int track = 0; track < kDiskTracks; ++track) {
    std::vector<devices::TrackSector> sectors(static_cast<std::size_t>(kDiskSectors));
    for (int index = 0; index < kDiskSectors; ++index) {
      devices::TrackSector& sector = sectors[static_cast<std::size_t>(index)];
      sector.c = static_cast<std::uint8_t>(track);
      sector.r = static_cast<std::uint8_t>(index + 1);
      sector.data.assign(image.begin() + static_cast<std::ptrdiff_t>(at),
                         image.begin() + static_cast<std::ptrdiff_t>(at + kDiskSectorSize));
      at += kDiskSectorSize;
    }
    // an 8-inch drive's track: single density at 250 kbit/s, 360 turns a minute
    disk.set_track(track, 0, devices::build_fitting_track(sectors, true, true));
  }
  return disk;
}

// And a written disk back as its sectors.
std::optional<MediaBay::Written> write_disk(const devices::FluxDisk& disk) {
  std::vector<std::uint8_t> raw(kDiskBytes, 0);
  devices::WeakBitRng random;
  for (int track = 0; track < kDiskTracks; ++track) {
    const auto recorded = disk.track(track, 0);
    if (!recorded) {
      continue;
    }
    for (const auto& sector : devices::fm_format::decode_sectors(*recorded, random)) {
      if (sector.r < 1 || sector.r > kDiskSectors || !sector.has_data) {
        continue;
      }
      const std::size_t place = (static_cast<std::size_t>(track) * kDiskSectors + (sector.r - 1u)) * kDiskSectorSize;
      std::copy_n(sector.data.begin(), std::min(kDiskSectorSize, sector.data.size()),
                  raw.begin() + static_cast<std::ptrdiff_t>(place));
    }
  }
  return MediaBay::Written{std::move(raw), "img"};
}

FluxStationSetup disk_setup() {
  FluxStationSetup setup;
  setup.clock_hz = kClockHz;
  setup.extensions = {"img", "imd", "td0"};
  setup.written_as = "img";
  setup.load = [](std::span<const std::uint8_t> image, std::string_view /*name*/) { return read_disk(image); };
  setup.save = [](const devices::FluxDisk& disk, std::string_view /*name*/) { return write_disk(disk); };
  // Drives of 500 kbit/s and 360 turns a minute stand in for the 8-inch ones, which they match.
  setup.profile = [](const devices::FluxDisk* /*disk*/) { return devices::FloppyDriveProfile::kFloppy2Hd; };
  return setup;
}

const RomVersion& version_of(std::string_view id) {
  const auto found = std::ranges::find_if(kRoms, [&](const RomVersion& rom) { return id == rom.id; });
  return found != kRoms.end() ? *found : kRoms.front();
}

std::vector<std::uint8_t> firmware_data(const CoreCreateParams& params, const char* id, std::size_t size) {
  auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (!data || data->size() != size) {
    throw std::runtime_error(std::string("The Corvus Concept needs its firmware (") + id +
                             "): see the firmware manager.");
  }
  return std::move(*data);
}

// A ROM of two chips, the high bytes in one.
std::vector<std::uint8_t> rom_pair(const CoreCreateParams& params, const char* high_id, const char* low_id) {
  const auto high = firmware_data(params, high_id, kRomHalf);
  const auto low = firmware_data(params, low_id, kRomHalf);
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

// The board. Time is the 68000's clock: Moira reports each step of a bus cycle and the 6522 is brought up to it, each
// half of its own clock; the disk controller and the clock chip when they are looked at. The class is in this file
// because Moira is built in a private namespace for this core.
class Machine final : public MachineBase, private OnScreenKeyboard {
public:
  explicit Machine(const CoreCreateParams& params)
      : MachineBase("Corvus Concept", kClockHz, kFrameCycles),
        rom_(rom_pair(params, version_of(params.sync_settings.get_string("rom")).high,
                      version_of(params.sync_settings.get_string("rom")).low)),
        macsbug_(params.sync_settings.get_bool("macsbug") ? rom_pair(params, kMacsbugHigh, kMacsbugLow)
                                                          : std::vector<std::uint8_t>{}),
        card_rom_(firmware_data(params, kFloppyCardRom, kCardRomSize)), ram_(kRamSize),
        boot_switches_(params.sync_settings.get_string("boot") == "floppy" ? kBootSwitches : std::uint8_t{0}),
        disks_(disk_setup()), keyboard_(controller_) {
    const auto start = Calendar::from_text(params.sync_settings.get_string("clock_start"));
    if (!start) {
      throw std::runtime_error("The Corvus Concept's clock setting must be a date and time: YYYY-MM-DD HH:MM:SS.");
    }
    // the chip's Sunday is day 1
    clock_chip_.set_time(start->year, start->month, start->day, start->weekday + 1, start->hour, start->minute);
    add_power_buttons();
    disks_.attach(bay_);
    disks_.controller().set_1791(true);         // a WD1793, with the drive's READY in its status
    disks_.controller().set_high_density(true); // an 8-inch drive's: the chip at 2 MHz, 250 kbit/s in single density
    via_.set_shift_register(true);

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(static_domain_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<DriveActivity>(disks_);
    offer<DiskInfo>(disks_);
    offer<DriveLight>(disks_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    while (frame_cycle_ < kFrameCycles) {
      debug_.instruction(cpu_.getPC(), false);
      cpu_.execute_instruction();
    }
    disks_.catch_up(clock_);
    clock_chip_.run_to(clock_);
    draw();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return screen_.view(); }

  void put_settings(const SettingsValues& settings) override {
    screen_.set_phosphor(settings.get_string("phosphor"));
    speaker_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("concept", 1, [&] {
      CpuArchive adapter{archive};
      cpu_.serialize(adapter);
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("static_ram", std::span(static_ram_));
      archive.sync("clock_latch", clock_latch_);
      archive.sync("clock_address", clock_address_);
      archive.sync("card_command", card_command_);
      archive.sync("interrupt_level", interrupt_level_);
      archive.sync("next_via_edge", next_via_edge_);
      archive.sync("via_rises", via_rises_);
      archive.sync("next_key", next_key_);
      via_.sync_state(archive);
      archive.section("keyboard_port", 1, [&] { keyboard_port_.sync_state(archive); });
      archive.section("serial0", 1, [&] { serial_[0].sync_state(archive); });
      archive.section("serial1", 1, [&] { serial_[1].sync_state(archive); });
      clock_chip_.sync_state(archive, "clock_chip");
      disks_.sync_state(archive);
      keyboard_.sync_state(archive);
      speaker_.sync_state(archive);
    });
  }

  // ---- the bus ----
  // One bus cycle: `lanes` has a bit for each byte strobed (2 the even, high one; 1 the odd).
  std::uint16_t bus_read(std::uint32_t address, int lanes) {
    address &= kAddressMask;
    if (address >= kRam && address < kRam + kRamSize) {
      debug_.ram_access(address, false);
      const std::uint8_t* memory = &ram_[(address - kRam) & ~1u];
      return static_cast<std::uint16_t>((memory[0] << 8) | memory[1]);
    }
    if (address < kStaticRamSize) {
      const std::uint8_t* memory = address < kVectors ? &rom_[address & ~1u] : &static_ram_[address & ~1u];
      return static_cast<std::uint16_t>((memory[0] << 8) | memory[1]);
    }
    if (address >= kIo && address < kIoEnd) {
      return (lanes & 1) != 0 ? read_io(address) : std::uint16_t{0};
    }
    if (const std::vector<std::uint8_t>* rom = rom_at(address)) {
      const std::size_t offset = address & (kRomSize - 2);
      return static_cast<std::uint16_t>(((*rom)[offset] << 8) | (*rom)[offset + 1]);
    }
    return 0;
  }

  void bus_write(std::uint32_t address, std::uint16_t value, int lanes) {
    address &= kAddressMask;
    std::uint8_t* memory = nullptr;
    if (address >= kRam && address < kRam + kRamSize) {
      debug_.ram_access(address, true);
      memory = &ram_[(address - kRam) & ~1u];
    } else if (address >= kVectors && address < kStaticRamSize) {
      memory = &static_ram_[address & ~1u];
    } else {
      if (address >= kIo && address < kIoEnd && (lanes & 1) != 0) {
        write_io(address, static_cast<std::uint8_t>(value & 0xFF));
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
    if (address >= kRam && address < kRam + kRamSize) {
      return ram_[address - kRam];
    }
    if (address < kStaticRamSize) {
      return address < kVectors ? rom_[address] : static_ram_[address];
    }
    if (const std::vector<std::uint8_t>* rom = rom_at(address)) {
      return (*rom)[address & (kRomSize - 1)];
    }
    return 0;
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    address &= kAddressMask;
    if (address >= kRam && address < kRam + kRamSize) {
      ram_[address - kRam] = value;
    } else if (address >= kVectors && address < kStaticRamSize) {
      static_ram_[address] = value;
    }
  }

  void advance(int cycles) {
    advance_clock(cycles);
    while (clock_ >= next_via_edge_) {
      next_via_edge_ += kViaHalfCycle;
      via_edge();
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
    static_ram_.fill(0);
    keyboard_.reset();
    next_via_edge_ = clock_ + kViaHalfCycle;
    via_rises_ = true;
    next_key_ = 0;
    reset_line();
  }

  void reset_line() override {
    via_.reset();
    keyboard_port_.reset();
    serial_[0].reset();
    serial_[1].reset();
    clock_latch_ = 0;
    clock_address_ = 0;
    card_command_ = 0;
    disks_.catch_up(clock_);
    disks_.controller().reset();
    select_drive();
    speaker_.set_level(synth_, sound_time(), false);
    interrupt_level_ = 0;
    cpu_.setIPL(0);
    cpu_.reset();
  }

  // ---- memory ----
  [[nodiscard]] const std::vector<std::uint8_t>* rom_at(std::uint32_t address) const {
    if (address >= kBootRom && address < kBootRom + kRomSize) {
      return &rom_;
    }
    if (address >= kMacsbug && address < kMacsbug + kRomSize && !macsbug_.empty()) {
      return &macsbug_;
    }
    return nullptr;
  }

  // ---- input and output ----
  [[nodiscard]] std::uint16_t read_io(std::uint32_t address) {
    const int reg = static_cast<int>(address >> 1);
    switch ((address >> 9) & 7) {
    case kSlotRegisters:
      return ((address >> 5) & 7) == kFloppySlot ? read_card(reg & 15) : std::uint16_t{0xFF};
    case kSlotRom4:
      return card_rom_[static_cast<std::size_t>(reg) % kCardRomSize];
    case kSlotRequests:
      return 0xFF; // no card asks for an interrupt
    case kClockData:
      if ((clock_latch_ & kClockStrobe) == 0) {
        clock_chip_.run_to(clock_);
        return clock_chip_.read(clock_address_);
      }
      return 0;
    case kBoard:
      return read_board(address, reg);
    default: // the other slots are empty
      return 0;
    }
  }

  void write_io(std::uint32_t address, std::uint8_t value) {
    const int reg = static_cast<int>(address >> 1);
    switch ((address >> 9) & 7) {
    case kSlotRegisters:
      if (((address >> 5) & 7) == kFloppySlot) {
        write_card(reg & 15, value);
      }
      break;
    case kClockData:
      if ((clock_latch_ & kClockStrobe) == 0) {
        clock_chip_.run_to(clock_);
        clock_chip_.write(clock_address_, value);
      }
      break;
    case kBoard:
      write_board(address, reg, value);
      break;
    default:
      break;
    }
  }

  [[nodiscard]] std::uint16_t read_board(std::uint32_t address, int reg) {
    std::uint8_t value = 0;
    switch ((address >> 5) & 7) {
    case kKeyboardPort:
      polled_ = true;
      value = keyboard_port_.read(reg & 3);
      break;
    case kSerial0:
      value = serial_[0].read(reg & 3);
      break;
    case kSerial1:
      value = serial_[1].read(reg & 3);
      break;
    case kVia:
      set_via_inputs();
      value = via_.read(reg & 15);
      break;
    default: // the clock's latch is only written; Omninet isn't here
      break;
    }
    update_interrupts();
    return value;
  }

  void write_board(std::uint32_t address, int reg, std::uint8_t value) {
    switch ((address >> 5) & 7) {
    case kKeyboardPort:
      keyboard_port_.write(reg & 3, value);
      keyboard_port_.sent.clear(); // to the lamp in the BREAK key, which isn't shown
      break;
    case kSerial0:
      serial_[0].write(reg & 3, value);
      serial_[0].sent.clear(); // nothing is on either line
      break;
    case kSerial1:
      serial_[1].write(reg & 3, value);
      serial_[1].sent.clear();
      break;
    case kVia:
      via_.write(reg & 15, value);
      break;
    case kClockAddress:
      if ((clock_latch_ & kClockStrobe) != 0 && (value & kClockStrobe) == 0) {
        clock_address_ = static_cast<std::uint8_t>(value & 15);
      }
      clock_latch_ = value;
      break;
    default:
      break;
    }
    update_interrupts();
  }

  // ---- the floppy controller card ----
  [[nodiscard]] int selected_drive() const {
    return ((card_command_ & kCardDriveHigh) != 0 ? 2 : 0) | ((card_command_ & kCardDriveLow) != 0 ? 1 : 0);
  }

  void select_drive() {
    const int drive = selected_drive();
    disks_.controller().select(drive < kDrives ? drive : -1, card_command_ & kCardSide,
                               (card_command_ & kCardSingleDensity) == 0);
    for (int index = 0; index < kDrives; ++index) {
      // An 8-inch drive's motor always turns: the register's bit 5, which the ROM sets when it has done (&0116A6),
      // is not followed, for the ROM gives a stopped motor no time to start.
      disks_.drive(index).motor_on = true;
    }
  }

  [[nodiscard]] std::uint16_t read_card(int reg) {
    disks_.catch_up(clock_);
    devices::Wd1772& controller = disks_.controller();
    if (reg >= kCardController && reg < kCardController + kControllerRegisters) {
      return controller.read(reg - kCardController);
    }
    if (reg != kCardLocal) {
      return 0xFF;
    }
    int status = kCardEightInch;
    if (controller.drq()) {
      status |= kCardDataRequest;
    }
    if (controller.intrq()) {
      status |= kCardInterrupt;
    }
    const int drive = selected_drive();
    if (drive < kDrives && disks_.disk(drive) != nullptr) {
      status |= kCardDiskNotChanged;
    }
    return static_cast<std::uint16_t>(status);
  }

  void write_card(int reg, std::uint8_t value) {
    disks_.catch_up(clock_);
    if (reg >= kCardController && reg < kCardController + kControllerRegisters) {
      disks_.controller().write(reg - kCardController, value);
    } else if (reg == kCardLocal) {
      card_command_ = value;
      select_drive();
    }
  }

  // ---- the 6522, the keyboard's line and the interrupts ----
  // The pins that the board drives: an input that it doesn't is left high by the chip.
  void set_via_inputs() {
    via_.a.p = static_cast<std::uint8_t>(via_.a.p & (kOmninetReady | via_.a.ddr));
    via_.b.p = static_cast<std::uint8_t>(via_.b.p & (boot_switches_ | via_.b.ddr));
  }

  // One edge of the 6522's clock.
  void via_edge() {
    if (via_rises_) {
      via_.phi2_leading();
      set_via_inputs();
    } else {
      set_via_inputs();
      via_.phi2_trailing();
      speaker_.set_level(synth_, sound_time(), via_.b.c2 != 0); // CB2, which the shift register drives
      // The keyboard sends a byte in ten bits' time, and waits for the last one to be taken.
      if (clock_ >= next_key_ && !keyboard_port_.receive_full()) {
        if (const auto code = keyboard_.take()) {
          keyboard_port_.receive(*code);
          next_key_ = clock_ + kKeyboardCycles;
        }
      }
    }
    via_rises_ = !via_rises_;
    update_interrupts();
  }

  void update_interrupts() {
    int level = 0;
    if (keyboard_port_.irq()) {
      level = kKeyboardLevel;
    } else if (via_.irq()) {
      level = kViaLevel;
    } else if (serial_[0].irq()) {
      level = kSerial0Level;
    } else if (serial_[1].irq()) {
      level = kSerial1Level;
    }
    if (level != interrupt_level_) {
      interrupt_level_ = level;
      cpu_.setIPL(static_cast<std::uint8_t>(level));
    }
  }

  // ---- the picture ----
  // The tube is scanned from the memory's far end: the first dot in memory is the last one of the bottom line.
  void draw() {
    const std::uint32_t paper = screen_.ink(cpm::MonoScreen::kDark);
    const std::uint32_t ink = screen_.ink(cpm::MonoScreen::kBright);
    for (int y = 0; y < kHeight; ++y) {
      std::uint32_t* line = screen_.line(kHeight - 1 - y);
      const std::uint8_t* bytes = &ram_[static_cast<std::size_t>(y) * kLineBytes];
      for (int x = 0; x < kWidth; ++x) {
        const int dot = x + kHiddenDots;
        line[kWidth - 1 - x] = (bytes[dot >> 3] & (0x80 >> (dot & 7))) != 0 ? ink : paper;
      }
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"terminal"}; }

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> macsbug_;
  std::vector<std::uint8_t> card_rom_;
  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, kStaticRamSize> static_ram_{};
  const std::uint8_t boot_switches_; // as the 6522's port B has them
  Processor cpu_{*this};
  devices::Via6522 via_;
  devices::Mos6551 keyboard_port_;
  std::array<devices::Mos6551, 2> serial_;
  devices::Mm58174 clock_chip_{kClockHz / 10}; // its time is counted in tenths of a second
  FluxStation disks_;
  Keyboard keyboard_;
  devices::OneBitBeeper speaker_{"speaker"};
  cpm::MonoScreen screen_{kWidth, kHeight, kBorderX, kBorderY};
  SlotBay bay_;

  std::uint8_t clock_latch_ = 0;
  std::uint8_t clock_address_ = 0;
  std::uint8_t card_command_ = 0;
  int interrupt_level_ = 0;
  std::int64_t next_via_edge_ = 0;
  bool via_rises_ = true;
  std::int64_t next_key_ = 0; // when the keyboard may send again

  M68000Debug<Processor> debug_{cpu_, clock_};
  SystemBus bus_{*this};
  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain static_domain_{"Static RAM", static_ram_};
  ByteSpanDomain rom_domain_{"ROM", rom_, false};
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

class ConceptFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"concept",
                                "",
                                "Corvus Concept",
                                "Concept",
                                "Raphael Nabet, Brett Wyer, R. Belmont, Vitrine contributors",
                                "Corvus's 68000 workstation with a page-sized picture of 720 by 560 dots, labelled "
                                "function keys and CCOS, its Pascal system with windows, from 8-inch floppies.",
                                "Corvus Systems",
                                1982};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"concept", "Motorola 68000, 8.18 MHz", "720x560 dots, black and white",
         "a speaker on the 6522's shift register", "512K, and 4K of static RAM", "8\" floppy disks of 250K (WD1793)"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The one machine of this board, with 512K.", "concept",
                      {{"concept", "Corvus Concept"}});
      std::vector<SettingOption> options;
      for (const RomVersion& rom : kRoms) {
        options.push_back({rom.id, rom.label});
      }
      schema.add_enum("rom", "Boot ROM", "The level of the boot ROM.", kRoms.front().id, std::move(options));
      schema.add_enum("boot", "Starts from", "The two boot switches on the board.", "floppy",
                      {{"floppy", "The floppy disk"}, {"prompt", "Asks which device"}});
      schema.add_bool("macsbug", "MACSBUG ROM",
                      "Motorola's debugger in the second ROM socket, on the first serial port.", false);
      schema.add_string("clock_start", "Clock start",
                        "The date and time the clock chip starts at, as YYYY-MM-DD HH:MM:SS.", "1984-01-01 00:00:00");
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      cpm::add_phosphor_setting(schema, "White");
      schema.add_int("volume", "Sound volume", "The speaker.", 50, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const RomVersion& rom : kRoms) {
        const std::string label = std::string("Corvus Concept boot ROM, ") + rom.label;
        const bool required = list.empty();
        list.push_back({rom.high, label + ", high bytes", required, {{rom.high_sha1, kRomHalf, label}}});
        list.push_back({rom.low, label + ", low bytes", required, {{rom.low_sha1, kRomHalf, label}}});
      }
      list.push_back({kFloppyCardRom,
                      "Corvus Concept: the 8-inch floppy controller's PROM",
                      true,
                      {{"b1e1e8a10618588b1b44b3be5d88857497f30b33", kCardRomSize, "ff01"}}});
      list.push_back({kMacsbugHigh,
                      "Corvus Concept: MACSBUG 2.0, high bytes",
                      false,
                      {{"88211e5f59887928c557c27cdea674f48bf8eaf7", kRomHalf, "mb20h"}}});
      list.push_back({kMacsbugLow,
                      "Corvus Concept: MACSBUG 2.0, low bytes",
                      false,
                      {{"3e8b8b5950b5359203c054f94af1fc5b8f0495b9", kRomHalf, "mb20l"}}});
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return Keyboard::bindings(); }

  std::unique_ptr<emu::Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Machine>(params);
  }
};

} // namespace corvus

const emu::CoreFactory& concept_factory() {
  static const corvus::ConceptFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
