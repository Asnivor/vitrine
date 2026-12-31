// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont
// Derived from: MAME @ db241df3f0 src/mame/apple/macquadra700.cpp (the wiring and the memory map), BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/mac/quadra_mac.h"

#include "Moira.h"
#include "common/least.h"
#include "cores/mac/board.h"
#include "cores/mac/colour_roms.h"
#include "devices/io/adb/adb_transceiver.h"
#include "devices/io/via6522/via6522.h"
#include "devices/rtc/macrtc/macrtc.h"
#include "devices/sound/easc/easc.h"
#include "devices/video/dafb/dafb.h"

#include <algorithm>
#include <array>
#include <optional>
#include <stdexcept>
#include <utility>

namespace vitrine::cores::macquadra {
using namespace emu;

// The board's clock, a twentieth of it for the VIAs, and the sound chip's own rate.
constexpr int kClock = mac::kBoardClock;
constexpr int kViaClocks = 20;
constexpr int kViaHalf = kViaClocks / 2;
constexpr int kViaAccess = 19; // in the VIA's cycle, where an access ends
constexpr int kViaShortestWait = 10;

// Moira counts a 68020's clocks for an instruction. A 68040 takes half of them for a DBRA and fewer for most others:
// its clock here is two and a quarter times the 25 MHz of the real one, an estimate (docs/mac.md). These are the parts
// of the processor's clock and the board's.
constexpr std::uint64_t kCpuPart = 15625;
constexpr std::uint64_t kBoardPart = 4352;
constexpr int kSwimWait =
    30; // of those: the ROM looks for a byte 32 times, which has to last longer than a byte's 16 us

// The memory map.
constexpr std::uint32_t kMegabyte = 0x100000;
constexpr std::uint32_t kRomStart = 0x40000000;
constexpr std::uint32_t kIoStart = 0x50000000;
constexpr std::uint32_t kIoEnd = 0x51000000;
constexpr std::uint32_t kIoMirror = 0x3ffff;
constexpr std::uint32_t kVideoStart = 0xf9000000;
constexpr std::uint32_t kVideoEnd = kVideoStart + static_cast<std::uint32_t>(devices::Dafb::kMemory);
constexpr std::uint32_t kDafbStart = 0xf9800000;
constexpr std::uint32_t kDafbEnd = kDafbStart + devices::Dafb::kRegisterSpace;
// The I/O devices, each in 8 KB.
constexpr std::uint32_t kVia1 = 0x0;
constexpr std::uint32_t kVia2 = 0x1;
constexpr std::uint32_t kEthernetAddress = 0x4;
constexpr std::uint32_t kEthernet = 0x5;
constexpr std::uint32_t kScc = 0x6;
constexpr std::uint32_t kScsi = 0x7; // after the memory controller's registers
constexpr std::uint32_t kSound = 0xa;
constexpr std::uint32_t kSwim = 0xf;
constexpr std::uint32_t kScsiRegisters = 0x1000;
constexpr std::uint32_t kScsiDma = 0x1100;

// VIA1's port A.
constexpr int kPortA1Inputs = 0xc1; // which model it is
constexpr int kHeadBit = 0x20;
// Port B.
constexpr int kRtcDataBit = 0x01;
constexpr int kRtcClockBit = 0x02;
constexpr int kRtcEnableBit = 0x04;
constexpr int kAdbInterruptBit = 0x08;
constexpr int kAdbStateShift = 4;
// VIA2's port A: the slots' interrupts, low for a request, the video's among them. Port B.
constexpr int kVideoInterruptBit = 0x40;
constexpr int kPortB2Inputs = 0xcf;

constexpr std::uint16_t kResetInstruction = 0x4e70;
constexpr std::uint16_t kSupervisor = 0x2000;

std::size_t ram_size(const SettingsValues& sync) {
  return static_cast<std::size_t>(std::stoi(sync.get_string("ram_quadra"))) * kMegabyte;
}
devices::Dafb::Monitor monitor_of(const std::string& name) {
  using Monitor = devices::Dafb::Monitor;
  return name == "portrait" ? Monitor::kPortrait
         : name == "rgb16"  ? Monitor::kRgb16
         : name == "rgb21"  ? Monitor::kRgb21
                            : Monitor::kRgb13;
}

class Machine;
class Processor final : public Moira {
public:
  explicit Processor(Machine& machine) : machine_(machine) {}
  using Moira::sync;
  // Clocks of waiting that nothing needs to hear of before the instruction ends.
  void add_wait(int clocks) { clock += clocks; }
  void execute_instruction() {
    try {
      execute();
    } catch (const BusError&) {
      // A second fault while the first is taken stops the processor (MC68040 User's Manual, "Double Bus Fault").
      flags |= State::HALTED;
      setPC(getPC0());
    }
  }
  Machine& machine_;
};

// The logic board of the Macintosh Quadra 700: a 25 MHz 68040, the Macintosh II's two VIAs, Desktop Bus, clock and
// serial chips, a SWIM, the DAFB for the picture and the SCSI chip's DMA, and the Enhanced Sound Chip. See docs/mac.md.
class Machine final : public mac::Board<Machine, Processor> {
public:
  explicit Machine(const CoreCreateParams& params)
      : Machine(params, devices::Dafb(monitor_of(params.sync_settings.get_string("monitor_quadra")))) {}

private:
  Machine(const CoreCreateParams& params, devices::Dafb video)
      : Board(params, ram_size(params.sync_settings), mac::load_colour_rom(params, mac::kRomQuadra700), video.raster(),
              {.drives = devices::Sony35Drive::Model::kSuperDrive,
               .second_drive = params.sync_settings.get_bool("external_drive"),
               .scsi = true,
               .both_inside = false,
               .iwm_scale = 1,
               .outside_only = false,
               .fast_scsi = true}),
        video_(std::move(video)) {
    if (!rtc_.start(params.sync_settings.get_string("rtc_start"))) {
      throw std::runtime_error("The clock's start must be a date and time from 1904 on, such as 1991-10-21 10:00:00.");
    }
    set_processor_rate(kCpuPart, kBoardPart);
    cpu_.setModel(CPUModel::M68040);
    adb_.connect(0, &adb_keyboard_);
    adb_.connect(1, &adb_mouse_);
    for (devices::Via6522* via : {&via1_, &via2_}) {
      via->set_shift_register(true);
      via->set_external_shift_clock(true);
    }
    fit_banks();
    map_ram();
    schedule();
    switch_on();
  }

public:
  void switch_on() {
    std::ranges::fill(ram_, std::uint8_t{0});
    adb_keyboard_.reset();
    adb_mouse_.reset();
    restart();
  }
  void restart() {
    reset_devices();
    cpu_.reset();
    cpu_.setIPL(static_cast<std::uint8_t>(level_)); // the reset forgets the lines
  }
  // The board's reset line, which the processor's RESET instruction pulls too. The serial chip has no such pin.
  void reset_devices() {
    const std::uint64_t now = time();
    via1_.reset();
    via2_.reset();
    storage_.reset(now);
    adb_.reset();
    sound_.reset();
    video_.reset();
    ethernet_.fill(0);
    ethernet_[0] = kEthernetStopped;
    overlay_ = true;
    map_ram();
    apply_ports(now);
    refresh_via_inputs();
    update_interrupts();
  }

  // ---- the bus ----

  template <int kBytes>
  std::uint32_t read(std::uint32_t address) {
    if (ram_in_order(address, kBytes)) {
      note_ram_access(address, false);
      return load<kBytes>(ram_.data() + address);
    }
    if (address < kRomStart) {
      note_ram_access(address, false);
      if (overlay_) {
        return load_from<kBytes>(rom_, address & (rom_.size() - 1));
      }
      if (crosses_page(address, kBytes)) {
        std::uint32_t value = 0;
        for (std::uint32_t i = 0; i < kBytes; ++i) {
          value = (value << 8) | peek(address + i);
        }
        return value;
      }
      const std::uint32_t place = ram_place(address);
      return place == kNoMemory ? ~std::uint32_t{0} : load<kBytes>(ram_.data() + place);
    }
    if (address < kIoStart) {
      if (overlay_) {
        overlay_ = false; // the first access to the ROM in its own place ends it
        map_ram();
      }
      return load_from<kBytes>(rom_, address & (rom_.size() - 1));
    }
    if (address < kIoEnd) {
      return io_read(address & kIoMirror, kBytes, address);
    }
    if (address >= kVideoStart && address < kVideoEnd) {
      return video_.memory_read(address - kVideoStart, kBytes);
    }
    if (address >= kDafbStart && address < kDafbEnd) {
      video_.set_scsi_request(storage_.fast_scsi().data_request());
      const std::uint32_t value = video_.read(address);
      update_interrupts();
      return devices::nubus_lanes(value, address, kBytes);
    }
    throw BusError(address); // nothing answers in the empty slots: the Slot Manager finds the cards by it
  }

  // ---- the memory controller ("Orwell") ----

  static constexpr std::uint32_t kNoMemory = ~std::uint32_t{0};
  static constexpr std::uint32_t kPage = 4 * kMegabyte;
  static constexpr std::uint32_t kPages = 64;

  static bool crosses_page(std::uint32_t address, std::uint32_t bytes) { return address % kPage + bytes > kPage; }
  // Whether an access is to RAM that is at its own place in the array: all of it, once the ROM has put the banks
  // together.
  [[nodiscard]] bool ram_in_order(std::uint32_t address, std::uint32_t bytes) const {
    return address < in_order_ && in_order_ - address >= bytes;
  }
  // Where an address of the RAM's is in it.
  [[nodiscard]] std::uint32_t ram_place(std::uint32_t address) const {
    const std::uint32_t page = address / kPage;
    return page < kPages && pages_[page] != kNoMemory ? pages_[page] + address % kPage : kNoMemory;
  }
  // The first bank, 4 MB on the board, is at the start. The controller has the starts of the other three, in units of
  // 4 MB, six registers of one bit for each; a bank repeats up to the next one's. The ROM first puts them 64 MB apart
  // to find their sizes, and then one after the other.
  void map_ram() {
    std::uint32_t place = 0;
    pages_.fill(kNoMemory);
    for (std::size_t bank = 0; bank < banks_.size(); ++bank) {
      const std::uint32_t size = banks_[bank];
      const std::uint32_t start = bank == 0 ? 0 : (bank_starts_ >> (6 * (bank - 1))) & 0x3f;
      for (std::uint32_t page = start; page < kPages; ++page) {
        pages_[page] = size == 0 ? kNoMemory : place + page * kPage % size;
      }
      place += size;
    }
    in_order_ = 0;
    while (!overlay_ && in_order_ < ram_.size() && pages_[in_order_ / kPage] == in_order_) {
      in_order_ += kPage;
    }
  }
  void fit_banks() {
    // The four SIMMs together are the second bank. This model's ROM looks for no more, which rules out double-sided
    // ones.
    banks_ = {kPage, static_cast<std::uint32_t>(ram_.size()) - kPage, 0, 0};
  }
  void controller_write(std::uint32_t address, std::uint8_t value) {
    constexpr std::uint32_t kStartBits = 18;
    constexpr std::uint32_t kLatch = 0xa0 / 4;
    const std::uint32_t number = (address & 0xff) / 4;
    if (number < kStartBits && (address & 3) == 3) {
      next_starts_ = (next_starts_ & ~(1u << number)) | ((value & 1u) << number);
    } else if (number == kLatch) {
      bank_starts_ = next_starts_;
      map_ram();
    }
  }

  template <int kBytes>
  static std::uint32_t load_from(const std::vector<std::uint8_t>& memory, std::size_t place) {
    if (place + kBytes <= memory.size()) {
      return load<kBytes>(memory.data() + place);
    }
    return ~std::uint32_t{0};
  }

  template <int kBytes>
  void write(std::uint32_t address, std::uint32_t value) {
    if (ram_in_order(address, kBytes)) {
      note_ram_access(address, true);
      for (int i = 0; i < kBytes; ++i) {
        ram_[address + static_cast<std::uint32_t>(i)] = static_cast<std::uint8_t>(value >> (8 * (kBytes - 1 - i)));
      }
      return;
    }
    if (address < kIoStart) {
      if (address >= kRomStart || overlay_) {
        return;
      }
      note_ram_access(address, true);
      for (std::uint32_t i = 0; i < kBytes; ++i) {
        if (const std::uint32_t place = ram_place(address + i); place != kNoMemory) {
          ram_[place] = static_cast<std::uint8_t>(value >> (8 * (kBytes - 1 - i)));
        }
      }
      return;
    }
    if (address < kIoEnd) {
      io_write(address & kIoMirror, value, kBytes, address);
      return;
    }
    if (address >= kVideoStart && address < kVideoEnd) {
      video_.memory_write(address - kVideoStart, value, kBytes);
      return;
    }
    if (address >= kDafbStart && address < kDafbEnd) {
      const int shift = 32 - 8 * (static_cast<int>(address & 3) + kBytes);
      video_.write(address, shift > 0 ? value << shift : value);
      update_interrupts();
      return;
    }
    throw BusError(address);
  }

  [[nodiscard]] bool is_memory(std::uint32_t address) const { return address < kIoStart; }
  [[nodiscard]] bool is_io(std::uint32_t address) const { return address >= kIoStart && address < kIoEnd; }

  // An access to a VIA ends with its clock's cycle.
  void wait_for_via() {
    const int phase = static_cast<int>((time() + kViaShortestWait) % kViaClocks);
    hold(kViaShortestWait + (kViaAccess - phase + kViaClocks) % kViaClocks);
  }

  std::uint32_t io_read(std::uint32_t address, int bytes, std::uint32_t logical) {
    if (is_scsi_dma(address)) {
      return scsi_dma_read(bytes, logical);
    }
    std::uint32_t value = 0;
    for (int i = 0; i < bytes; ++i) {
      value = (value << 8) | io_read_byte(address + static_cast<std::uint32_t>(i));
    }
    update_interrupts();
    return value;
  }
  void io_write(std::uint32_t address, std::uint32_t value, int bytes, std::uint32_t logical) {
    if (is_scsi_dma(address)) {
      scsi_dma_write(value, bytes, logical);
      return;
    }
    for (int i = 0; i < bytes; ++i) {
      io_write_byte(address + static_cast<std::uint32_t>(i), static_cast<std::uint8_t>(value >> (8 * (bytes - 1 - i))));
    }
    update_interrupts();
  }

  std::uint8_t io_read_byte(std::uint32_t address) {
    const std::uint32_t device = device_at(address);
    switch (device) {
    case kVia1:
    case kVia2:
      wait_for_via();
      refresh_ports();
      polled_ = polled_ || (device == kVia1 && chip_register(address) == 0);
      return (device == kVia1 ? via1_ : via2_).read(chip_register(address));
    case kScc:
      return scc_read(address);
    case kScsi:
      return is_scsi_register(address) ? storage_.fast_scsi().read(scsi_register(address), time()) : std::uint8_t{0};
    case kSound:
      return sound_.read(static_cast<int>(address & 0xfff));
    case kSwim:
      cpu_.add_wait(kSwimWait);
      return storage_.iwm_read(chip_register(address), time());
    default:
      return peek_byte(address);
    }
  }

  void io_write_byte(std::uint32_t address, std::uint8_t value) {
    const std::uint32_t device = device_at(address);
    switch (device) {
    case kVia1:
    case kVia2:
      wait_for_via();
      (device == kVia1 ? via1_ : via2_).write(chip_register(address), value);
      apply_ports(time());
      break;
    case kEthernet:
      ethernet_write(address, value);
      break;
    case kScc:
      scc_write(address, value);
      break;
    case kScsi:
      if (is_scsi_register(address)) {
        storage_.fast_scsi().write(scsi_register(address), value, time());
      } else if ((address & 0x1f00) == 0) {
        controller_write(address, value);
      }
      break;
    case kSound:
      sound_.write(static_cast<int>(address & 0xfff), value);
      break;
    case kSwim:
      cpu_.add_wait(kSwimWait);
      storage_.iwm_write(chip_register(address), value, time());
      break;
    default:
      break;
    }
  }

  static std::uint32_t device_at(std::uint32_t address) { return address >> 13; }
  // The VIAs' and the SWIM's registers are 512 bytes apart, the SCSI chip's 16.
  static int chip_register(std::uint32_t address) { return static_cast<int>(address >> 9) & 15; }
  static int scsi_register(std::uint32_t address) { return static_cast<int>(address >> 4) & 15; }
  static bool is_scsi_register(std::uint32_t address) {
    return (address & 0x1f00) == kScsiRegisters && (address & 15) == 0;
  }
  static bool is_scsi_dma(std::uint32_t address) {
    return device_at(address) == kScsi && (address & 0x1f00) == kScsiDma;
  }

  // The DAFB holds the processor until the SCSI chip has or wants a word. After too long, a bus error.
  void wait_for_words(std::uint32_t logical) {
    constexpr int kStep = 8;
    constexpr int kLongest = kClock / 4;
    for (int waited = 0; !storage_.fast_scsi().data_request(); waited += kStep) {
      if (waited > kLongest) {
        throw BusError(logical);
      }
      hold(kStep);
      storage_.fast_scsi().advance(time());
    }
  }
  std::uint32_t scsi_dma_read(int bytes, std::uint32_t logical) {
    auto& chip = storage_.fast_scsi();
    std::uint32_t value = 0;
    int done = 0;
    do {
      if (video_.scsi_read_waits()) {
        wait_for_words(logical);
      }
      if (bytes == 1) {
        value = chip.dma_read(time());
      } else {
        value = (value << 16) | chip.dma_read_word(time());
      }
      done += 2;
    } while (done < bytes);
    update_interrupts();
    return value;
  }
  void scsi_dma_write(std::uint32_t value, int bytes, std::uint32_t logical) {
    auto& chip = storage_.fast_scsi();
    int left = bytes;
    do {
      if (video_.scsi_write_waits()) {
        wait_for_words(logical);
      }
      if (bytes == 1) {
        chip.dma_write(static_cast<std::uint8_t>(value), time());
      } else {
        chip.dma_write_word(static_cast<std::uint16_t>(value >> (8 * (left - 2))), time());
      }
      left -= 2;
    } while (left > 0);
    update_interrupts();
  }

  // The Ethernet controller has no cable and does nothing: its registers can be set and read, a word in each longword.
  // Its address, from the three bytes that Apple's begin with, is in a PROM of its own with the bits turned round.
  static constexpr std::uint16_t kEthernetStopped = 0x0094; // reset, stopped, the receiver off
  static constexpr int kEthernetRevision = 0x28;
  static int ethernet_register(std::uint32_t address) { return static_cast<int>(address >> 2) & 63; }
  void ethernet_write(std::uint32_t address, std::uint8_t value) {
    if ((address & 2) == 0) {
      return;
    }
    std::uint16_t& place = ethernet_[static_cast<std::size_t>(ethernet_register(address))];
    place = static_cast<std::uint16_t>((address & 1) != 0 ? (place & 0xff00) | value : (place & 0x00ff) | (value << 8));
  }
  [[nodiscard]] std::uint8_t ethernet_read(std::uint32_t address) const {
    if ((address & 2) == 0) {
      return 0;
    }
    constexpr int kSilicon = 6;
    const int number = ethernet_register(address);
    const int value = number == kEthernetRevision ? kSilicon : ethernet_[static_cast<std::size_t>(number)];
    return static_cast<std::uint8_t>((address & 1) != 0 ? value : value >> 8);
  }
  static std::uint8_t ethernet_address(std::uint32_t index) {
    constexpr std::array<std::uint8_t, 8> kAddress = {0x00, 0xa0, 0x40, 0x12, 0x34, 0x56, 0x00, 0x6f};
    static_assert((0x00 ^ 0xa0 ^ 0x40 ^ 0x12 ^ 0x34 ^ 0x56 ^ 0xff) == kAddress[7]);
    return index < kAddress.size() ? kAddress[index] : std::uint8_t{0};
  }

  // What the processor would read, without the effects (tools).
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    if (address < kRomStart && !overlay_) {
      const std::uint32_t place = ram_place(address);
      return place == kNoMemory ? std::uint8_t{0xff} : ram_[place];
    }
    if (address < kIoStart) {
      return rom_[address & (rom_.size() - 1)];
    }
    if (address < kIoEnd) {
      return peek_byte(address & kIoMirror);
    }
    if (address >= kVideoStart && address < kVideoEnd) {
      return video_.memory_peek(address - kVideoStart);
    }
    if (address >= kDafbStart && address < kDafbEnd) {
      return static_cast<std::uint8_t>(video_.peek(address) >> (8 * (3 - (address & 3))));
    }
    return 0xff;
  }
  [[nodiscard]] std::uint8_t peek_byte(std::uint32_t address) const {
    switch (device_at(address)) {
    case kVia1:
      return via1_.peek(chip_register(address));
    case kVia2:
      return via2_.peek(chip_register(address));
    case kEthernetAddress:
      return ethernet_address(address & 0x1fff);
    case kEthernet:
      return ethernet_read(address);
    case kScsi:
      return is_scsi_register(address) ? storage_.fast_scsi().peek(scsi_register(address)) : std::uint8_t{0};
    case kSound:
      return sound_.peek(static_cast<int>(address & 0xfff));
    case kSwim:
      return storage_.iwm_peek(chip_register(address));
    default:
      return 0;
    }
  }

  // ---- the VIAs' lines ----

  // A port's pins as the VIA drives them, those that it doesn't pulled high.
  static int driven(const devices::Via6522::Port& port) {
    return static_cast<std::uint8_t>(~port.ddr | (port.or_ & port.ddr));
  }
  static void set_pins(devices::Via6522::Port& port, int inputs) {
    port.p = static_cast<std::uint8_t>(driven(port) & (inputs | port.ddr));
  }

  void refresh_ports() {
    set_pins(via1_.a, kPortA1Inputs);
    int b1 = kRtcDataBit | kAdbInterruptBit;
    b1 &= rtc_.sending() && !rtc_.data_out() ? ~kRtcDataBit : 0xff;
    b1 &= adb_.interrupt() ? ~kAdbInterruptBit : 0xff;
    set_pins(via1_.b, b1);
    set_pins(via2_.a, video_.interrupt() ? 0xff & ~kVideoInterruptBit : 0xff);
    set_pins(via2_.b, kPortB2Inputs);
  }

  void refresh_via_inputs() {
    refresh_ports();
    via1_.a.c1 = via2_.pb7() ? 1 : 0; // VIA2's timer gives the 60.15 Hz tick
    via1_.a.c2 = second_high_ ? 1 : 0;
    via1_.b.c1 = adb_.clock_line() ? 1 : 0;
    if (!adb_.data_line()) {
      via1_.b.c2 = 0;
    }
    via2_.a.c1 = video_.interrupt() ? 0 : 1;
    via2_.a.c2 = storage_.fast_scsi().data_request() ? 0 : 1;
    via2_.b.c1 = sound_.interrupt() ? 0 : 1;
    if (storage_.fast_scsi().interrupt()) {
      via2_.b.c2 = 0;
    }
  }

  // The outputs' effects, after a write to a VIA.
  void apply_ports(std::uint64_t now) {
    const bool head = (driven(via1_.a) & kHeadBit) != 0;
    if (head != head_select_) {
      head_select_ = head;
      storage_.set_head_select(head, now);
    }
    const int b1 = driven(via1_.b);
    rtc_.set_lines((b1 & kRtcEnableBit) != 0, (b1 & kRtcClockBit) != 0, (b1 & kRtcDataBit) != 0);
    adb_.set_state(static_cast<std::uint8_t>((b1 >> kAdbStateShift) & 3));
  }

  void via_edge() {
    if (via_rising_) {
      via1_.phi2_leading();
      via2_.phi2_leading();
      refresh_via_inputs();
    } else {
      refresh_via_inputs();
      via1_.phi2_trailing();
      via2_.phi2_trailing();
      adb_.advance(kViaClocks, kClock, via1_.b.c2 != 0);
    }
    via_time_ += kViaHalf;
    via_rising_ = !via_rising_;
    update_interrupts();
  }

  void update_interrupts() {
    constexpr int kSwitchLevel = 7;
    constexpr int kSerialLevel = 4;
    const int level = nmi_ ? kSwitchLevel : scc_.irq() ? kSerialLevel : via2_.irq() ? 2 : via1_.irq() ? 1 : 0;
    if (level != level_) {
      level_ = level;
      cpu_.setIPL(static_cast<std::uint8_t>(level));
    }
  }

  // ---- time ----

  void advance() {
    if (static_cast<std::uint64_t>(cpu_.getClock()) < next_event_clock_) {
      return;
    }
    const std::uint64_t now = time();
    while (now >= next_event_) {
      if (via_time_ == next_event_) {
        via_edge();
      } else if (raster_time_ == next_event_) {
        video_.start_line(line_ + 1);
        next_line();
      } else if (sample_time_ == next_event_) {
        next_sample();
      } else {
        scc_.advance(next_event_);
        update_interrupts();
      }
      schedule();
    }
  }
  void schedule() {
    next_event_ = least(via_time_, raster_time_, sample_time_, scc_.next_event());
    find_event_clock();
  }
  // The processor's clock from which on time() has reached it.
  void find_event_clock() {
    next_event_clock_ =
        next_event_ == devices::Z8530::kNever ? next_event_ : (next_event_ * kCpuPart + kBoardPart - 1) / kBoardPart;
  }

  void draw_line(int row, std::span<std::uint32_t> pixels) { video_.draw(row, pixels); }
  void picture_ended() {}
  void picture_started() { video_.start_line(0); }

  // A sound sample; and the slow things are counted by it. Its length in the board's clocks has a fraction.
  void next_sample() {
    sound_.tick();
    constexpr int kLoudest = 7;
    const auto levels = sound_.levels();
    set_sound_level(sample_time_, levels.left * sound_.volume() / kLoudest, levels.right * sound_.volume() / kLoudest);
    storage_.tick(sample_time_);
    constexpr int kRate = static_cast<int>(devices::EnhancedSoundChip::kSampleRate);
    sample_fraction_ += kClock % kRate;
    const int length = kClock / kRate + (sample_fraction_ >= kRate ? 1 : 0);
    sample_fraction_ %= kRate;
    if (++samples_ == kRate) {
      samples_ = 0;
      rtc_.tick_second();
    }
    second_high_ = samples_ < kRate / 2;
    sample_time_ += static_cast<std::uint64_t>(length);
    update_interrupts();
  }

  // ---- Core ----

  void set_interrupt_button(bool down) {
    nmi_ = down;
    update_interrupts();
  }
  void take_input(const InputFrame& input) {
    adb_keyboard_.set_keys(keyboard_.bus_keys());
    adb_mouse_.set_button(input.pressed(mouse_left_));
    adb_mouse_.move(input.axis(mouse_x_), input.axis(mouse_y_));
  }
  void run_instruction() {
    const std::uint32_t before = cpu_.getPC();
    const bool resets = cpu_.getIRD() == kResetInstruction && (cpu_.getSR() & kSupervisor) != 0;
    cpu_.execute_instruction();
    if (resets && cpu_.getPC() == before + 2) {
      reset_devices();
    }
  }

  void sync_state(StateArchive& archive) override {
    archive.section("MacintoshQuadra", 1, [&] {
      sync_board(archive);
      archive.sync("ViaTime", via_time_);
      archive.sync("ViaRising", via_rising_);
      archive.sync("SampleTime", sample_time_);
      archive.sync("SampleFraction", sample_fraction_);
      archive.sync("Samples", samples_);
      archive.sync("NextEvent", next_event_);
      archive.sync("BankStarts", bank_starts_);
      archive.sync("NextStarts", next_starts_);
      archive.sync("Overlay", overlay_);
      if (archive.is_reading()) {
        map_ram();
        find_event_clock();
      }
      archive.sync("HeadSelect", head_select_);
      archive.sync("Level", level_);
      archive.sync("Interrupt", nmi_);
      archive.sync("SecondHigh", second_high_);
      archive.sync_array("Ethernet", std::span(ethernet_));
      via1_.sync_state(archive);
      via2_.sync_state(archive);
      rtc_.sync_state(archive);
      adb_.sync_state(archive);
      sound_.sync_state(archive);
      video_.sync_state(archive);
    });
  }

  // ---- SaveRam: the parameter RAM ----

  std::vector<std::uint8_t> save_ram() const override {
    const auto bytes = std::as_const(rtc_).parameter_ram();
    return {bytes.begin(), bytes.end()};
  }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    const auto bytes = rtc_.parameter_ram();
    if (data.size() == bytes.size()) {
      std::ranges::copy(data, bytes.begin());
    } else {
      std::ranges::fill(bytes, std::uint8_t{0});
    }
  }

  // ---- debugging ----

  // Where a program's address is once the 68040's own map has been applied, for the tools.
  [[nodiscard]] std::optional<std::uint32_t> mapped(std::uint32_t logical) const {
    constexpr std::uint8_t kSupervisorData = 5;
    return cpu_.mmu.peek(logical, kSupervisorData);
  }
  std::string cpu_name() const override { return "68040"; }
  std::uint8_t* ram_at(std::uint32_t address) {
    const std::uint32_t place = address < kRomStart ? ram_place(address) : kNoMemory;
    return place == kNoMemory ? nullptr : &ram_[place];
  }

private:
  devices::Dafb video_;
  devices::Via6522 via1_;
  devices::Via6522 via2_;
  devices::AdbKeyboard adb_keyboard_;
  devices::AdbMouse adb_mouse_;
  devices::AdbTransceiver adb_;
  devices::MacRtc rtc_{devices::MacRtc::Model::k3430042};
  devices::EnhancedSoundChip sound_;
  std::array<std::uint16_t, 64> ethernet_{};

  std::uint64_t via_time_ = kViaHalf;
  bool via_rising_ = true;
  std::uint64_t sample_time_ = 1;
  int sample_fraction_ = 0;
  int samples_ = 0;
  std::uint64_t next_event_ = 1;
  std::uint64_t next_event_clock_ = 0; // not state: worked out from it

  std::array<std::uint32_t, 4> banks_{}; // bytes
  std::array<std::uint32_t, kPages> pages_{};
  std::uint32_t in_order_ = 0; // bytes. Not state: worked out from the banks
  std::uint32_t bank_starts_ = 0;
  std::uint32_t next_starts_ = 0;
  bool overlay_ = true;
  bool head_select_ = false;
  int level_ = 0;
  bool nmi_ = false;
  bool second_high_ = true;
};

// ---- Moira's bus ----

Machine& board(const Moira& cpu) { return static_cast<const Processor&>(cpu).machine_; }

void Moira::sync(int cycles) {
  clock += cycles;
  board(*this).advance();
}
std::uint8_t Moira::read8(std::uint32_t address) const {
  return static_cast<std::uint8_t>(board(*this).read<1>(address));
}
std::uint16_t Moira::read16(std::uint32_t address) const {
  return static_cast<std::uint16_t>(board(*this).read<2>(address));
}
std::uint32_t Moira::read32(std::uint32_t address) const { return board(*this).read<4>(address); }
void Moira::write8(std::uint32_t address, std::uint8_t value) const { board(*this).write<1>(address, value); }
void Moira::write16(std::uint32_t address, std::uint16_t value) const { board(*this).write<2>(address, value); }
void Moira::write32(std::uint32_t address, std::uint32_t value) const { board(*this).write<4>(address, value); }
std::uint16_t Moira::read16Dasm(std::uint32_t address) const {
  return static_cast<std::uint16_t>((board(*this).peek(address) << 8) | board(*this).peek(address + 1));
}
std::uint8_t Moira::dsack(std::uint32_t) const { return DSACK_32; }

#define VITRINE_MOIRA_HOST_SYNC
#define VITRINE_MOIRA_HOST_READ16_DASM
#define VITRINE_MOIRA_HOST_DSACK
#include "moira_hooks.h"

bool has_model(std::string_view model) { return model == "q700"; }

std::unique_ptr<emu::Core> create(const emu::CoreCreateParams& params) { return std::make_unique<Machine>(params); }

} // namespace vitrine::cores::macquadra
