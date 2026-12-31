// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont
// Derived from: MAME @ db241df3f0 src/mame/apple/macprtb.cpp (the wiring and the memory map), BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/mac/portable_mac.h"

#include "Moira.h"
#include "common/least.h"
#include "cores/mac/board.h"
#include "cores/mac/colour_roms.h"
#include "devices/io/mac_pmu/mac_pmu.h"
#include "devices/io/via6522/via6522.h"
#include "devices/rtc/macrtc/macrtc.h"
#include "devices/sound/asc/asc.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace vitrine::cores::macportable {
using namespace emu;

constexpr int kClock = mac::kBoardClock;
constexpr int kViaClocks = 20;
constexpr int kViaHalf = kViaClocks / 2;
constexpr int kViaAccess = 19; // in the VIA's cycle, where an access ends
constexpr int kViaShortestWait = 10;

// Waiting in a bus cycle, beyond the processor's own four clocks: the Guide to the Macintosh Family Hardware gives the
// Portable's RAM, and the PowerBook 100's developer note its RAM and the ROM, which is the same chip in both.
constexpr int kPortableRamWait = 1;
constexpr int kRomWait = 2;
constexpr int kIdleWait = 64; // on both, while nothing happens
constexpr int kSwimWait = 5;  // (MAME's)

constexpr std::uint32_t kAddressMask = 0xffffff;
constexpr std::uint32_t kMegabyte = 0x100000;
constexpr std::uint32_t kRomStart = 0x900000;
constexpr std::uint32_t kRomEnd = 0x940000;
constexpr std::uint32_t kOverlayEnd = 0xa00000; // an access to here ends the overlay
constexpr std::uint32_t kIoStart = 0xf60000;
// The devices, each in 64 KB.
constexpr std::uint32_t kSwim = 0xf6;
constexpr std::uint32_t kVia = 0xf7;
constexpr std::uint32_t kScsi = 0xf9;
constexpr std::uint32_t kVideo = 0xfa;
constexpr std::uint32_t kSound = 0xfb;
constexpr std::uint32_t kIdentity = 0xfc;
constexpr std::uint32_t kScc = 0xfd;
constexpr std::uint32_t kSpeed = 0xfe;

// The VIA's port B. Port A is the power manager's data.
constexpr int kRequestBit = 0x01;
constexpr int kAcknowledgeBit = 0x02;
constexpr int kLowerDriveBit = 0x10;
constexpr int kHeadBit = 0x20;
constexpr int kNoPlugBit = 0x40; // in the sound socket, which here has one, for stereo
constexpr int kSccRequestBit = 0x80;

constexpr std::size_t kVideoMemory = 0x8000;
constexpr std::size_t kVideoRow = 80;
// The panel is 640 by 400. Its whole raster isn't published: this has the board's own dot clock and 60.15 Hz.
constexpr devices::NubusRaster kPanel{15667200, 640, 400, 640, 407};

constexpr std::uint16_t kResetInstruction = 0x4e70;
constexpr std::uint16_t kSupervisor = 0x2000;

bool is_powerbook(const SettingsValues& sync) { return sync.get_string("model") == "pb100"; }
std::size_t ram_size(const SettingsValues& sync) {
  return static_cast<std::size_t>(std::stoi(sync.get_string(is_powerbook(sync) ? "ram_pb100" : "ram_portable"))) *
         kMegabyte;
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

// The logic board of the Macintosh Portable and the PowerBook 100: a 68000 at twice the earlier ones' speed, memory of
// its own for the picture, the Apple Sound Chip and the SWIM, and the power manager, which starts the processor and has
// the keyboard, the mouse and the clock. See docs/mac.md.
class Machine final : public mac::Board<Machine, Processor> {
public:
  explicit Machine(const CoreCreateParams& params)
      : Board(params, ram_size(params.sync_settings),
              mac::load_colour_rom(params,
                                   is_powerbook(params.sync_settings) ? mac::kRomPowerBook100 : mac::kRomPortable),
              kPanel,
              {.drives = devices::Sony35Drive::Model::kSuperDrive,
               .second_drive = !is_powerbook(params.sync_settings) && params.sync_settings.get_bool("external_drive"),
               .scsi = true,
               .both_inside = false,
               .iwm_scale = 1,
               .outside_only = is_powerbook(params.sync_settings)}),
        powerbook_(is_powerbook(params.sync_settings)), video_memory_(kVideoMemory),
        pmu_(static_cast<std::uint64_t>(kClock), mac::load_colour_rom(params, mac::kRomPmu)) {
    devices::MacRtc start(devices::MacRtc::Model::k3430042);
    if (!start.start(params.sync_settings.get_string("rtc_start"))) {
      throw std::runtime_error("The clock's start must be a date and time from 1904 on, such as 1990-10-15 10:00:00.");
    }
    pmu_.set_seconds(start.seconds());
    schedule();
    switch_on();
  }

  void switch_on() {
    std::ranges::fill(ram_, std::uint8_t{0});
    std::ranges::fill(video_memory_, std::uint8_t{0});
    pmu_.power_on(time());
    restart();
  }
  // The processor's own reset: the power manager goes on.
  void restart() {
    held_ = true;
    reset_devices();
  }
  // The reset line, which the processor's RESET instruction pulls too.
  void reset_devices() {
    const std::uint64_t now = time();
    overlay_ = true;
    idle_ = false;
    via_.reset();
    sound_.reset();
    storage_.reset(now);
    apply_ports(now);
    refresh_via_inputs();
    update_interrupts();
  }

  // ---- memory ----

  [[nodiscard]] bool in_rom(std::uint32_t address) const {
    return (address >= kRomStart && address < kRomEnd) || (overlay_ && address < kMegabyte);
  }
  [[nodiscard]] std::uint8_t memory_byte(std::uint32_t address) const {
    if (in_rom(address)) {
      return rom_[address & (rom_.size() - 1)];
    }
    return address < ram_.size() ? ram_[address] : std::uint8_t{0xff};
  }
  [[nodiscard]] std::uint16_t memory_word(std::uint32_t address) const {
    address &= ~1u;
    return static_cast<std::uint16_t>((memory_byte(address) << 8) | memory_byte(address | 1));
  }
  void wait_for_memory(std::uint32_t address) {
    // (nobody's addresses above the ROM's are answered as quickly as the RAM's)
    const int wait = (idle_ ? kIdleWait : 0) + (in_rom(address) ? kRomWait : powerbook_ ? 0 : kPortableRamWait);
    if (wait != 0) {
      cpu_.sync(wait);
    }
  }
  void wait_for_via() {
    const int phase = static_cast<int>((time() + kViaShortestWait) % kViaClocks);
    cpu_.sync(kViaShortestWait + (kViaAccess - phase + kViaClocks) % kViaClocks);
  }

  // One bus cycle: `lanes` has a bit for each byte strobed (2 the even, high one; 1 the odd).
  std::uint16_t bus_read(std::uint32_t address, int lanes) {
    address &= kAddressMask;
    if (address < kIoStart) {
      const std::uint16_t value = memory_word(address);
      wait_for_memory(address);
      if (address >= kRomStart) {
        overlay_ = overlay_ && address >= kOverlayEnd;
      } else {
        note_ram_access(address, false);
      }
      return value;
    }
    std::uint16_t value = 0xffff;
    switch (address >> 16) {
    case kSwim:
      cpu_.sync(kSwimWait);
      value = both(storage_.iwm_read(chip_register(address), time()));
      break;
    case kVia:
      wait_for_via();
      refresh_ports();
      polled_ = polled_ || chip_register(address) == 0;
      value = both(via_.read(chip_register(address)));
      break;
    case kScsi:
      value = both(scsi_transfers(address) ? storage_.scsi().dma_read(time())
                                           : storage_.scsi().read(scsi_register(address), time()));
      break;
    case kVideo: {
      const std::size_t at = address & (kVideoMemory - 2);
      value = static_cast<std::uint16_t>((video_memory_[at] << 8) | video_memory_[at + 1]);
      break;
    }
    case kSound: {
      const int high = (lanes & 2) != 0 ? sound_.read(static_cast<int>(address & 0xffe)) : 0xff;
      const int low = (lanes & 1) != 0 ? sound_.read(static_cast<int>(address & 0xffe) | 1) : 0xff;
      value = static_cast<std::uint16_t>((high << 8) | low);
      break;
    }
    case kIdentity:
      // Bit 3 is low where the case has no slots for memory cards: with it high the ROM looks for them, and finds a
      // disk that isn't there. System 7.5 knows some machine by $AD in the high half: taken for the PowerBook, whose
      // developer note says that its register tells it from the Portable.
      value = powerbook_ ? 0xad00 : 0x0000;
      break;
    case kScc:
      value = both(scc_read(address));
      break;
    case kSpeed:
      set_speed(address);
      break;
    default:
      break;
    }
    update_interrupts();
    return value;
  }

  void bus_write(std::uint32_t address, std::uint16_t value, int lanes) {
    address &= kAddressMask;
    const auto low = static_cast<std::uint8_t>(value);
    const auto high = static_cast<std::uint8_t>(value >> 8);
    if (address < kIoStart) {
      wait_for_memory(address);
      if (in_rom(address) || address >= ram_.size()) {
        return;
      }
      note_ram_access(address, true);
      store(ram_, address, value, lanes);
      return;
    }
    switch (address >> 16) {
    case kSwim:
      cpu_.sync(kSwimWait);
      storage_.iwm_write(chip_register(address), low, time());
      break;
    case kVia:
      wait_for_via();
      via_.write(chip_register(address), high);
      apply_ports(time());
      break;
    case kScsi:
      if (scsi_transfers(address)) {
        storage_.scsi().dma_write(high, time());
      } else {
        storage_.scsi().write(scsi_register(address), high, time());
      }
      break;
    case kVideo:
      store(video_memory_, address & (kVideoMemory - 1), value, lanes);
      break;
    case kSound:
      if ((lanes & 2) != 0) {
        sound_.write(static_cast<int>(address & 0xffe), high);
      }
      if ((lanes & 1) != 0) {
        sound_.write(static_cast<int>(address & 0xffe) | 1, low);
      }
      break;
    case kScc:
      scc_write(address, high);
      break;
    case kSpeed:
      set_speed(address);
      break;
    default:
      break;
    }
    update_interrupts();
  }

  static void store(std::vector<std::uint8_t>& memory, std::uint32_t address, std::uint16_t value, int lanes) {
    const std::size_t at = address & ~1u;
    if ((lanes & 2) != 0) {
      memory[at] = static_cast<std::uint8_t>(value >> 8);
    }
    if ((lanes & 1) != 0) {
      memory[at + 1] = static_cast<std::uint8_t>(value);
    }
  }
  static std::uint16_t both(std::uint8_t value) { return static_cast<std::uint16_t>((value << 8) | value); }
  // The system's program reads the first of two words to run at full speed, and the second to idle.
  void set_speed(std::uint32_t address) {
    constexpr std::uint32_t kSwitches = 4;
    if ((address & 0xffff) < kSwitches) {
      idle_ = (address & 2) != 0;
    }
  }
  static int chip_register(std::uint32_t address) { return static_cast<int>(address >> 9) & 15; }
  static int scsi_register(std::uint32_t address) { return static_cast<int>(address >> 4) & 7; }
  // Whether an access to the SCSI chip is one of data under its handshake, for which it waits.
  bool scsi_transfers(std::uint32_t address) {
    constexpr std::uint32_t kHandshake = 0x200;
    storage_.scsi().advance(time());
    if ((address & kHandshake) == 0) {
      return false;
    }
    if (!wait_for_scsi()) {
      throw BusError(address);
    }
    return true;
  }

  // What the processor would read, without the effects (tools).
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    address &= kAddressMask;
    if (address < kIoStart) {
      return memory_byte(address);
    }
    switch (address >> 16) {
    case kSwim:
      return storage_.iwm_peek(chip_register(address));
    case kVia:
      return via_.peek(chip_register(address));
    case kVideo:
      return video_memory_[address & (kVideoMemory - 1)];
    case kSound:
      return sound_.peek(static_cast<int>(address & 0xfff));
    default:
      return 0xff;
    }
  }
  std::uint8_t* ram_at(std::uint32_t address) {
    address &= kAddressMask;
    return address < ram_.size() ? &ram_[address] : nullptr;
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
    set_pins(via_.a, pmu_.data());
    set_pins(via_.b,
             ~(kNoPlugBit | (pmu_.acknowledge() ? 0 : kAcknowledgeBit) | (scc_.request() ? kSccRequestBit : 0)));
  }
  void refresh_via_inputs() {
    refresh_ports();
    via_.a.c1 = tick_high_ ? 1 : 0;
    via_.a.c2 = pmu_.second() ? 1 : 0;
    via_.b.c1 = pmu_.interrupt_line() ? 1 : 0;
    via_.b.c2 = storage_.scsi().interrupt() ? 1 : 0;
  }

  // The outputs' effects, after a write to the VIA.
  void apply_ports(std::uint64_t now) {
    const int b = driven(via_.b);
    const bool head = (b & kHeadBit) != 0;
    if (head != head_select_) {
      head_select_ = head;
      storage_.set_head_select(head, now);
    }
    // the upper of the two drives in the case, which was an option, isn't there
    if (const bool lower = (b & kLowerDriveBit) != 0; !powerbook_ && lower != lower_drive_) {
      lower_drive_ = lower;
      storage_.set_first(lower, now);
    }
    pmu_.set_via_lines(static_cast<std::uint8_t>(driven(via_.a)), (b & kRequestBit) != 0);
  }

  void via_edge() {
    if (via_rising_) {
      via_.phi2_leading();
      refresh_via_inputs();
    } else {
      refresh_via_inputs();
      via_.phi2_trailing();
      pmu_.run_to(via_time_);
    }
    via_time_ += kViaHalf;
    via_rising_ = !via_rising_;
    update_interrupts();
  }

  void update_interrupts() {
    constexpr int kSwitchLevel = 7;
    const int level = nmi_ ? kSwitchLevel : scc_.irq() || sound_.interrupt() ? 2 : via_.irq() ? 1 : 0;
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
    if (!pmu_.display_on()) {
      std::ranges::fill(pixels, light());
      return;
    }
    const std::uint8_t* from = video_memory_.data() + static_cast<std::size_t>(row) * kVideoRow;
    for (std::size_t i = 0; i < pixels.size(); ++i) {
      pixels[i] = ((from[i / 8] >> (7 - i % 8)) & 1) != 0 ? dark() : light();
    }
  }
  // The panels' two shades: the Portable's reflects the room's light, the PowerBook's has a light behind it.
  [[nodiscard]] std::uint32_t light() const { return powerbook_ ? 0xffdfe6ea : 0xffc9cdbf; }
  [[nodiscard]] std::uint32_t dark() const { return powerbook_ ? 0xff26304e : 0xff272b2a; }
  void picture_ended() {}
  void picture_started() {}

  // The 60.15 Hz tick: half of its period.
  void next_tick() {
    constexpr std::uint64_t kHalfTicks = 12030; // in 100 seconds
    tick_high_ = !tick_high_;
    if (!tick_high_) {
      pmu_.tick();
    }
    ++tick_count_;
    tick_time_ = (tick_count_ + 1) * (static_cast<std::uint64_t>(kClock) * 100) / kHalfTicks;
  }

  // A sound sample; and the slow things are counted by it.
  void next_sample() {
    constexpr int kUnit = 8; // as the Macintosh II's: four voices at their loudest stay inside 16 bits
    sound_.tick();
    const auto levels = sound_.levels();
    set_sound_level(sample_time_, levels.left * sound_.volume() * kUnit, levels.right * sound_.volume() * kUnit);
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
      pmu_.set_key(static_cast<std::uint8_t>(code), keys[code]);
    }
    pmu_.mouse().set_button(input.pressed(mouse_left_));
    pmu_.mouse().move(input.axis(mouse_x_), input.axis(mouse_y_));
  }
  void run_instruction() {
    constexpr int kHeldStep = 40;
    if (pmu_.holds_reset()) {
      if (!held_) {
        restart();
      }
      cpu_.sync(kHeldStep);
      return;
    }
    if (held_) {
      held_ = false;
      cpu_.reset();
      cpu_.setIPL(static_cast<std::uint8_t>(level_)); // the reset forgets the lines
    }
    const std::uint32_t before = cpu_.getPC();
    const bool resets = cpu_.getIRD() == kResetInstruction && (cpu_.getSR() & kSupervisor) != 0;
    cpu_.execute_instruction();
    if (resets && cpu_.getPC() == before + 2) {
      reset_devices();
    }
  }

  void sync_state(StateArchive& archive) override {
    archive.section("MacintoshPortable", 1, [&] {
      sync_board(archive);
      archive.sync_array("VideoMemory", std::span(video_memory_));
      archive.sync("ViaTime", via_time_);
      archive.sync("ViaRising", via_rising_);
      archive.sync("SampleTime", sample_time_);
      archive.sync("TickTime", tick_time_);
      archive.sync("TickCount", tick_count_);
      archive.sync("TickHigh", tick_high_);
      archive.sync("NextEvent", next_event_);
      archive.sync("Held", held_);
      archive.sync("Overlay", overlay_);
      archive.sync("Idle", idle_);
      archive.sync("HeadSelect", head_select_);
      archive.sync("LowerDrive", lower_drive_);
      archive.sync("Level", level_);
      archive.sync("Interrupt", nmi_);
      via_.sync_state(archive);
      sound_.sync_state(archive);
      pmu_.sync_state(archive);
    });
  }

  // ---- SaveRam: the power manager's RAM ----

  std::vector<std::uint8_t> save_ram() const override {
    const auto bytes = pmu_.ram();
    return {bytes.begin(), bytes.end()};
  }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    const auto bytes = pmu_.ram();
    if (data.size() == bytes.size()) {
      std::ranges::copy(data, bytes.begin());
    } else {
      std::ranges::fill(bytes, std::uint8_t{0});
    }
  }

  std::string cpu_name() const override { return "68000"; }

private:
  bool powerbook_;
  std::vector<std::uint8_t> video_memory_;
  devices::Via6522 via_;
  devices::AppleSoundChip sound_{devices::AppleSoundChip::Model::kAsc};
  devices::MacPmu pmu_;

  std::uint64_t via_time_ = kViaHalf;
  bool via_rising_ = true;
  std::uint64_t sample_time_ = kSampleClocks;
  std::uint64_t tick_time_ = static_cast<std::uint64_t>(kClock) / 120;
  std::uint64_t tick_count_ = 0;
  bool tick_high_ = true;
  std::uint64_t next_event_ = kViaHalf;

  bool held_ = true; // the processor, by the power manager
  bool overlay_ = true;
  bool idle_ = false;
  bool head_select_ = false;
  bool lower_drive_ = true;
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

#define VITRINE_MOIRA_HOST_SYNC
#define VITRINE_MOIRA_HOST_READ16_DASM
#include "moira_hooks.h"

bool has_model(std::string_view model) { return model == "portable" || model == "pb100"; }

std::unique_ptr<emu::Core> create(const emu::CoreCreateParams& params) { return std::make_unique<Machine>(params); }

} // namespace vitrine::cores::macportable
