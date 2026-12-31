// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont
// Derived from: MAME @ db241df3f0
//               src/mame/apple/maclc.cpp (the wiring and the memory map) and src/mame/apple/v8.cpp (the V8),
//               BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/mac/lc_mac.h"

#include "Moira.h"
#include "common/least.h"
#include "cores/mac/board.h"
#include "cores/mac/colour_roms.h"
#include "devices/io/egret/egret.h"
#include "devices/io/pseudovia/pseudovia.h"
#include "devices/io/via6522/via6522.h"
#include "devices/rtc/macrtc/macrtc.h"
#include "devices/sound/asc/asc.h"
#include "devices/sound/dfac/dfac.h"
#include "devices/video/ariel/ariel.h"

#include <algorithm>
#include <array>
#include <optional>
#include <stdexcept>
#include <utility>

namespace vitrine::cores::maclc {
using namespace emu;

constexpr int kClock = mac::kBoardClock;
constexpr int kViaClocks = 20;
constexpr int kViaHalf = kViaClocks / 2;
constexpr int kViaAccess = 19; // in the VIA's cycle, where an access ends
constexpr int kViaShortestWait = 10;

// Waiting in a bus cycle, beyond the three clocks of the processor's own. These are estimates.
constexpr int kMemoryWait = 1;
constexpr int kVideoWait = 2;
constexpr int kSwimWait = 5;

// The V8 decodes bit 31 and the low 24 of an address.
constexpr std::uint32_t kDecoded = 0x80ffffff;
constexpr std::uint32_t kShortAddress = 0x00ffffff;
constexpr std::uint32_t kBoardMemory = 0x800000;
constexpr std::uint32_t kRomStart = 0xa00000;
constexpr std::uint32_t kRomEnd = 0xb00000;
constexpr std::uint32_t kSlotStart = 0xe00000; // the expansion slot's
constexpr std::uint32_t kIoStart = 0xf00000;
constexpr std::uint32_t kVideoStart = 0xf40000;
constexpr std::uint32_t kVideoEnd = 0xfc0000;
constexpr std::uint32_t kAddressEnd = 0x1000000;
constexpr std::uint32_t kMegabyte = 0x100000;
// The I/O devices, each in 8 KB.
constexpr std::uint32_t kVia = 0x00;
constexpr std::uint32_t kScc = 0x02;
constexpr std::uint32_t kScsiHandshake = 0x03;
constexpr std::uint32_t kScsi = 0x08;
constexpr std::uint32_t kScsiHandshake2 = 0x09;
constexpr std::uint32_t kSound = 0x0a;
constexpr std::uint32_t kSwim = 0x0b;
constexpr std::uint32_t kPalette = 0x12;
constexpr std::uint32_t kPseudoVia = 0x13;

// The VIA's port A.
constexpr int kPortAInputs = 0xd5; // which model it is
constexpr int kHeadBit = 0x20;
// Port B: the Egret's handshake.
constexpr int kSessionBit = 0x08;
constexpr int kViaFullBit = 0x10;
constexpr int kSystemSessionBit = 0x20;
// The pseudo-VIA's port B.
constexpr int kLongAddressBit = 0x08;

// The picture's memory: 1024 bytes to a line, whatever the depth.
constexpr std::size_t kVideoMemory = kVideoEnd - kVideoStart;
constexpr std::size_t kVideoRow = 1024;
constexpr int kDepth16 = 4;
constexpr devices::NubusRaster kRgb13{25175000, 640, 480, 800, 525};
constexpr devices::NubusRaster kRgb12{15667200, 512, 384, 640, 407};
constexpr int kRgb13Sense = 6;
constexpr int kRgb12Sense = 2;

std::size_t ram_size(const SettingsValues& sync) {
  const bool lc2 = sync.get_string("model") == "lc2";
  return static_cast<std::size_t>(std::stoi(sync.get_string(lc2 ? "ram_lc2" : "ram_lc"))) * kMegabyte;
}
std::vector<std::uint8_t> system_rom(const CoreCreateParams& params) {
  return params.sync_settings.get_string("model") == "lc2" ? mac::load_colour_rom(params, mac::kRomLc2)
                                                           : mac::load_colour_rom(params, mac::kRomLc);
}
bool has_small_monitor(const SettingsValues& sync) { return sync.get_string("monitor_lc") == "rgb12"; }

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

// The logic board of the Macintosh LC and LC II: a 68020 or 68030 on a 16-bit bus, and the V8, which is the memory's
// controller, the first VIA, a pseudo-VIA, the sound chip and the picture in one. The Egret starts the processor, and
// runs the keyboard, the mouse, the clock and the volume. See docs/mac.md.
class Machine final : public mac::Board<Machine, Processor> {
public:
  explicit Machine(const CoreCreateParams& params)
      : Board(params, ram_size(params.sync_settings), system_rom(params),
              has_small_monitor(params.sync_settings) ? kRgb12 : kRgb13,
              {.drives = devices::Sony35Drive::Model::kSuperDrive,
               .second_drive = params.sync_settings.get_bool("external_drive"),
               .scsi = true,
               .both_inside = true,
               .iwm_scale = 1}),
        lc2_(model_name_ == "lc2"),
        video_memory_(kVideoMemory),
        egret_(static_cast<std::uint64_t>(kClock), mac::load_colour_rom(params, mac::kRomEgret), dfac_) {
    devices::MacRtc start(devices::MacRtc::Model::k3430042);
    if (!start.start(params.sync_settings.get_string("rtc_start"))) {
      throw std::runtime_error("The clock's start must be a date and time from 1904 on, such as 1990-10-15 10:00:00.");
    }
    egret_.set_seconds(start.seconds());
    pseudo_via_.set_monitor(has_small_monitor(params.sync_settings) ? kRgb12Sense : kRgb13Sense);
    cpu_.setModel(lc2_ ? CPUModel::M68030 : CPUModel::M68020);
    cpu_.setCPModel(CPModel::NONE);
    via_.set_shift_register(true);
    via_.set_external_shift_clock(true);
    schedule();
    switch_on();
  }

  void switch_on() {
    std::ranges::fill(ram_, std::uint8_t{0});
    std::ranges::fill(video_memory_, std::uint8_t{0});
    dfac_.reset();
    restart();
  }
  // The whole board, with the Egret, which holds the processor until it is ready.
  void restart() {
    egret_.power_on(time());
    reset_chips();
  }
  void reset_chips() {
    const std::uint64_t now = time();
    held_ = true;
    overlay_ = true;
    via_.reset();
    pseudo_via_.reset();
    ariel_.reset();
    sound_.reset();
    storage_.reset(now);
    apply_ports(now);
    apply_pseudo_via();
    refresh_via_inputs();
    update_interrupts();
  }

  // ---- the bus ----

  [[nodiscard]] std::uint32_t translate(std::uint32_t address) const {
    return address & (short_addresses_ ? kShortAddress : kDecoded);
  }
  static constexpr std::uint32_t kNoMemory = ~std::uint32_t{0};
  // Where an address below the ROM's is in the RAM.
  [[nodiscard]] std::uint32_t ram_place(std::uint32_t address) const {
    const std::uint32_t page = pages_[address / kMegabyte];
    return page == kNoMemory ? kNoMemory : page + address % kMegabyte;
  }
  // The V8 puts the SIMMs at 0 and the board's own memory after them, as the configuration register says, with the
  // board's first 2 MB always at $800000 too. In `ram_` the SIMMs are first, so that it runs in the same order.
  void map_ram(int config) {
    constexpr int kBoardBank2Mb = 0x20;
    constexpr int kSimmShift = 6;
    constexpr int kSimm8Mb = 3;
    constexpr std::array<std::uint32_t, 4> kSimmSizes = {0, 2 * kMegabyte, 4 * kMegabyte, 8 * kMegabyte};
    const std::uint32_t total = static_cast<std::uint32_t>(ram_.size());
    std::uint32_t board = (lc2_ ? 4u : 2u) * kMegabyte;
    if (total == 10 * kMegabyte) {
      board = 2 * kMegabyte; // half of the LC II's own isn't used then
    }
    const std::uint32_t simm = total - board;
    const int simm_setting = (config >> kSimmShift) & 3;
    pages_.fill(kNoMemory);
    const auto place = [&](std::uint32_t address, std::uint32_t size, std::uint32_t from) {
      for (std::uint32_t at = 0; at < size && address + at < kRomStart; at += kMegabyte) {
        pages_[(address + at) / kMegabyte] = from + at;
      }
    };
    place(kBoardMemory, 2 * kMegabyte, simm);
    if (simm_setting != 0) {
      place(0, simm, 0);
    }
    if (simm_setting != kSimm8Mb) {
      const std::uint32_t start = simm == 0 ? 0 : kSimmSizes[static_cast<std::size_t>(simm_setting)];
      place(start, (config & kBoardBank2Mb) != 0 ? 2 * kMegabyte : board, simm);
    }
  }

  // The ROM finds a floating point chip by reading its register in the processor's own space, where nothing answers.
  void check_space(std::uint32_t logical) const {
    constexpr int kProcessorSpace = 7;
    if (cpu_.getFC() == kProcessorSpace) {
      throw BusError(logical);
    }
  }

  template <int kBytes>
  std::uint32_t read(std::uint32_t logical) {
    check_space(logical);
    const std::uint32_t address = translate(logical);
    if (address < kRomEnd) {
      cpu_.add_wait(kMemoryWait);
      return read_memory<kBytes>(address);
    }
    if (address >= kVideoStart && address < kVideoEnd) {
      cpu_.add_wait(kVideoWait);
      return devices::nubus_load(video_memory_, address - kVideoStart, kBytes);
    }
    std::uint32_t value = 0;
    for (std::uint32_t i = 0; i < kBytes; ++i) {
      value = (value << 8) | io_read(address + i, logical + i);
    }
    return value;
  }

  template <int kBytes>
  std::uint32_t read_memory(std::uint32_t address) {
    if (address >= kRomStart) {
      if (overlay_) {
        overlay_ = false;
        constexpr int kLargest = 0xc0;
        map_ram(kLargest);
      }
    } else {
      note_ram_access(address, false);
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
    if (address < kRomEnd) {
      cpu_.add_wait(kMemoryWait);
      if (address >= kRomStart || overlay_) {
        return;
      }
      note_ram_access(address, true);
      for (std::uint32_t i = 0; i < kBytes; ++i) {
        const std::uint32_t place = address + i < kRomStart ? ram_place(address + i) : kNoMemory;
        if (place != kNoMemory) {
          ram_[place] = static_cast<std::uint8_t>(value >> (8 * (kBytes - 1 - i)));
        }
      }
      return;
    }
    if (address >= kVideoStart && address < kVideoEnd) {
      cpu_.add_wait(kVideoWait);
      devices::nubus_store(video_memory_, address - kVideoStart, value, kBytes);
      return;
    }
    for (std::uint32_t i = 0; i < kBytes; ++i) {
      io_write(address + i, static_cast<std::uint8_t>(value >> (8 * (kBytes - 1 - i))), logical + i);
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
  [[nodiscard]] bool is_memory(std::uint32_t logical) const { return translate(logical) < kRomEnd; }
  [[nodiscard]] bool is_io(std::uint32_t logical) const {
    const std::uint32_t address = translate(logical);
    return address >= kIoStart && address < kVideoStart;
  }

  // An access to the VIA ends with its clock's cycle.
  void wait_for_via() {
    const int phase = static_cast<int>((time() + kViaShortestWait) % kViaClocks);
    hold(kViaShortestWait + (kViaAccess - phase + kViaClocks) % kViaClocks);
  }
  // Nothing answers in the empty expansion slot, and the bus gives up: the Slot Manager finds a card by it.
  // The processor's fault has the address as it gave it: the ROM's handler looks at its top byte.
  static void check_slot(std::uint32_t address, std::uint32_t logical) {
    if (address >= kAddressEnd || (address >= kSlotStart && address < kIoStart)) {
      throw BusError(logical);
    }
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

  std::uint8_t io_read(std::uint32_t address, std::uint32_t logical) {
    check_slot(address, logical);
    if (address < kIoStart || address >= kVideoStart) {
      return 0xff;
    }
    const std::uint32_t device = (address - kIoStart) >> 13;
    std::uint8_t value = 0xff;
    switch (device) {
    case kVia:
      wait_for_via();
      refresh_ports();
      polled_ = polled_ || chip_register(address) == 0;
      value = via_.read(chip_register(address));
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
    case kSwim:
      cpu_.add_wait(kSwimWait);
      value = storage_.iwm_read(chip_register(address), time());
      break;
    case kPalette:
      value = ariel_.read(static_cast<int>(address & 3));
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
    check_slot(address, logical);
    if (address < kIoStart || address >= kVideoStart) {
      return;
    }
    const std::uint32_t device = (address - kIoStart) >> 13;
    switch (device) {
    case kVia:
      wait_for_via();
      via_.write(chip_register(address), value);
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
    case kSwim:
      cpu_.add_wait(kSwimWait);
      storage_.iwm_write(chip_register(address), value, time());
      break;
    case kPalette:
      ariel_.write(static_cast<int>(address & 3), value);
      break;
    case kPseudoVia:
      pseudo_via_.write(static_cast<int>(address & 0x1f), value);
      if ((address & 0x1f) == devices::PseudoVia::kConfig && !overlay_) {
        map_ram(value);
      }
      apply_pseudo_via();
      break;
    default:
      break;
    }
    update_interrupts();
  }
  // The VIA's and the SWIM's registers are 512 bytes apart.
  static int chip_register(std::uint32_t address) { return static_cast<int>(address >> 9) & 15; }
  static int scsi_register(std::uint32_t address) { return static_cast<int>(address >> 4) & 7; }

  // What the processor would read, without the effects (tools).
  [[nodiscard]] std::uint8_t peek(std::uint32_t logical) const {
    const std::uint32_t address = translate(logical);
    if (address < kRomEnd) {
      return memory_byte(address);
    }
    if (address >= kVideoStart && address < kVideoEnd) {
      return video_memory_[address - kVideoStart];
    }
    if (address < kIoStart || address >= kVideoStart) {
      return 0xff;
    }
    switch ((address - kIoStart) >> 13) {
    case kVia: return via_.peek(chip_register(address));
    case kSound: return sound_.peek(static_cast<int>(address & 0xfff));
    case kSwim: return storage_.iwm_peek(chip_register(address));
    case kPalette: return ariel_.peek(static_cast<int>(address & 3));
    case kPseudoVia: return pseudo_via_.read(static_cast<int>(address & 0x1f));
    default: return 0xff;
    }
  }

  // ---- the VIA's lines ----

  // A port's pins as the VIA drives them, those that it doesn't pulled high.
  static int driven(const devices::Via6522::Port& port) {
    return static_cast<std::uint8_t>(~port.ddr | (port.or_ & port.ddr));
  }
  static void set_pins(devices::Via6522::Port& port, int inputs) {
    port.p = static_cast<std::uint8_t>(driven(port) & (inputs | port.ddr));
  }
  void refresh_ports() {
    set_pins(via_.a, kPortAInputs);
    set_pins(via_.b, egret_.transceiver_session() ? kSessionBit : 0);
  }
  void refresh_via_inputs() {
    refresh_ports();
    via_.a.c1 = tick_high_ ? 1 : 0;
    via_.b.c1 = egret_.via_clock() ? 1 : 0;
    if (!egret_.via_data()) {
      via_.b.c2 = 0;
    }
  }
  void refresh_pseudo_via() {
    pseudo_via_.set_sound(sound_.interrupt());
    pseudo_via_.set_scsi(storage_.scsi().interrupt(), storage_.scsi().data_request());
  }

  // The outputs' effects, after a write to a VIA.
  void apply_ports(std::uint64_t now) {
    const bool head = (driven(via_.a) & kHeadBit) != 0;
    if (head != head_select_) {
      head_select_ = head;
      storage_.set_head_select(head, now);
    }
  }
  void apply_pseudo_via() { short_addresses_ = (pseudo_via_.port_b() & kLongAddressBit) == 0; }

  void via_edge() {
    if (via_rising_) {
      via_.phi2_leading();
      refresh_via_inputs();
    } else {
      refresh_via_inputs();
      via_.phi2_trailing();
      const int b = driven(via_.b);
      egret_.set_via_lines((b & kViaFullBit) != 0, (b & kSystemSessionBit) != 0, via_.b.c2 != 0);
      egret_.run_to(via_time_);
    }
    via_time_ += kViaHalf;
    via_rising_ = !via_rising_;
    update_interrupts();
  }

  void update_interrupts() {
    constexpr int kSwitchLevel = 7;
    constexpr int kSerialLevel = 4;
    refresh_pseudo_via();
    const int level = nmi_ ? kSwitchLevel : scc_.irq() ? kSerialLevel : pseudo_via_.irq() ? 2 : via_.irq() ? 1 : 0;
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
      } else if (tick_time_ == next_event_) {
        next_tick();
      } else {
        scc_.advance(next_event_);
        update_interrupts();
      }
      schedule();
    }
  }
  void schedule() { next_event_ = least(via_time_, raster_time_, sample_time_, tick_time_, scc_.next_event()); }

  void draw_line(int row, std::span<std::uint32_t> pixels) {
    const std::uint8_t* from = video_memory_.data() + static_cast<std::size_t>(row) * kVideoRow;
    const int depth = pseudo_via_.video() & 7;
    if (depth >= kDepth16) {
      for (std::uint32_t& pixel : pixels) {
        const std::uint32_t word = load<2>(from);
        from += 2;
        pixel = kBlack | ((word >> 10) & 31) << 19 | ((word >> 5) & 31) << 11 | (word & 31) << 3;
      }
      return;
    }
    // The palette is looked up with the pixel's bits on top and ones below them.
    const int bits = 1 << depth;
    const int ones = 0xff >> bits;
    int left = 0;
    int byte = 0;
    for (std::uint32_t& pixel : pixels) {
      if (left == 0) {
        byte = *from++;
        left = 8;
      }
      pixel = ariel_.colour((byte & ~ones & 0xff) | ones);
      byte <<= bits;
      left -= bits;
    }
  }
  void picture_ended() {
    pseudo_via_.set_slot(devices::PseudoVia::kVideoLine, true);
    update_interrupts();
  }
  void picture_started() { pseudo_via_.set_slot(devices::PseudoVia::kVideoLine, false); }

  // The 60.15 Hz tick, whatever the picture's rate: half of its period.
  void next_tick() {
    constexpr std::uint64_t kHalfTicks = 12030; // in 100 seconds
    tick_high_ = !tick_high_;
    ++tick_count_;
    tick_time_ = (tick_count_ + 1) * (static_cast<std::uint64_t>(kClock) * 100) / kHalfTicks;
  }

  // A sound sample; and the slow things are counted by it.
  void next_sample() {
    constexpr int kUnit = 56; // a voice as loud as the Macintosh II's
    sound_.tick();
    const auto levels = sound_.levels();
    set_sound_level(sample_time_, dfac_.apply(levels.left * kUnit), dfac_.apply(levels.right * kUnit));
    storage_.tick(sample_time_);
    sample_time_ += kSampleClocks;
    update_interrupts();
  }

  // ---- Core ----

  void set_interrupt_button(bool down) {
    nmi_ = down;
    update_interrupts();
  }
  void take_input(const InputFrame& input) {
    const auto& keys = keyboard_.bus_keys();
    for (std::size_t code = 0; code < keys.size(); ++code) {
      egret_.keyboard().set_key(static_cast<std::uint8_t>(code), keys[code]);
    }
    egret_.mouse().set_button(input.pressed(mouse_left_));
    egret_.mouse().move(input.axis(mouse_x_), input.axis(mouse_y_));
  }
  void run_instruction() {
    constexpr int kHeldStep = 40;
    if (egret_.holds_reset()) {
      if (!held_) {
        reset_chips();
      }
      cpu_.sync(kHeldStep);
      return;
    }
    if (held_) {
      held_ = false;
      cpu_.reset();
      cpu_.setIPL(static_cast<std::uint8_t>(level_)); // the reset forgets the lines
    }
    cpu_.execute_instruction();
  }

  void sync_state(StateArchive& archive) override {
    archive.section("MacintoshLC", 1, [&] {
      sync_board(archive);
      archive.sync_array("VideoMemory", std::span(video_memory_));
      archive.sync_array("Pages", std::span(pages_));
      archive.sync("ViaTime", via_time_);
      archive.sync("ViaRising", via_rising_);
      archive.sync("SampleTime", sample_time_);
      archive.sync("TickTime", tick_time_);
      archive.sync("TickCount", tick_count_);
      archive.sync("TickHigh", tick_high_);
      archive.sync("NextEvent", next_event_);
      archive.sync("Held", held_);
      archive.sync("Overlay", overlay_);
      archive.sync("ShortAddresses", short_addresses_);
      archive.sync("HeadSelect", head_select_);
      archive.sync("Level", level_);
      archive.sync("Interrupt", nmi_);
      via_.sync_state(archive);
      pseudo_via_.sync_state(archive);
      ariel_.sync_state(archive);
      sound_.sync_state(archive);
      dfac_.sync_state(archive);
      egret_.sync_state(archive);
    });
  }

  // ---- SaveRam: the parameter RAM ----

  std::vector<std::uint8_t> save_ram() const override {
    const auto bytes = egret_.parameter_ram();
    return {bytes.begin(), bytes.end()};
  }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    egret_.set_parameter_ram(data.size() == devices::Egret::kParameterBytes ? data
                                                                            : std::span<const std::uint8_t>());
  }

  // ---- debugging ----

  // Where a program's address is once the 68030's own map has been applied, for the tools: a IIci's low memory is not at
  // the start of its RAM.
  [[nodiscard]] std::optional<std::uint32_t> mapped(std::uint32_t logical) const {
    constexpr std::uint8_t kSupervisorData = 5;
    return cpu_.mmu.peek(logical, kSupervisorData);
  }

  std::string cpu_name() const override { return lc2_ ? "68030" : "68020"; }
  std::uint8_t* ram_at(std::uint32_t logical) {
    const std::uint32_t address = translate(logical);
    const std::uint32_t place = address < kRomStart ? ram_place(address) : kNoMemory;
    return place == kNoMemory ? nullptr : &ram_[place];
  }

private:
  bool lc2_;
  std::vector<std::uint8_t> video_memory_;
  std::array<std::uint32_t, kRomStart / kMegabyte> pages_{};
  devices::Via6522 via_;
  devices::PseudoVia pseudo_via_{devices::PseudoVia::Model::kV8};
  devices::Ariel ariel_;
  devices::AppleSoundChip sound_{devices::AppleSoundChip::Model::kV8};
  devices::Dfac dfac_;
  devices::Egret egret_;

  std::uint64_t via_time_ = kViaHalf;
  bool via_rising_ = true;
  std::uint64_t sample_time_ = kSampleClocks;
  std::uint64_t tick_time_ = static_cast<std::uint64_t>(kClock) / 120;
  std::uint64_t tick_count_ = 0;
  bool tick_high_ = true;
  std::uint64_t next_event_ = kViaHalf;

  bool held_ = true; // the processor, by the Egret
  bool overlay_ = true;
  bool short_addresses_ = false;
  bool head_select_ = false;
  int level_ = 0;
  bool nmi_ = false;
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
// The chips are on eight data lines, and everything else on sixteen.
std::uint8_t Moira::dsack(std::uint32_t address) const { return board(*this).is_io(address) ? DSACK_8 : DSACK_16; }
bool Moira::ciin(std::uint32_t address) const { return !board(*this).is_memory(address); }

#define VITRINE_MOIRA_HOST_SYNC
#define VITRINE_MOIRA_HOST_READ16_DASM
#define VITRINE_MOIRA_HOST_DSACK
#define VITRINE_MOIRA_HOST_CIIN
#include "moira_hooks.h"

bool has_model(std::string_view model) { return model == "lc" || model == "lc2"; }

std::unique_ptr<emu::Core> create(const emu::CoreCreateParams& params) { return std::make_unique<Machine>(params); }

} // namespace vitrine::cores::maclc
