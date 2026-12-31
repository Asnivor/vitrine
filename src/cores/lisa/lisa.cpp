// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) Raphael Nabet, Olivier Galibert
// Derived from: MAME @ db241df3f0
//               src/mame/apple/lisa.cpp, lisammu.cpp and lisavideo.cpp (the memory maps, the wiring, the status
//               register and the parity test's use), BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/lisa/lisa.h"

#include "Moira.h"
#include "common/least.h"
#include "cores/lisa/keyboard.h"
#include "cores/lisa/mmu.h"
#include "cores/lisa/sound.h"
#include "cores/lisa/storage.h"
#include "cores/lisa/video.h"
#include "devices/cpu/cop400/cop400.h"
#include "devices/io/via6522/via6522.h"
#include "devices/io/z8530/z8530.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <format>
#include <optional>
#include <stdexcept>
#include <utility>

namespace vitrine::cores {
namespace lisa {
using namespace emu;

// The clocks: a 20.37504 MHz crystal gives the pixels, a quarter of it the processor's. The SCC has two of its own.
constexpr int kClock = 5093760;
constexpr int kSccClock = 4000000;
constexpr int kSccBaudClock = 3686400;

// The I/O board's COP421 runs 245,760 instruction cycles a second: one every 2653/128 of the processor's clocks.
constexpr std::uint64_t kCopClocks = 2653;
constexpr std::uint64_t kCopCycles = 128;

// The 68000's memory cycles start on the video's, one of every four clocks.
constexpr int kMemoryCycle = 4;
// A bus cycle that nothing answers ends in a bus error: after 30 to 300 us, by the Lisa Hardware Manual (September
// 1982).
constexpr int kBusTimeout = kClock / 1000 * 100 / 1000;
constexpr int kIntoCycle = 2;  // Moira calls in the middle of its four clocks
// The older boards time their VIAs by the 68000's E clock.
constexpr int kEClock = 10;
constexpr int kEAccess = 9;
constexpr int kEShortestWait = 6;

// The I/O space, by regions.
constexpr std::uint32_t kIoMask = 0xffff;
constexpr std::uint32_t kDiskMemory = 0xc000;
constexpr std::uint32_t kDiskMemoryEnd = 0xc800;
constexpr std::uint32_t kSerial = 0xd000;
constexpr std::uint32_t kParallel = 0xd800;
constexpr std::uint32_t kCops = 0xdc00;
constexpr std::uint32_t kSwitches = 0xe000;
constexpr std::uint32_t kVideoLatch = 0xe800;
constexpr std::uint32_t kParityAddress = 0xf000;
constexpr std::uint32_t kStatus = 0xf800;
// In the special space.
constexpr std::uint32_t kMmuRegisters = 0x8000;

// The switches that an access throws, by the address over two: each has its two.
enum class Switch : std::uint8_t {
  kSoftErrorTestOff,
  kSoftErrorTestOn,
  kHardErrorTestOff,
  kHardErrorTestOn,
  kContextLowOff,
  kContextLowOn,
  kContextHighOff,
  kContextHighOn,
  kSetupOn,
  kSetupOff,
  kSoftErrorsOff,
  kSoftErrorsOn,
  kRetraceOff,
  kRetraceOn,
  kHardErrorsOff,
  kHardErrorsOn,
};

// The status register.
constexpr int kStatusNoSoftError = 0x01;
constexpr std::uint32_t kParityVideo = 1;  // the address latch's lowest bit: the picture's access, not the processor's
constexpr int kStatusNoHardError = 0x02;
constexpr int kStatusNoRetrace = 0x04;
constexpr int kStatusNoBusTimeout = 0x08;
constexpr int kStatusVideo = 0x10;
constexpr int kStatusSync = 0x20;
constexpr int kStatusUnused = 0x80;
constexpr std::uint16_t kStatusPixel = 0x0100;

// The VIA beside the COP421. Its port A is the COP's L lines.
constexpr int kKeyboardResetBit = 0x01;
constexpr int kVolumeShift = 1;
constexpr int kVolumeMask = 7;
constexpr int kDiskInterruptBit = 0x10;
constexpr int kCopReadyBit = 0x40;
constexpr int kProfileResetBit = 0x80;
// The parallel port's VIA. Its port A is the hard disk's data.
constexpr int kUnconnectedBit = 0x01;
constexpr int kReadyBit = 0x02;
constexpr int kInwardBit = 0x08;
constexpr int kNoCommandBit = 0x10;
constexpr int kEvenParityBit = 0x20;
constexpr int kDiskReadyBit = 0x40;
constexpr int kContrastBit = 0x80;

// The COP421's lines.
constexpr int kCopPower = 0x01;
constexpr int kCopSelectShift = 1;
constexpr int kCopKeyboardOut = 0x04;
constexpr int kCopReady = 0x08;
constexpr int kCopNoNmi = 0x04;
constexpr int kCopSwitchUp = 0x08;

// How long the switch reads as pressed after the power comes on, in milliseconds. A capacitor (C33 of the drawing
// 050-4033, 47 uF into about 5K) holds the line low as long as it charges, by which the COP421's program notices that
// its own alarm turned the machine on: the Office System starts again so.
constexpr int kPowerSettle = 500;
constexpr int kFirstPress = 100;      // milliseconds for which it is pressed to start the machine
constexpr int kNmiClocks = 256;       // long enough for the processor to see it
constexpr int kMouseCycles = 246;     // of the COP: a step each way at most every millisecond
constexpr int kMouseLimit = 512;

// The parameter memory before the machine has written any. Its checksum has to be wrong, for a machine whose battery
// ran out: all zeros would be right, and would name the first floppy drive to start from.
constexpr std::uint8_t kFlatBattery = 0xff;

constexpr std::uint8_t kContrastMask = 0xfc;
constexpr std::uint8_t kContrastFull = 0x80;  // the boot ROM's setting; a larger one is darker
constexpr std::uint32_t kScreenBytes = 0x8000;
// Both memory boards start where they meet and fill outwards, and a single one is the upper (Lisa Hardware Manual,
// 1982, 5).
constexpr std::uint32_t kBoardsMeet = 0x100000;
constexpr std::uint32_t kSmallestBoard = 0x80000;
constexpr std::uint8_t kVideoLatchMask = 0x3f;

constexpr std::uint16_t kResetInstruction = 0x4e70;
constexpr std::uint16_t kSupervisor = 0x2000;
constexpr int kParityShift = 5;

constexpr std::size_t kRomHalf = 8 * 1024;
constexpr std::size_t kCopRom = 1024;
constexpr std::size_t kKeyboardRom = 1024;

enum class Model : std::uint8_t { k1, k25, k210, kXl };

Model model_of(const SettingsValues& sync) {
  const auto name = sync.get_string("model");
  return name == "1" ? Model::k1 : name == "2-5" ? Model::k25 : name == "xl" ? Model::kXl : Model::k210;
}

// The first two have the first I/O board: its VIAs run at another speed, and it makes its sound another way.
bool has_first_io_board(Model model) { return model == Model::k1 || model == Model::k25; }

// The firmware, by the numbers on the chips.
struct Chip {
  const char* id;
  const char* what;
  const char* file;
  const char* hash;
  std::size_t size;
  bool required;
};
constexpr Chip kChips[] = {
    {"lisa.boot_h_high", "Lisa boot ROM, revision H, high byte", "341-0175-h",
     "97a89ce1218b8aa38f69f92f6f363f435c887914", kRomHalf, true},
    {"lisa.boot_h_low", "Lisa boot ROM, revision H, low byte", "341-0176-h",
     "2a81e4d483f50ae8a2519621daeb7feb440a3e4d", kRomHalf, true},
    {"lisa.cop", "Lisa I/O board's COP421", "341-0064a.u9f", "d46e67df75c9e3e773d20542fb9d5b1d2ac0fb9b", kCopRom, true},
    {"lisa.keyboard", "Lisa keyboard's 8049", "23-08048-423.bin", "6a482a6d1d6b882f9930b16020b8090ff4dd946d",
     kKeyboardRom, true},
    {"lisa.video", "Lisa video PROM", "341-0229-a.rom", "3b0023bd90f2ca1be0b099160a566b044856885d",
     Raster::kPromBytes, true},
    {"lisa.disk", "Lisa 2/10 and Macintosh XL disk controller", "341-0281-d",
     "a0e484ead2d2315fca261f39fff2f211ff61b0ef", devices::LisaDiskController::kRomBytes, true},
    {"lisa.disk_lite", "Lisa 2/5 disk controller", "341-0290-b", "f3164923330a51366a06d9d8a4a01ec7b0d3a8aa",
     devices::LisaDiskController::kRomBytes, false},
    {"lisa.disk_twiggy", "Lisa 1 disk controller", "341-0138-f", "872211d21386cd9625b3735d7682e2b2ecff05b4",
     devices::LisaDiskController::kRomBytes, false},
    {"lisa.sequencer", "Lisa 1 and 2/5 disk controllers' PROM", "341-0172-a",
     "c7d32f091c3a02a0f8159bf51f6c810d23bd7b9f", devices::LisaDiskController::kSequencerBytes, false},
    {"lisa.boot_f_high", "Lisa boot ROM, revision F, high byte", "341-0175-f",
     "b116e5fada7b9a51f1b6e25757b2814d1b2737a5", kRomHalf, false},
    {"lisa.boot_f_low", "Lisa boot ROM, revision F, low byte", "341-0176-f",
     "ac93e6dbe4ce59396d7d191ee3e3e79a504e518f", kRomHalf, false},
    {"lisa.boot_xl_high", "Macintosh XL boot ROM, high byte", "341-0347-a",
     "82215688b778d8c712a8186235f7981e3dc4dd7f", kRomHalf, false},
    {"lisa.boot_xl_low", "Macintosh XL boot ROM, low byte", "341-0346-a",
     "b0388ee8dbbc51a2d628473dc29b65ce913fcd76", kRomHalf, false},
    {"lisa.video_xl", "Macintosh XL video PROM", "341-0348-a", "ec2533a6bd9e75d02fa69754fb82c7c28f0366ab",
     Raster::kPromBytes, false},
    {"lisa.disk_800k", "Macintosh XL disk controller for an 800K drive", "341-8003-c",
     "aa446b0c4acb4cb6c9d0adfbbea900fb8c04c1e9", devices::LisaDiskController::kRomBytes, false},
};

std::vector<std::uint8_t> load_chip(const CoreCreateParams& params, std::string_view id) {
  const auto* chip = std::ranges::find_if(kChips, [&](const Chip& known) { return id == known.id; });
  auto bytes = params.firmware ? params.firmware(std::string(id)) : std::nullopt;
  if (!bytes || bytes->size() != chip->size) {
    throw std::runtime_error(std::format("Firmware is missing: the {} ({}).", chip->what, chip->file));
  }
  return std::move(*bytes);
}

std::vector<std::uint8_t> load_boot_rom(const CoreCreateParams& params, Model model) {
  const std::string set = model == Model::kXl ? "xl" : params.sync_settings.get_string("rom");
  const auto high = load_chip(params, "lisa.boot_" + set + "_high");
  const auto low = load_chip(params, "lisa.boot_" + set + "_low");
  std::vector<std::uint8_t> rom(2 * kRomHalf);
  for (std::size_t i = 0; i < kRomHalf; ++i) {
    rom[2 * i] = high[i];
    rom[2 * i + 1] = low[i];
  }
  return rom;
}

Storage::Fittings storage_fittings(const CoreCreateParams& params, Model model) {
  using Controller = devices::LisaDiskController;
  using Drive = devices::Sony35Drive;
  if (model == Model::k1) {
    return {Controller::Board::kTwiggy, Drive::Model::k400K, load_chip(params, "lisa.disk_twiggy"),
            load_chip(params, "lisa.sequencer"), false};
  }
  if (model == Model::k25) {
    return {Controller::Board::kLisaLite, Drive::Model::k400K, load_chip(params, "lisa.disk_lite"),
            load_chip(params, "lisa.sequencer"), false};
  }
  const bool double_sided = model == Model::kXl && params.sync_settings.get_string("drive") == "800k";
  return {Controller::Board::kIwm, double_sided ? Drive::Model::k800K : Drive::Model::k400K,
          load_chip(params, double_sided ? "lisa.disk_800k" : "lisa.disk"), {}, true};
}

std::size_t ram_size(const SettingsValues& sync) {
  constexpr std::size_t kKilobyte = 1024;
  return static_cast<std::size_t>(std::stoi(sync.get_string("ram"))) * kKilobyte;
}

// The clock that the COP421 keeps, with the sixteen years it can count.
struct ClockTime {
  int year;  // from 1980
  int day;   // of the year, from 1
  int hour;
  int minute;
  int second;
};
std::optional<ClockTime> parse_clock(std::string_view text) {
  constexpr std::string_view kShape = "0000-00-00 00:00:00";
  if (text.size() != kShape.size()) {
    return std::nullopt;
  }
  for (std::size_t i = 0; i < text.size(); ++i) {
    const bool digit = text[i] >= '0' && text[i] <= '9';
    if (kShape[i] == '0' ? !digit : text[i] != kShape[i]) {
      return std::nullopt;
    }
  }
  const auto two = [&](std::size_t at) { return 10 * (text[at] - '0') + (text[at + 1] - '0'); };
  constexpr int kFirstYear = 1980;
  constexpr int kYears = 16;
  const int year = two(0) * 100 + two(2);
  const std::chrono::year_month_day date{std::chrono::year{year}, std::chrono::month{static_cast<unsigned>(two(5))},
                                         std::chrono::day{static_cast<unsigned>(two(8))}};
  if (!date.ok() || year < kFirstYear || year >= kFirstYear + kYears || two(11) > 23 || two(14) > 59 || two(17) > 59) {
    return std::nullopt;
  }
  const std::chrono::sys_days new_year{std::chrono::January / 1 / std::chrono::year{year}};
  const auto day = (std::chrono::sys_days{date} - new_year).count() + 1;
  return ClockTime{year - kFirstYear, static_cast<int>(day), two(11), two(14), two(17)};
}

constexpr const char* kClockError =
    "The clock's start must be a date and time from 1980 to 1995, such as 1984-06-01 10:00:00.";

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

// The Lisa: a 68000 behind a memory management unit, two VIAs, and three more processors that the 68000 talks to: a
// COP421 with the keyboard, the mouse, the clock and the power switch, the keyboard's own 8049, and the disk
// controller's 6504. The 68000 is Moira, and its clock is the time everything else counts by: Moira calls advance() as
// each bus cycle's halves pass, and advance() runs the events that have come due. The 6504 is brought up to time once
// a scan line, and whenever the 68000 looks. See docs/lisa.md.
class Machine final : public emu::Core,
                      public MemoryDomains,
                      public Debuggable,
                      public Disassembler,
                      public Tracer,
                      public ExecHooks,
                      public SaveRam {
public:
  explicit Machine(const CoreCreateParams& params)
      : model_(model_of(params.sync_settings)),
        ram_(ram_size(params.sync_settings)),
        rom_(load_boot_rom(params, model_)),
        raster_(load_chip(params, model_ == Model::kXl ? "lisa.video_xl" : "lisa.video")),
        keyboard_(kClock, controller_, params),
        cop_rom_(load_chip(params, "lisa.cop")),
        storage_(kClock, storage_fittings(params, model_)),
        sound_(kClock, !has_first_io_board(model_)),
        via_period_(has_first_io_board(model_) ? kEClock : kMemoryCycle) {
    const auto start = parse_clock(params.sync_settings.get_string("rtc_start"));
    if (!start) {
      throw std::runtime_error(kClockError);
    }
    clock_start_ = *start;
    if (model_ == Model::k1) {
      drive_buttons_ = {controller_.add_button("Drive 1 Button", "Disk Drives"),
                        controller_.add_button("Drive 2 Button", "Disk Drives")};
    }
    screen_.assign(static_cast<std::size_t>(raster_.width()) * static_cast<std::size_t>(raster_.height()), kBlack);
    constexpr std::size_t kBytesPerEntry = 8;
    bad_parity_.assign(ram_.size() / kBytesPerEntry, 0);
    cops_via_.set_shift_register(true);
    cops_via_.set_edge_handshake(true);
    std::ranges::fill(storage_.controller().ram(), kFlatBattery);
    cop_.set_rom(cop_rom_);
    raster_time_ = std::uint64_t{raster_.lines().front().end} * Raster::kStateClocks;
    plug_in();
  }

  // The mains: the COP421 starts, and waits for its switch. Somebody presses it.
  void plug_in() {
    const std::uint64_t now = time();
    powered_ = false;
    stopped_ = true;
    clock_set_ = false;
    std::ranges::fill(cop_.ram(), std::uint8_t{0});
    cop_start_ = now;
    cop_count_ = 0;
    cop_time_ = now;
    first_press_end_ = now + milliseconds(kFirstPress);
    switch_settle_end_ = 0;
    nmi_end_ = 0;
    keyboard_.power_on(now);
    cop_.reset();
    reset_devices();
    schedule();
  }

  // The reset line: power coming on, the button at the back, or the processor's RESET instruction.
  void reset_devices() {
    const std::uint64_t now = time();
    cops_via_.reset();
    parallel_via_.reset();
    storage_.controller().run_to(now);
    storage_.controller().reset();
    storage_.profile().reset(now);
    profile_held_ = false;
    command_ = false;
    contrast_clock_ = true;
    contrast_ = 0;
    video_latch_ = kVideoLatchMask;
    mmu_.reset();
    hard_error_ = false;
    hard_errors_on_ = false;
    wrong_parity_ = false;
    bus_timeout_ = false;
    soft_error_ = false;
    soft_errors_on_ = false;
    soft_error_test_ = false;
    retrace_on_ = false;
    retrace_ = false;
    scc_.reset(now);
    apply_cops_ports(now);
    apply_parallel_ports(now);
    update_interrupts();
  }

  [[nodiscard]] std::uint64_t time() const { return static_cast<std::uint64_t>(cpu_.getClock()); }
  [[nodiscard]] static std::uint64_t milliseconds(int count) {
    return static_cast<std::uint64_t>(count) * kClock / 1000;
  }

  // ---- memory ----

  [[nodiscard]] Mmu::Place translate(std::uint32_t address, bool write) const {
    constexpr int kSupervisorFunction = 4;
    return mmu_.translate(address, (cpu_.getFC() & kSupervisorFunction) != 0, write);
  }
  [[nodiscard]] std::uint8_t rom_byte(std::uint32_t address) const { return rom_[address & (rom_.size() - 1)]; }

  void wait_for_memory() {
    const int wait = -(static_cast<int>(time() % kMemoryCycle) - kIntoCycle) & (kMemoryCycle - 1);
    if (wait != 0) {
      cpu_.sync(wait);
    }
  }

  // An I/O address is decoded in the 68000's state S5 (Lisa Hardware Manual, 1982, chapter 3), too late to answer
  // without a wait, so the next memory cycle ends the access. LisaTest's video test counts how often it can read the
  // status register in a frame, and wants the 2122 times that this gives.
  void wait_for_io(std::uint32_t address) {
    const bool is_via = address >= kParallel && address < kSwitches;
    if (!is_via || !has_first_io_board(model_)) {
      cpu_.sync(kMemoryCycle);
      return;
    }
    const int phase = static_cast<int>((time() + kEShortestWait) % kEClock);
    cpu_.sync(kEShortestWait + (kEAccess - phase + kEClock) % kEClock);
  }

  // The disk controller takes its memory away from the processor while it can't be disturbed: an access waits, and ends
  // in a bus error if that is long.
  [[nodiscard]] bool wait_for_disk_memory(std::uint32_t address) {
    if (address < kDiskMemory || address >= kDiskMemoryEnd) {
      return true;
    }
    for (int waited = 0; waited < kBusTimeout; waited += kMemoryCycle) {
      storage_.controller().run_to(time());
      if (!storage_.controller().locked()) {
        return true;
      }
      cpu_.sync(kMemoryCycle);
    }
    bus_timeout_ = true;
    return false;
  }

  // What a tool sees, as the supervisor.
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    const Mmu::Place place = mmu_.translate(address, true, false);
    const std::uint32_t at = place.address - ram_base_;
    if (place.space == Mmu::Space::kRam && at < ram_.size()) {
      return ram_[at];
    }
    if (place.space == Mmu::Space::kSpecial && (place.address & kMmuRegisters) == 0) {
      return rom_byte(place.address);
    }
    return 0xff;
  }

  // One bus cycle: `lanes` has a bit for each byte strobed (2 the even, high one; 1 the odd).
  std::uint16_t bus_read(std::uint32_t address, int lanes) {
    wait_for_memory();
    const Mmu::Place place = translate(address, false);
    switch (place.space) {
    case Mmu::Space::kRam: return ram_read(place.address, lanes);
    case Mmu::Space::kIo:
      if (!wait_for_disk_memory(place.address & kIoMask)) {
        break;
      }
      wait_for_io(place.address & kIoMask);
      return io_read(place.address & kIoMask);
    case Mmu::Space::kSpecial:
      if ((place.address & kMmuRegisters) != 0) {
        const int serial = raster_.state(raster_state()).serial ? 0x8000 : 0;
        return static_cast<std::uint16_t>(mmu_.read_register(place.address) | serial);
      }
      return static_cast<std::uint16_t>((rom_byte(place.address & ~1u) << 8) | rom_byte(place.address | 1));
    case Mmu::Space::kFault: break;
    }
    throw BusError(address);
  }

  void bus_write(std::uint32_t address, std::uint16_t value, int lanes) {
    wait_for_memory();
    const Mmu::Place place = translate(address, true);
    switch (place.space) {
    case Mmu::Space::kRam: ram_write(place.address, value, lanes); return;
    case Mmu::Space::kIo:
      if (!wait_for_disk_memory(place.address & kIoMask)) {
        break;
      }
      wait_for_io(place.address & kIoMask);
      io_write(place.address & kIoMask, value, lanes);
      return;
    case Mmu::Space::kSpecial:
      if ((place.address & kMmuRegisters) != 0) {
        const int mask = ((lanes & 2) != 0 ? 0xff00 : 0) | ((lanes & 1) != 0 ? 0x00ff : 0);
        mmu_.write_register(place.address, value, static_cast<std::uint16_t>(mask));
      }
      return;
    case Mmu::Space::kFault: break;
    }
    throw BusError(address);
  }

  std::uint16_t ram_read(std::uint32_t address, int lanes) {
    address &= ~1u;
    const std::uint32_t at = address - ram_base_;  // below the memory it wraps, and is as far out
    if (at >= ram_.size()) {
      return 0xffff;
    }
    note_ram_access(at, false);
    if (wrong_parity_ || soft_error_test_ || bad_parity_seen_) {
      check_parity(at, lanes);
    }
    return static_cast<std::uint16_t>((ram_[at] << 8) | ram_[at + 1]);
  }
  void ram_write(std::uint32_t address, std::uint16_t value, int lanes) {
    address &= ~1u;
    const std::uint32_t at = address - ram_base_;
    if (at >= ram_.size()) {
      return;
    }
    note_ram_access(at, true);
    if (wrong_parity_ || bad_parity_seen_) {
      bad_parity_seen_ = true;
      auto& bits = bad_parity_[at >> 3];
      const auto written = static_cast<std::uint8_t>(parity_lanes(lanes) << (at & 7));
      bits = static_cast<std::uint8_t>(wrong_parity_ ? bits | written : bits & ~written);
    }
    if ((lanes & 2) != 0) {
      ram_[at] = static_cast<std::uint8_t>(value >> 8);
    }
    if ((lanes & 1) != 0) {
      ram_[at + 1] = static_cast<std::uint8_t>(value);
    }
  }

  // The strobes of a word in memory's order: bit 0 the even byte, bit 1 the odd.
  [[nodiscard]] static int parity_lanes(int lanes) { return ((lanes & 2) >> 1) | ((lanes & 1) << 1); }
  // One circuit makes the parity of what is written and checks what is read, and the test turns it over for both: then
  // a sound byte is an error, and one written so is not. LisaTest checks each, and that the soft errors' test
  // interrupts, though no memory board that can have one was sold. The picture's own reads aren't checked.
  void check_parity(std::uint32_t at, int lanes) {
    const int bad = (bad_parity_[at >> 3] >> (at & 7)) & 3;
    const bool hard = hard_errors_on_ && ((bad ^ (wrong_parity_ ? 3 : 0)) & parity_lanes(lanes)) != 0;
    const bool soft = soft_errors_on_ && soft_error_test_;
    if (!hard && !soft) {
      return;
    }
    if (!hard_error_ && !soft_error_) {
      parity_address_ = ram_base_ + at;
    }
    hard_error_ = hard_error_ || hard;
    soft_error_ = soft_error_ || soft;
    update_interrupts();
  }

  // ---- the I/O space ----

  std::uint16_t io_read(std::uint32_t address) {
    if (address < kDiskMemory) {
      return 0xffff;  // the three slots, empty
    }
    if (address >= kStatus) {
      return status();
    }
    if (address >= kParityAddress) {
      bus_timeout_ = false;  // reading the latch clears it (Lisa Hardware Manual, 1982, 4.7.4)
      return static_cast<std::uint16_t>((parity_address_ >> kParityShift) & ~kParityVideo);
    }
    if (address >= kVideoLatch) {
      return both(video_latch_);
    }
    if (address >= kSwitches) {
      throw_switch(address);
      return 0;
    }
    // The I/O board decodes no data strobe (Apple's drawing 050-4033, sheet 2): an even byte's access reaches the chips
    // as well. LisaTest times the VIAs with a loop that reads one, and gives the disk controller its orders at one.
    if (address >= kCops) {
      return both(read_cops_via(static_cast<int>(address >> 1) & 15));
    }
    if (address >= kParallel) {
      return both(read_parallel_via(static_cast<int>(address >> 3) & 15));
    }
    if (address >= kSerial) {
      const int channel = (address & 2) != 0 ? devices::Z8530::kChannelA : devices::Z8530::kChannelB;
      const std::uint8_t value =
          (address & 4) != 0 ? scc_.read_data(channel, time()) : scc_.read_control(channel, time());
      update_interrupts();
      return both(value);
    }
    if (address < kDiskMemoryEnd) {
      storage_.controller().run_to(time());
      return both(storage_.controller().read((address - kDiskMemory) >> 1));
    }
    return 0xffff;
  }

  void io_write(std::uint32_t address, std::uint16_t value, int lanes) {
    if (address < kDiskMemory || address >= kParityAddress) {
      return;
    }
    if (address >= kVideoLatch) {
      if ((lanes & 2) != 0) {
        video_latch_ = static_cast<std::uint8_t>((value >> 8) & kVideoLatchMask);
      }
      return;
    }
    if (address >= kSwitches) {
      throw_switch(address);
      return;
    }
    const auto byte = static_cast<std::uint8_t>(value);  // an even byte as well: write8 has it on both halves
    if (address >= kCops) {
      cops_via_.write(static_cast<int>(address >> 1) & 15, byte);
      apply_cops_ports(time());
      update_interrupts();
    } else if (address >= kParallel) {
      write_parallel_via(static_cast<int>(address >> 3) & 15, byte);
    } else if (address >= kSerial) {
      const int channel = (address & 2) != 0 ? devices::Z8530::kChannelA : devices::Z8530::kChannelB;
      if ((address & 4) != 0) {
        scc_.write_data(channel, byte, time());
      } else {
        scc_.write_control(channel, byte, time());
      }
      update_interrupts();
    } else if (address < kDiskMemoryEnd) {
      storage_.controller().run_to(time());
      storage_.controller().write((address - kDiskMemory) >> 1, byte);
    }
  }

  [[nodiscard]] std::uint32_t screen_address(std::uint32_t words) const {
    return (video_latch_ * kScreenBytes + words * 2 - ram_base_) & static_cast<std::uint32_t>(ram_.size() - 1);
  }
  [[nodiscard]] std::uint32_t raster_state() const {
    const auto states = static_cast<std::uint32_t>((time() - frame_start_) / Raster::kStateClocks);
    return std::min(states, raster_.states() - 1);
  }
  // The picture and its sync can be read back, which the boot ROM tests the video with.
  [[nodiscard]] std::uint16_t status() const {
    const Raster::State& state = raster_.state(raster_state());
    const std::uint32_t at = screen_address(state.address);
    const int pixels = (ram_[at] << 8) | ram_[at + 1];
    int value = kStatusUnused;
    value |= soft_error_ ? 0 : kStatusNoSoftError;
    value |= hard_error_ ? 0 : kStatusNoHardError;
    value |= retrace_ ? 0 : kStatusNoRetrace;
    value |= bus_timeout_ ? 0 : kStatusNoBusTimeout;
    value |= (pixels & kStatusPixel) != 0 ? kStatusVideo : 0;
    value |= state.sync ? kStatusSync : 0;
    return static_cast<std::uint16_t>(value);
  }

  void throw_switch(std::uint32_t address) {
    switch (static_cast<Switch>((address >> 1) & 15)) {
    case Switch::kSoftErrorTestOff: soft_error_test_ = false; break;
    case Switch::kSoftErrorTestOn: soft_error_test_ = true; break;
    case Switch::kHardErrorTestOff: wrong_parity_ = false; break;
    case Switch::kHardErrorTestOn: wrong_parity_ = true; break;
    case Switch::kContextLowOff: mmu_.set_context_bit(0, false); break;
    case Switch::kContextLowOn: mmu_.set_context_bit(0, true); break;
    case Switch::kContextHighOff: mmu_.set_context_bit(1, false); break;
    case Switch::kContextHighOn: mmu_.set_context_bit(1, true); break;
    case Switch::kSetupOn: mmu_.set_setup(true); break;
    case Switch::kSetupOff: mmu_.set_setup(false); break;
    case Switch::kRetraceOff:
      retrace_on_ = false;
      retrace_ = false;
      break;
    case Switch::kRetraceOn: retrace_on_ = true; break;
    case Switch::kHardErrorsOff:
      hard_errors_on_ = false;
      hard_error_ = false;
      break;
    case Switch::kHardErrorsOn: hard_errors_on_ = true; break;
    case Switch::kSoftErrorsOff:
      soft_errors_on_ = false;
      soft_error_ = false;
      break;
    case Switch::kSoftErrorsOn: soft_errors_on_ = true; break;
    }
    update_interrupts();
  }

  // ---- the VIA beside the COP421 ----

  [[nodiscard]] static std::uint8_t outputs(const devices::Via6522::Port& port) {
    return static_cast<std::uint8_t>(~port.ddr | (port.or_ & port.ddr));
  }
  static void drive_inputs(devices::Via6522::Port& port, std::uint8_t pins) {
    port.p = static_cast<std::uint8_t>(outputs(port) & (pins | port.ddr));
  }

  void refresh_cops_via() {
    drive_inputs(cops_via_.a, cop_.l_enabled() ? cop_.l_out() : std::uint8_t{0xff});
    int pins = 0xff;
    pins &= storage_.controller().interrupt() ? 0xff : ~kDiskInterruptBit;
    pins &= (cop_lines_ & kCopReady) != 0 ? 0xff : ~kCopReadyBit;
    drive_inputs(cops_via_.b, static_cast<std::uint8_t>(pins));
    cops_via_.a.c1 = cop_.so() ? 1 : 0;
  }
  std::uint8_t read_cops_via(int reg) {
    if (reg == 0) {
      storage_.controller().run_to(time());
    }
    refresh_cops_via();
    const std::uint8_t value = cops_via_.read(reg);
    update_interrupts();
    return value;
  }
  void apply_cops_ports(std::uint64_t now) {
    const std::uint8_t port_b = outputs(cops_via_.b);
    sound_.set_volume((port_b >> kVolumeShift) & kVolumeMask, now);
    update_keyboard_line();
    const bool held = (port_b & kProfileResetBit) == 0;
    if (held != profile_held_) {
      profile_held_ = held;
      storage_.profile().reset(now);
    }
  }

  // ---- the parallel port ----

  void refresh_parallel_via(std::uint64_t now) {
    const devices::ProfileDrive& disk = storage_.profile();
    const std::uint8_t port_b = outputs(parallel_via_.b);
    const bool inward = (port_b & kInwardBit) != 0;
    const std::uint8_t from_disk = inward && disk.connected() ? disk.data() : std::uint8_t{0xff};
    drive_inputs(parallel_via_.a, from_disk);
    const bool ready = !disk.connected() || disk.ready(now);
    int pins = 0xff;
    pins &= disk.connected() ? ~kUnconnectedBit : 0xff;
    pins &= ready ? 0xff : ~kReadyBit;
    pins &= storage_.controller().ready() ? 0xff : ~kDiskReadyBit;
    if (!has_first_io_board(model_)) {
      // U5F of the drawing 050-4033, sheet 3. The CPU test disk tells the two I/O boards apart by it, and leaves the
      // picture black on the wrong one.
      const std::uint8_t cable = inward ? from_disk : outputs(parallel_via_.a);
      pins &= std::popcount(cable) % 2 == 0 ? 0xff : ~kEvenParityBit;
    }
    drive_inputs(parallel_via_.b, static_cast<std::uint8_t>(pins));
    parallel_via_.a.c1 = ready ? 1 : 0;
  }
  // CA2 is the port's strobe, which an access to port A's handshaking register sends by itself.
  [[nodiscard]] bool strobes() const {
    constexpr int kCa2Mask = 0x0c;
    constexpr int kCa2Handshake = 0x08;
    return (parallel_via_.pcr() & kCa2Mask) == kCa2Handshake;
  }
  std::uint8_t read_parallel_via(int reg) {
    if (reg == 0) {
      storage_.controller().run_to(time());
    }
    refresh_parallel_via(time());
    const std::uint8_t value = parallel_via_.read(reg);
    if (reg == 1 && strobes()) {
      storage_.profile().strobe(false, value, time());
    }
    update_interrupts();
    return value;
  }
  void write_parallel_via(int reg, std::uint8_t value) {
    parallel_via_.write(reg, value);
    apply_parallel_ports(time());
    if (reg == 1 && strobes()) {
      storage_.profile().strobe(true, outputs(parallel_via_.a), time());
    }
    update_interrupts();
  }
  void apply_parallel_ports(std::uint64_t now) {
    const std::uint8_t port_a = outputs(parallel_via_.a);
    const std::uint8_t port_b = outputs(parallel_via_.b);
    const bool command = (port_b & kNoCommandBit) == 0;
    if (command != command_) {
      command_ = command;
      storage_.profile().set_command(command, port_a, now);
    }
    // the contrast is latched from the same lines
    const bool contrast_clock = (port_b & kContrastBit) != 0;
    if (contrast_clock && !contrast_clock_) {
      contrast_ = port_a & kContrastMask;
    }
    contrast_clock_ = contrast_clock;
  }

  // ---- the COP421: the keyboard, the mouse, the clock and the switch ----

  struct CopLink {
    Machine* machine;
    std::uint8_t g_in() { return machine->cop_g_in(); }
    std::uint8_t l_in() { return outputs(machine->cops_via_.a); }
    std::uint8_t in_in() { return 0; }
    bool si() { return machine->cops_via_.a.c2 != 0; }
    void d_out(std::uint8_t value) { machine->cop_d_out(value); }
    void g_out(std::uint8_t value) { machine->cop_g_out(value); }
  };

  [[nodiscard]] std::uint8_t cop_g_in() const {
    // each axis of the mouse goes through these as it moves one way
    static constexpr std::uint8_t kQuadrature[4] = {0, 2, 3, 1};
    const std::uint64_t now = cop_time_;
    const bool pressed = switch_pressed_ || now < first_press_end_ || now < switch_settle_end_;
    int lines = kCopNoNmi | (pressed ? 0 : kCopSwitchUp);
    switch ((cop_lines_ >> kCopSelectShift) & 3) {
    case 0: lines |= kQuadrature[mouse_phase_[0]]; break;
    case 1: lines |= kQuadrature[mouse_phase_[1]]; break;
    case 2: lines |= mouse_button_ ? 0 : 1; break;  // and the other line low: it is plugged in
    default: lines |= 2 | (keyboard_.line_low() ? 0 : 1); break;
    }
    return static_cast<std::uint8_t>(lines);
  }
  void cop_d_out(std::uint8_t value) {
    cop_lines_ = value;
    const bool power = (value & kCopPower) != 0;
    if (power == powered_) {
      return;
    }
    powered_ = power;
    if (power) {
      switch_settle_end_ = cop_time_ + milliseconds(kPowerSettle);
      if (!clock_set_) {
        set_clock();
      }
    } else {
      stopped_ = true;
    }
  }
  void cop_g_out(std::uint8_t value) {
    if ((value & kCopNoNmi) == 0 && powered_) {
      nmi_end_ = cop_time_ + kNmiClocks;
    }
  }
  // The clock's digits, as if the battery had kept the COP421 counting since the last time.
  void set_clock() {
    constexpr std::size_t kSeconds = 0x11;  // each number's low digit first
    constexpr std::size_t kMinutes = 0x13;
    constexpr std::size_t kHours = 0x15;
    constexpr std::size_t kDays = 0x17;
    constexpr std::size_t kYear = 0x1a;
    constexpr std::size_t kMode = 0x3b;
    constexpr std::uint8_t kRunning = 1;
    clock_set_ = true;
    const auto put = [&](std::size_t at, int value, int digits) {
      for (int i = 0; i < digits; ++i) {
        cop_.ram()[at + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(value % 10);
        value /= 10;
      }
    };
    put(kSeconds, clock_start_.second, 2);
    put(kMinutes, clock_start_.minute, 2);
    put(kHours, clock_start_.hour, 2);
    put(kDays, clock_start_.day, 3);
    cop_.ram()[kYear] = static_cast<std::uint8_t>(clock_start_.year);
    cop_.ram()[kMode] = static_cast<std::uint8_t>((cop_.ram()[kMode] & ~3) | kRunning);
  }

  void update_keyboard_line() {
    const bool by_cop = cop_.sk() && (cop_lines_ & kCopKeyboardOut) != 0;
    keyboard_.set_computer_low(by_cop || (outputs(cops_via_.b) & kKeyboardResetBit) == 0);
  }
  void cop_event() {
    keyboard_.run_to(cop_time_);
    move_mouse();
    cop_.step();
    update_keyboard_line();
    ++cop_count_;
    cop_time_ = cop_start_ + (cop_count_ * kCopClocks) / kCopCycles;
  }
  void move_mouse() {
    ++mouse_wait_;
    if (mouse_wait_ < kMouseCycles) {
      return;
    }
    mouse_wait_ = 0;
    for (std::size_t axis = 0; axis < mouse_count_.size(); ++axis) {
      if (mouse_count_[axis] > 0) {
        --mouse_count_[axis];
        mouse_phase_[axis] = (mouse_phase_[axis] + 1) & 3;
      } else if (mouse_count_[axis] < 0) {
        ++mouse_count_[axis];
        mouse_phase_[axis] = (mouse_phase_[axis] - 1) & 3;
      }
    }
  }

  void update_interrupts() {
    int level = 0;
    if (hard_error_ || soft_error_ || time() < nmi_end_) {
      level = 7;
    } else if (scc_.irq()) {
      level = 6;
    } else if (cops_via_.irq()) {
      level = 2;
    } else if (parallel_via_.irq() || storage_.controller().interrupt() || retrace_) {
      level = 1;
    }
    if (level != level_) {
      level_ = level;
      cpu_.setIPL(static_cast<std::uint8_t>(level));
    }
  }

  // ---- time ----

  void advance() {
    const std::uint64_t now = time();
    while (now >= next_event_) {
      if (via_time_ == next_event_) {
        via_event();
      } else if (cop_time_ == next_event_) {
        cop_event();
      } else if (raster_time_ == next_event_) {
        raster_event();
      } else {
        scc_.advance(next_event_);
      }
      update_interrupts();
      schedule();
    }
  }
  void schedule() { next_event_ = least(via_time_, cop_time_, raster_time_, scc_.next_event()); }

  // A cycle of both VIAs' clock.
  void via_event() {
    refresh_cops_via();
    refresh_parallel_via(via_time_);
    cops_via_.phi2_trailing();
    parallel_via_.phi2_trailing();
    sound_.set_tone(cops_via_.b.c2 != 0, via_time_);
    cops_via_.phi2_leading();
    parallel_via_.phi2_leading();
    via_time_ += static_cast<std::uint64_t>(via_period_);
  }

  // The end of a line, or the retrace's interrupt inside one.
  void raster_event() {
    if (!retrace_passed_ && raster_time_ == retrace_time()) {
      retrace_passed_ = true;
      retrace_ = retrace_ || retrace_on_;
    } else {
      end_line();
    }
    const std::uint64_t line_end = frame_start_ + std::uint64_t{raster_.lines()[line_].end} * Raster::kStateClocks;
    raster_time_ = retrace_passed_ ? line_end : std::min(line_end, retrace_time());
  }
  [[nodiscard]] std::uint64_t retrace_time() const {
    return frame_start_ + std::uint64_t{raster_.retrace()} * Raster::kStateClocks;
  }
  void end_line() {
    draw_line(raster_.lines()[line_]);
    storage_.tick(raster_time_);
    ++line_;
    if (line_ == raster_.lines().size()) {
      line_ = 0;
      frame_start_ = raster_time_;
      retrace_passed_ = false;
      ++fields_;
    }
  }
  void draw_line(const Raster::Line& line) {
    if (line.row < 0) {
      return;
    }
    const int words = raster_.width() / Raster::kStatePixels;
    std::uint32_t* pixel = screen_.data() + line.row * raster_.width();
    const std::uint32_t white = powered_ ? white_level() : kBlack;
    for (int word = 0; word < words; ++word) {
      const std::uint32_t at = screen_address(line.address + static_cast<std::uint32_t>(word));
      const int pixels = (ram_[at] << 8) | ram_[at + 1];
      for (int bit = Raster::kStatePixels - 1; bit >= 0; --bit) {
        *pixel = ((pixels >> bit) & 1) != 0 ? kBlack : white;
        ++pixel;
      }
    }
  }
  // The contrast, from full to nothing.
  [[nodiscard]] std::uint32_t white_level() const {
    if (contrast_ <= kContrastFull) {
      return kWhite;
    }
    constexpr std::uint32_t kGrey = 0x010101;
    const int level = 255 * (kContrastMask - contrast_) / (kContrastMask - kContrastFull);
    return kBlack | static_cast<std::uint32_t>(level) * kGrey;
  }

  // ---- Core ----

  FrameResult run_frame(const InputFrame& input, RunFlags) override {
    if (input.pressed(power_)) {
      plug_in();
    } else if (input.pressed(reset_) && powered_) {
      stopped_ = true;
    }
    switch_pressed_ = input.pressed(power_switch_);
    for (std::size_t drive = 0; drive < drive_buttons_.size(); ++drive) {
      storage_.set_button(static_cast<int>(drive), input.pressed(drive_buttons_[drive]));
    }
    keyboard_.update(input);
    mouse_button_ = input.pressed(mouse_left_);
    mouse_count_[0] = std::clamp(mouse_count_[0] + input.axis(mouse_x_), -kMouseLimit, kMouseLimit);
    mouse_count_[1] = std::clamp(mouse_count_[1] + input.axis(mouse_y_), -kMouseLimit, kMouseLimit);
    const std::uint64_t start = time();
    const std::uint32_t field = fields_;
    while (field == fields_) {
      if (stopped_) {
        run_stopped();
      } else {
        run_instruction();
      }
    }
    const std::uint64_t end = time();
    audio_ = sound_.end_frame(start, end);
    ++counters_.frame;
    counters_.is_lag = false;  // the COP421 looks at the keyboard and the mouse all the time
    return {false, end - start};
  }

  // The processor is held in reset while the power is off.
  void run_stopped() {
    if (powered_) {
      stopped_ = false;
      reset_devices();
      cpu_.reset();
    } else {
      constexpr int kStep = 16;
      cpu_.sync(kStep);
    }
  }
  void run_instruction() {
    if (exec_) {
      exec_(cpu_.getPC() & kAddressMask);
    }
    if (step_) {
      step_({cpu_.getPC() & kAddressMask, cpu_.getA(7), false});
    }
    if (trace_) {
      trace_line();
    }
    const std::uint32_t before = cpu_.getPC();
    const bool resets = cpu_.getIRD() == kResetInstruction && (cpu_.getSR() & kSupervisor) != 0;
    cpu_.execute_instruction();
    if (cpu_.isHalted()) {
      // The board resets a 68000 that a double bus fault has stopped (Lisa Boot ROM Manual, 2.1). The Office System
      // starts the machine again by it.
      stopped_ = true;
    } else if (resets && cpu_.getPC() == before + 2) {
      reset_devices();
    }
  }

  const ControllerDefinition& controller() const override { return controller_; }
  VideoView video() const override {
    // The Lisa's dots are half as tall again as they are wide; the XL's are square.
    const int width = raster_.width();
    const int height = raster_.height();
    return {screen_.data(), width, height, width, width, model_ == Model::kXl ? height : height * 3 / 2, 1};
  }
  AudioView audio() const override { return audio_; }
  Rational refresh_rate() const override { return {kClock, static_cast<std::uint64_t>(raster_.clocks())}; }
  FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  void put_settings(const SettingsValues&) override {}

  void sync_state(StateArchive& archive) override {
    // 3: the memory starts where it does in the machine, so an older state's segments point elsewhere.
    constexpr std::uint16_t kStateVersion = 3;
    archive.section("Lisa", kStateVersion, [&] {
      if (archive.section_version() < kStateVersion) {
        throw StateError("The state is of an older Lisa core, with its memory elsewhere. It can't be loaded.");
      }
      CpuArchive adapter{archive};
      cpu_.serialize(adapter);
      archive.sync("Frame", counters_.frame);
      archive.sync("Lag", counters_.lag_count);
      archive.sync("IsLag", counters_.is_lag);
      archive.sync_array("RAM", std::span(ram_));
      archive.sync_array("Screen", std::span(screen_));
      archive.sync("Fields", fields_);
      archive.sync("Line", line_);
      archive.sync("FrameStart", frame_start_);
      archive.sync("RetracePassed", retrace_passed_);
      archive.sync("RasterTime", raster_time_);
      archive.sync("ViaTime", via_time_);
      archive.sync("CopStart", cop_start_);
      archive.sync("CopCount", cop_count_);
      archive.sync("CopTime", cop_time_);
      archive.sync("CopLines", cop_lines_);
      archive.sync("NextEvent", next_event_);
      archive.sync("Powered", powered_);
      archive.sync("Stopped", stopped_);
      archive.sync("ClockSet", clock_set_);
      archive.sync("SwitchPressed", switch_pressed_);
      archive.sync("FirstPressEnd", first_press_end_);
      archive.sync("SwitchSettleEnd", switch_settle_end_);
      archive.sync("NmiEnd", nmi_end_);
      archive.sync("Level", level_);
      archive.sync("HardError", hard_error_);
      archive.sync("HardErrorsOn", hard_errors_on_);
      archive.sync("WrongParity", wrong_parity_);
      archive.sync_array("BadParity", std::span(bad_parity_));
      archive.sync("BadParitySeen", bad_parity_seen_);
      archive.sync("BusTimeout", bus_timeout_);
      archive.sync("SoftError", soft_error_);
      archive.sync("SoftErrorsOn", soft_errors_on_);
      archive.sync("SoftErrorTest", soft_error_test_);
      archive.sync("ParityAddress", parity_address_);
      archive.sync("RetraceOn", retrace_on_);
      archive.sync("Retrace", retrace_);
      archive.sync("VideoLatch", video_latch_);
      archive.sync("Contrast", contrast_);
      archive.sync("ContrastClock", contrast_clock_);
      archive.sync("Command", command_);
      archive.sync("ProfileHeld", profile_held_);
      archive.sync("MouseButton", mouse_button_);
      archive.sync("MouseWait", mouse_wait_);
      archive.sync_array("MouseCount", std::span(mouse_count_));
      archive.sync_array("MousePhase", std::span(mouse_phase_));
      mmu_.sync_state(archive);
      cop_.sync_state(archive);
      keyboard_.sync_state(archive);
      cops_via_.sync_state(archive);
      parallel_via_.sync_state(archive);
      scc_.sync_state(archive);
      storage_.sync_state(archive);
      sound_.sync_state(archive);
    });
  }

  // ---- SaveRam: the parameter memory, which is the battery-backed memory of the disk controller ----

  std::string save_ram_name() const override {
    const char* model = "2-10";
    switch (model_) {
    case Model::k1: model = "1"; break;
    case Model::k25: model = "2-5"; break;
    case Model::kXl: model = "xl"; break;
    case Model::k210: break;
    }
    return std::string("Lisa-") + model + "-pram";
  }
  std::vector<std::uint8_t> save_ram() const override {
    const auto bytes = storage_.controller().ram();
    return {bytes.begin(), bytes.end()};
  }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    const auto bytes = storage_.controller().ram();
    if (data.size() == bytes.size()) {
      std::ranges::copy(data, bytes.begin());
    } else {
      std::ranges::fill(bytes, kFlatBattery);
    }
  }

  // ---- debugging ----

  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override { return &ram_domain_; }
  std::string cpu_name() const override { return "68000"; }
  std::string pc_register() const override { return "PC"; }
  std::uint64_t total_cycles() const override { return time(); }
  std::vector<RegisterValue> registers() const override {
    std::vector<RegisterValue> values;
    for (int i = 0; i < 8; ++i) {
      values.push_back({std::format("D{}", i), cpu_.getD(i), 32});
      values.push_back({std::format("A{}", i), cpu_.getA(i), 32});
    }
    values.push_back({"PC", cpu_.getPC() & kAddressMask, 24});
    values.push_back({"SR", cpu_.getSR(), 16});
    return values;
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    if (name == "PC") {
      cpu_.jump(static_cast<std::uint32_t>(value));
      return true;
    }
    for (int i = 0; i < 8; ++i) {
      if (name == std::format("D{}", i)) {
        cpu_.setD(i, static_cast<std::uint32_t>(value));
        return true;
      }
      if (name == std::format("A{}", i)) {
        cpu_.setA(i, static_cast<std::uint32_t>(value));
        return true;
      }
    }
    return false;
  }
  Disassembly disassemble(std::uint64_t address) const override {
    int length = 0;
    auto text = cpu_.disassemble("%i", static_cast<std::uint32_t>(address), &length);
    return {text, length};
  }
  std::string trace_header() const override { return "PC      Instruction    SR D0-D7 A0-A7"; }
  void trace_line() const {
    std::string values = std::format("SR={:04X} D=", cpu_.getSR());
    for (int i = 0; i < 8; ++i) {
      values += std::format("{:08X} ", cpu_.getD(i));
    }
    values += "A=";
    for (int i = 0; i < 8; ++i) {
      values += std::format("{:08X} ", cpu_.getA(i));
    }
    trace_({std::format("{:06X}  {}", cpu_.getPC() & kAddressMask, disassemble(cpu_.getPC()).text), values});
  }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override { trace_ = std::move(sink); }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override { exec_ = std::move(hook); }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_ = std::move(hook);
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    ram_hook_ = std::move(hook);
    return true;
  }

private:
  static constexpr std::uint32_t kAddressMask = 0xffffff;
  static constexpr std::uint32_t kBlack = 0xff000000;
  static constexpr std::uint32_t kWhite = 0xffffffff;

  static std::uint16_t both(std::uint8_t value) { return static_cast<std::uint16_t>((value << 8) | value); }
  void note_ram_access(std::uint32_t address, bool write) {
    if (ram_hook_ && (cpu_.getFC() & 3) == 1) {
      ram_hook_(address, write);
    }
  }

  void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::OnScreenKeyboard: return static_cast<OnScreenKeyboard*>(&keyboard_);
    case ServiceId::MediaBay: return static_cast<MediaBay*>(&storage_);
    case ServiceId::DriveActivity: return static_cast<DriveActivity*>(&storage_);
    case ServiceId::DriveLight: return static_cast<DriveLight*>(&storage_);
    case ServiceId::SaveRam: return static_cast<SaveRam*>(this);
    case ServiceId::MemoryDomains: return static_cast<MemoryDomains*>(this);
    case ServiceId::Debuggable: return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler: return static_cast<Disassembler*>(this);
    case ServiceId::Tracer: return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks: return static_cast<ExecHooks*>(this);
    default: return nullptr;
    }
  }

  // The addresses as the 68000's supervisor sees them.
  class BusDomain final : public MemoryDomain {
  public:
    explicit BusDomain(Machine& machine) : machine_(machine) {}
    std::string_view name() const override { return "System Bus"; }
    std::uint64_t size() const override { return 1u << 24; }
    int word_size() const override { return 2; }
    std::uint8_t peek(std::uint64_t address) const override {
      return machine_.peek(static_cast<std::uint32_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      const Mmu::Place place = machine_.mmu_.translate(static_cast<std::uint32_t>(address), true, true);
      const std::uint32_t at = place.address - machine_.ram_base_;
      if (place.space == Mmu::Space::kRam && at < machine_.ram_.size()) {
        machine_.ram_[at] = value;
      }
    }

  private:
    Machine& machine_;
  };

  Model model_;
  std::vector<std::uint8_t> ram_;
  std::uint32_t ram_base_ = ram_.size() == kSmallestBoard
                                ? kBoardsMeet
                                : kBoardsMeet - static_cast<std::uint32_t>(ram_.size() / 2);  // its first address
  std::vector<std::uint8_t> rom_;
  Raster raster_;
  std::vector<std::uint32_t> screen_;
  ControllerDefinition controller_{"Lisa"};
  Keyboard keyboard_;
  std::size_t mouse_left_ = controller_.add_button("Mouse Left", "Mouse");
  std::size_t mouse_x_ = controller_.add_axis("Mouse X", {-127, 127, 0}, "Mouse");
  std::size_t mouse_y_ = controller_.add_axis("Mouse Y", {-127, 127, 0}, "Mouse");
  std::size_t power_switch_ = controller_.add_button("Power Switch", "Power");
  std::size_t reset_ = controller_.add_button("Reset", "Power");
  std::size_t power_ = controller_.add_button("Power", "Power");
  std::vector<std::size_t> drive_buttons_;  // the Lisa 1's, which ask for a disk

  Processor cpu_{*this};
  Mmu mmu_;
  std::vector<std::uint8_t> cop_rom_;
  devices::Cop420<CopLink> cop_{CopLink{this}};
  devices::Via6522 cops_via_;
  devices::Via6522 parallel_via_;
  devices::Z8530 scc_{{kClock, 1, kSccClock, kSccBaudClock}};
  // The controller's state is read by const functions, through its shared memory's accessor.
  mutable Storage storage_;
  Sound sound_;
  AudioView audio_{};
  FrameCounters counters_{};

  int via_period_;
  std::uint64_t via_time_ = 0;
  std::uint64_t raster_time_ = 0;
  std::uint64_t next_event_ = 0;

  std::uint32_t fields_ = 0;
  std::uint32_t line_ = 0;
  std::uint64_t frame_start_ = 0;
  bool retrace_passed_ = false;
  bool retrace_on_ = false;
  bool retrace_ = false;
  std::uint8_t video_latch_ = kVideoLatchMask;
  std::uint8_t contrast_ = 0;
  bool contrast_clock_ = true;

  std::uint64_t cop_start_ = 0;
  std::uint64_t cop_count_ = 0;
  std::uint64_t cop_time_ = 0;
  std::uint8_t cop_lines_ = 0;
  bool powered_ = false;
  bool stopped_ = true;  // held in reset
  bool clock_set_ = false;
  ClockTime clock_start_{};
  bool switch_pressed_ = false;
  std::uint64_t first_press_end_ = 0;
  std::uint64_t switch_settle_end_ = 0;
  std::uint64_t nmi_end_ = 0;

  int level_ = 0;
  bool hard_error_ = false;
  bool hard_errors_on_ = false;
  bool wrong_parity_ = false;  // the test: writes store it, and reads expect it
  std::vector<std::uint8_t> bad_parity_;  // a bit for each byte of the memory
  bool bad_parity_seen_ = false;          // whether any was ever written, so that the rest costs nothing until then
  bool bus_timeout_ = false;
  bool soft_error_ = false;
  bool soft_errors_on_ = false;
  bool soft_error_test_ = false;
  std::uint32_t parity_address_ = 0;

  bool command_ = false;
  bool profile_held_ = false;

  bool mouse_button_ = false;
  int mouse_wait_ = 0;
  std::array<int, 2> mouse_count_{};
  std::array<int, 2> mouse_phase_{};

  BusDomain bus_{*this};
  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain rom_domain_{"ROM", rom_, false};
  std::array<MemoryDomain*, 3> domains_{&bus_, &ram_domain_, &rom_domain_};
  std::function<void(std::uint64_t)> exec_;
  std::function<void(const Step&)> step_;
  std::function<void(std::uint64_t, bool)> ram_hook_;
  std::function<void(const TraceLine&)> trace_;
};

// ---- Moira's bus ----

Machine& board(const Moira& cpu) { return static_cast<const Processor&>(cpu).machine_; }

void Moira::sync(int cycles) {
  clock += cycles;
  board(*this).advance();
}
std::uint8_t Moira::read8(std::uint32_t address) const {
  const bool odd = (address & 1) != 0;
  const std::uint16_t word = board(*this).bus_read(address, odd ? 1 : 2);
  return static_cast<std::uint8_t>(odd ? word : word >> 8);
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
  write16(address + 2, static_cast<std::uint16_t>(value));
}
std::uint16_t Moira::read16Dasm(std::uint32_t address) const {
  return static_cast<std::uint16_t>((board(*this).peek(address) << 8) | board(*this).peek(address + 1));
}
bool Moira::acceptsTasWrite(std::uint32_t) const { return true; }

#define VITRINE_MOIRA_HOST_SYNC
#define VITRINE_MOIRA_HOST_READ16_DASM
#define VITRINE_MOIRA_HOST_ACCEPTS_TAS_WRITE
#include "moira_hooks.h"

// ---- the factory ----

class Factory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"lisa",
                                "Lisa",
                                "Lisa",
                                "Lisa",
                                "Vitrine contributors",
                                "Apple's Lisa: the first one, the 2/5, the 2/10, and the Macintosh XL that it became.",
                                "Apple",
                                1983};
    return kInfo;
  }
  std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "Motorola 68000, 5.1 MHz; COP421, 8049 and 6504 for the keyboard, clock and disk",
         "Black and white, 720 x 364, from RAM", "Square wave, 6522 VIA", "512K to 2 MB",
         "3.5-inch 400K disk drive, 10 MB hard disk"},
        {"1", "", "", "", "", "Two 5.25-inch 860K \"Twiggy\" disk drives, ProFile hard disk"},
        {"2-5", "", "", "", "", "3.5-inch 400K disk drive, ProFile hard disk"},
        {"xl", "", "Black and white, 608 x 431, from RAM", "", "", "3.5-inch disk drive, 10 MB hard disk"},
    };
    return kParts;
  }
  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSchema = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "Choose the computer.", "2-10",
                      {{"1", "Lisa 1"}, {"2-5", "Lisa 2/5"}, {"2-10", "Lisa 2/10"}, {"xl", "Macintosh XL"}});
      schema.add_enum("ram", "Memory", "Choose the memory fitted.", "1024",
                      {{"512", "512 KB"}, {"1024", "1 MB"}, {"2048", "2 MB"}});
      schema
          .add_enum("rom", "Boot ROM", "Choose the revision of the boot ROM.", "h",
                    {{"h", "Revision H (1984)"}, {"f", "Revision F (1983)"}})
          .for_models({"1", "2-5", "2-10"});
      schema
          .add_enum("drive", "Disk drive", "Choose the disk drive, with the controller ROM that it needs.", "400k",
                    {{"400k", "400K, single-sided"}, {"800k", "800K, double-sided (Sun Remarketing's)"}})
          .for_models({"xl"});
      schema.add_string("rtc_start", "Clock start",
                        "The date and time when the power comes on (YYYY-MM-DD HH:MM:SS), from 1980 to 1995.",
                        "1984-06-01 10:00:00");
      return schema;
    }();
    return kSchema;
  }
  std::vector<MachinePreset> presets() const override { return model_presets(sync_schema(), "model", ""); }
  std::vector<std::string> check(const SettingsValues& sync) const override {
    if (!parse_clock(sync.get_string("rtc_start"))) {
      return {kClockError};
    }
    return {};
  }
  std::map<std::string, std::string> default_bindings() const override {
    auto result = Keyboard::bindings();
    result["Mouse Left"] = "Mouse Left";
    return result;
  }
  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings;
    return kSettings;
  }
  std::span<const FirmwareRequirement> firmware() const override {
    static const auto kFiles = [] {
      std::vector<FirmwareRequirement> files;
      for (const Chip& chip : kChips) {
        files.push_back({chip.id, chip.what, chip.required, {{chip.hash, chip.size, chip.file}}});
      }
      return files;
    }();
    return kFiles;
  }
  std::unique_ptr<emu::Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Machine>(params);
  }
};

} // namespace lisa

const emu::CoreFactory& lisa_factory() {
  static const lisa::Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
