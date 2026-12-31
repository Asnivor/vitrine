// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) Nathan Woods, Raphael Nabet, R. Belmont, O. Galibert
// Derived from: MAME @ db241df3f0 src/mame/apple/macii.cpp and maciici.cpp (the wiring and the memory maps), rbv.cpp
// Derived from: MAME @ db241df3f0 src/devices/cpu/m68000/m68kmmu.h
//               (the address translation unit), BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/mac/colour_mac.h"

#include "Moira.h"
#include "common/least.h"
#include "cores/mac/board.h"
#include "cores/mac/colour_roms.h"
#include "cores/mac/display.h"
#include "devices/io/adb/adb_transceiver.h"
#include "devices/io/pseudovia/pseudovia.h"
#include "devices/io/via6522/via6522.h"
#include "devices/rtc/macrtc/macrtc.h"
#include "devices/sound/asc/asc.h"
#include "devices/video/ariel/ariel.h"

#include <algorithm>
#include <array>
#include <optional>
#include <stdexcept>
#include <utility>

namespace vitrine::cores::mac2 {
using namespace emu;

// The clocks: 15.6672 MHz for the processor, a twentieth of it for the VIAs. A sound sample takes 704 clocks.
constexpr int kClock = mac::kBoardClock;
constexpr int kViaClocks = 20;
constexpr int kViaHalf = kViaClocks / 2;
constexpr int kViaAccess = 19; // in the VIA's cycle, where an access ends
constexpr int kViaShortestWait = 10;

// Waiting in a bus cycle, beyond the three clocks of the processor's own. These are estimates.
constexpr int kMemoryWait = 1;
constexpr int kSlotWait = 8;
constexpr int kIwmWait = 5;

// The 32-bit memory map (Guide to the Macintosh Family Hardware, second edition).
constexpr std::uint32_t kRomStart = 0x40000000;
constexpr std::uint32_t kIoStart = 0x50000000;
constexpr std::uint32_t kIoEnd = 0x60000000;
constexpr std::uint32_t kSlotStart = 0xf0000000;
constexpr std::uint32_t kMegabyte = 0x100000;
// The I/O devices, each in 8 KB.
constexpr std::uint32_t kVia1 = 0x0;
constexpr std::uint32_t kVia2 = 0x1;
constexpr std::uint32_t kScc = 0x2;
constexpr std::uint32_t kScsiHandshake = 0x3;
constexpr std::uint32_t kScsi = 0x8;
constexpr std::uint32_t kScsiHandshake2 = 0x9;
constexpr std::uint32_t kSound = 0xa;
constexpr std::uint32_t kIwm = 0xb;
constexpr std::uint32_t kPalette = 0x12;   // the IIci's
constexpr std::uint32_t kPseudoVia = 0x13; // and its second VIA
constexpr std::uint32_t kNoDevice = 0x7f;

// VIA1's port A.
constexpr int kOverlayBit = 0x10;
constexpr int kHeadBit = 0x20;
constexpr int kMainScreenBit = 0x40; // the SE/30's, as an output
constexpr int kSccRequestBit = 0x80;
constexpr int kPortA1Inputs = 0x81;
constexpr int kLaterBoardBit = 0x40; // tells a IIcx or SE/30 from a II or IIx
// Port B.
constexpr int kRtcDataBit = 0x01;
constexpr int kRtcClockBit = 0x02;
constexpr int kRtcEnableBit = 0x04;
constexpr int kAdbInterruptBit = 0x08;
constexpr int kAdbStateShift = 4;
constexpr int kVideoInterruptOffBit = 0x40; // the SE/30's
// VIA2's port A: the slots' interrupts, low for a request, and the size of the memory's first bank.
constexpr int kSlotLines = 0x3f;
constexpr int kRamSizeShift = 6;
constexpr std::uint32_t kFirstSlot = 9;
// Port B.
constexpr int kLongAddressBit = 0x08;
constexpr int kPortB2Inputs = 0xcf;
constexpr int kPortB2InputsIix = 0x87; // PB3 low on the IIx and SE/30

constexpr std::uint16_t kResetInstruction = 0x4e70;
constexpr std::uint16_t kSupervisor = 0x2000;

// The IIci's banks of memory are 64 MB apart, and its board makes the 60.15 Hz tick: this is half of it.
constexpr std::uint32_t kIiciBankShare = 64 * kMegabyte;
constexpr std::uint64_t kIiciHalfTick = 130240;
constexpr int kPortAIici = 0xc7;
constexpr int kRgb13Sense = 6;
constexpr int kRgb12Sense = 2;

enum class Model : std::uint8_t { kIi, kIix, kIicx, kIici, kSe30 };

Model model_of(std::string_view name) {
  return name == "iix"    ? Model::kIix
         : name == "iicx" ? Model::kIicx
         : name == "iici" ? Model::kIici
         : name == "se30" ? Model::kSe30
                          : Model::kIi;
}

std::size_t ram_size(Model model, const SettingsValues& sync) {
  return static_cast<std::size_t>(std::stoi(sync.get_string(model == Model::kIi ? "ram_ii" : "ram_030"))) * kMegabyte;
}

devices::Mdc824Card::Monitor monitor_of(const std::string& name) {
  using Monitor = devices::Mdc824Card::Monitor;
  return name == "rgb12"      ? Monitor::kRgb12
         : name == "portrait" ? Monitor::kPortrait
         : name == "rgb16"    ? Monitor::kRgb16
         : name == "rgb21"    ? Monitor::kRgb21
                              : Monitor::kRgb13;
}

std::vector<std::uint8_t> system_rom(Model model, const CoreCreateParams& params) {
  if (model == Model::kIici) {
    return mac::load_colour_rom(params, mac::kRomIici);
  }
  if (model != Model::kIi) {
    return mac::load_colour_rom(params, mac::kRom030);
  }
  return mac::load_colour_rom(params, params.sync_settings.get_string("rom_ii") == "a" ? mac::kRomIiA : mac::kRomIiB);
}
bool has_small_monitor(const SettingsValues& sync) { return sync.get_string("monitor_lc") == "rgb12"; }

Display make_display(Model model, const CoreCreateParams& params) {
  using Monitor = devices::Mdc824Card::Monitor;
  if (model == Model::kSe30) {
    return Display(Display::Kind::kSe30, mac::load_colour_rom(params, mac::kRomSe30Video), Monitor::kRgb13);
  }
  if (model == Model::kIici) {
    const Monitor monitor = has_small_monitor(params.sync_settings) ? Monitor::kRgb12 : Monitor::kRgb13;
    return Display(Display::Kind::kIici, {}, monitor);
  }
  if (params.sync_settings.get_string("display_card") == "toby") {
    return Display(Display::Kind::kToby, mac::load_colour_rom(params, mac::kRomToby), Monitor::kRgb13);
  }
  return Display(Display::Kind::kMdc824, mac::load_colour_rom(params, mac::kRomMdc824),
                 monitor_of(params.sync_settings.get_string("monitor")));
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
      // A second fault while the first is taken stops the processor (MC68020 User's Manual, "Double Bus Fault").
      flags |= State::HALTED;
      setPC(getPC0());
    }
  }
  Machine& machine_;
};

// The logic board of the Macintosh II, IIx, IIcx, IIci and SE/30: a 68020 or 68030 with its floating point chip, the GLUE's
// decoding, two VIAs, and the Macintosh SE's disks, Desktop Bus, SCSI and serial chips behind it. The processor's clock
// is the time everything counts by. Moira runs these processors an instruction at a time, so what a program does to the
// chips happens at its instruction's start, plus the waits. See docs/mac.md.
class Machine final : public mac::Board<Machine, Processor> {
public:
  explicit Machine(const CoreCreateParams& params)
      : Machine(params, model_of(params.sync_settings.get_string("model"))) {}

private:
  Machine(const CoreCreateParams& params, Model model)
      : Machine(params, model, make_display(model, params)) {}
  Machine(const CoreCreateParams& params, Model model, Display display)
      : Board(params, ram_size(model, params.sync_settings), system_rom(model, params), display.raster(),
              {.drives = model == Model::kIi ? devices::Sony35Drive::Model::k800K
                                             : devices::Sony35Drive::Model::kSuperDrive,
               .second_drive = params.sync_settings.get_bool("external_drive"),
               .scsi = true,
               .both_inside = model == Model::kIi || model == Model::kIix,
               .iwm_scale = 1}),
        model_(model),
        display_(std::move(display)) {
    if (!rtc_.start(params.sync_settings.get_string("rtc_start"))) {
      throw std::runtime_error("The clock's start must be a date and time from 1904 on, such as 1987-03-02 10:00:00.");
    }
    cpu_.setModel(model_ == Model::kIi ? CPUModel::M68020 : CPUModel::M68030);
    cpu_.setCPModel(model_ == Model::kIi ? CPModel::M68881 : CPModel::M68882);
    // The first bank holds the larger SIMMs: 1, 4, 16 or 64 MB of the total.
    while (bank_a_ < 64 * kMegabyte && bank_a_ * 4 <= ram_.size()) {
      bank_a_ *= 4;
    }
    bank_b_ = static_cast<std::uint32_t>(ram_.size()) - bank_a_;
    if (model_ == Model::kIici) {
      set_fast_processor();
      bank_share_ = kIiciBankShare;
      pseudo_via_.set_monitor(has_small_monitor(params.sync_settings) ? kRgb12Sense : kRgb13Sense);
    }
    adb_.connect(0, &adb_keyboard_);
    adb_.connect(1, &adb_mouse_);
    for (devices::Via6522* via : {&via1_, &via2_}) {
      via->set_shift_register(true);
      via->set_external_shift_clock(true);
    }
    schedule();
    switch_on();
  }

public:
  void switch_on() {
    std::ranges::fill(ram_, std::uint8_t{0});
    adb_keyboard_.reset();
    adb_mouse_.reset();
    sound_.reset();
    restart();
  }
  void restart() {
    reset_devices();
    cpu_.reset();
    cpu_.setIPL(static_cast<std::uint8_t>(level_)); // the reset forgets the lines
  }
  // The board's reset line, which the processor's RESET instruction pulls too. The serial chip has no such pin, and the
  // sound chip isn't on it (MAME's macii.cpp, from the schematics).
  void reset_devices() {
    const std::uint64_t now = time();
    via1_.reset();
    via2_.reset();
    storage_.reset(now);
    adb_.reset();
    display_.reset();
    pseudo_via_.reset();
    palette_.reset();
    overlay_ = true;
    apply_ports(now);
    refresh_via_inputs();
    update_interrupts();
  }

  // ---- the bus ----

  // The Macintosh II's address translation unit, in the 68851's socket: in 24-bit mode it spreads the old map of 16 MB
  // over the new one.
  [[nodiscard]] std::uint32_t translate(std::uint32_t address) const {
    if (!short_addresses_) {
      return address;
    }
    constexpr std::uint32_t kShortRom = 0x800000;
    constexpr std::uint32_t kShortSlots = 0x900000;
    constexpr std::uint32_t kShortIo = 0xf00000;
    address &= 0xffffff;
    if (address < kShortRom) {
      return address;
    }
    if (address < kShortSlots) {
      return kRomStart | address;
    }
    if (address < kShortIo) {
      return kSlotStart | ((address & 0xf00000) << 4) | (address & 0xfffff);
    }
    return kIoStart | address;
  }

  static constexpr std::uint32_t kNoMemory = ~std::uint32_t{0};
  // Where an address of the RAM's is in it. The GLUE starts the second bank where VIA2 says that the first ends; a bank
  // smaller than its share repeats in it, and the two repeat through the whole space.
  [[nodiscard]] std::uint32_t ram_place(std::uint32_t address) const {
    const std::uint32_t place = address & (bank_share_ - 1);
    if ((address & bank_share_) == 0) {
      return place & (bank_a_ - 1);
    }
    return bank_b_ == 0 ? kNoMemory : bank_a_ + (place & (bank_b_ - 1));
  }

  template <int kBytes>
  std::uint32_t read(std::uint32_t logical) {
    const std::uint32_t address = translate(logical);
    if (address < kIoStart) {
      cpu_.add_wait(kMemoryWait);
      return read_memory<kBytes>(address);
    }
    if (address < kIoEnd) {
      std::uint32_t value = 0;
      for (std::uint32_t i = 0; i < kBytes; ++i) {
        value = (value << 8) | io_read(address + i, logical + i);
      }
      return value;
    }
    check_slot(address, logical);
    cpu_.add_wait(kSlotWait);
    const std::uint32_t place = address & (devices::kNubusSlotSize - 1);
    if (crosses_longword(place, kBytes)) {
      std::uint32_t value = 0;
      for (std::uint32_t i = 0; i < kBytes; ++i) {
        value = (value << 8) | display_.read(place + i, 1, beam());
      }
      return value;
    }
    return display_.read(place, kBytes, beam());
  }

  template <int kBytes>
  std::uint32_t read_memory(std::uint32_t address) {
    if (address < kRomStart) {
      note_ram_access(address, false);
    } else if (model_ == Model::kIici) {
      overlay_ = false; // the first access to the ROM in its own place ends it
    }
    if ((address & (kBytes - 1)) != 0) {
      std::uint32_t value = 0;
      for (std::uint32_t i = 0; i < kBytes; ++i) {
        value = (value << 8) | memory_byte(address + i);
      }
      return value;
    }
    if (address >= kRomStart || overlay_) {
      return load<kBytes>(rom_.data() + (address & (rom_.size() - 1)));
    }
    const std::uint32_t place = ram_place(address);
    return place == kNoMemory ? ~std::uint32_t{0} : load<kBytes>(ram_.data() + place);
  }

  template <int kBytes>
  void write(std::uint32_t logical, std::uint32_t value) {
    const std::uint32_t address = translate(logical);
    if (address < kIoStart) {
      cpu_.add_wait(kMemoryWait);
      if (address >= kRomStart || overlay_) {
        return;
      }
      note_ram_access(address, true);
      for (std::uint32_t i = 0; i < kBytes; ++i) {
        const std::uint32_t place = ram_place(address + i);
        if (place != kNoMemory) {
          ram_[place] = static_cast<std::uint8_t>(value >> (8 * (kBytes - 1 - i)));
        }
      }
      return;
    }
    if (address < kIoEnd) {
      for (std::uint32_t i = 0; i < kBytes; ++i) {
        io_write(address + i, static_cast<std::uint8_t>(value >> (8 * (kBytes - 1 - i))), logical + i);
      }
      return;
    }
    check_slot(address, logical);
    cpu_.add_wait(kSlotWait);
    const std::uint32_t place = address & (devices::kNubusSlotSize - 1);
    if (crosses_longword(place, kBytes)) {
      for (std::uint32_t i = 0; i < kBytes; ++i) {
        display_.write(place + i, (value >> (8 * (kBytes - 1 - i))) & 0xff, 1);
      }
    } else {
      display_.write(place, value, kBytes);
    }
    update_interrupts();
  }
  // The bus carries a longword: what lies in two of them takes two cycles, and each register sees its own bytes. The
  // Display Card 8*24's driver reads a bit field out of its beam register's last byte so.
  static constexpr bool crosses_longword(std::uint32_t address, int bytes) {
    return static_cast<int>(address & 3) + bytes > 4;
  }

  // Nothing answers in an empty slot, and the bus gives up: the Slot Manager finds the cards by it. The processor's
  // fault has the address as it gave it.
  void check_slot(std::uint32_t address, std::uint32_t logical) const {
    if (address < kSlotStart || ((address >> 24) & 0x0f) != display_.slot()) {
      throw BusError(logical);
    }
  }

  [[nodiscard]] std::uint8_t memory_byte(std::uint32_t address) const {
    if (address >= kRomStart || overlay_) {
      return rom_[address & (rom_.size() - 1)];
    }
    const std::uint32_t place = ram_place(address);
    return place == kNoMemory ? std::uint8_t{0xff} : ram_[place];
  }
  // Whether an address, before translation, is memory: fit for the caches.
  [[nodiscard]] bool is_memory(std::uint32_t logical) const { return translate(logical) < kIoStart; }
  [[nodiscard]] bool is_io(std::uint32_t logical) const {
    const std::uint32_t address = translate(logical);
    return address >= kIoStart && address < kIoEnd;
  }

  // An access to a VIA ends with its clock's cycle.
  void wait_for_via() {
    const int phase = static_cast<int>((time() + kViaShortestWait) % kViaClocks);
    hold(kViaShortestWait + (kViaAccess - phase + kViaClocks) % kViaClocks);
  }
  // Whether an access to the SCSI chip is one of data under its handshake, for which it waits at two of the addresses.
  bool scsi_transfers(std::uint32_t device, std::uint32_t address, std::uint32_t logical) {
    storage_.scsi().advance(time());
    if (device != kScsi) {
      if (!wait_for_scsi()) {
        throw BusError(logical);
      }
      return true;
    }
    return (address & 0x200) != 0 && storage_.scsi().data_request();
  }

  // Which device: the older boards repeat theirs through the whole space. The IIci's has the RBV's two after the rest,
  // no second VIA, and VIA1 again 256 KB on but not at 128 KB: that is how the ROM tells the boards apart.
  [[nodiscard]] std::uint32_t device_at(std::uint32_t address) const {
    if (model_ != Model::kIici) {
      return (address >> 13) & 0x0f;
    }
    constexpr std::uint32_t kVia1Again = 0x20;
    const std::uint32_t device = (address >> 13) & 0x7f;
    if (device == kVia1Again) {
      return kVia1;
    }
    const bool fitted = device < 0x10 ? device != kVia2 : device == kPalette || device == kPseudoVia;
    return fitted ? device : kNoDevice;
  }
  // The palette chip's third address is for reading.
  static int palette_register(std::uint32_t address) {
    const int reg = static_cast<int>(address >> 2) & 3;
    return reg == 3 ? 0 : reg;
  }

  std::uint8_t io_read(std::uint32_t address, std::uint32_t logical) {
    const std::uint32_t device = device_at(address);
    std::uint8_t value = 0xff;
    switch (device) {
    case kVia1:
    case kVia2:
      wait_for_via();
      refresh_ports();
      polled_ = polled_ || (device == kVia1 && via_register(address) == 0);
      value = (device == kVia1 ? via1_ : via2_).read(via_register(address));
      break;
    case kScc:
      value = scc_read(address);
      break;
    case kScsiHandshake:
    case kScsiHandshake2:
    case kScsi:
      value = scsi_transfers(device, address, logical) ? storage_.scsi().dma_read(time())
                                              : storage_.scsi().read(scsi_register(address), time());
      break;
    case kSound:
      value = sound_.read(static_cast<int>(address & 0xfff));
      break;
    case kIwm:
      cpu_.add_wait(kIwmWait);
      value = storage_.iwm_read(via_register(address), time());
      break;
    case kPalette:
      value = (address & 3) == 0 ? palette_.read(palette_register(address)) : std::uint8_t{0xff};
      break;
    case kPseudoVia:
      refresh_pseudo_via();
      value = pseudo_via_.read(static_cast<int>(address & 0x1f));
      break;
    default:
      break;
    }
    update_interrupts();
    return value;
  }

  void io_write(std::uint32_t address, std::uint8_t value, std::uint32_t logical) {
    const std::uint32_t device = device_at(address);
    switch (device) {
    case kVia1:
    case kVia2:
      wait_for_via();
      (device == kVia1 ? via1_ : via2_).write(via_register(address), value);
      apply_ports(time());
      break;
    case kScc:
      scc_write(address, value);
      break;
    case kScsiHandshake:
    case kScsiHandshake2:
    case kScsi:
      if (scsi_transfers(device, address, logical)) {
        storage_.scsi().dma_write(value, time());
      } else {
        storage_.scsi().write(scsi_register(address), value, time());
      }
      break;
    case kSound:
      sound_.write(static_cast<int>(address & 0xfff), value);
      break;
    case kIwm:
      cpu_.add_wait(kIwmWait);
      storage_.iwm_write(via_register(address), value, time());
      break;
    case kPalette:
      if ((address & 3) == 0) {
        palette_.write(palette_register(address), value);
      }
      break;
    case kPseudoVia:
      pseudo_via_.write(static_cast<int>(address & 0x1f), value);
      break;
    default:
      break;
    }
    update_interrupts();
  }
  // The VIAs' and the IWM's registers are 512 bytes apart.
  static int via_register(std::uint32_t address) { return static_cast<int>(address >> 9) & 15; }
  static int scsi_register(std::uint32_t address) { return static_cast<int>(address >> 4) & 7; }

  // What the processor would read, without the effects (tools).
  [[nodiscard]] std::uint8_t peek(std::uint32_t logical) const {
    const std::uint32_t address = translate(logical);
    if (address < kIoStart) {
      return memory_byte(address);
    }
    if (address < kIoEnd) {
      switch (device_at(address)) {
      case kVia1:
        return via1_.peek(via_register(address));
      case kVia2:
        return via2_.peek(via_register(address));
      case kSound:
        return sound_.peek(static_cast<int>(address & 0xfff));
      case kIwm:
        return storage_.iwm_peek(via_register(address));
      case kPalette:
        return palette_.peek(palette_register(address));
      case kPseudoVia:
        return pseudo_via_.read(static_cast<int>(address & 0x1f));
      default:
        return 0xff;
      }
    }
    if (address >= kSlotStart && ((address >> 24) & 0x0f) == display_.slot()) {
      return display_.peek(address & (devices::kNubusSlotSize - 1));
    }
    return 0xff;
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
    const bool later_board = model_ == Model::kIicx || model_ == Model::kSe30;
    int a1 = model_ == Model::kIici ? kPortAIici : kPortA1Inputs | (later_board ? kLaterBoardBit : 0);
    a1 &= scc_.request() ? ~kSccRequestBit : 0xff;
    set_pins(via1_.a, a1);
    int b1 = kRtcDataBit | kAdbInterruptBit;
    b1 &= rtc_.sending() && !rtc_.data_out() ? ~kRtcDataBit : 0xff;
    b1 &= adb_.interrupt() ? ~kAdbInterruptBit : 0xff;
    set_pins(via1_.b, b1);
    const int slot = display_.interrupt() ? 1 << (display_.slot() - kFirstSlot) : 0;
    set_pins(via2_.a, (0xff & ~kSlotLines) | (kSlotLines & ~slot));
    const bool low_pb3 = model_ == Model::kIix || model_ == Model::kSe30;
    set_pins(via2_.b, low_pb3 ? kPortB2InputsIix : kPortB2Inputs);
  }

  void refresh_via_inputs() {
    refresh_ports();
    // VIA2's timer gives the 60.15 Hz tick, but on the IIci
    const bool tick = model_ == Model::kIici ? (via_time_ / kIiciHalfTick) % 2 == 0 : via2_.pb7();
    via1_.a.c1 = tick ? 1 : 0;
    via1_.a.c2 = second_high_ ? 1 : 0;
    via1_.b.c1 = adb_.clock_line() ? 1 : 0;
    if (!adb_.data_line()) {
      via1_.b.c2 = 0;
    }
    via2_.a.c1 = display_.interrupt() ? 0 : 1;
    via2_.a.c2 = storage_.scsi().data_request() ? 0 : 1;
    via2_.b.c1 = sound_.interrupt() ? 0 : 1;
    if (storage_.scsi().interrupt()) {
      via2_.b.c2 = 0;
    }
  }

  void refresh_pseudo_via() {
    pseudo_via_.set_sound(sound_.interrupt());
    pseudo_via_.set_scsi(storage_.scsi().interrupt(), storage_.scsi().data_request());
  }

  // The outputs' effects, after a write to a VIA.
  void apply_ports(std::uint64_t now) {
    const int a1 = driven(via1_.a);
    const bool head = (a1 & kHeadBit) != 0;
    if (head != head_select_) {
      head_select_ = head;
      storage_.set_head_select(head, now);
    }
    const int b1 = driven(via1_.b);
    rtc_.set_lines((b1 & kRtcEnableBit) != 0, (b1 & kRtcClockBit) != 0, (b1 & kRtcDataBit) != 0);
    adb_.set_state(static_cast<std::uint8_t>((b1 >> kAdbStateShift) & 3));
    if (model_ == Model::kSe30) {
      display_.set_main_picture((a1 & kMainScreenBit) != 0);
      display_.set_interrupts((b1 & kVideoInterruptOffBit) == 0);
    }
    if (model_ == Model::kIici) {
      return;
    }
    overlay_ = (a1 & kOverlayBit) != 0;
    bank_share_ = kMegabyte << (2 * (driven(via2_.a) >> kRamSizeShift));
    short_addresses_ = model_ == Model::kIi && (driven(via2_.b) & kLongAddressBit) == 0;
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
    bool second = via2_.irq();
    if (model_ == Model::kIici) {
      refresh_pseudo_via();
      second = pseudo_via_.irq();
    }
    const int level = nmi_ ? kSwitchLevel : scc_.irq() ? kSerialLevel : second ? 2 : via1_.irq() ? 1 : 0;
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
        via_edge();
      } else if (raster_time_ == next_event_) {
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
  void schedule() { next_event_ = least(via_time_, raster_time_, sample_time_, scc_.next_event()); }

  void draw_line(int row, std::span<std::uint32_t> pixels) {
    if (model_ == Model::kIici) {
      draw_from_memory(row, pixels);
    } else {
      display_.draw(row, pixels);
    }
  }
  // The IIci's RBV shows the start of the first bank of memory. The palette is looked up with ones above the pixel's
  // bits.
  void draw_from_memory(int row, std::span<std::uint32_t> pixels) const {
    constexpr int kOff = 0x40;
    if ((pseudo_via_.video() & kOff) != 0) {
      std::ranges::fill(pixels, kBlack);
      return;
    }
    const int bits = 1 << (pseudo_via_.video() & 3);
    const int ones = 0xff & (0xff << bits);
    const std::uint8_t* from = ram_.data() + static_cast<std::size_t>(row) * pixels.size() *
                                                 static_cast<std::size_t>(bits) / 8;
    int left = 0;
    int byte = 0;
    for (std::uint32_t& pixel : pixels) {
      if (left == 0) {
        byte = *from++;
        left = 8;
      }
      left -= bits;
      pixel = palette_.colour(ones | ((byte >> left) & ~ones));
    }
  }
  void picture_ended() {
    display_.start_blanking();
    pseudo_via_.set_slot(devices::PseudoVia::kVideoLine, true);
    update_interrupts();
  }
  void picture_started() { pseudo_via_.set_slot(devices::PseudoVia::kVideoLine, false); }

  // A sound sample; and the slow things are counted by it.
  void next_sample() {
    sound_.tick();
    constexpr int kUnit = 8; // four voices at their loudest stay inside 16 bits
    const auto levels = sound_.levels();
    set_sound_level(sample_time_, levels.left * sound_.volume() * kUnit, levels.right * sound_.volume() * kUnit);
    storage_.tick(sample_time_);
    clock_phase_ += kSampleClocks;
    if (clock_phase_ >= kClock) {
      clock_phase_ -= kClock;
      rtc_.tick_second();
    }
    second_high_ = clock_phase_ < kClock / 2;
    sample_time_ += kSampleClocks;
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
    archive.section("MacintoshII", 1, [&] {
      sync_board(archive);
      archive.sync("ViaTime", via_time_);
      archive.sync("ViaRising", via_rising_);
      archive.sync("SampleTime", sample_time_);
      archive.sync("NextEvent", next_event_);
      archive.sync("Overlay", overlay_);
      archive.sync("ShortAddresses", short_addresses_);
      archive.sync("BankShare", bank_share_);
      archive.sync("HeadSelect", head_select_);
      archive.sync("Level", level_);
      archive.sync("Interrupt", nmi_);
      archive.sync("ClockPhase", clock_phase_);
      archive.sync("SecondHigh", second_high_);
      via1_.sync_state(archive);
      via2_.sync_state(archive);
      rtc_.sync_state(archive);
      adb_.sync_state(archive);
      sound_.sync_state(archive);
      display_.sync_state(archive);
      pseudo_via_.sync_state(archive);
      palette_.sync_state(archive);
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

  // Where a program's address is once the 68030's own map has been applied, for the tools: a IIci's low memory is not at
  // the start of its RAM.
  [[nodiscard]] std::optional<std::uint32_t> mapped(std::uint32_t logical) const {
    constexpr std::uint8_t kSupervisorData = 5;
    return cpu_.mmu.peek(logical, kSupervisorData);
  }

  std::string cpu_name() const override { return model_ == Model::kIi ? "68020" : "68030"; }
  std::uint8_t* ram_at(std::uint32_t logical) {
    const std::uint32_t address = translate(logical);
    const std::uint32_t place = address < kRomStart ? ram_place(address) : kNoMemory;
    return place == kNoMemory ? nullptr : &ram_[place];
  }

private:
  Model model_;
  Display display_;
  devices::Via6522 via1_;
  devices::Via6522 via2_;
  devices::PseudoVia pseudo_via_{devices::PseudoVia::Model::kRbv}; // the IIci's, with the palette
  devices::Ariel palette_;
  devices::AdbKeyboard adb_keyboard_;
  devices::AdbMouse adb_mouse_;
  devices::AdbTransceiver adb_;
  devices::MacRtc rtc_{devices::MacRtc::Model::k3430042};
  devices::AppleSoundChip sound_{devices::AppleSoundChip::Model::kAsc};

  std::uint64_t via_time_ = kViaHalf;
  bool via_rising_ = true;
  std::uint64_t sample_time_ = kSampleClocks;
  std::uint64_t next_event_ = kViaHalf;

  std::uint32_t bank_a_ = kMegabyte;
  std::uint32_t bank_b_ = 0;
  std::uint32_t bank_share_ = kMegabyte;
  bool overlay_ = true;
  bool short_addresses_ = false;
  bool head_select_ = false;
  int level_ = 0;
  bool nmi_ = false;
  int clock_phase_ = 0;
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
// The chips are on eight data lines, and everything else on all 32.
std::uint8_t Moira::dsack(std::uint32_t address) const { return board(*this).is_io(address) ? DSACK_8 : DSACK_32; }
bool Moira::ciin(std::uint32_t address) const { return !board(*this).is_memory(address); }

#define VITRINE_MOIRA_HOST_SYNC
#define VITRINE_MOIRA_HOST_READ16_DASM
#define VITRINE_MOIRA_HOST_DSACK
#define VITRINE_MOIRA_HOST_CIIN
#include "moira_hooks.h"

bool has_model(std::string_view model) {
  return model == "ii" || model == "iix" || model == "iicx" || model == "iici" || model == "se30";
}

std::unique_ptr<emu::Core> create(const emu::CoreCreateParams& params) { return std::make_unique<Machine>(params); }

} // namespace vitrine::cores::mac2
