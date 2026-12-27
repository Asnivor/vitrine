// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME src/mame/luxor/abc1600.cpp and abc1600_mmu.cpp (BSD-3-Clause, Curt Coder), for the memory
// mapper's registers and how an address goes through them, the ports' addresses, the control latch's bits and what
// the CIO's pins are wired to
// Modifications: written anew as a part of Vitrine's

#include "cores/abc1600/abc1600.h"

#include "Moira.h"
#include "cores/abc1600/hard_disk_card.h"
#include "cores/abc1600/keyboard.h"
#include "cores/abc1600/mover.h"
#include "cores/shared/flux_station.h"
#include "cores/shared/m68000_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/io/e0516/e0516.h"
#include "devices/io/z80dart/z80dart.h"
#include "devices/io/z80dma/z80dma.h"
#include "devices/io/z8530/z8530.h"
#include "devices/io/z8536/z8536.h"
#include "devices/nvram/nmc93c46/nmc93c46.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/flux_disk.h"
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
namespace abc1600 {

using namespace vitrine::emu;
using devices::Z80Dart;
using devices::Z8530;
using devices::Z8536;

constexpr int kClockHz = 8'000'000; // the 64 MHz crystal, by eight
constexpr int kLineCycles = 124;    // 992 dots at 64 MHz
constexpr int kFrameLines = 1075;
constexpr int kFrameCycles = kFrameLines * kLineCycles; // 60 a second
constexpr int kByteCycle = 4;                           // the 68008's second bus cycle for a word

constexpr std::uint32_t kLogicalMask = 0xFFFFF; // the 68008's megabyte
constexpr std::uint32_t kBootSpace = 0x20000;   // where the ROM is read after a reset
constexpr std::uint32_t kA19 = 0x80000;
constexpr std::size_t kRomSize = 0x4000;
constexpr std::size_t kRamSize = 0x100000;
// the physical addresses, 21 bits
constexpr std::uint32_t kVideoMemory = 0x100000;
constexpr std::uint32_t kVideoMemoryEnd = 0x180000;
constexpr std::uint32_t kPorts = 0x1FF000;
constexpr std::uint32_t kCards = 0x1FE000; // the ABC bus

// a card's registers: the address's bits 5 to 10 select the card, 1 to 3 the register
constexpr std::uint32_t kCardAnswer = 0x800; // not a register: which card has answered the select
constexpr std::uint32_t kCardExpansion = 0x10;
constexpr std::uint32_t kCardData = 0;    // INP and OUT
constexpr std::uint32_t kCardStatus = 1;  // read
constexpr std::uint32_t kCardSelect = 2;  // C1, written
constexpr std::uint32_t kCardReset = 4;   // C3
constexpr std::uint32_t kCardMode = 5;    // C4
constexpr std::uint8_t kCardThere = 0xFE; // the answer: the hard disk's place has the card
constexpr std::uint8_t kNoCard = 0xFF;

// the mapper's registers, by the address's low bits
constexpr std::uint32_t kPageHigh = 0;
constexpr std::uint32_t kPageLow = 1;
constexpr std::uint32_t kSegment = 3;
constexpr std::uint32_t kTask = 5;
constexpr std::uint32_t kCause = 7;
constexpr std::uint16_t kNotThere = 0x8000;   // a page's flags: NONX
constexpr std::uint16_t kWritable = 0x4000;   // and _WP
constexpr std::uint16_t kPageBits = 0x03FF;
constexpr std::uint8_t kRomOffNot = 0x40;     // the task register: BOOTE*
constexpr std::uint8_t kMagicNot = 0x80;
constexpr std::uint8_t kCauseAlways = 0x02;
constexpr std::uint8_t kDmaOk = 0x04;
constexpr std::size_t kMapSize = 0x400;

// the ports' blocks, by the address's bits 8 to 11
constexpr std::uint32_t kFloppy = 0x0;
constexpr std::uint32_t kCrtc = 0x1;
constexpr std::uint32_t kDart = 0x2;
constexpr std::uint32_t kDma0 = 0x3;
constexpr std::uint32_t kDma2 = 0x5;
constexpr std::uint32_t kScc = 0x6;
constexpr std::uint32_t kCio = 0x7;
constexpr std::uint32_t kMoverSizes = 0x8;
constexpr std::uint32_t kMoverSource = 0x9;
constexpr std::uint32_t kMoverControl = 0xA;
constexpr std::uint32_t kFloppyLatches = 0xB;
constexpr std::uint32_t kDmaMap = 0xD;
constexpr std::uint32_t kControlLatch = 0xE;

// the control latch's bits
constexpr int kCardSelectHigh = 0; // the seventh bit of a card's address
constexpr int kParityTest = 4;
constexpr int kSccOnDma = 6;
constexpr int kFloppyOnDma = 7;

// the floppy's two latches
constexpr std::uint8_t kSelectFitted = 0x04; // FW0: the third place of three, where the machine's own drive is
constexpr std::uint8_t kSelectFirst = 0x01;
constexpr std::uint8_t kMotor = 0x08;
constexpr std::uint8_t kControllerRuns = 0x01; // FW1: the FD1797's reset, low
constexpr std::uint8_t kSingleDensity = 0x02;

// the DMA's map: one entry for each half of a channel's 64K
constexpr std::size_t kFloppyDmaMap = 6;
constexpr std::size_t kHardDiskDmaMap = 0;
constexpr std::uint8_t kDmaPage = 0x1F;
constexpr std::uint8_t kDmaFromMemory = 0x80;
constexpr std::uint32_t kDmaPortMask = 0x1800; // a DMA's port address reaches the chips' block only
constexpr std::uint32_t kDmaPortBlock = 0x1000;
constexpr std::uint32_t kDmaPortBits = 0x1FFF;
constexpr std::uint32_t kFirstPort = 0x1FE000;

// A disk: two sides of 80 tracks, 16 sectors of 256 bytes. An image has the first side whole, then the second, which
// is the order of ABCenix's blocks.
constexpr int kDiskTracks = 80;
constexpr int kDiskSides = 2;
constexpr int kDiskSectors = 16;
constexpr std::size_t kDiskSectorSize = 256;
constexpr std::size_t kDiskBytes = kDiskSides * kDiskTracks * kDiskSectors * kDiskSectorSize;
constexpr int kDiskGap = 54;

constexpr int kPrinterChannel = 0; // the DART's A
constexpr int kKeyboardChannel = 1;

// the CIO's pins
constexpr std::uint8_t kMoverIdle = 0x10; // port B
constexpr std::uint8_t kSccNotOnDma = 0x20;
constexpr std::uint8_t kFloppyNotOnDma = 0x40;
constexpr std::uint8_t kCardInterrupt = 0x01; // port A: the hard disk's place
constexpr std::uint8_t kFloppyInterrupt = 0x80;
constexpr std::uint8_t kPrinterClock = 0x01;
constexpr std::uint8_t kSerialClock = 0x01; // port C: the clock chip's and the EEPROM's three wires
constexpr std::uint8_t kSerialData = 0x02;
constexpr std::uint8_t kClockChipOff = 0x04;
constexpr std::uint8_t kEepromOn = 0x08;
constexpr std::uint8_t kPortCHigh = 0x0D;

constexpr std::uint32_t kDark = 0xFF000000;
constexpr std::uint32_t kLit = 0xFFF2F2EC; // a white tube

constexpr const char* kBootRom = "abc1600.boot";
constexpr const char* kMaskLow = "abc1600.wrmsk_low";
constexpr const char* kMaskHigh = "abc1600.wrmsk_high";
constexpr const char* kShiftRom = "abc1600.shinf";
constexpr const char* kJoinLow = "abc1600.drmsk_low";
constexpr const char* kJoinHigh = "abc1600.drmsk_high";
constexpr const char* kKeysRom = "abc1600.keyboard";
constexpr const char* kMouseRom = "abc1600.keyboard_mouse";

devices::FluxDisk read_disk(std::span<const std::uint8_t> image) {
  if (image.size() != kDiskBytes) {
    return devices::load_disk_image(image);
  }
  devices::FluxDisk disk;
  std::size_t at = 0;
  for (int side = 0; side < kDiskSides; ++side) {
    for (int track = 0; track < kDiskTracks; ++track) {
      std::vector<devices::TrackSector> sectors(static_cast<std::size_t>(kDiskSectors));
      for (int index = 0; index < kDiskSectors; ++index) {
        devices::TrackSector& sector = sectors[static_cast<std::size_t>(index)];
        sector.c = static_cast<std::uint8_t>(track);
        sector.h = static_cast<std::uint8_t>(side);
        sector.r = static_cast<std::uint8_t>(index + 1);
        sector.n = 1;
        sector.data.assign(image.begin() + static_cast<std::ptrdiff_t>(at),
                           image.begin() + static_cast<std::ptrdiff_t>(at + kDiskSectorSize));
        at += kDiskSectorSize;
      }
      disk.set_track(track, side, devices::mfm_format::build_standard_track(sectors, kDiskGap));
    }
  }
  return disk;
}

// And a written disk back as its sectors.
std::optional<MediaBay::Written> write_disk(const devices::FluxDisk& disk) {
  std::vector<std::uint8_t> raw(kDiskBytes, 0);
  devices::WeakBitRng random;
  for (int side = 0; side < kDiskSides; ++side) {
    for (int track = 0; track < kDiskTracks; ++track) {
      const auto recorded = disk.track(track, side);
      if (!recorded) {
        continue;
      }
      for (const auto& sector : devices::mfm_format::decode_sectors(*recorded, random)) {
        if (sector.r < 1 || sector.r > kDiskSectors || !sector.has_data) {
          continue;
        }
        const std::size_t place =
            ((static_cast<std::size_t>(side) * kDiskTracks + static_cast<std::size_t>(track)) * kDiskSectors +
             (sector.r - 1U)) *
            kDiskSectorSize;
        std::copy_n(sector.data.begin(), std::min(kDiskSectorSize, sector.data.size()),
                    raw.begin() + static_cast<std::ptrdiff_t>(place));
      }
    }
  }
  return MediaBay::Written{std::move(raw), "img"};
}

// The serial EEPROM's sixteen words: how the machine starts. The boot ROM and the loader read them, and believe them
// when they add up; without them the ROM uses these same values, but the newer loader ("Incompatible prom boot") goes
// wrong. The fields are named after what the ROM and the loader do with them.
constexpr std::size_t kEepromWords = 16; // an NMC9306, a quarter of the NMC93C46
constexpr std::size_t kEepromBytes = 2 * kEepromWords;
constexpr std::uint8_t kEepromMark = 'd';
constexpr std::size_t kEepromMode = 3; // a byte: 0 waits at the prompt, 3 starts by itself
constexpr std::size_t kEepromChecksum = kEepromBytes - 1;
constexpr std::uint8_t kModeAsk = 0;
constexpr std::uint8_t kModeStart = 3;

// The last byte makes the sum of all come to 1, every carry added in again.
void seal_eeprom(std::array<std::uint8_t, kEepromBytes>& bytes) {
  unsigned sum = 0;
  for (std::size_t at = 0; at < kEepromChecksum; ++at) {
    sum += bytes[at];
  }
  while (sum > 0xFF) {
    sum = (sum & 0xFF) + (sum >> 8);
  }
  bytes[kEepromChecksum] = static_cast<std::uint8_t>(sum <= 1 ? 1 - sum : 0x100 - sum);
}

std::array<std::uint8_t, kEepromBytes> factory_eeprom() {
  constexpr std::uint8_t kHardDisk = 5; // the major number of the device sa, and its unit: "sa(40,0)"
  constexpr std::uint8_t kUnit = 40;
  constexpr std::uint8_t kFlags = 0x0D;                       // as the ROM's own
  constexpr std::uint8_t kClockHigh = 0x7A, kClockLow = 0x12; // 7A1200, the processor's 8,000,000 Hz
  constexpr std::uint8_t kBuffers = 0x78;                     // as Luxor delivered it; what it counts is not known
  std::array<std::uint8_t, kEepromBytes> bytes{kEepromMark, kEepromBytes, kFlags, kModeAsk};
  for (std::size_t device = 4; device < 12; device += 2) { // where to start from, the root, and two more
    bytes[device] = kHardDisk;
    bytes[device + 1] = kUnit;
  }
  bytes[13] = kBuffers;
  bytes[17] = kClockHigh;
  bytes[18] = kClockLow;
  seal_eeprom(bytes);
  return bytes;
}

FluxStationSetup disk_setup() {
  FluxStationSetup setup;
  setup.clock_hz = kClockHz;
  setup.extensions = {"img", "td0", "imd"};
  setup.written_as = "img";
  setup.load = [](std::span<const std::uint8_t> image, std::string_view /*name*/) { return read_disk(image); };
  setup.save = [](const devices::FluxDisk& disk, std::string_view /*name*/) { return write_disk(disk); };
  setup.profile = [](const devices::FluxDisk* /*disk*/) { return devices::FloppyDriveProfile::kFloppy525; };
  return setup;
}

std::vector<std::uint8_t> firmware_data(const CoreCreateParams& params, const char* id, std::size_t size) {
  auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (!data || data->size() != size) {
    throw std::runtime_error(std::string("The ABC 1600 needs its firmware (") + id + "): see the firmware manager.");
  }
  return std::move(*data);
}

Mover::Roms mover_roms(const CoreCreateParams& params) {
  return {firmware_data(params, kMaskLow, Mover::kMaskRomSize), firmware_data(params, kMaskHigh, Mover::kMaskRomSize),
          firmware_data(params, kShiftRom, Mover::kShiftRomSize), firmware_data(params, kJoinLow, Mover::kJoinRomSize),
          firmware_data(params, kJoinHigh, Mover::kJoinRomSize)};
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
      flags |= State::HALTED;
      setPC(getPC0());
    }
  }
  // The function code's lines, which the mapper looks at.
  [[nodiscard]] bool supervisor() const { return reg.sr.s; }
  [[nodiscard]] bool fetching() const { return fcl == 2; }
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

// The Luxor ABC 1600's board. A 68008 sees a megabyte through the mapper ("MAC"): sixteen tasks of 32 segments of
// 32K, each of sixteen pages of 2K anywhere in two megabytes of physical addresses, where the memory, the video
// memory and the ports are. The supervisor has task 0 for the lower half and the mapper's own registers in the upper;
// a page says whether it is there and whether it may be written, and the 68008 has a bus error otherwise. After a
// reset the ROM is read in the first 128K whatever the map says.
class Machine final : public MachineBase, private OnScreenKeyboard, private SaveRam {
public:
  explicit Machine(const CoreCreateParams& params)
      : MachineBase("ABC 1600", kClockHz, kFrameCycles), rom_(firmware_data(params, kBootRom, kRomSize)),
        ram_(kRamSize), landscape_(params.sync_settings.get_string("monitor") == "landscape"),
        mover_(mover_roms(params),
               params.sync_settings.get_string("video_ram") == "512" ? Mover::kLargeWords : Mover::kSmallWords),
        keyboard_(controller_, firmware_data(params, kKeysRom, Keyboard::kKeysRomSize),
                  firmware_data(params, kMouseRom, Keyboard::kMouseRomSize), kClockHz),
        disks_(disk_setup()),
        scan_(static_cast<std::size_t>(Mover::kWidth) * Mover::kHeight, kDark),
        framebuffer_(static_cast<std::size_t>(Mover::kWidth) * Mover::kHeight, kDark) {
    if (!rtc_.start(params.sync_settings.get_string("rtc_start"))) {
      throw std::runtime_error("The ABC 1600's clock start must be a date and time, as YYYY-MM-DD HH:MM:SS.");
    }
    dart_.set_transmit_listener(
        [](void* machine, int channel, std::uint8_t byte) {
          if (channel == kKeyboardChannel) {
            static_cast<Machine*>(machine)->keyboard_.send(byte);
          }
        },
        this);
    add_power_buttons();
    disks_.attach(bay_);
    bay_.attach(hard_disk_);
    disks_.controller().set_2797(true); // the FD1797: it chooses the side itself, and the latch runs the motor
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
    add_domain(video_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<SaveRam>(*this);
    start_mode_ = params.sync_settings.get_string("start") == "hard_disk" ? kModeStart : kModeAsk;
    load_save_ram({});
    offer<DriveActivity>(disks_);
    offer<DiskInfo>(disks_);
    offer<DriveLight>(disks_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    card_.attach(hard_disk_.disk());
    while (frame_cycle_ < kFrameCycles) {
      debug_.instruction(cpu_.getPC(), false);
      cpu_.execute_instruction();
    }
    disks_.catch_up(clock_);
    draw();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    const int width = landscape_ ? Mover::kHeight : Mover::kWidth;
    const int height = landscape_ ? Mover::kWidth : Mover::kHeight;
    return {framebuffer_.data(), width, height, width, width, height, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    speaker_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("abc1600", 1, [&] {
      CpuArchive adapter{archive};
      cpu_.serialize(adapter);
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("segments", std::span(segments_));
      archive.sync_array("pages", std::span(pages_));
      archive.sync_array("dma_map", std::span(dma_map_));
      archive.sync("task", task_);
      archive.sync("rom_off", rom_off_);
      archive.sync("magic", magic_);
      archive.sync("cause", cause_);
      archive.sync("control", control_);
      archive.sync_array("floppy_latches", std::span(floppy_latches_));
      archive.sync("nmi", nmi_);
      archive.sync("printer_clock", printer_clock_);
      archive.sync("next_service", next_service_);
      mover_.sync_state(archive);
      keyboard_.sync_state(archive);
      dart_.sync_state(archive);
      scc_.sync_state(archive);
      cio_.sync_state(archive);
      constexpr std::array<const char*, 3> kDmaNames = {"dma0", "dma1", "dma2"};
      for (std::size_t channel = 0; channel < dma_.size(); ++channel) {
        archive.section(kDmaNames[channel], 1, [&] { dma_[channel].sync_state(archive); });
      }
      rtc_.sync_state(archive);
      eeprom_.sync_state(archive);
      disks_.sync_state(archive);
      speaker_.sync_state(archive);
      hard_disk_.sync_state(archive);
      card_.sync_state(archive);
    });
  }

  // ---- the 68008's bus ----

  std::uint8_t read_byte(std::uint32_t logical) {
    logical &= kLogicalMask;
    if (!rom_off_ && logical < kBootSpace) {
      return rom_[logical & (kRomSize - 1)];
    }
    const bool mapped = user_map(cpu_.fetching());
    if (!mapped && (logical & kA19) != 0) {
      return read_mapper(logical);
    }
    const Place place = translate(logical, mapped);
    if ((place.page & kNotThere) != 0) {
      throw BusError(logical);
    }
    return read_physical(place.address);
  }

  void write_byte(std::uint32_t logical, std::uint8_t value) {
    logical &= kLogicalMask;
    const bool mapped = user_map(false);
    if (!mapped && (logical & kA19) != 0) {
      write_mapper(logical, value);
      return;
    }
    const Place place = translate(logical, mapped);
    if ((place.page & kNotThere) != 0 || (place.page & kWritable) == 0) {
      throw BusError(logical);
    }
    write_physical(place.address, value);
  }

  // The supervisor's view, for the debugger: nothing is changed by it.
  [[nodiscard]] std::uint8_t peek(std::uint32_t logical) const {
    logical &= kLogicalMask;
    if (!rom_off_ && logical < kBootSpace) {
      return rom_[logical & (kRomSize - 1)];
    }
    if ((logical & kA19) != 0) {
      return 0xFF;
    }
    const std::uint32_t physical = physical_of(logical, segment_place(logical, false));
    if (physical < kRamSize) {
      return ram_[physical];
    }
    return physical < kVideoMemoryEnd ? mover_.read_memory(physical - kVideoMemory) : std::uint8_t{0xFF};
  }

  void poke(std::uint32_t logical, std::uint8_t value) {
    logical &= kLogicalMask;
    if ((logical & kA19) != 0) {
      return;
    }
    const std::uint32_t physical = physical_of(logical, segment_place(logical, false));
    if (physical < kRamSize) {
      ram_[physical] = value;
    }
  }

  void advance(int cycles) {
    advance_clock(cycles);
    while (clock_ >= next_service_) {
      next_service_ += kLineCycles;
      service();
    }
  }

  IrqMode acknowledge(int level, std::uint8_t* vector) {
    IrqMode mode = IrqMode::AUTO;
    if (level == 5) { // the SCC before the DART, each with its own vector
      if (scc_.irq()) {
        const int given = scc_.acknowledge();
        if (given >= 0) {
          *vector = static_cast<std::uint8_t>(given);
          mode = IrqMode::USER;
        }
      } else if (dart_.interrupt_request()) {
        *vector = dart_.acknowledge();
        mode = IrqMode::USER;
      }
    } else if (level == 2) { // the CIO's own vector
      update_pins();
      if (const auto given = cio_.acknowledge()) {
        *vector = *given;
        mode = IrqMode::USER;
      }
    } else if (level == 7) {
      nmi_ = false;
    }
    update_irq();
    return mode;
  }

private:
  struct Place {
    std::uint16_t page;
    std::uint32_t address;
  };

  class SystemBus final : public MemoryDomain {
  public:
    explicit SystemBus(Machine& machine) : machine_(machine) {}
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return kLogicalMask + 1ULL; }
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

  void power_on() override {
    std::ranges::fill(ram_, std::uint8_t{0});
    std::ranges::fill(segments_, std::uint8_t{0xFF});
    std::ranges::fill(pages_, std::uint16_t{0xFFFF});
    dma_map_ = {};
    mover_.power_on();
    cio_.power_on();
    next_service_ = clock_ + kLineCycles;
    reset_line();
  }

  void reset_line() override {
    task_ = 0;
    rom_off_ = false;
    magic_ = false;
    cause_ = 0;
    control_ = 0;
    floppy_latches_ = {};
    nmi_ = false;
    mover_.reset();
    keyboard_.reset(clock_);
    dart_.reset();
    scc_.reset(static_cast<std::uint64_t>(clock_));
    for (auto& dma : dma_) {
      dma.reset();
    }
    disks_.catch_up(clock_);
    set_floppy_latches();
    card_.attach(hard_disk_.disk());
    card_.reset();
    update_pins();
    cpu_.setIPL(0);
    cpu_.reset();
  }

  // ---- the mapper ----

  // Whether the access goes by the task's own map (IFC2): a user's, except the fetches of a task without "magic".
  [[nodiscard]] bool user_map(bool fetch) const { return (magic_ || !fetch) && !cpu_.supervisor(); }

  [[nodiscard]] std::size_t segment_place(std::uint32_t logical, bool mapped) const {
    const bool a19 = (logical & kA19) != 0;
    const std::size_t task = a19 || mapped ? task_ : 0U;
    const std::size_t upper = a19 && (mapped || (logical & 0x100) != 0) ? 0x10U : 0U;
    return (task << 5) | upper | ((logical >> 15) & 0x0FU);
  }

  [[nodiscard]] std::size_t page_place(std::uint32_t logical, std::size_t segment) const {
    return (static_cast<std::size_t>(segments_[segment] & 0x3F) << 4) | ((logical >> 11) & 0x0FU);
  }

  [[nodiscard]] std::uint32_t physical_of(std::uint32_t logical, std::size_t segment) const {
    const std::uint16_t page = pages_[page_place(logical, segment)];
    return (static_cast<std::uint32_t>(page & kPageBits) << 11) | (logical & 0x7FF);
  }

  Place translate(std::uint32_t logical, bool mapped) {
    const std::size_t segment = segment_place(logical, mapped);
    cause_ = static_cast<std::uint8_t>(((logical >> 13) & 0x1F) | kDmaOk);
    return {pages_[page_place(logical, segment)], physical_of(logical, segment)};
  }

  // The registers are in the supervisor's upper half; the address's other bits say which segment or page is meant.
  [[nodiscard]] std::uint8_t read_mapper(std::uint32_t logical) {
    const std::size_t segment = segment_place(logical, !cpu_.supervisor());
    const std::uint16_t page = pages_[page_place(logical, segment)];
    switch (logical & 7) {
    case kPageHigh: {
      const std::uint8_t top = (page & 0x0200) != 0 ? 0x3C : 0x00; // the page's highest bit is read in four more
      return static_cast<std::uint8_t>((page >> 8) | top);
    }
    case kPageLow:
      return static_cast<std::uint8_t>(page & 0xFF);
    case kSegment:
      return static_cast<std::uint8_t>((magic_ ? 0 : 0x80) | (segments_[segment] & 0x7F));
    case kCause: // which also quiets the watchdog, which is not here
      return static_cast<std::uint8_t>(kCauseAlways | (control_bit(kParityTest) ? 0 : cause_));
    default:
      return 0;
    }
  }

  void write_mapper(std::uint32_t logical, std::uint8_t value) {
    const std::size_t segment = segment_place(logical, !cpu_.supervisor());
    std::uint16_t& page = pages_[page_place(logical, segment)];
    switch (logical & 7) {
    case kPageHigh:
      page = static_cast<std::uint16_t>(((value & 0xC3) << 8) | (page & 0x00FF));
      break;
    case kPageLow:
      page = static_cast<std::uint16_t>((page & 0xFF00) | value);
      break;
    case kSegment:
      segments_[segment] = value & 0x7F;
      break;
    case kTask:
      task_ = value & 0x0F;
      rom_off_ = (value & kRomOffNot) == 0;
      magic_ = (value & kMagicNot) == 0;
      break;
    default:
      break;
    }
  }

  // ---- the physical addresses ----

  [[nodiscard]] std::uint8_t read_physical(std::uint32_t address) {
    if (address < kRamSize) {
      debug_.ram_access(address, false);
      return ram_[address];
    }
    if (address < kVideoMemoryEnd) {
      return mover_.read_memory(address - kVideoMemory);
    }
    return address >= kPorts   ? read_port(address)
           : address >= kCards ? read_card(address - kCards)
                               : std::uint8_t{0xFF};
  }

  void write_physical(std::uint32_t address, std::uint8_t value) {
    if (address < kRamSize) {
      debug_.ram_access(address, true);
      ram_[address] = value;
    } else if (address < kVideoMemoryEnd) {
      mover_.write_memory(address - kVideoMemory, value);
    } else if (address >= kPorts) {
      write_port(address, value);
    } else if (address >= kCards) {
      write_card(address - kCards, value);
    }
  }

  [[nodiscard]] int frame_line() const { return std::clamp(frame_cycle_, 0, kFrameCycles - 1) / kLineCycles; }

  [[nodiscard]] std::uint8_t read_port(std::uint32_t address) {
    const int pair = static_cast<int>((address >> 1) & 3); // A2 and A1 choose a chip's register
    std::uint8_t value = 0xFF;
    switch ((address >> 8) & 0x0F) {
    case kFloppy:
      disks_.catch_up(clock_);
      value = disks_.controller().read(pair);
      update_pins();
      break;
    case kCrtc:
      return mover_.read_crtc((address & 1) != 0, mover_.vertical_blank(frame_line()));
    case kDart: // channel B's control first, channel A's data last
      value = dart_.read((pair & 2) != 0 ? kPrinterChannel : kKeyboardChannel, (pair & 1) == 0);
      break;
    case kDma0:
    case kDma0 + 1:
    case kDma2:
      value = dma_[((address >> 8) & 0x0F) - kDma0].read();
      break;
    case kScc: {
      const int channel = (pair & 2) != 0 ? Z8530::kChannelA : Z8530::kChannelB;
      const auto now = static_cast<std::uint64_t>(clock_);
      value = (pair & 1) != 0 ? scc_.read_data(channel, now) : scc_.read_control(channel, now);
      break;
    }
    case kCio:
      update_pins();
      value = cio_.read(static_cast<Z8536::Address>(pair));
      break;
    case kMoverSizes:
      if ((address & 7) == 0) {
        return mover_.read_status(clock_, mover_.vertical_sync(frame_line()), landscape_);
      }
      break;
    default:
      break;
    }
    update_irq();
    return value;
  }

  void write_port(std::uint32_t address, std::uint8_t value) {
    const int pair = static_cast<int>((address >> 1) & 3);
    switch ((address >> 8) & 0x0F) {
    case kFloppy:
      disks_.catch_up(clock_);
      disks_.controller().write(pair, value);
      update_pins();
      break;
    case kCrtc:
      mover_.write_crtc((address & 1) != 0, value);
      return;
    case kDart:
      dart_.write((pair & 2) != 0 ? kPrinterChannel : kKeyboardChannel, (pair & 1) == 0, value);
      break;
    case kDma0:
    case kDma0 + 1:
    case kDma2:
      dma_[((address >> 8) & 0x0F) - kDma0].write(value);
      break;
    case kScc: {
      const int channel = (pair & 2) != 0 ? Z8530::kChannelA : Z8530::kChannelB;
      const auto now = static_cast<std::uint64_t>(clock_);
      if ((pair & 1) != 0) {
        scc_.write_data(channel, value, now);
      } else {
        scc_.write_control(channel, value, now);
      }
      break;
    }
    case kCio:
      cio_.write(static_cast<Z8536::Address>(pair), value);
      update_pins();
      break;
    case kMoverSizes:
      mover_.write_sizes(static_cast<int>(address & 7), value);
      return;
    case kMoverSource:
      mover_.write_source(address & 0xFF, value, clock_);
      update_pins();
      return;
    case kMoverControl:
      mover_.write_control(static_cast<int>(address & 7), value, clock_);
      update_pins();
      return;
    case kFloppyLatches:
      if ((address & 0x80) == 0) {
        disks_.catch_up(clock_);
        floppy_latches_[address & 1] = value;
        set_floppy_latches();
      }
      return;
    case kDmaMap:
      dma_map_[address & 7] = value;
      return;
    case kControlLatch: { // an addressable latch: three bits say which, the fourth what
      const auto bit = static_cast<std::uint8_t>(1U << (value & 7));
      control_ = static_cast<std::uint8_t>((value & 8) != 0 ? control_ | bit : control_ & ~bit);
      update_pins();
      break;
    }
    default:
      break;
    }
    update_irq();
  }

  [[nodiscard]] bool control_bit(int bit) const { return (control_ & (1U << bit)) != 0; }

  // The first latch chooses a drive and runs its motor; the second holds the controller's reset and its density.
  // The machine's own drive is the third of three places, and is the first disk slot here; the first place is the
  // second slot.
  void set_floppy_latches() {
    const std::uint8_t select = floppy_latches_[0];
    const int drive = (select & kSelectFitted) != 0 ? 0 : (select & kSelectFirst) != 0 ? 1 : -1;
    devices::Wd1772& controller = disks_.controller();
    controller.select(drive, controller.selected_side(), (floppy_latches_[1] & kSingleDensity) == 0);
    for (int index = 0; index < FluxStation::kDrives; ++index) {
      disks_.drive(index).motor_on = index == drive && (select & kMotor) != 0;
    }
    if ((floppy_latches_[1] & kControllerRuns) == 0) {
      controller.reset();
    }
  }

  // ---- emu::SaveRam: the EEPROM. Whether the machine starts by itself is the setting's, whatever is kept. ----
  [[nodiscard]] std::string save_ram_name() const override { return "ABC1600-eeprom"; }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override {
    std::vector<std::uint8_t> bytes;
    for (std::size_t word = 0; word < kEepromWords; ++word) {
      bytes.push_back(static_cast<std::uint8_t>(eeprom_.words()[word] >> 8));
      bytes.push_back(static_cast<std::uint8_t>(eeprom_.words()[word] & 0xFF));
    }
    return bytes;
  }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    std::array<std::uint8_t, kEepromBytes> bytes = factory_eeprom();
    if (data.size() == bytes.size() && data[0] == kEepromMark) {
      std::copy(data.begin(), data.end(), bytes.begin());
    }
    bytes[kEepromMode] = start_mode_;
    seal_eeprom(bytes);
    std::array<std::uint16_t, devices::Nmc93c46::kWords> words{};
    for (std::size_t word = 0; word < words.size(); ++word) { // its four quarters are the one
      const std::size_t at = word % kEepromWords * 2;
      words[word] = static_cast<std::uint16_t>(bytes[at] << 8 | bytes[at + 1]);
    }
    eeprom_.set_words(words);
  }

  // ---- the ABC bus: the hard disk's card is the only one ----

  [[nodiscard]] bool card_selected(std::uint32_t address) const {
    const std::uint32_t select = (control_bit(kCardSelectHigh) ? 0x80U : 0U) | ((address >> 5) & 0x3F);
    return select == abc1600::HardDiskCard::kAddress;
  }
  [[nodiscard]] std::uint8_t read_card(std::uint32_t address) {
    const bool selected = card_selected(address);
    if ((address & kCardAnswer) != 0) {
      return selected && (address & kCardExpansion) == 0 ? kCardThere : kNoCard;
    }
    if (!selected) {
      return 0xFF;
    }
    card_.run_to(clock_);
    std::uint8_t value = 0xFF;
    switch ((address >> 1) & 7) {
    case kCardData:
      value = card_.read_data();
      break;
    case kCardStatus:
      value = card_.status();
      break;
    default:
      break;
    }
    update_pins();
    update_irq();
    return value;
  }
  void write_card(std::uint32_t address, std::uint8_t value) {
    if (!card_selected(address)) {
      return;
    }
    card_.run_to(clock_);
    switch ((address >> 1) & 7) {
    case kCardData:
      card_.write_data(value);
      break;
    case kCardSelect:
      card_.select();
      break;
    case kCardReset:
      card_.reset();
      break;
    case kCardMode:
      card_.write_mode(value);
      break;
    default:
      break;
    }
    update_pins();
    update_irq();
  }

  // The third DMA moves a block between the memory and the card. It is set to read memory only: the bus gives the card
  // its byte with the same cycle (TREN), and the map's top bit says which way it goes. The card's own time runs on
  // from byte to byte here, up to now.
  void run_hard_disk() {
    devices::Z80Dma& dma = dma_[2];
    while (true) {
      while (dma.enabled() && dma.ready(!card_.dma_request())) {
        const std::uint8_t entry = dma_map_[kHardDiskDmaMap | (dma.source() >> 15)];
        const std::uint32_t place = (static_cast<std::uint32_t>(entry & kDmaPage) << 16) | dma.source();
        std::uint8_t value = 0;
        if ((entry & kDmaFromMemory) != 0) {
          value = read_physical(place);
          card_.dma_write(value);
        } else {
          value = card_.dma_read();
          write_physical(place, value);
        }
        (void)dma.complete(value);
      }
      if (card_.next_event() > clock_) {
        break;
      }
      card_.run_to(card_.next_event());
    }
    card_.run_to(clock_);
  }

  // The first DMA moves the floppy's bytes while the control latch gives it the controller: one whenever the
  // controller asks. Its memory address is 16 bits, to which the DMA map adds the upper ones, an entry for each half
  // of the 64K so that a block may cross into the next.
  void run_floppy_dma() {
    devices::Z80Dma& dma = dma_[0];
    if (!control_bit(kFloppyOnDma) || !dma.enabled()) {
      return;
    }
    constexpr int kMostBytes = 0x10000; // a block's
    for (int bytes = 0; bytes < kMostBytes && dma.ready(!disks_.controller().drq()); ++bytes) {
      const std::uint8_t value = dma.source_io() ? dma_port_read(dma.source()) : dma_memory_read(dma.source());
      if (dma.transfers()) {
        if (dma.destination_io()) {
          dma_port_write(dma.destination(), value);
        } else {
          dma_memory_write(dma.destination(), value);
        }
      }
      (void)dma.complete(value);
    }
  }

  [[nodiscard]] std::uint32_t dma_address(std::uint16_t address) {
    const std::uint8_t entry = dma_map_[kFloppyDmaMap | (address >> 15)];
    cause_ = static_cast<std::uint8_t>((entry & kDmaPage) << 3);
    return (static_cast<std::uint32_t>(entry & kDmaPage) << 16) | address;
  }
  [[nodiscard]] std::uint8_t dma_memory_read(std::uint16_t address) { return read_physical(dma_address(address)); }
  void dma_memory_write(std::uint16_t address, std::uint8_t value) { write_physical(dma_address(address), value); }
  [[nodiscard]] std::uint8_t dma_port_read(std::uint16_t address) {
    return (address & kDmaPortMask) == kDmaPortBlock ? read_port(kFirstPort | (address & kDmaPortBits))
                                                     : std::uint8_t{0xFF};
  }
  void dma_port_write(std::uint16_t address, std::uint8_t value) {
    if ((address & kDmaPortMask) == kDmaPortBlock) {
      write_port(kFirstPort | (address & kDmaPortBits), value);
    }
  }

  // The CIO's pins: the cards' interrupts on port A (the hard disk's), the DMA's sources, the mover and the floppy's
  // interrupt on B, and on C the three wires that the clock chip and the EEPROM share. What it drives itself goes back
  // out.
  void update_pins() {
    rtc_.run_to(clock_);
    cio_.set_pins(Z8536::Port::A, card_.interrupt() ? kCardInterrupt : std::uint8_t{0});
    cio_.set_pins(Z8536::Port::B,
                  static_cast<std::uint8_t>((disks_.controller().intrq() ? kFloppyInterrupt : 0) |
                                            (mover_.moving(clock_) ? 0 : kMoverIdle) |
                                            (control_bit(kSccOnDma) ? 0 : kSccNotOnDma) |
                                            (control_bit(kFloppyOnDma) ? 0 : kFloppyNotOnDma)));
    cio_.set_pins(Z8536::Port::C,
                  static_cast<std::uint8_t>(kPortCHigh | (rtc_.data() && eeprom_.output() ? kSerialData : 0)));

    const std::uint8_t wires = cio_.pins(Z8536::Port::C);
    rtc_.set_select((wires & kClockChipOff) == 0);
    rtc_.set_data((wires & kSerialData) != 0);
    rtc_.set_clock((wires & kSerialClock) != 0);
    eeprom_.set_lines((wires & kEepromOn) != 0, (wires & kSerialClock) != 0, (wires & kSerialData) != 0);

    // Port B's lowest pin is the printer channel's clock, which the program moves itself.
    const bool printer_clock = (cio_.pins(Z8536::Port::B) & kPrinterClock) != 0;
    if (printer_clock && !printer_clock_) {
      dart_.clock(kPrinterChannel);
    }
    printer_clock_ = printer_clock;
  }

  void update_irq() {
    int level = 0;
    if (cio_.interrupt()) {
      level = 2;
    }
    if (dart_.interrupt_request() || scc_.irq()) {
      level = 5;
    }
    if (nmi_) {
      level = 7;
    }
    cpu_.setIPL(static_cast<std::uint8_t>(level));
  }

  // Once a line of the picture: the keyboard's two processors, whose characters and clock the DART takes, and the
  // chips' own clocks.
  void service() {
    keyboard_.run_to(clock_);
    for (int clocks = keyboard_.take_clocks(); clocks > 0; --clocks) {
      dart_.clock(kKeyboardChannel);
    }
    while (const auto character = keyboard_.take()) {
      dart_.receive(kKeyboardChannel, *character);
    }
    dart_.set_dcd(kKeyboardChannel, keyboard_.key_down());
    speaker_.set_level(synth_, sound_time(), keyboard_.speaker());
    scc_.advance(static_cast<std::uint64_t>(clock_));
    disks_.catch_up(clock_);
    run_floppy_dma();
    run_hard_disk();
    if (cio_.clocked_counters()) {
      for (int tick = 0; tick < kLineCycles / 2; ++tick) { // its clock is 4 MHz
        cio_.tick();
      }
    }
    update_pins();
    update_irq();
  }

  // The tube is scanned upright. Laid on its side, the monitor shows the lines as columns, the first at the left
  // from the bottom upwards.
  void draw() {
    if (!landscape_) {
      mover_.draw(framebuffer_, kLit, kDark);
      return;
    }
    mover_.draw(scan_, kLit, kDark);
    for (int y = 0; y < Mover::kWidth; ++y) {
      std::uint32_t* out = &framebuffer_[static_cast<std::size_t>(y) * Mover::kHeight];
      const std::size_t column = static_cast<std::size_t>(Mover::kWidth - 1 - y);
      for (int x = 0; x < Mover::kHeight; ++x) {
        out[x] = scan_[static_cast<std::size_t>(x) * Mover::kWidth + column];
      }
    }
  }

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"abc800"}; }

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> ram_;
  bool landscape_;
  Processor cpu_{*this};
  Mover mover_;
  Keyboard keyboard_;
  Z80Dart dart_;
  Z8530 scc_{Z8530::Clocks{kClockHz, 1, kClockHz / 2, kClockHz / 2}};
  Z8536 cio_;
  std::array<devices::Z80Dma, 3> dma_{};
  devices::E0516 rtc_{kClockHz, false};
  devices::Nmc93c46 eeprom_;
  std::uint8_t start_mode_ = kModeAsk;
  devices::OneBitBeeper speaker_{"speaker"};
  FluxStation disks_;
  HardDiskSlot hard_disk_{{"hard_disk", "Hard disk", HardDiskSlot::extensions()}};
  abc1600::HardDiskCard card_{kClockHz};
  SlotBay bay_;
  std::vector<std::uint32_t> scan_;
  std::vector<std::uint32_t> framebuffer_;

  std::array<std::uint8_t, kMapSize> segments_{};
  std::array<std::uint16_t, kMapSize> pages_{};
  std::array<std::uint8_t, 8> dma_map_{};
  std::uint8_t task_ = 0;
  bool rom_off_ = false;
  bool magic_ = false;
  std::uint8_t cause_ = 0;
  std::uint8_t control_ = 0;
  std::array<std::uint8_t, 2> floppy_latches_{};
  bool nmi_ = false;
  bool printer_clock_ = false;
  std::int64_t next_service_ = 0;

  M68000Debug<Processor> debug_{cpu_, clock_};
  SystemBus bus_{*this};
  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain rom_domain_{"ROM", rom_, false};
  ByteSpanDomain video_domain_{"Video RAM", mover_.memory()};
};

Machine& board(const Moira& cpu) { return static_cast<const Processor&>(cpu).machine_; }

void Moira::sync(int cycles) {
  clock += cycles;
  board(*this).advance(cycles);
}
std::uint8_t Moira::read8(std::uint32_t address) const { return board(*this).read_byte(address); }
// The 68008's bus is a byte wide: a word is two cycles, the high byte first.
std::uint16_t Moira::read16(std::uint32_t address) const {
  Machine& machine = board(*this);
  const std::uint8_t high = machine.read_byte(address);
  machine.advance(kByteCycle);
  return static_cast<std::uint16_t>((high << 8) | machine.read_byte(address + 1));
}
std::uint32_t Moira::read32(std::uint32_t address) const {
  const std::uint32_t high = read16(address);
  return (high << 16) | read16(address + 2);
}
void Moira::write8(std::uint32_t address, std::uint8_t value) const { board(*this).write_byte(address, value); }
void Moira::write16(std::uint32_t address, std::uint16_t value) const {
  Machine& machine = board(*this);
  machine.write_byte(address, static_cast<std::uint8_t>(value >> 8));
  machine.advance(kByteCycle);
  machine.write_byte(address + 1, static_cast<std::uint8_t>(value & 0xFF));
}
void Moira::write32(std::uint32_t address, std::uint32_t value) const {
  write16(address, static_cast<std::uint16_t>(value >> 16));
  write16(address + 2, static_cast<std::uint16_t>(value & 0xFFFF));
}
std::uint16_t Moira::read16Dasm(std::uint32_t address) const {
  return static_cast<std::uint16_t>((board(*this).peek(address) << 8) | board(*this).peek(address + 1));
}
IrqMode Moira::readIrqVector(std::uint8_t level, std::uint8_t* vector) const {
  return board(*this).acknowledge(level, vector);
}

#define VITRINE_MOIRA_HOST_SYNC
#define VITRINE_MOIRA_HOST_READ16_DASM
#define VITRINE_MOIRA_HOST_READ_IRQ_VECTOR
#include "moira_hooks.h"

class Abc1600Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"abc1600",
                                "",
                                "Luxor ABC 1600",
                                "ABC 1600",
                                "Curt Coder, Vitrine contributors",
                                "Luxor's Unix computer of 1985: a 68008 behind a memory mapper, and a tall or wide "
                                "bitmap of a million dots that a circuit of its own, the mover, copies about.",
                                "Luxor",
                                1985};
    return kInfo;
  }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"abc1600", "Motorola 68008, 8 MHz, with Luxor's memory mapper",
         "a bitmap of 768 by 1024 dots, upright or on its side, with the mover (a 6845 for the timing)",
         "the keyboard's beeper", "1M, and 128K or 512K for the picture",
         "a 5.25\" floppy disk of 640K (FD1797), a hard disk on SASI (Xebec S1410)"},
    };
    return kParts;
  }
  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The one machine there was.", "abc1600", {{"abc1600", "ABC 1600"}});
      schema.add_enum("monitor", "Monitor",
                      "The monitor turns in its stand, and programs ask which way it stands: upright, 768 dots by "
                      "1024, or on its side.",
                      "portrait", {{"portrait", "Upright"}, {"landscape", "On its side"}});
      schema.add_enum("video_ram", "Video memory", "The picture board's memory.", "128",
                      {{"128", "128K"}, {"512", "512K"}});
      schema.add_enum("start", "Start", "What the machine does when it is switched on (a value in its EEPROM).", "ask",
                      {{"ask", "Wait at the boot ROM's prompt"}, {"hard_disk", "Start ABCenix from the hard disk"}});
      schema.add_string("rtc_start", "Clock start",
                        "The date and time the clock chip starts at, as YYYY-MM-DD HH:MM:SS.", "1986-01-01 00:00:00");
      return schema;
    }();
    return kSync;
  }
  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The keyboard's beeper.", 50, 0, 100);
      return schema;
    }();
    return kSettings;
  }
  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {kBootRom,
         "ABC 1600 boot ROM (6490356-04)",
         true,
         {{"86f0681f7ef8dd190b49eda5e781881582e0c2a4", kRomSize, "boot 6490356-04.1f"}}},
        {kMaskLow,
         "ABC 1600 mover: the write masks, low bytes (WRMSKL 6490362-01)",
         true,
         {{"80e2c3757eb7f713018808d6e41ebef612425028", Mover::kMaskRomSize, "wrmskl 6490362-01.1g"}}},
        {kMaskHigh,
         "ABC 1600 mover: the write masks, high bytes (WRMSKH 6490363-01)",
         true,
         {{"7155a993adcf08a5a8a2f22becf9fd66fda698be", Mover::kMaskRomSize, "wrmskh 6490363-01.1j"}}},
        {kShiftRom,
         "ABC 1600 mover: the shifts (SHINF 6490361-01)",
         true,
         {{"29bf49c64e7cc7592e88cde2768ac57c7ce5e085", Mover::kShiftRomSize, "shinf 6490361-01.1f"}}},
        {kJoinLow,
         "ABC 1600 mover: the word mixer's masks, low bytes (DRMSKL 6490359-01)",
         true,
         {{"0acf67700d6227f4b315cf8fb0fb31c0e7fb9496", Mover::kJoinRomSize, "drmskl 6490359-01.1k"}}},
        {kJoinHigh,
         "ABC 1600 mover: the word mixer's masks, high bytes (DRMSKH 6490358-01)",
         true,
         {{"d8575c0335d6021cbb5f7bcd298b41c35294a80a", Mover::kJoinRomSize, "drmskh 6490358-01.1l"}}},
        {kKeysRom,
         "ABC 99 keyboard: the keys' 8035 (106819-09)",
         true,
         {{"fa2ce8e0216a433f9bbad0bdd6e3dc0b540f03b7", Keyboard::kKeysRomSize, "106819-09.z3"}}},
        {kMouseRom,
         "ABC 99 keyboard: the mouse's 8035 (107268-64)",
         true,
         {{"0c1d9e320f82df05f4804992ef6f6f6cd20623f3", Keyboard::kMouseRomSize, "107268-64.z6"}}},
    };
    return kFirmware;
  }
  std::map<std::string, std::string> default_bindings() const override { return Keyboard::bindings(); }
  std::unique_ptr<emu::Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Machine>(params);
  }
};

} // namespace abc1600

const emu::CoreFactory& abc1600_factory() {
  static const abc1600::Abc1600Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
