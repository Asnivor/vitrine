// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Dirk Best
// Derived from: MAME @ db241df3f0 src/mame/act/apricot.cpp (the memory, the ports and the wiring)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// ACT's Apricot PC (1983) and Xi (1984): an 8086 at 5 MHz with an Intel 8089 beside it that moves the disks' data. They
// run MS-DOS and CP/M-86 but aren't IBM's machine: the memory, the ports and the display are their own. All ports are
// even:
//
//   00  8259: interrupts            58  8253: the clock's tick, the serial port's speeds
//   40  WD2797: floppy disks        60  Z80 SIO: the serial port (A), the keyboard (B)
//   48  8255: printer, display      68  HD6845S
//   50  SN76489                     70  the 8089's attention lines
//   E0, 1E0  the Xi's hard disk
//
// See docs/apricot.md.

#include "cores/apricot/apricot.h"

#include "cores/apricot/f1.h"
#include "cores/apricot/f1_keyboard.h"
#include "cores/apricot/keyboard.h"
#include "cores/apricot/portable.h"
#include "cores/apricot/winchester.h"
#include "cores/shared/cell_video.h"
#include "cores/shared/i8086_unit.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/pc_drives.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/i8089/i8089.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/i8259/i8259.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/io/z80dart/z80dart.h"
#include "devices/sound/sn76489/sn76489.h"
#include "devices/storage/floppy/controllers/wd1793/wd1793.h"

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
namespace {

using namespace vitrine::emu;

constexpr int kClockHz = 5'000'000;
// A field of the display as the ROM sets it: 213 lines of 950 dots at 15 MHz.
constexpr int kFrameClocks = 950 * 213 / CellVideo::kDotsPerClock;
constexpr std::size_t kKilobyte = 1024;
constexpr std::size_t kRomBytes = 0x4000;
constexpr std::uint32_t kCellsStart = 0xF0000;
constexpr std::uint32_t kRomStart = 0xF8000;

struct RomVersion {
  const char* id;
  const char* label;
  std::array<const char*, 2> firmware; // even bytes, odd bytes
  std::array<const char*, 2> sha1;
};
constexpr std::array<RomVersion, 2> kVersions = {{
    {"ve009",
     "Ve009 (October 1984)",
     {"apricot.ve009.low", "apricot.ve009.high"},
     {"0d7a2b61e17966462b555115f962a175fadcf72a", "c801bbf904815f76ec6463e948f57e0118a26292"}},
    {"ve007",
     "Ve007 (April 1984)",
     {"apricot.ve007.low", "apricot.ve007.high"},
     {"569133b0266ce3563b21ae36fa5727308797deee", "cc2b2392f1b4c04bb6ec8ee26f8122242c02e572"}},
}};

std::vector<std::uint8_t> load_rom(const CoreCreateParams& params) {
  const std::string wanted = params.sync_settings.get_string("rom");
  const auto found = std::ranges::find_if(kVersions, [&](const RomVersion& version) { return wanted == version.id; });
  const RomVersion& version = found != kVersions.end() ? *found : kVersions.front();
  std::vector<std::uint8_t> rom(kRomBytes);
  for (std::size_t half = 0; half < version.firmware.size(); ++half) {
    const auto data = params.firmware ? params.firmware(version.firmware[half]) : std::nullopt;
    if (!data || data->size() != kRomBytes / 2) {
      throw std::runtime_error(std::string("The Apricot needs its firmware (") + version.firmware[half] +
                               "): see the firmware manager.");
    }
    for (std::size_t index = 0; index < data->size(); ++index) {
      rom[index * 2 + half] = (*data)[index];
    }
  }
  return rom;
}

std::size_t ram_bytes(const CoreCreateParams& params) {
  const std::string kilobytes = params.sync_settings.get_string("memory");
  for (const std::size_t size : {std::size_t{384}, std::size_t{512}, std::size_t{640}, std::size_t{768}}) {
    if (kilobytes == std::to_string(size)) {
      return size * kKilobyte;
    }
  }
  return 256 * kKilobyte;
}

PcDriveSlot make_drive(const char* id, const char* label) {
  return PcDriveSlot({id, label, PcDriveSlot::extensions()}, devices::FloppyDriveProfile::kFloppy35, "3.5inch",
                     kClockHz);
}

class Apricot final : public MachineBase, private OnScreenKeyboard, private Printer {
public:
  explicit Apricot(const CoreCreateParams& params)
      : MachineBase("Apricot Controller", kClockHz, kFrameClocks), ram_(ram_bytes(params)), rom_(load_rom(params)),
        video_(CellVideo::Wiring::kApricot, ram_), keyboard_(controller_),
        has_hard_disk_(params.sync_settings.get_string("model") == "xi"),
        drives_{make_drive("drive_a", "Drive A"), make_drive("drive_b", "Drive B")},
        unit_(*this) {
    add_power_buttons();
    // The Xi's hard disk has the second floppy disk's place.
    const std::size_t floppy_drives = has_hard_disk_ ? 1 : 2;
    for (std::size_t index = 0; index < drives_.size(); ++index) {
      floppy_.drives[index] = &drives_[index].drive();
      if (index >= floppy_drives) {
        continue;
      }
      reports_.attach(drives_[index]);
      media_.attach(drives_[index]);
    }
    if (has_hard_disk_) {
      media_.attach(hard_disk_);
    }
    floppy_.paced_reads = true;
    floppy_.configure_timing(kClockHz);
    floppy_.set_rates(true, false);
    serial_.set_transmit_listener(
        [](void* machine, int channel, std::uint8_t value) {
          if (channel == kKeyboardChannel) {
            static_cast<Apricot*>(machine)->keyboard_.receive(value);
          }
        },
        this);

    ram_domain_.rebind(ram_);
    video_domain_.rebind(video_.cells());
    rom_domain_.rebind(rom_);
    add_domain(ram_domain_);
    add_domain(unit_.bus_domain());
    add_domain(video_domain_);
    add_domain(rom_domain_);
    offer_debugger(unit_);
    offer<MediaBay>(media_);
    offer<DriveActivity>(reports_);
    offer<DiskInfo>(reports_);
    offer<DriveLight>(reports_);
    offer<OnScreenKeyboard>(*this);
    offer<Printer>(*this);
    put_settings(params.settings);
    keyboard_.power_on();
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    printed_.clear();
    begin_frame(input);
    keyboard_.sample(input);
    unit_.run(clock_ - frame_cycle_ + frame_cycles_);
    run_to(unit_.now());
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    constexpr int kVirtualWidth = 800;
    constexpr int kVirtualHeight = 600;
    return {video_.picture().data(), CellVideo::kWidth, CellVideo::kHeight, CellVideo::kWidth,
            kVirtualWidth,           kVirtualHeight};
  }

  void put_settings(const SettingsValues& settings) override {
    sound_.set_volume(static_cast<int>(settings.get_int("volume")));
    const std::string monitor = settings.get_string("monitor");
    if (monitor == "amber") {
      video_.set_colours(0xFFC87A10, 0xFFFFC04A);
    } else if (monitor == "white") {
      video_.set_colours(0xFFB0B4B8, 0xFFFFFFFF);
    } else {
      video_.set_colours(0xFF1FA63A, 0xFF62FF7E);
    }
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("apricot", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("port_b", port_b_);
      archive.sync("port_c", port_c_);
      archive.sync("side", side_);
      archive.sync("printer_data", printer_data_);
      archive.sync("acknowledge_until", acknowledge_until_);
      archive.sync("timer_edges", timer_edges_);
      archive.sync("sound_ticks", sound_ticks_);
      archive.sync("floppy_time", floppy_time_);
      archive.sync("key_time", key_time_);
      archive.sync("coprocessor_clocks", coprocessor_clocks_);
      video_.sync_state(archive);
      keyboard_.sync_state(archive);
      interrupts_.sync_state(archive);
      timers_.sync_state(archive);
      parallel_.sync_state(archive);
      serial_.sync_state(archive);
      sound_.sync_state(archive);
      for (PcDriveSlot& drive : drives_) {
        drive.sync_state(archive);
      }
      floppy_.sync_state(archive);
      if (has_hard_disk_) {
        hard_disk_.sync_state(archive);
        connect_hard_disk(true);
        winchester_.sync_state(archive);
      }
      coprocessor_.sync_state(archive);
      unit_.sync_state(archive);
    });
  }

  // ---- the 8086's board (see I8086Unit) ----
  std::uint16_t read_memory(std::uint32_t address, bool word) {
    const std::uint8_t low = peek(address);
    return static_cast<std::uint16_t>(word ? low | peek(address + 1) << 8 : low);
  }
  void write_memory(std::uint32_t address, std::uint16_t value, bool word) {
    poke(address, static_cast<std::uint8_t>(value & 0xFF));
    if (word) {
      poke(address + 1, static_cast<std::uint8_t>(value >> 8));
    }
  }
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    if (address < ram_.size()) {
      return ram_[address];
    }
    if (address >= kRomStart) {
      return rom_[address % kRomBytes];
    }
    return address >= kCellsStart ? video_.cells()[address % kCellBytes] : std::uint8_t{0xFF};
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    if (address < ram_.size()) {
      ram_[address] = value;
    } else if (address >= kCellsStart && address < kRomStart) {
      video_.cells()[address % kCellBytes] = value;
    }
  }
  [[nodiscard]] static int memory_wait(std::uint32_t) { return 0; }
  [[nodiscard]] static int io_wait(std::uint16_t) { return 0; }

  std::uint16_t read_io(std::uint16_t port, bool word) {
    const int low = (port & 1) == 0 ? read_port(port) : 0xFF;
    update_lines();
    return static_cast<std::uint16_t>(word ? low | 0xFF00 : low);
  }
  void write_io(std::uint16_t port, std::uint16_t value, bool) {
    if ((port & 1) == 0) {
      write_port(port, static_cast<std::uint8_t>(value & 0xFF));
    }
    update_lines();
  }
  std::uint8_t acknowledge_interrupt() {
    const std::uint8_t vector = interrupts_.inta();
    update_lines();
    return vector;
  }

  void run_to(std::int64_t now) {
    if (now <= clock_) {
      return;
    }
    advance_clock(static_cast<int>(now - clock_));
    video_.run_to(now);
    run_timers(now);
    run_sound(now);
    for (PcDriveSlot& drive : drives_) {
      drive.run_to(now);
      drive.drive().motor_on = drive.drive().disk != nullptr;
    }
    floppy_.clock(static_cast<int>(now - floppy_time_));
    floppy_time_ = now;
    if (has_hard_disk_) {
      connect_hard_disk(false);
      winchester_.run_to(now);
      reports_.set_hard_disk_busy(winchester_.busy());
    }
    run_keyboard(now);
    serial_.set_cts(kKeyboardChannel, now < acknowledge_until_);
    update_lines();
  }

  [[nodiscard]] std::int64_t next_event() const {
    constexpr std::int64_t kSlice = 32; // clocks: 6.4 us
    return clock_ + kSlice;
  }

  // The 8089 takes the bus from the processor for as long as it has something to do.
  bool clock_bus_master(bool granted) {
    if (coprocessor_clocks_ > 0) {
      --coprocessor_clocks_;
      return true;
    }
    if (!coprocessor_.runnable()) {
      return false;
    }
    if (granted) {
      coprocessor_clocks_ = std::max(coprocessor_.step() - 1, 0);
      update_lines();
    }
    return true;
  }

  // ---- the 8089's bus ----
  std::uint16_t iop_read(bool io, std::uint32_t address, bool word) {
    if (io) {
      run_to(unit_.now());
      return read_io(static_cast<std::uint16_t>(address), word);
    }
    return read_memory(address, word);
  }
  void iop_write(bool io, std::uint32_t address, std::uint16_t value, bool word) {
    if (io) {
      run_to(unit_.now());
      write_io(static_cast<std::uint16_t>(address), value, word);
    } else {
      write_memory(address, value, word);
    }
  }
  void iop_interrupt(int channel, bool high) { interrupts_.set_request(channel, high); }

  // ---- the 8255's pins (see Ppi8255) ----
  void ppi_port_a_output(int value) { printer_data_ = static_cast<std::uint8_t>(value); }
  int ppi_port_a_input() { return printer_data_; }
  int ppi_port_b_input() { return 0xFF; }
  void ppi_port_b_output(int value) {
    port_b_ = static_cast<std::uint8_t>(value);
    apply_port_b();
  }
  void ppi_port_c_output(int latch, bool, bool) {
    constexpr int kStrobe = 0x20;
    constexpr int kAcknowledgeClocks = 50;
    if ((port_c_ & ~latch & kStrobe) != 0) {
      printed_.push_back(printer_data_);
      acknowledge_until_ = clock_ + kAcknowledgeClocks;
    }
    port_c_ = static_cast<std::uint8_t>(latch);
  }
  // A printer that has its paper and nothing wrong with it, and the display's own signal.
  int ppi_port_c_pins() {
    constexpr int kNoFault = 0x04;
    constexpr int kDisplayEnabled = 0x08;
    return kNoFault | (video_.display_enabled() ? kDisplayEnabled : 0);
  }

private:
  static constexpr std::size_t kCellBytes = CellVideo::kCells * 2;
  static constexpr int kSerialChannel = 0;
  static constexpr int kKeyboardChannel = 1;

  void power_on() override {
    std::ranges::fill(ram_, std::uint8_t{0});
    video_.power_on();
    reset_line();
  }

  void reset_line() override {
    acknowledge_until_ = 0;
    coprocessor_clocks_ = 0;
    port_b_ = 0;
    port_c_ = 0xFF;
    keyboard_.reset();
    interrupts_.reset();
    timers_.reset();
    for (int channel = 0; channel < 3; ++channel) {
      timers_.gate(channel, true);
    }
    parallel_.reset();
    apply_port_b();
    serial_.reset();
    serial_.set_dcd(kSerialChannel, false);
    serial_.set_cts(kSerialChannel, false);
    serial_.set_dcd(kKeyboardChannel, true); // the printer isn't busy
    serial_.set_cts(kKeyboardChannel, false);
    sound_.reset(false);
    floppy_.reset();
    winchester_.reset();
    coprocessor_.reset();
    update_lines();
    unit_.reset();
  }

  // ---- ports ----
  // With no hard disk image in, the Xi's controller is left out too: its ROM would wait for the disk and never try the
  // floppy drive.
  [[nodiscard]] int read_port(int port) {
    if (connected_disk_ != nullptr && apricot::Winchester::decodes(port)) {
      return winchester_.read(port);
    }
    switch (port >> 3) {
    case 0x00: return interrupts_.read(port >> 1 & 1);
    case 0x08: return read_floppy(port >> 1 & 3);
    case 0x09: return parallel_.read(port >> 1 & 3);
    case 0x0B: return timers_.read(port >> 1 & 3);
    case 0x0C:
      // A locked read is this board's interrupt acknowledge to the SIO, which has no other way to ask for one.
      if (unit_.locked()) {
        return serial_.acknowledge();
      }
      return serial_.read(port >> 2 & 1, (port & 2) != 0);
    case 0x0D: return (port & 2) != 0 ? video_.read_data() : std::uint8_t{0xFF};
    default: return 0xFF;
    }
  }

  void write_port(int port, std::uint8_t value) {
    if (connected_disk_ != nullptr && apricot::Winchester::decodes(port)) {
      winchester_.write(port, value);
      return;
    }
    switch (port >> 3) {
    case 0x00: interrupts_.write(port >> 1 & 1, value); break;
    case 0x08: write_floppy(port >> 1 & 3, value); break;
    case 0x09: parallel_.write(port >> 1 & 3, value); break;
    case 0x0A: sound_.write_byte(value); break;
    case 0x0B: timers_.write(port >> 1 & 3, value); break;
    case 0x0C: serial_.write(port >> 2 & 1, (port & 2) != 0, value); break;
    case 0x0D:
      if ((port & 2) != 0) {
        video_.write_data(value);
      } else {
        video_.write_index(value);
      }
      break;
    case 0x0E: coprocessor_.attention(port >> 1 & 1); break;
    default: break;
    }
  }

  [[nodiscard]] std::uint8_t read_floppy(int function) {
    switch (function) {
    case 0: return floppy_.read_status();
    case 1: return floppy_.read_track();
    case 2: return floppy_.read_sector();
    default: return floppy_.read_data();
    }
  }
  void write_floppy(int function, std::uint8_t value) {
    switch (function) {
    case 0:
      if (value >= 0x80 && (value & 0xF0) != 0xD0) {
        side_ = value >> 1 & 1; // the WD2797 gives the side from its command
        select_drive();
      }
      floppy_.write_command(value);
      break;
    case 1: floppy_.write_track(value); break;
    case 2: floppy_.write_sector(value); break;
    default: floppy_.write_data(value); break;
    }
  }

  // Port B: the drive, and how the display shows its memory.
  void apply_port_b() {
    constexpr int kCrtcRuns = 0x01;
    constexpr int kDisplayOff = 0x08;
    constexpr int kText = 0x10;
    video_.set_reset((port_b_ & kCrtcRuns) == 0);
    video_.set_shown((port_b_ & kDisplayOff) == 0);
    video_.set_text((port_b_ & kText) != 0);
    select_drive();
  }
  void select_drive() {
    constexpr int kNoDrive = 2;
    constexpr int kDeselect = 0x20;
    const int drive = (port_b_ & kDeselect) != 0 ? kNoDrive : port_b_ >> 6 & 1;
    floppy_.set_system(drive, side_, true);
  }

  void update_lines() {
    constexpr int kHardDiskInput = 2;
    constexpr int kFloppyInput = 4;
    constexpr int kSerialInput = 5;
    constexpr int kTimerInput = 6;
    interrupts_.set_request(kHardDiskInput, winchester_.interrupt());
    interrupts_.set_request(kFloppyInput, floppy_.int_request());
    interrupts_.set_request(kSerialInput, serial_.interrupt_request());
    interrupts_.set_request(kTimerInput, timers_.output(0));
    coprocessor_.set_request(0, floppy_.data_request());
    coprocessor_.set_terminate(0, floppy_.int_request());
    unit_.cpu().set_intr(interrupts_.interrupt());
  }

  // The disk in the slot, once it is another.
  void connect_hard_disk(bool restored) {
    devices::DiskImage* const disk = hard_disk_.disk();
    if (disk == connected_disk_) {
      return;
    }
    connected_disk_ = disk;
    if (restored) {
      winchester_.reattach(disk);
    } else {
      winchester_.attach(disk);
    }
  }

  // ---- clocks ----
  // The 8253's fast clock is 2 MHz, and its slow one, which is the keyboard line's as well, an eighth of that.
  void run_timers(std::int64_t now) {
    const std::int64_t before = timer_edges_;
    timer_edges_ = now * 2 / 5;
    const auto fast = static_cast<int>(timer_edges_ - before);
    if (fast == 0) {
      return;
    }
    const auto slow = static_cast<int>(timer_edges_ / 8 - before / 8);
    static_cast<void>(timers_.clock(0, slow));
    static_cast<void>(timers_.clock(1, fast));
    for (int pulses = timers_.clock(2, fast); pulses > 0; --pulses) {
      serial_.clock(kSerialChannel);
    }
    for (int pulses = slow; pulses > 0 && serial_.tx_busy(kKeyboardChannel); --pulses) {
      serial_.clock(kKeyboardChannel);
    }
  }

  // The SN76489 divides its 2 MHz by 16.
  void run_sound(std::int64_t now) {
    constexpr int kSoundClocks = 40;
    while ((sound_ticks_ + 1) * kSoundClocks <= now) {
      ++sound_ticks_;
      const std::int64_t behind = now - sound_ticks_ * kSoundClocks;
      const std::int64_t time = std::clamp<std::int64_t>(frame_cycle_ - behind, 0, frame_cycles_ - 1);
      sound_.tick(false, 0, synth_, static_cast<std::uint32_t>(time));
    }
  }

  void run_keyboard(std::int64_t now) {
    constexpr std::int64_t kCrystalHz = 32'768;
    constexpr std::int64_t kCharacterClocks = kClockHz / 780; // ten bits at 7800 baud
    keyboard_.run_clock_to(now / kClockHz * kCrystalHz + now % kClockHz * kCrystalHz / kClockHz);
    if (keyboard_.waiting() && now >= key_time_) {
      key_time_ = now + kCharacterClocks;
      polled_ = true;
      serial_.receive(kKeyboardChannel, keyboard_.take());
    }
  }

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"apricot"}; }
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }

  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> rom_;

  CellVideo video_;
  apricot::Keyboard keyboard_;
  devices::I8259 interrupts_;
  devices::I8253 timers_;
  devices::Ppi8255<Apricot> parallel_{*this};
  devices::Z80Dart serial_;
  devices::Sn76489 sound_;
  devices::I8089<Apricot> coprocessor_{*this};
  int coprocessor_clocks_ = 0; // left of what it is doing

  const bool has_hard_disk_;
  SlotBay media_;
  std::array<PcDriveSlot, 2> drives_;
  PcDriveReports reports_;
  devices::Wd1793 floppy_;
  HardDiskSlot hard_disk_{{"hard_disk", "Hard Disk", HardDiskSlot::extensions()}};
  devices::DiskImage* connected_disk_ = nullptr;
  apricot::Winchester winchester_;
  int side_ = 0;
  std::int64_t floppy_time_ = 0;

  std::uint8_t port_b_ = 0;
  std::uint8_t port_c_ = 0xFF;
  std::uint8_t printer_data_ = 0;
  std::vector<std::uint8_t> printed_;
  std::int64_t acknowledge_until_ = 0;

  std::int64_t timer_edges_ = 0;
  std::int64_t sound_ticks_ = 0;
  std::int64_t key_time_ = 0;

  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain video_domain_{"Video RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
  I8086Unit<Apricot> unit_;
};

class ApricotFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "ACT ");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "apricot",
        "",
        "Apricot PC",
        "Apricot PC",
        "Dirk Best, Vitrine contributors",
        "British business computers with an 8086 and MS-DOS, an 800 x 400 display, 3.5-inch disks and a keyboard with "
        "its own small display. They are not compatible with the IBM PC.",
        "ACT",
        1983};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view model) const override { return model == "portable"; }
  [[nodiscard]] emu::LcdDots lcd_dots(std::string_view model) const override {
    return flat_screen(model) ? emu::LcdDots::Light : emu::LcdDots::None;
  }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"pc", "Intel 8086, 5 MHz; Intel 8089", "HD6845S, 800x400 in one colour", "TI SN76489",
         "256K to 768K, 4K video", "3.5\" floppy disk (WD2797)"},
        {"xi", "Intel 8086, 5 MHz; Intel 8089", "HD6845S, 800x400 in one colour", "TI SN76489",
         "256K to 768K, 4K video", "3.5\" floppy disk (WD2797), hard disk (WD1010)"},
        {"f1", "Intel 8086, 4.67 MHz", "16 colours: 640x256 in 4, 320x256 in 16", "One tone, from the Z80 SIO",
         "256K to 768K", "3.5\" floppy disk (WD2797)"},
        {"f2", "Intel 8086, 4.67 MHz", "16 colours: 640x256 in 4, 320x256 in 16", "One tone, from the Z80 SIO",
         "256K to 768K", "Two 3.5\" floppy disks (WD2797)"},
        {"portable", "Intel 8086, 5 MHz", "Liquid crystal, 640x200", "TI SN76489", "256K to 768K, 16K video",
         "3.5\" floppy disk (WD2797)"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model",
                      "The Apricot PC of 1983, the Xi of 1984 with its hard disk, the F1 and F2 of 1984 with their colours and "
                      "one or two floppy disks, or the Portable of 1984 with its flat display.",
                      "pc",
                      {{"pc", "Apricot PC"},
                       {"xi", "Apricot Xi"},
                       {"f1", "Apricot F1"},
                       {"f2", "Apricot F2"},
                       {"portable", "Apricot Portable"}});
      std::vector<SettingOption> versions;
      for (const RomVersion& version : kVersions) {
        versions.push_back({version.id, version.label});
      }
      schema.add_enum("rom", "ROM", "The version of the PC's and Xi's ROMs.",
                      kVersions.front().id, std::move(versions));
      schema.add_enum("memory", "RAM", "256K is on the main board; the rest is on expansion cards.", "256",
                      {{"256", "256K"}, {"384", "384K"}, {"512", "512K"}, {"640", "640K"}, {"768", "768K"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Volume", "The machine's loudspeaker.", 75, 0, 100);
      schema.add_enum("monitor", "Monitor", "The colour of the PC's and Xi's phosphor.", "green",
                      {{"green", "Green"}, {"amber", "Amber"}, {"white", "White"}});
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const RomVersion& version : kVersions) {
        for (std::size_t half = 0; half < version.firmware.size(); ++half) {
          const std::string description =
              std::string("Apricot PC: ROM ") + version.label + (half == 0 ? ", low bytes" : ", high bytes");
          list.push_back({version.firmware[half],
                          description,
                          &version == &kVersions.front(),
                          {{version.sha1[half], kRomBytes / 2, description}}});
        }
      }
      for (std::size_t half = 0; half < apricot::kF1Firmware.size(); ++half) {
        const std::string description =
            std::string("Apricot F1 and F2: ROM 1.6 (November 1984)") + (half == 0 ? ", low bytes" : ", high bytes");
        list.push_back({apricot::kF1Firmware[half],
                        description,
                        false,
                        {{apricot::kF1Sha1[half], apricot::kF1RomBytes / 2, description}}});
      }
      for (std::size_t half = 0; half < apricot::kPortableFirmware.size(); ++half) {
        const std::string description =
            std::string("Apricot Portable: ROM 3.1 (September 1985)") + (half == 0 ? ", low bytes" : ", high bytes");
        list.push_back({apricot::kPortableFirmware[half],
                        description,
                        false,
                        {{apricot::kPortableSha1[half], apricot::kPortableRomBytes / 2, description}}});
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = apricot::Keyboard::bindings();
    bindings.merge(apricot::F1Keyboard::bindings());
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    const std::string model = params.sync_settings.get_string("model");
    if (model == "f1" || model == "f2") {
      return apricot::make_f1(params);
    }
    if (model == "portable") {
      return apricot::make_portable(params);
    }
    return std::make_unique<Apricot>(params);
  }
};

} // namespace

const emu::CoreFactory& apricot_factory() {
  static const ApricotFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
