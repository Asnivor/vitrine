// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) Nathan Woods, Raphael Nabet, R. Belmont, O. Galibert
// Derived from: MAME src/mame/apple/macii.cpp (the wiring and the memory map) and src/devices/cpu/m68000/m68kmmu.h
//               (the address translation unit), BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/mac/colour_mac.h"

#include "Moira.h"
#include "cores/mac/display.h"
#include "cores/mac/keyboard.h"
#include "cores/mac/storage.h"
#include "devices/io/adb/adb_transceiver.h"
#include "devices/io/via6522/via6522.h"
#include "devices/io/z8530/z8530.h"
#include "devices/rtc/macrtc/macrtc.h"
#include "devices/sound/asc/asc.h"
#include "devices/sound/synth/band_limited_synth.h"

#include <algorithm>
#include <array>
#include <format>
#include <functional>
#include <stdexcept>
#include <utility>

namespace vitrine::cores::mac2 {
using namespace emu;

// The clocks: 15.6672 MHz for the processor, a twentieth of it for the VIAs. A sound sample takes 704 clocks.
constexpr int kClock = 15667200;
constexpr int kSccClock = 3672000;
constexpr int kViaClocks = 20;
constexpr int kViaHalf = kViaClocks / 2;
constexpr int kViaAccess = 19; // in the VIA's cycle, where an access ends
constexpr int kViaShortestWait = 10;
constexpr int kSampleClocks = 704;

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

constexpr std::size_t kRomSize = 256 * 1024;
constexpr const char* kRomIiB = "9779d2c4.rom";
constexpr const char* kRomIiA = "97851db6.rom";
constexpr const char* kRom030 = "97221136.rom";
constexpr const char* kRomSe30Video = "se30vrom.uk6";
constexpr const char* kRomToby = "342-0008-a.bin";
constexpr const char* kRomMdc824 = "3410868.bin";
constexpr RomFile kRomFiles[] = {
    {kRomIiB, "Macintosh II ROM (second)", "db6b504744281369794e26ba71a6e385cf6227fa", kRomSize},
    {kRomIiA, "Macintosh II ROM (first)", "5c264fe976f1e8495d364947c932a5e8309b4300", kRomSize},
    {kRom030, "Macintosh IIx, IIcx and SE/30 ROM", "753b94351d94c369616c2c87b19d568dc5e2764e", kRomSize},
    {kRomSe30Video, "Macintosh SE/30 video ROM", "584201cc67d9452b2488f7aaaf91619ed8ce8f03", 8 * 1024},
    {kRomToby, "Macintosh II Video Card ROM", "abe85d8a882bb2b8187a28bd6707fc2f5d77eedd", 4 * 1024},
    {kRomMdc824, "Macintosh Display Card 8*24 ROM", "4d3c0632711b7b31c8e0c5cfdd7ec1904f178336", 32 * 1024},
};

enum class Model : std::uint8_t { kIi, kIix, kIicx, kSe30 };

Model model_of(std::string_view name) {
  return name == "iix" ? Model::kIix : name == "iicx" ? Model::kIicx : name == "se30" ? Model::kSe30 : Model::kIi;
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

std::vector<std::uint8_t> load_rom(const CoreCreateParams& params, const char* file) {
  const auto* known =
      std::ranges::find_if(kRomFiles, [&](const RomFile& rom) { return std::string_view(rom.file) == file; });
  auto bytes = params.firmware ? params.firmware(std::string("mac.") + file) : std::nullopt;
  if (!bytes || bytes->size() != known->size) {
    throw std::runtime_error(std::format("This Macintosh needs the {}, {}.", known->description, file));
  }
  return std::move(*bytes);
}

const char* system_rom(Model model, const SettingsValues& sync) {
  if (model != Model::kIi) {
    return kRom030;
  }
  return sync.get_string("rom_ii") == "a" ? kRomIiA : kRomIiB;
}

Display make_display(Model model, const CoreCreateParams& params) {
  using Monitor = devices::Mdc824Card::Monitor;
  if (model == Model::kSe30) {
    return Display(Display::Kind::kSe30, load_rom(params, kRomSe30Video), Monitor::kRgb13);
  }
  if (params.sync_settings.get_string("display_card") == "toby") {
    return Display(Display::Kind::kToby, load_rom(params, kRomToby), Monitor::kRgb13);
  }
  return Display(Display::Kind::kMdc824, load_rom(params, kRomMdc824),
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

struct CpuArchive {
  StateArchive& archive;
  template <class T>
  CpuArchive& operator<<(T& value) {
    archive.sync("CPU", value);
    return *this;
  }
};

// The logic board of the Macintosh II, IIx, IIcx and SE/30: a 68020 or 68030 with its floating point chip, the GLUE's
// decoding, two VIAs, and the Macintosh SE's disks, Desktop Bus, SCSI and serial chips behind it. The processor's clock
// is the time everything counts by. Moira runs these processors an instruction at a time, so what a program does to the
// chips happens at its instruction's start, plus the waits. See docs/mac.md.
class Machine final : public emu::Core,
                      public MemoryDomains,
                      public Debuggable,
                      public Disassembler,
                      public Tracer,
                      public ExecHooks,
                      public SaveRam {
public:
  explicit Machine(const CoreCreateParams& params)
      : model_name_(params.sync_settings.get_string("model")),
        model_(model_of(model_name_)),
        ram_(ram_size(model_, params.sync_settings)),
        rom_(load_rom(params, system_rom(model_, params.sync_settings))),
        display_(make_display(model_, params)),
        raster_(display_.raster()),
        screen_(static_cast<std::size_t>(raster_.width) * static_cast<std::size_t>(raster_.height), kBlack),
        keyboard_(mac::Keyboard::Model::kM0116, controller_, params),
        storage_(kClock, {.drives = model_ == Model::kIi ? devices::Sony35Drive::Model::k800K
                                                    : devices::Sony35Drive::Model::kSuperDrive,
                          .second_drive = params.sync_settings.get_bool("external_drive"),
                          .scsi = true,
                          .both_inside = model_ == Model::kIi || model_ == Model::kIix,
                          .iwm_scale = 1}),
        rtc_(devices::MacRtc::Model::k3430042) {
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
    adb_.connect(0, &adb_keyboard_);
    adb_.connect(1, &adb_mouse_);
    for (devices::Via6522* via : {&via1_, &via2_}) {
      via->set_shift_register(true);
      via->set_external_shift_clock(true);
    }
    synth_.set_rates(kClock, kAudioSampleRate);
    schedule_line();
    power_on();
  }

  void power_on() {
    std::ranges::fill(ram_, std::uint8_t{0});
    adb_keyboard_.reset();
    adb_mouse_.reset();
    sound_.reset();
    restart();
  }
  void restart() {
    reset_devices();
    cpu_.reset();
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
    apply_ports(now);
    refresh_via_inputs();
    update_interrupts();
  }

  [[nodiscard]] std::uint64_t time() const { return static_cast<std::uint64_t>(cpu_.getClock()); }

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
        value = (value << 8) | io_read(address + i);
      }
      return value;
    }
    check_slot(address);
    cpu_.add_wait(kSlotWait);
    return display_.read(address & (devices::kNubusSlotSize - 1), kBytes, beam());
  }

  template <int kBytes>
  std::uint32_t read_memory(std::uint32_t address) {
    note_ram_access(address, false);
    if ((address & (kBytes - 1)) != 0) {
      std::uint32_t value = 0;
      for (std::uint32_t i = 0; i < kBytes; ++i) {
        value = (value << 8) | memory_byte(address + i);
      }
      return value;
    }
    if (address >= kRomStart || overlay_) {
      return load<kBytes>(rom_.data() + (address & (kRomSize - 1)));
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
        io_write(address + i, static_cast<std::uint8_t>(value >> (8 * (kBytes - 1 - i))));
      }
      return;
    }
    check_slot(address);
    cpu_.add_wait(kSlotWait);
    display_.write(address & (devices::kNubusSlotSize - 1), value, kBytes);
    update_interrupts();
  }

  // Nothing answers in an empty slot, and the bus gives up: the Slot Manager finds the cards by it.
  void check_slot(std::uint32_t address) const {
    if (address < kSlotStart || ((address >> 24) & 0x0f) != display_.slot()) {
      throw BusError(address);
    }
  }

  template <int kBytes>
  static std::uint32_t load(const std::uint8_t* from) {
    std::uint32_t value = 0;
    for (int i = 0; i < kBytes; ++i) {
      value = (value << 8) | from[i];
    }
    return value;
  }
  [[nodiscard]] std::uint8_t memory_byte(std::uint32_t address) const {
    if (address >= kRomStart || overlay_) {
      return rom_[address & (kRomSize - 1)];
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
    cpu_.sync(kViaShortestWait + (kViaAccess - phase + kViaClocks) % kViaClocks);
  }
  // The GLUE holds the processor until the SCSI chip has or wants a byte. If that takes too long, a bus error ends it.
  void wait_for_scsi(std::uint32_t address) {
    constexpr int kStep = 8;
    constexpr int kLongest = kClock / 4;
    for (int waited = 0; !storage_.scsi().data_request(); waited += kStep) {
      if (waited > kLongest) {
        throw BusError(address);
      }
      cpu_.sync(kStep);
      storage_.scsi().advance(time());
    }
  }
  // Whether an access to the SCSI chip is one of data under its handshake, for which it waits at two of the addresses.
  bool scsi_transfers(std::uint32_t device, std::uint32_t address) {
    storage_.scsi().advance(time());
    if (device != kScsi) {
      wait_for_scsi(address);
      return true;
    }
    return (address & 0x200) != 0 && storage_.scsi().data_request();
  }

  std::uint8_t io_read(std::uint32_t address) {
    const std::uint32_t device = (address >> 13) & 0x0f;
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
      value = (address & 4) != 0 ? scc_.read_data(scc_channel(address), time())
                                 : scc_.read_control(scc_channel(address), time());
      break;
    case kScsiHandshake:
    case kScsiHandshake2:
    case kScsi:
      value = scsi_transfers(device, address) ? storage_.scsi().dma_read(time())
                                              : storage_.scsi().read(scsi_register(address), time());
      break;
    case kSound:
      value = sound_.read(static_cast<int>(address & 0xfff));
      break;
    case kIwm:
      cpu_.add_wait(kIwmWait);
      value = storage_.iwm_read(via_register(address), time());
      break;
    default:
      break;
    }
    update_interrupts();
    return value;
  }

  void io_write(std::uint32_t address, std::uint8_t value) {
    const std::uint32_t device = (address >> 13) & 0x0f;
    switch (device) {
    case kVia1:
    case kVia2:
      wait_for_via();
      (device == kVia1 ? via1_ : via2_).write(via_register(address), value);
      apply_ports(time());
      break;
    case kScc:
      if ((address & 4) != 0) {
        scc_.write_data(scc_channel(address), value, time());
      } else {
        scc_.write_control(scc_channel(address), value, time());
      }
      break;
    case kScsiHandshake:
    case kScsiHandshake2:
    case kScsi:
      if (scsi_transfers(device, address)) {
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
    default:
      break;
    }
    update_interrupts();
  }
  // The VIAs' and the IWM's registers are 512 bytes apart.
  static int via_register(std::uint32_t address) { return static_cast<int>(address >> 9) & 15; }
  static int scsi_register(std::uint32_t address) { return static_cast<int>(address >> 4) & 7; }
  static int scc_channel(std::uint32_t address) {
    return (address & 2) != 0 ? devices::Z8530::kChannelA : devices::Z8530::kChannelB;
  }

  // What the processor would read, without the effects (tools).
  [[nodiscard]] std::uint8_t peek(std::uint32_t logical) const {
    const std::uint32_t address = translate(logical);
    if (address < kIoStart) {
      return memory_byte(address);
    }
    if (address < kIoEnd) {
      switch ((address >> 13) & 0x0f) {
      case kVia1:
        return via1_.peek(via_register(address));
      case kVia2:
        return via2_.peek(via_register(address));
      case kSound:
        return sound_.peek(static_cast<int>(address & 0xfff));
      case kIwm:
        return storage_.iwm_peek(via_register(address));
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
    int a1 = kPortA1Inputs | (later_board ? kLaterBoardBit : 0);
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
    via1_.a.c1 = via2_.pb7() ? 1 : 0; // VIA2's timer gives the 60.15 Hz tick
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

  // The outputs' effects, after a write to a VIA.
  void apply_ports(std::uint64_t now) {
    const int a1 = driven(via1_.a);
    overlay_ = (a1 & kOverlayBit) != 0;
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
    const int level = nmi_ ? kSwitchLevel : scc_.irq() ? kSerialLevel : via2_.irq() ? 2 : via1_.irq() ? 1 : 0;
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
  void schedule() { next_event_ = std::min({via_time_, raster_time_, sample_time_, scc_.next_event()}); }

  // A line's length in the processor's clocks has a fraction, which is carried on.
  void schedule_line() {
    const std::uint64_t part =
        line_fraction_ + static_cast<std::uint64_t>(raster_.line_pixels) * static_cast<std::uint64_t>(kClock);
    raster_time_ = line_start_ + part / raster_.pixel_clock;
    line_fraction_ = part % raster_.pixel_clock;
  }
  void next_line() {
    if (line_ < raster_.height) {
      const auto width = static_cast<std::size_t>(raster_.width);
      display_.draw(line_, std::span(screen_).subspan(static_cast<std::size_t>(line_) * width, width));
    }
    line_start_ = raster_time_;
    ++line_;
    if (line_ == raster_.height) {
      ++fields_;
      display_.start_blanking();
    } else if (line_ == raster_.lines) {
      line_ = 0;
    }
    schedule_line();
  }
  [[nodiscard]] devices::NubusBeam beam() const {
    const std::uint64_t now = time();
    const std::uint64_t into = now > line_start_ ? now - line_start_ : 0;
    return {line_, static_cast<int>(into * raster_.pixel_clock / kClock)};
  }

  // A sound sample; and the slow things are counted by it.
  void next_sample() {
    sound_.tick();
    set_sound_level(sample_time_);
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
  void set_sound_level(std::uint64_t now) {
    constexpr int kUnit = 8; // four voices at their loudest stay inside 16 bits
    const auto levels = sound_.levels();
    const int left = levels.left * sound_.volume() * kUnit;
    const int right = levels.right * sound_.volume() * kUnit;
    const auto offset = static_cast<std::uint32_t>(now > frame_start_ ? now - frame_start_ : 0);
    synth_.add_delta(offset, left - sound_left_, right - sound_right_);
    sound_left_ = left;
    sound_right_ = right;
  }

  // ---- Core ----

  FrameResult run_frame(const InputFrame& input, RunFlags) override {
    if (input.pressed(power_)) {
      power_on();
    } else if (input.pressed(reset_)) {
      restart();
    }
    nmi_ = input.pressed(interrupt_);
    update_interrupts();
    keyboard_.update(input);
    adb_keyboard_.set_keys(keyboard_.bus_keys());
    adb_mouse_.set_button(input.pressed(mouse_left_));
    adb_mouse_.move(input.axis(mouse_x_), input.axis(mouse_y_));
    polled_ = false;
    const std::uint32_t field = fields_;
    while (field == fields_) {
      if (exec_) {
        exec_(cpu_.getPC());
      }
      if (step_) {
        step_({cpu_.getPC(), cpu_.getA(7), false});
      }
      if (trace_) {
        trace_line();
      }
      const std::uint32_t before = cpu_.getPC();
      const bool resets = cpu_.getIRD() == kResetInstruction && (cpu_.getSR() & kSupervisor) != 0;
      cpu_.execute_instruction();
      if (resets && cpu_.getPC() == before + 2) {
        reset_devices();
      }
    }
    const std::uint64_t end = time();
    const std::uint64_t length = end - frame_start_;
    storage_.set_time(end);
    audio_.samples = synth_.end_frame(static_cast<std::uint32_t>(length));
    frame_start_ = end;
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {!polled_, length};
  }

  const ControllerDefinition& controller() const override { return controller_; }
  VideoView video() const override {
    return {screen_.data(), raster_.width, raster_.height, raster_.width, raster_.width, raster_.height, 1};
  }
  AudioView audio() const override { return audio_; }
  Rational refresh_rate() const override {
    return {raster_.pixel_clock,
            static_cast<std::uint64_t>(raster_.line_pixels) * static_cast<std::uint64_t>(raster_.lines)};
  }
  FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  void put_settings(const SettingsValues&) override {}

  void sync_state(StateArchive& archive) override {
    archive.section("MacintoshII", 1, [&] {
      CpuArchive adapter{archive};
      cpu_.serialize(adapter);
      archive.sync("Frame", counters_.frame);
      archive.sync("Lag", counters_.lag_count);
      archive.sync("IsLag", counters_.is_lag);
      archive.sync_array("RAM", std::span(ram_));
      archive.sync_array("Screen", std::span(screen_));
      archive.sync("Fields", fields_);
      archive.sync("Line", line_);
      archive.sync("LineStart", line_start_);
      archive.sync("LineFraction", line_fraction_);
      archive.sync("RasterTime", raster_time_);
      archive.sync("ViaTime", via_time_);
      archive.sync("ViaRising", via_rising_);
      archive.sync("SampleTime", sample_time_);
      archive.sync("NextEvent", next_event_);
      archive.sync("FrameStart", frame_start_);
      archive.sync("Overlay", overlay_);
      archive.sync("ShortAddresses", short_addresses_);
      archive.sync("BankShare", bank_share_);
      archive.sync("HeadSelect", head_select_);
      archive.sync("Level", level_);
      archive.sync("Interrupt", nmi_);
      archive.sync("ClockPhase", clock_phase_);
      archive.sync("SecondHigh", second_high_);
      archive.sync("SoundLeft", sound_left_);
      archive.sync("SoundRight", sound_right_);
      via1_.sync_state(archive);
      via2_.sync_state(archive);
      scc_.sync_state(archive);
      rtc_.sync_state(archive);
      adb_.sync_state(archive);
      sound_.sync_state(archive);
      synth_.sync_state(archive);
      display_.sync_state(archive);
      storage_.sync_state(archive);
    });
  }

  // ---- SaveRam: the parameter RAM ----

  std::string save_ram_name() const override { return "Macintosh-" + model_name_ + "-pram"; }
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

  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override { return &ram_domain_; }
  std::string cpu_name() const override { return model_ == Model::kIi ? "68020" : "68030"; }
  std::string pc_register() const override { return "PC"; }
  std::uint64_t total_cycles() const override { return time(); }
  std::vector<RegisterValue> registers() const override {
    std::vector<RegisterValue> values;
    for (int i = 0; i < 8; ++i) {
      values.push_back({std::format("D{}", i), cpu_.getD(i), 32});
      values.push_back({std::format("A{}", i), cpu_.getA(i), 32});
    }
    values.push_back({"PC", cpu_.getPC(), 32});
    values.push_back({"SR", cpu_.getSR(), 16});
    values.push_back({"VBR", cpu_.getVBR(), 32});
    values.push_back({"CACR", cpu_.getCACR(), 32});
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
  std::string trace_header() const override { return "PC        Instruction    SR D0-D7 A0-A7"; }
  void trace_line() const {
    std::string values = std::format("SR={:04X} D=", cpu_.getSR());
    for (int i = 0; i < 8; ++i) {
      values += std::format("{:08X} ", cpu_.getD(i));
    }
    values += "A=";
    for (int i = 0; i < 8; ++i) {
      values += std::format("{:08X} ", cpu_.getA(i));
    }
    trace_({std::format("{:08X}  {}", cpu_.getPC(), disassemble(cpu_.getPC()).text), values});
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
  static constexpr std::uint32_t kBlack = 0xff000000;

  void note_ram_access(std::uint32_t address, bool write) {
    if (ram_hook_ && address < kRomStart && (cpu_.getFC() & 3) == 1) {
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

  class BusDomain final : public MemoryDomain {
  public:
    explicit BusDomain(Machine& machine) : machine_(machine) {}
    std::string_view name() const override { return "System Bus"; }
    std::uint64_t size() const override { return std::uint64_t{1} << 32; }
    int word_size() const override { return 4; }
    std::uint8_t peek(std::uint64_t address) const override {
      return machine_.peek(static_cast<std::uint32_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      const std::uint32_t at = machine_.translate(static_cast<std::uint32_t>(address));
      if (at < kRomStart && machine_.ram_place(at) != kNoMemory) {
        machine_.ram_[machine_.ram_place(at)] = value;
      }
    }

  private:
    Machine& machine_;
  };

  std::string model_name_;
  Model model_;
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> rom_;
  Display display_;
  devices::NubusRaster raster_;
  std::vector<std::uint32_t> screen_;
  ControllerDefinition controller_{"Macintosh"};
  mac::Keyboard keyboard_;
  std::size_t mouse_left_ = controller_.add_button("Mouse Left", "Mouse");
  std::size_t mouse_x_ = controller_.add_axis("Mouse X", {-127, 127, 0}, "Mouse");
  std::size_t mouse_y_ = controller_.add_axis("Mouse Y", {-127, 127, 0}, "Mouse");
  std::size_t reset_ = controller_.add_button("Reset", "Power");
  std::size_t interrupt_ = controller_.add_button("Interrupt", "Power");
  std::size_t power_ = controller_.add_button("Power", "Power");

  Processor cpu_{*this};
  devices::Via6522 via1_;
  devices::Via6522 via2_;
  devices::AdbKeyboard adb_keyboard_;
  devices::AdbMouse adb_mouse_;
  devices::AdbTransceiver adb_;
  devices::Z8530 scc_{{kClock, 1, kSccClock, kSccClock}};
  mac::Storage storage_;
  devices::MacRtc rtc_;
  devices::AppleSoundChip sound_{devices::AppleSoundChip::Model::kAsc};
  devices::StereoSynth synth_;
  AudioView audio_{};
  FrameCounters counters_{};
  bool polled_ = false;

  std::uint32_t fields_ = 0;
  int line_ = 0; // from the picture's first
  std::uint64_t line_start_ = 0;
  std::uint64_t line_fraction_ = 0;
  std::uint64_t raster_time_ = 0;
  std::uint64_t via_time_ = kViaHalf;
  bool via_rising_ = true;
  std::uint64_t sample_time_ = kSampleClocks;
  std::uint64_t next_event_ = kViaHalf;
  std::uint64_t frame_start_ = 0;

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
  int sound_left_ = 0;
  int sound_right_ = 0;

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

std::span<const RomFile> rom_files() { return kRomFiles; }

bool has_model(std::string_view model) {
  return model == "ii" || model == "iix" || model == "iicx" || model == "se30";
}

std::unique_ptr<emu::Core> create(const emu::CoreCreateParams& params) { return std::make_unique<Machine>(params); }

} // namespace vitrine::cores::mac2
