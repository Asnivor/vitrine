// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Lobo MAX-80, from its Technical Reference Manual, its schematics, and the sources of its boot ROM and CP/M 3 that
// Lobo gave away (docs/trs80.md). A Z80B at 5.07 MHz with 128K, a 6845 whose characters are drawn in RAM, disk drives
// of 5.25 and 8 inches on one controller, two serial ports, a printer port and a clock with a battery.
//
// The devices and the boot ROM take up 4K, which a latch puts at the start of any of the sixteen 4K blocks:
//
//   &x000  the boot ROM, bank A's RAM, the second half of the video RAM, or the characters
//   &x400  RAM of bank A
//   &x7D0  the devices
//   &x800  the keyboard
//   &x900  RAM of bank A
//   &xC00  the first half of the video RAM

#include "cores/trs80/max80.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/flux_station.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/text_crtc.h"
#include "cores/shared/z80_debug.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/z80dart/z80dart.h"
#include "devices/io/z80pio/z80pio.h"
#include "devices/rtc/msm5832/msm5832.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/floppy/formats/trs80/trs80_formats.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores::trs80 {
namespace {

using namespace vitrine::emu;

// Time is counted in the 15.2 MHz crystal: a T-state is three of its cycles and a character of the picture eight.
constexpr int kClockHz = 15'200'000;
constexpr int kTicksPerState = 3;
constexpr int kTicksPerCharacter = 8;
// 120 characters by 264 lines, as Lobo's CP/M and LDOS both set the 6845: 59.97 Hz.
constexpr int kFrameTicks = 120 * 264 * kTicksPerCharacter;
constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();

constexpr int kViewWidth = 768;
constexpr int kViewHeight = 240;
constexpr int kVirtualHeight = 576;
constexpr std::uint32_t kWhite = 0xFFFFFFFF;
constexpr std::uint32_t kBlack = 0xFF000000;

constexpr std::size_t kBootRomBytes = 0x200;
constexpr std::size_t kChunkBytes = 0x8000;
constexpr std::size_t kBankBytes = 2 * kChunkBytes;
constexpr std::size_t kRamBytes = 2 * kBankBytes;
constexpr std::size_t kVideoRamBytes = 0x800;
constexpr std::size_t kCharacterRamBytes = 0x800;
constexpr std::size_t kTallCharacters = 0x400; // of the character RAM: the short ones come first

// The heartbeat: the crystal through a chain of dividers, 61.04 times a second.
constexpr std::int64_t kHeartbeatTicks = 249'037;
constexpr std::uint8_t kHeartbeatVector = 0xFE;

// A write to the beeper starts about 2 kHz for a fifteenth of a second.
constexpr std::int64_t kBeepTicks = kClockHz / 15;
constexpr std::int64_t kBeepHalfPeriod = kClockHz / 4000;

constexpr std::int64_t kMiniMotorTicks = 3 * std::int64_t{kClockHz};

// The COM8116's sixteen rates; the serial chip is given sixteen times each.
constexpr std::array<double, 16> kBaudRates = {50,   75,   110,  134.5, 150,  300,  600,  1200,
                                               1800, 2000, 2400, 3600,  4800, 7200, 9600, 19200};

// The video latch.
constexpr std::uint8_t kSwapBits = 0x07;
constexpr std::uint8_t kWide = 0x08;
constexpr std::uint8_t kBlockBits = 0xF0;
// The disk latch.
constexpr std::uint8_t kSide = 0x10;
constexpr std::uint8_t kEightInch = 0x20;
constexpr std::uint8_t kDoubleDensity = 0x40;
// The system flags.
constexpr std::uint8_t kSingleSided = 0x10;
constexpr std::uint8_t kMiniMotors = 0x20;
constexpr std::uint8_t kDisplaying = 0x40;
constexpr std::uint8_t kHeartbeat = 0x80;
// The disk and hard disk status.
constexpr std::uint8_t kNoInterrupt = 0x40;
constexpr std::uint8_t kNoData = 0x80;
// The printer's status.
constexpr std::uint8_t kPrinterReady = 0x20;
constexpr std::uint8_t kPrinterMissing = 0xF0;
// The parallel chip's port B: the clock's lines.
constexpr std::uint8_t kClockWrite = 0x10;
constexpr std::uint8_t kClockRead = 0x20;
constexpr std::uint8_t kClockHold = 0x40;
constexpr std::uint8_t kPioReset = 0xFF; // its pins float high

// The switches that say what to start from.
constexpr std::uint8_t kBootMini = 1;
constexpr std::uint8_t kBootEightInch = 2;

constexpr std::size_t kPrintedRoom = 32768;

constexpr int kFastTrackCells = 150'000; // a turn of an 8-inch disk is 166,667 of its cells, of a 5.25-inch one 100,000

bool eight_inch(const devices::FluxDisk* disk) {
  if (disk == nullptr) {
    return false;
  }
  const auto track = disk->track(0, 0);
  return track != nullptr && track->cell_count() > kFastTrackCells;
}

// Both sizes are ready as soon as they turn: the interface has no signal from a drive that says it is up to speed.
devices::FloppyDriveProfile drive_for(const devices::FluxDisk* disk) {
  if (eight_inch(disk)) {
    return {77, 2, 360, 1, 3, 0, 0};
  }
  return {80, 2, 300, 1, 6, 0, 0};
}

FluxStationSetup station_setup() {
  return {kClockHz,
          {"imd", "dmk", "dsk", "jv1", "jv3", "td0", "hfe"},
          [](std::span<const std::uint8_t> image, std::string_view name) {
            return devices::load_trs80_disk(image, name);
          },
          "imd",
          drive_for};
}

class Max80;

struct Link {
  Max80* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  // Nothing is on the ports: every device is in memory.
  std::uint8_t ReadHardware(std::uint16_t /*port*/) { return 0xFF; }
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t /*address*/) {}
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback();
};
using Cpu = devices::Z80<Link>;

class Max80 final : public MachineBase, private OnScreenKeyboard, private Printer {
  friend struct Link;

public:
  explicit Max80(const CoreCreateParams& params)
      : MachineBase("TRS-80 Controller", kClockHz, kFrameTicks), cpu_(Link{this}),
        keyboard_(controller_, max80_keyboard_rows()), disks_(station_setup()), rtc_(kClockHz),
        rtc_start_(params.sync_settings.get_string("max80_clock")),
        boot_from_(params.sync_settings.get_string("max80_boot")),
        printer_fitted_(params.sync_settings.get_bool("printer")),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    auto rom = params.firmware ? params.firmware("trs80.max80") : std::nullopt;
    if (!rom || rom->size() != kBootRomBytes) {
      throw std::runtime_error("The MAX-80 needs its boot ROM, firmware trs80.max80 (see the firmware manager): "
                               "512 bytes expected.");
    }
    rom_ = std::move(*rom);
    if (!rtc_.start(rtc_start_)) {
      throw std::runtime_error("The MAX-80's clock setting must be a date and time: YYYY-MM-DD HH:MM:SS.");
    }
    ram_.resize(kRamBytes);
    printed_.reserve(kPrintedRoom);

    pio_.in_pa = [this] { return static_cast<std::uint8_t>(banks_ | rtc_.data()); };
    pio_.out_pa = [this](std::uint8_t value) {
      banks_ = static_cast<std::uint8_t>(value & 0xF0);
      rtc_.set_data(value);
    };
    pio_.in_pb = [] { return std::uint8_t{0xFF}; };
    pio_.out_pb = [this](std::uint8_t value) {
      rtc_.set_lines(value & 0x0F, (value & kClockHold) != 0, (value & kClockRead) != 0, (value & kClockWrite) != 0);
    };

    disks_.controller().set_1791(true);
    disks_.controller().set_inverted_bus(true);
    disks_.controller().set_high_density(false);

    add_power_buttons();
    disks_.attach(bay_);
    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    video_domain_.rebind(std::span<std::uint8_t>(video_ram_));
    character_domain_.rebind(std::span<std::uint8_t>(character_ram_));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(video_domain_);
    add_domain(character_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<DriveLight>(disks_);
    offer<DriveActivity>(disks_);
    offer<DiskInfo>(disks_);
    if (printer_fitted_) {
      offer<Printer>(*this);
    }
    offer_debugger(debug_);
    put_settings(params.settings);
    picture_.fill(kBlack);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    printed_.clear();
    while (frame_cycle_ < kFrameTicks) {
      if (!reset_held_) {
        cpu_.ExecuteOne();
      }
      advance_clock(kTicksPerState);
      if (clock_ >= next_event_) {
        run_events();
      }
    }
    disks_.catch_up(clock_);
    catch_up_rtc();
    if (flags.render_video) {
      draw();
    }
    crtc_.end_frame();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {picture_.data(), kViewWidth, kViewHeight, kViewWidth, kViewWidth, kVirtualHeight, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    beeper_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("max80", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("video_ram", std::span(video_ram_));
      archive.sync_array("character_ram", std::span(character_ram_));
      archive.sync("video_latch", video_latch_);
      archive.sync("disk_latch", disk_latch_);
      archive.sync("banks", banks_);
      archive.sync("heartbeat", heartbeat_);
      archive.sync("heartbeat_at", heartbeat_at_);
      archive.sync("motors_until", motors_until_);
      archive.sync("beep_until", beep_until_);
      archive.sync("beep_edge", beep_edge_);
      archive.sync_array("baud", std::span(baud_));
      archive.sync_array("serial_at", std::span(serial_at_));
      archive.sync("next_event", next_event_);
      archive.sync("rtc_at", rtc_at_);
      archive.sync("last_fetch", last_fetch_);
      archive.sync("vector", vector_);
      cpu_.sync_state(archive);
      crtc_.sync_state(archive);
      serial_.sync_state(archive);
      pio_.sync_state(archive);
      rtc_.sync_state(archive, "rtc");
      beeper_.sync_state(archive);
      disks_.sync_state(archive);
    });
  }

private:
  // ---- emu::OnScreenKeyboard and emu::Printer ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"max80"}; }
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }

  // ---- power and reset ----
  void power_on() override {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    video_ram_.fill(0);
    character_ram_.fill(0);
    crtc_.reset();
    baud_.fill(0);
    cpu_.Reset();
    reset_line();
  }

  void reset_line() override {
    disks_.catch_up(clock_);
    cpu_.ResetLine();
    video_latch_ = 0;
    pio_.reset();
    banks_ = kPioReset & 0xF0;
    serial_.reset();
    serial_at_.fill(kNever);
    heartbeat_ = false;
    heartbeat_at_ = clock_ + kHeartbeatTicks;
    motors_until_ = 0;
    beep_until_ = 0;
    beep_edge_ = kNever;
    beeper_.set_level(synth_, sound_time(), false);
    disks_.controller().reset();
    set_disk_latch(0);
    last_fetch_ = 0;
    update_interrupt();
    plan_events();
  }

  // ---- memory ----
  [[nodiscard]] std::size_t ram_offset(std::uint16_t address) const {
    const int chunk = (address & 0x8000) != 0 ? banks_ >> 6 : (banks_ >> 4) & 3;
    return static_cast<std::size_t>(chunk) * kChunkBytes + (address & 0x7FFF);
  }
  [[nodiscard]] bool in_block(std::uint16_t address) const {
    return ((address >> 8) & kBlockBits) == (video_latch_ & kBlockBits);
  }

  // The RAM that shows through the block: always bank A's, in the half of it that the parallel chip has put at this
  // address. (The manual says "the corresponding address in Bank A"; CP/M 3 has bank A's first half at &8000, and loses
  // its latches' copies if they are kept in the second.)
  [[nodiscard]] std::uint8_t& block_ram(std::uint16_t address) { return ram_[ram_offset(address) % kBankBytes]; }

  // What the block's first 1K is, where it isn't the ROM or bank A's RAM.
  [[nodiscard]] std::uint8_t* swapped_byte(std::size_t offset) {
    if ((video_latch_ & 0x04) != 0) {
      return &character_ram_[((video_latch_ & 0x02) != 0 ? kTallCharacters : 0) + offset];
    }
    return (video_latch_ & 0x02) != 0 ? &video_ram_[kVideoRamBytes / 2 + offset] : nullptr;
  }

  // A byte of the block's memory: null for the ROM and the devices.
  [[nodiscard]] std::uint8_t* block_memory(std::uint16_t address) {
    const std::size_t offset = address & 0x0FFF;
    if (offset < 0x400) {
      if ((video_latch_ & kSwapBits) == 0) {
        return nullptr;
      }
      std::uint8_t* const swapped = swapped_byte(offset);
      return swapped != nullptr ? swapped : &block_ram(address);
    }
    if (offset >= 0xC00) {
      return &video_ram_[offset - 0xC00];
    }
    // the four latches (&7D0 to &7DF) can only be written: they read as the RAM behind them
    const bool device = offset >= 0x7E0 && offset < 0x900;
    return device ? nullptr : &block_ram(address);
  }

  std::uint8_t read(std::uint16_t address) {
    if (!in_block(address)) [[likely]] {
      return ram_[ram_offset(address)];
    }
    if (const std::uint8_t* const byte = block_memory(address); byte != nullptr) {
      return *byte;
    }
    const int offset = address & 0x0FFF;
    if (offset < 0x400) {
      return rom_[static_cast<std::size_t>(offset) % kBootRomBytes];
    }
    return offset >= 0x800 ? read_keyboard(offset) : read_device(offset);
  }

  void write(std::uint16_t address, std::uint8_t value) {
    if (!in_block(address)) [[likely]] {
      ram_[ram_offset(address)] = value;
      return;
    }
    if (std::uint8_t* const byte = block_memory(address); byte != nullptr) {
      *byte = value;
    }
    const int offset = address & 0x0FFF;
    if (offset >= 0x7D0 && offset < 0x800) {
      write_device(offset, value);
    }
  }

  // The bus as tools see it: a device's register is &FF, so that looking changes nothing.
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) {
    if (!in_block(address)) {
      return ram_[ram_offset(address)];
    }
    if (const std::uint8_t* const byte = block_memory(address); byte != nullptr) {
      return *byte;
    }
    const std::size_t offset = address & 0x0FFF;
    return offset < 0x400 ? rom_[offset % kBootRomBytes] : std::uint8_t{0xFF};
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (!in_block(address)) {
      ram_[ram_offset(address)] = value;
    } else if (std::uint8_t* const byte = block_memory(address); byte != nullptr) {
      *byte = value;
    }
  }

  // ---- the devices ----
  std::uint8_t read_keyboard(int offset) {
    polled_ = true;
    std::uint32_t contacts = 0;
    for (std::size_t line = 0; line < 8; ++line) {
      if ((offset & (1 << line)) != 0) {
        contacts |= keyboard_.line(line);
      }
    }
    return static_cast<std::uint8_t>(contacts);
  }

  std::uint8_t read_device(int offset) {
    switch ((offset >> 2) & 7) {
    case 0:
      if ((offset & 1) == 0) {
        heartbeat_ = false;
        update_interrupt();
        return 0xFF;
      }
      return system_flags();
    case 1: {
      const std::uint8_t value = serial_.read((offset >> 1) & 1, (offset & 1) != 0);
      update_interrupt();
      return value;
    }
    case 2:
      return printer_fitted_ ? kPrinterReady : kPrinterMissing;
    case 3:
      disks_.catch_up(clock_);
      return disks_.controller().read(offset & 3);
    case 4:
      return 0xFF; // the hard disk's data: none is fitted
    case 5: {
      disks_.catch_up(clock_);
      const bool data = disks_.controller().drq();
      const bool interrupt = disks_.controller().intrq();
      return static_cast<std::uint8_t>((data ? 0 : kNoData) | (interrupt ? 0 : kNoInterrupt));
    }
    case 6:
      return boot_switches();
    default: {
      catch_up_rtc();
      const std::uint8_t value = pio_.read_alt(offset & 3);
      update_interrupt();
      return value;
    }
    }
  }

  void write_device(int offset, std::uint8_t value) {
    if (offset < 0x7E0) {
      switch ((offset >> 2) & 3) {
      case 0:
      case 1:
        baud_[static_cast<std::size_t>((offset >> 2) & 1)] = value & 0x0F;
        break;
      case 2:
        set_disk_latch(value);
        break;
      default:
        video_latch_ = value;
        break;
      }
      return;
    }
    switch ((offset >> 2) & 7) {
    case 0:
      if ((offset & 1) == 0) {
        crtc_.select(value);
      } else {
        crtc_.write(value);
      }
      break;
    case 1:
      serial_.write((offset >> 1) & 1, (offset & 1) != 0, value);
      update_interrupt();
      plan_events();
      break;
    case 2:
      if (printer_fitted_ && printed_.size() < kPrintedRoom) {
        printed_.push_back(value);
      }
      break;
    case 3:
      disks_.catch_up(clock_);
      disks_.controller().write(offset & 3, value);
      break;
    case 6:
      beep_until_ = clock_ + kBeepTicks;
      if (beep_edge_ == kNever) {
        beep_edge_ = clock_ + kBeepHalfPeriod;
      }
      plan_events();
      break;
    case 7:
      catch_up_rtc();
      pio_.write_alt(offset & 3, value);
      update_interrupt();
      break;
    default:
      break;
    }
  }

  [[nodiscard]] std::uint8_t system_flags() const {
    std::uint8_t flags = 0x0F;
    if (heartbeat_) {
      flags |= kHeartbeat;
    }
    if (crtc_.displaying(crtc_time())) {
      flags |= kDisplaying;
    }
    if (clock_ < motors_until_) {
      flags |= kMiniMotors;
    }
    const int drive = selected_drive();
    if (drive >= 0 && disks_.disk(drive) != nullptr && disks_.disk(drive)->sides() == 1) {
      flags |= kSingleSided;
    }
    return flags;
  }
  [[nodiscard]] std::int64_t crtc_time() const {
    const std::int64_t frame = static_cast<std::int64_t>(crtc_.line_length()) * crtc_.frame_lines();
    return clock_ / kTicksPerCharacter % frame;
  }

  // The switches, which the owner sets for the drive they have. "auto" follows the disk that is in when the boot
  // ROM reads them, once.
  [[nodiscard]] std::uint8_t boot_switches() const {
    const bool eight = boot_from_ == "8" || (boot_from_ == "auto" && eight_inch(disks_.disk(0)));
    return eight ? kBootEightInch : kBootMini;
  }

  // ---- the drives ----
  [[nodiscard]] int selected_drive() const {
    for (int drive = 0; drive < FluxStation::kDrives; ++drive) {
      if ((disk_latch_ & (1 << drive)) != 0) {
        return drive;
      }
    }
    return -1;
  }

  void set_disk_latch(std::uint8_t value) {
    disks_.catch_up(clock_);
    disk_latch_ = value;
    const bool eight = (value & kEightInch) != 0;
    if (!eight) {
      motors_until_ = clock_ + kMiniMotorTicks;
      plan_events();
    }
    turn_motors();
    // the two sizes have a connector each: a drive answers only on its own
    const int drive = selected_drive();
    const bool answers = drive >= 0 && disks_.disk(drive) != nullptr && eight_inch(disks_.disk(drive)) == eight;
    auto& controller = disks_.controller();
    controller.set_high_density(eight);
    controller.select(answers ? drive : -1, (value & kSide) != 0 ? 1 : 0, (value & kDoubleDensity) != 0);
  }

  void turn_motors() {
    for (int drive = 0; drive < FluxStation::kDrives; ++drive) {
      disks_.drive(drive).motor_on = eight_inch(disks_.disk(drive)) || clock_ < motors_until_;
    }
  }

  // ---- what happens at a time of its own ----
  void run_events() {
    if (clock_ >= heartbeat_at_) {
      heartbeat_at_ += kHeartbeatTicks;
      heartbeat_ = true;
      update_interrupt();
      // (a disk may have gone in since the latch was written)
      disks_.catch_up(clock_);
      turn_motors();
    }
    if (clock_ >= beep_edge_) {
      const bool goes_on = clock_ < beep_until_;
      beeper_.set_level(synth_, sound_time(), goes_on && !beeper_.level());
      beep_edge_ = goes_on ? beep_edge_ + kBeepHalfPeriod : kNever;
    }
    for (std::size_t channel = 0; channel < serial_at_.size(); ++channel) {
      if (clock_ >= serial_at_[channel]) {
        serial_.clock(static_cast<int>(channel));
        serial_at_[channel] += serial_period(channel);
        update_interrupt();
      }
    }
    plan_events();
  }

  [[nodiscard]] std::int64_t serial_period(std::size_t channel) const {
    return static_cast<std::int64_t>(kClockHz / (16.0 * kBaudRates[baud_[channel]]));
  }

  void plan_events() {
    next_event_ = std::min(heartbeat_at_, beep_edge_);
    for (std::size_t channel = 0; channel < serial_at_.size(); ++channel) {
      if (!serial_.tx_busy(static_cast<int>(channel))) {
        serial_at_[channel] = kNever;
      } else if (serial_at_[channel] == kNever) {
        serial_at_[channel] = clock_ + serial_period(channel);
      }
      next_event_ = std::min(next_event_, serial_at_[channel]);
    }
  }

  void catch_up_rtc() {
    rtc_.advance(static_cast<std::uint64_t>(clock_ - rtc_at_));
    rtc_at_ = clock_;
  }

  // ---- interrupts: the serial and parallel chips are a daisy chain, and the heartbeat answers when neither does ----
  void update_interrupt() {
    const bool pio = serial_.ieo(true) && pio_.interrupt_request();
    cpu_.FlagI = serial_.interrupt_request() || pio || heartbeat_;
  }
  void acknowledge() {
    if (serial_.interrupt_request()) {
      vector_ = serial_.acknowledge();
    } else if (serial_.ieo(true) && pio_.interrupt_request()) {
      vector_ = pio_.acknowledge();
    } else {
      vector_ = kHeartbeatVector;
    }
    update_interrupt();
  }
  void return_from_interrupt() {
    if (!serial_.ieo(true)) {
      serial_.reti();
    } else {
      pio_.reti();
    }
    update_interrupt();
  }

  // ---- the picture ----
  void draw() {
    picture_.fill(kBlack);
    const int columns = std::min(crtc_.columns(), kViewWidth / 8);
    const int lines = crtc_.lines();
    const int left = (kViewWidth - columns * 8) / 2;
    const int top = std::max(0, (kViewHeight - crtc_.rows() * lines) / 2);
    const bool wide = (video_latch_ & kWide) != 0;
    for (int y = 0; y < crtc_.rows() * lines && top + y < kViewHeight; ++y) {
      const int row = y / lines;
      std::uint32_t* pixel = &picture_[static_cast<std::size_t>((top + y) * kViewWidth + left)];
      for (int column = 0; column < columns; column += wide ? 2 : 1) {
        const int address = crtc_.start() + row * crtc_.columns() + column;
        const std::uint8_t code = video_ram_[static_cast<std::size_t>(address) % kVideoRamBytes];
        const std::uint8_t dots = character_line(code, y % lines);
        const int copies = wide && column + 1 < columns ? 2 : 1;
        for (int bit = 7; bit >= 0; --bit) {
          pixel = std::fill_n(pixel, copies, (dots & (1 << bit)) != 0 ? kWhite : kBlack);
        }
      }
    }
  }

  // The first 128 characters are 8 lines tall, with nothing below them; the other 64, twice over, are 16.
  [[nodiscard]] std::uint8_t character_line(std::uint8_t code, int line) const {
    if (code < 0x80) {
      return line < 8 ? character_ram_[static_cast<std::size_t>(code * 8 + line)] : std::uint8_t{0};
    }
    const int half = (line & 8) != 0 ? 0x200 : 0;
    return character_ram_[kTallCharacters + static_cast<std::size_t>(half + (code & 0x3F) * 8 + (line & 7))];
  }

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> ram_; // bank A's 64K, then bank B's
  std::array<std::uint8_t, kVideoRamBytes> video_ram_{};
  std::array<std::uint8_t, kCharacterRamBytes> character_ram_{};
  Cpu cpu_;
  MatrixKeyboard keyboard_;
  TextCrtc crtc_;
  FluxStation disks_;
  devices::Z80Dart serial_;
  devices::Z80Pio pio_;
  devices::Msm5832 rtc_;
  devices::OneBitBeeper beeper_{"MAX-80"};
  const std::string rtc_start_;
  const std::string boot_from_;
  const bool printer_fitted_;

  std::uint8_t video_latch_ = 0;
  std::uint8_t disk_latch_ = 0;
  std::uint8_t banks_ = 0; // the parallel chip's port A, bits 4 to 7
  bool heartbeat_ = false;
  std::int64_t heartbeat_at_ = 0;
  std::int64_t motors_until_ = 0; // the 5.25-inch drives'
  std::int64_t beep_until_ = 0;
  std::int64_t beep_edge_ = kNever;
  std::array<std::uint8_t, 2> baud_{};
  std::array<std::int64_t, 2> serial_at_{kNever, kNever}; // the next cycle of a sending channel's clock
  std::int64_t next_event_ = 0;
  std::int64_t rtc_at_ = 0;
  std::uint8_t last_fetch_ = 0;
  std::uint8_t vector_ = 0xFF;

  std::vector<std::uint8_t> printed_;
  std::array<std::uint32_t, static_cast<std::size_t>(kViewWidth) * kViewHeight> picture_{};
  SlotBay bay_;
  Z80Debug<Cpu> debug_;
  ByteSpanDomain ram_domain_{"RAM", {}};
  BusDomain bus_;
  ByteSpanDomain video_domain_{"Video RAM", {}};
  ByteSpanDomain character_domain_{"Character RAM", {}};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) {
  const std::uint8_t value = machine_->read(address);
  if (value == 0x4D && machine_->last_fetch_ == 0xED) { // RETI
    machine_->return_from_interrupt();
  }
  machine_->last_fetch_ = value;
  return value;
}
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->read(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->write(address, value);
}
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) { machine_->debug_.port_write(port, value); }
std::uint8_t Link::FetchDB() { return machine_->vector_; }
void Link::IRQACKCallback() { machine_->acknowledge(); }

MatrixKey key(int line, int bit, const char* control, const char* label, const char* shifted = "", float width = 1.0f,
              std::uint8_t look = MatrixKey::kPlain) {
  return {control, label, shifted, "", line, bit, "", width, look};
}
MatrixKey light_key(int line, int bit, const char* control, const char* label, float width = 1.0f) {
  return key(line, bit, control, label, "", width, MatrixKey::kModifier);
}
MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

} // namespace

std::unique_ptr<Core> make_max80(const CoreCreateParams& params) { return std::make_unique<Max80>(params); }

// The keypad's keys are wired across the main ones. (The host keys are the core's: Trs80Factory::default_bindings.)
std::vector<MatrixRow> max80_keyboard_rows() {
  constexpr float kKeypadGap = 1.0f;
  return {
      {{gap(0.75f), key(4, 1, "Key 1", "1", "!"), key(4, 2, "Key 2", "2", "\""), key(4, 3, "Key 3", "3", "#"),
        key(4, 4, "Key 4", "4", "$"), key(4, 5, "Key 5", "5", "%"), key(4, 6, "Key 6", "6", "&"),
        key(4, 7, "Key 7", "7", "'"), key(5, 0, "Key 8", "8", "("), key(5, 1, "Key 9", "9", ")"),
        key(4, 0, "Key 0", "0"), key(5, 5, "Key Minus", "-", "="), key(3, 3, "Key Left Bracket", "[", "{"),
        key(3, 5, "Key Right Bracket", "]", "}"), key(3, 4, "Key Backslash", "\\", "|"),
        light_key(6, 2, "Key Break", "BREAK"), gap(kKeypadGap), light_key(7, 1, "Key F1", "F1"),
        key(4, 7, "Key 7", "7"), key(5, 0, "Key 8", "8"), key(5, 1, "Key 9", "9")}},
      {{gap(0.25f), light_key(7, 5, "Key Escape", "ESC"), key(2, 1, "Key Q", "Q"), key(2, 7, "Key W", "W"),
        key(0, 5, "Key E", "E"), key(2, 2, "Key R", "R"), key(2, 4, "Key T", "T"), key(3, 1, "Key Y", "Y"),
        key(2, 5, "Key U", "U"), key(1, 1, "Key I", "I"), key(1, 7, "Key O", "O"), key(2, 0, "Key P", "P"),
        key(0, 0, "Key @", "@", "`"), light_key(6, 0, "Key Enter", "RETURN", 1.5f), light_key(6, 3, "Key Up", "↑"),
        key(3, 6, "Key Caret", "^", "~"), gap(kKeypadGap), light_key(7, 2, "Key F2", "F2"), key(4, 4, "Key 4", "4"),
        key(4, 5, "Key 5", "5"), key(4, 6, "Key 6", "6")}},
      {{gap(0.25f),
        key(7, 7, "Key Control", "CTRL", "", 1.25f, MatrixKey::kShift),
        key(0, 1, "Key A", "A"), key(2, 3, "Key S", "S"), key(0, 4, "Key D", "D"), key(0, 6, "Key F", "F"),
        key(0, 7, "Key G", "G"), key(1, 0, "Key H", "H"), key(1, 2, "Key J", "J"), key(1, 3, "Key K", "K"),
        key(1, 4, "Key L", "L"), key(5, 3, "Key Semicolon", ";", "+"), key(5, 2, "Key Colon", ":", "*"), gap(0.25f),
        light_key(6, 5, "Key Left", "←"), light_key(6, 1, "Key Clear", "CLEAR"), light_key(6, 6, "Key Right", "→"),
        gap(kKeypadGap), light_key(7, 3, "Key F3", "F3"), key(4, 1, "Key 1", "1"), key(4, 2, "Key 2", "2"),
        key(4, 3, "Key 3", "3")}},
      {{key(7, 0, "Key Shift", "SHIFT", "", 1.75f, MatrixKey::kShift),
        key(3, 2, "Key Z", "Z"), key(3, 0, "Key X", "X"), key(0, 3, "Key C", "C"), key(2, 6, "Key V", "V"),
        key(0, 2, "Key B", "B"), key(1, 6, "Key N", "N"), key(1, 5, "Key M", "M"), key(5, 4, "Key Comma", ",", "<"),
        key(5, 6, "Key Period", ".", ">"), key(5, 7, "Key Slash", "/", "?"),
        key(7, 0, "Key Shift", "SHIFT", "", 2.0f, MatrixKey::kShift), light_key(6, 4, "Key Down", "↓"),
        key(3, 7, "Key Underscore", "_", "DEL"), gap(kKeypadGap), light_key(7, 4, "Key F4", "F4"),
        key(4, 0, "Key 0", "0"), key(5, 6, "Key Period", "."), light_key(6, 0, "Key Enter", "ENTER")}},
      {{gap(2.5f), key(6, 7, "Key Space", "", "", 8.0f)}},
  };
}

} // namespace vitrine::cores::trs80
