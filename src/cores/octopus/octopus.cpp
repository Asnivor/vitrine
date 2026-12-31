// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Barry Rodewald
// Derived from: MAME @ db241df3f0
//               src/mame/lsi/octopus.cpp (where the processors, chips and ports are, and the clock chip's lines)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The LSI Octopus of 1984: an 8088 for CP/M-86, Concurrent DOS and MS-DOS and a Z80 for CP/M's older programs, which
// have the one bus in turn. The ports, which only the 8088 has:
//
//   00  8237A: hard disk, memory refresh, and the other's requests     A0  Z80 SIO: two serial ports
//   10  8237A: floppy disk                                              B0  8259A, B4 another behind its input 7
//   20  switches; the Z80's NMI                                         C0  SCN2674, and the display's registers
//   28  gives the bus to the Z80                                        D0  FD1793: floppy disk
//   31  the hard disk's, 32 the floppy disk's, 33 the Z80's 64K         E0  the SIO's interrupt vector
//   50  8251A: keyboard, and what starts the speaker                    F0  parallel port
//   70  hard disk: a SASI bus                                           F8  8255A: clock, drives, sides
//   80  8253: the serial ports' rates, and the speaker's note
//
// See docs/octopus.md.

#include "cores/octopus/octopus.h"

#include "cores/octopus/keyboard.h"
#include "cores/octopus/video.h"
#include "cores/shared/i8086_unit.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/pc_drives.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/i8237/i8237.h"
#include "devices/io/i8251/i8251.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/i8259/i8259.h"
#include "devices/io/z80dart/z80dart.h"
#include "devices/rtc/mc146818/mc146818.h"
#include "devices/storage/floppy/controllers/wd1793/wd1793.h"
#include "devices/storage/scsi/xebec_s1410/xebec_s1410.h"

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

constexpr int kClockHz = 8'000'000; // the 8088's; the Z80 has 6 MHz
// A frame as the ROM sets the display: 350 lines of 102 characters of 9 dots, at 16 MHz.
constexpr int kFrameClocks = 350 * 459;
constexpr std::size_t kKilobyte = 1024;
constexpr std::size_t kRomBytes = 16 * kKilobyte;
constexpr const char* kRomId = "octopus.rom";
constexpr const char* kRomName = "LSI Octopus: system PROM 18B";

std::vector<std::uint8_t> load_rom(const CoreCreateParams& params) {
  auto data = params.firmware ? params.firmware(kRomId) : std::nullopt;
  if (!data || data->size() != kRomBytes) {
    throw std::runtime_error(std::string("The LSI Octopus needs its firmware (") + kRomId +
                             "): see the firmware manager.");
  }
  return *std::move(data);
}

std::size_t ram_bytes(const CoreCreateParams& params) {
  const std::string kilobytes = params.sync_settings.get_string("memory");
  for (const std::size_t size : {std::size_t{128}, std::size_t{512}, std::size_t{768}}) {
    if (kilobytes == std::to_string(size)) {
      return size * kKilobyte;
    }
  }
  return 256 * kKilobyte;
}

class Octopus final : public MachineBase, private OnScreenKeyboard, private Printer, private SaveRam {
public:
  explicit Octopus(const CoreCreateParams& params)
      : MachineBase("LSI Octopus Controller", kClockHz, kFrameClocks), ram_(ram_bytes(params)), rom_(load_rom(params)),
        switches_(switches(params)), keyboard_(controller_),
        slots_{drive_slot("drive_a", "Drive A", quad(params)), drive_slot("drive_b", "Drive B", quad(params))},
        has_hard_disk_(params.sync_settings.get_string("hard_disk") != "none"), z80_(Z80Link{this}), unit_(*this) {
    add_power_buttons();
    // The case has two places: a hard disk is in the second drive's.
    floppy_.drives[1] = &absent_;
    for (std::size_t index = 0; index < (has_hard_disk_ ? 1u : 2u); ++index) {
      floppy_.drives[index] = &slots_[index].drive();
      reports_.attach(slots_[index]);
      media_.attach(slots_[index]);
    }
    if (has_hard_disk_) {
      media_.attach(hard_disk_);
    }
    absent_.configure_timing(kClockHz);
    floppy_.drives[2] = &absent_;
    floppy_.drives[3] = &absent_;
    floppy_.paced_reads = true;
    floppy_.unread_address_ends = true;
    floppy_.configure_timing(kClockHz);

    ram_domain_.rebind(ram_);
    video_domain_.rebind(video_.memory());
    font_domain_.rebind(video_.font());
    rom_domain_.rebind(rom_);
    add_domain(ram_domain_);
    add_domain(unit_.bus_domain());
    add_domain(video_domain_);
    add_domain(font_domain_);
    add_domain(rom_domain_);
    offer_debugger(unit_);
    offer<MediaBay>(media_);
    offer<DriveActivity>(reports_);
    offer<DiskInfo>(reports_);
    offer<DriveLight>(reports_);
    offer<OnScreenKeyboard>(*this);
    offer<Printer>(*this);
    offer<SaveRam>(*this);
    serial_.set_transmit_listener(&Octopus::serial_sent, this);
    put_settings(params.settings);
    start_clock_chip();
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    printed_.clear();
    begin_frame(input);
    if (keyboard_.sample(input)) {
      reset_line();
    }
    controller_card_.attach(has_hard_disk_ ? hard_disk_.disk() : nullptr);
    run_processors(clock_ - frame_cycle_ + frame_cycles_);
    run_to(unit_.now());
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return video_.view(); }

  void put_settings(const SettingsValues& settings) override {
    volume_ = static_cast<int>(settings.get_int("volume"));
    const std::string monitor = settings.get_string("monitor");
    video_.set_monitor(monitor == "green"   ? octopus::Video::Monitor::kGreen
                       : monitor == "amber" ? octopus::Video::Monitor::kAmber
                       : monitor == "white" ? octopus::Video::Monitor::kWhite
                                            : octopus::Video::Monitor::kColour);
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("octopus", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("z80_runs", z80_runs_);
      archive.sync("z80_has_bus", z80_has_bus_);
      archive.sync("z80_owed", z80_owed_);
      archive.sync("hard_bank", hard_bank_);
      archive.sync("floppy_bank", floppy_bank_);
      archive.sync("z80_bank", z80_bank_);
      archive.sync("dma_phase", dma_phase_);
      archive.sync("refresh_wanted", refresh_wanted_);
      archive.sync("refresh_at", refresh_at_);
      archive.sync("port_a", port_a_);
      archive.sync("port_a_input", port_a_input_);
      archive.sync("port_b", port_b_);
      archive.sync("port_c", port_c_);
      archive.sync("floppy_time", floppy_time_);
      archive.sync("timer_clocks", timer_clocks_);
      archive.sync("clock_chip_time", clock_chip_time_);
      archive.sync("key_at", key_at_);
      archive.sync("beep_until", beep_until_);
      archive.sync("strobe", strobe_);
      archive.sync("printer_done_at", printer_done_at_);
      archive.sync("printer_data", printer_data_);
      archive.sync("sound_level", sound_level_);
      video_.sync_state(archive);
      keyboard_.sync_state(archive);
      master_dma_.sync_state(archive);
      archive.section("floppy_dma", 1, [&] { floppy_dma_.sync_state(archive); });
      interrupts_.sync_state(archive);
      archive.section("second_pic", 1, [&] { more_interrupts_.sync_state(archive); });
      timers_.sync_state(archive);
      serial_.sync_state(archive);
      keyboard_port_.sync_state(archive);
      clock_chip_.sync_state(archive);
      for (PcDriveSlot& slot : slots_) {
        slot.sync_state(archive);
      }
      absent_.sync_state(archive);
      floppy_.sync_state(archive);
      if (has_hard_disk_) {
        hard_disk_.sync_state(archive);
        controller_card_.sync_state(archive);
      }
      z80_.sync_state(archive);
      unit_.sync_state(archive);
    });
  }

  // ---- the 8088's board (see I8086Unit) ----
  std::uint16_t read_memory(std::uint32_t address, bool) const { return peek(address); }
  void write_memory(std::uint32_t address, std::uint16_t value, bool) {
    poke(address, static_cast<std::uint8_t>(value & 0xFF));
  }
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    if (address < ram_.size()) {
      return ram_[address];
    }
    if (address >= kRomStart) {
      return rom_[address - kRomStart];
    }
    return address - kFontStart < octopus::Video::kFontBytes ? video_.font()[address - kFontStart] : std::uint8_t{0xFF};
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    if (address < ram_.size()) {
      ram_[address] = value;
    } else if (address - kFontStart < octopus::Video::kFontBytes) {
      video_.font()[address - kFontStart] = value;
    }
  }
  [[nodiscard]] static int memory_wait(std::uint32_t) { return 0; }
  // The manual says up to six, and that the vector's port has them; the others' are assumed.
  [[nodiscard]] static int io_wait(std::uint16_t port) { return (port & 0x3F0) == 0xE0 ? 6 : 2; }
  std::uint16_t read_io(std::uint16_t port, bool) {
    const std::uint8_t value = read_port(port & 0x3FF);
    update_lines();
    return value;
  }
  void write_io(std::uint16_t port, std::uint16_t value, bool) {
    write_port(port & 0x3FF, static_cast<std::uint8_t>(value & 0xFF));
    update_lines();
  }
  std::uint8_t acknowledge_interrupt() {
    std::uint8_t value = interrupts_.inta();
    if (interrupts_.cascade() == kSecondPic) {
      value = more_interrupts_.inta();
    }
    update_lines();
    return value;
  }

  // The two 8237As have 4 MHz. The second one asks through the first.
  bool clock_bus_master(bool granted) {
    dma_phase_ = !dma_phase_;
    if (dma_phase_) {
      return master_dma_.hrq();
    }
    master_dma_.set_dreq(kCascaded, floppy_dma_.hrq());
    master_dma_.set_hlda(granted || z80_has_bus_);
    if (master_dma_.active()) {
      MasterDmaBus bus{this};
      master_dma_.clock(bus);
    }
    using State = devices::I8237A<>::State;
    floppy_dma_.set_hlda(master_dma_.state() == State::kCascade && master_dma_.channel() == kCascaded);
    if (floppy_dma_.active()) {
      FloppyDmaBus bus{this};
      floppy_dma_.clock(bus);
    }
    return master_dma_.hrq();
  }

  void run_to(std::int64_t now) {
    if (now <= clock_) {
      return;
    }
    advance_clock(static_cast<int>(now - clock_));
    video_.run_to(now);
    run_refresh(now);
    run_timers(now);
    run_keyboard(now);
    run_drives(now);
    run_clock_chip(now);
    if (has_hard_disk_) {
      controller_card_.run_to(now);
    }
    if (printer_done_at_ != 0 && now >= printer_done_at_) {
      printer_done_at_ = 0;
    }
    run_sound();
    update_lines();
  }

  [[nodiscard]] std::int64_t next_event() const {
    constexpr std::int64_t kSlice = 64; // clocks: 8 us
    return std::min(clock_ + kSlice, video_.next_event());
  }

private:
  static constexpr std::uint32_t kRomStart = 0xFC000;
  static constexpr std::uint32_t kFontStart = 0xE4000;

  // The requests of the two 8237As and the two 8259As.
  static constexpr int kCascaded = 0;
  static constexpr int kHardDiskDma = 1;
  static constexpr int kRefreshDma = 2;
  static constexpr int kFloppyDma = 1;
  static constexpr int kSecondPic = 7;

  // Port B of the 8255A: the clock chip's lines, and the drives'.
  static constexpr std::uint8_t kClockWrite = 0x01;
  static constexpr std::uint8_t kClockRead = 0x02;
  static constexpr std::uint8_t kClockAddress = 0x04;
  static constexpr std::uint8_t kClockOff = 0x08;
  static constexpr std::uint8_t kDrive0 = 0x40;
  static constexpr std::uint8_t kDrive1 = 0x80;
  // And its port C.
  static constexpr std::uint8_t kSide = 0x04;

  struct MasterDmaBus {
    Octopus* board;
    std::uint8_t dma_memory_read(int channel, std::uint16_t address) const {
      return board->peek(board->dma_page(channel) | address);
    }
    void dma_memory_write(int channel, std::uint16_t address, std::uint8_t value) const {
      board->poke(board->dma_page(channel) | address, value);
    }
    std::uint8_t dma_device_read(int channel) const {
      return channel == kHardDiskDma ? board->read_hard_disk_data() : std::uint8_t{0xFF};
    }
    void dma_device_write(int channel, std::uint8_t value) const {
      if (channel == kRefreshDma) {
        board->refresh_wanted_ = false;
        board->master_dma_.set_dreq(kRefreshDma, false);
      } else if (channel == kHardDiskDma) {
        board->write_hard_disk_data(value);
      }
    }
    void dma_end(int) const {}
  };
  struct FloppyDmaBus {
    Octopus* board;
    std::uint8_t dma_memory_read(int, std::uint16_t address) const {
      return board->peek(static_cast<std::uint32_t>(board->floppy_bank_ & 15) << 16 | address);
    }
    void dma_memory_write(int, std::uint16_t address, std::uint8_t value) const {
      board->poke(static_cast<std::uint32_t>(board->floppy_bank_ & 15) << 16 | address, value);
    }
    std::uint8_t dma_device_read(int) const {
      const std::uint8_t value = board->floppy_.read_data();
      board->update_floppy_lines();
      return value;
    }
    void dma_device_write(int, std::uint8_t value) const {
      board->floppy_.write_data(value);
      board->update_floppy_lines();
    }
    void dma_end(int) const {}
  };

  // The Z80 has memory but no ports: a use of one gives the bus back.
  struct Z80Link {
    Octopus* board;
    std::uint8_t FetchMemory(std::uint16_t address) const { return ReadMemory(address); }
    std::uint8_t ReadMemory(std::uint16_t address) const { return board->peek(board->z80_address(address)); }
    void WriteMemory(std::uint16_t address, std::uint8_t value) const {
      board->poke(board->z80_address(address), value);
    }
    std::uint8_t ReadHardware(std::uint16_t) const {
      board->z80_runs_ = false;
      return 0xFF;
    }
    void WriteHardware(std::uint16_t, std::uint8_t) const { board->z80_runs_ = false; }
    static std::uint8_t FetchDB() { return 0xFF; }
    static void OnExecFetch(std::uint16_t) {}
    static void IRQCallback() {}
    void NMICallback() const { board->z80_.SetNonMaskableInterrupt(false); }
    static void IRQACKCallback() {}
  };

  [[nodiscard]] static bool quad(const CoreCreateParams& params) {
    return params.sync_settings.get_string("drives") == "96tpi";
  }
  [[nodiscard]] static PcDriveSlot drive_slot(const char* id, const char* name, bool quad) {
    return {{id, name, PcDriveSlot::extensions()},
            quad ? devices::FloppyDriveProfile::kFloppy525 : devices::FloppyDriveProfile::kFloppy525Pc360,
            "5.25inch",
            kClockHz};
  }

  // Eight switches, of which the ROM reads all.
  [[nodiscard]] static std::uint8_t switches(const CoreCreateParams& params) {
    constexpr int kOneDrive = 0x01;
    constexpr int kTwoDrives = 0x02;
    constexpr int kQuadDrives = 0x04;
    constexpr int kColourMonitor = 0x80;
    const std::string disk = params.sync_settings.get_string("hard_disk");
    const int hard_disk = disk == "5" ? 1 : disk == "10" ? 2 : disk == "20" ? 4 : disk == "40" ? 6 : 0;
    return static_cast<std::uint8_t>((hard_disk != 0 ? kOneDrive : kTwoDrives) | (quad(params) ? kQuadDrives : 0) |
                                     hard_disk << 3 |
                                     (params.sync_settings.get_string("display") != "mono" ? kColourMonitor : 0));
  }

  void power_on() override {
    std::ranges::fill(ram_, std::uint8_t{0});
    std::ranges::fill(video_.memory(), std::uint8_t{0});
    std::ranges::fill(video_.font(), std::uint8_t{0});
    z80_.Reset();
    reset_line();
  }

  void reset_line() override {
    z80_runs_ = false;
    z80_has_bus_ = false;
    z80_owed_ = 0;
    hard_bank_ = floppy_bank_ = z80_bank_ = 0;
    refresh_wanted_ = false;
    port_a_ = 0;
    port_b_ = static_cast<std::uint8_t>(~(kDrive0 | kDrive1)); // inputs, which stay high; no drive is chosen
    port_c_ = 0;
    beep_until_ = 0;
    strobe_ = true;
    printer_done_at_ = 0;
    video_.reset();
    keyboard_.reset();
    master_dma_.reset();
    floppy_dma_.reset();
    interrupts_.reset();
    more_interrupts_.reset();
    timers_.reset();
    for (int channel = 0; channel < 3; ++channel) {
      timers_.gate(channel, true);
    }
    serial_.reset();
    serial_.set_cts(0, true); // a printer is on channel A, and is ready
    serial_.set_dcd(0, true);
    keyboard_port_.reset();
    floppy_.reset();
    controller_card_.reset();
    z80_.ResetLine();
    select_drive();
    update_lines();
    unit_.reset();
  }

  // ---- the processors ----
  void run_processors(std::int64_t until) {
    unit_.settle();
    while (unit_.now() < until) {
      if (z80_runs_) {
        step_z80();
      } else {
        unit_.cpu().step();
      }
    }
  }

  // One T state of the Z80, or the 8237As' use of the bus. An instruction that is under way when the 8088 gets the bus
  // back goes on when the Z80 has it again.
  void step_z80() {
    if (master_dma_.hrq()) {
      z80_has_bus_ = true; // to give away
      while (master_dma_.hrq()) {
        unit_.tick();
      }
      z80_has_bus_ = false;
    }
    constexpr int kZ80Clocks = 4; // thirds of the 8088's clocks
    z80_.ExecuteOne();
    for (z80_owed_ += kZ80Clocks; z80_owed_ >= 3; z80_owed_ -= 3) {
      unit_.tick();
    }
  }

  [[nodiscard]] std::uint32_t z80_address(std::uint16_t address) const {
    return static_cast<std::uint32_t>(z80_bank_ & 15) << 16 | address;
  }
  [[nodiscard]] std::uint32_t dma_page(int channel) const {
    return static_cast<std::uint32_t>((channel == kHardDiskDma ? hard_bank_ : z80_bank_) & 15) << 16;
  }

  // ---- ports ----
  [[nodiscard]] std::uint8_t read_port(int port) {
    switch (port & 0x3F0) {
    case 0x00:
      return master_dma_.read(port & 15);
    case 0x10:
      return floppy_dma_.read(port & 15);
    case 0x20:
      return port == 0x20 ? switches_ : port == 0x21 ? kPrinterSelected : std::uint8_t{0xFF};
    case 0x30:
      return port == 0x31 ? hard_bank_ : port == 0x32 ? floppy_bank_ : port == 0x33 ? z80_bank_ : std::uint8_t{0xFF};
    case 0x40:
      return port == 0x4F ? video_.read(15) : std::uint8_t{0xFF}; // where an older board has the display
    case 0x50:
      return read_keyboard_port(port);
    case 0x70:
      return port == 0x71 ? hard_disk_status() : port == 0x73 ? read_hard_disk_data() : std::uint8_t{0xFF};
    case 0x80:
      return timers_.read(port & 3);
    case 0xA0:
      return serial_.read(port >> 1 & 1, (port & 1) != 0);
    case 0xB0:
      return (port & 4) != 0 ? more_interrupts_.read(port & 1) : interrupts_.read(port & 1);
    case 0xC0:
      return video_.read(port & 15);
    case 0xD0:
      return read_floppy(port & 3);
    case 0xE0:
      return (port & 4) == 0 && serial_.interrupt_request() ? serial_.acknowledge() : std::uint8_t{0xFF};
    case 0xF0:
      return (port & 8) != 0 ? read_ppi(port & 3) : read_printer(port);
    default:
      return 0xFF;
    }
  }

  void write_port(int port, std::uint8_t value) {
    switch (port & 0x3F0) {
    case 0x00:
      master_dma_.write(port & 15, value);
      break;
    case 0x10:
      floppy_dma_.write(port & 15, value);
      break;
    case 0x20:
      if (port == 0x20) {
        z80_.SetNonMaskableInterrupt(true);
      } else if (port == 0x28) {
        z80_runs_ = true;
      }
      break;
    case 0x30:
      if (port == 0x31) {
        hard_bank_ = value;
      } else if (port == 0x32) {
        floppy_bank_ = value;
      } else if (port == 0x33) {
        z80_bank_ = value;
      }
      break;
    case 0x50:
      write_keyboard_port(port, value);
      break;
    case 0x70:
      write_hard_disk(port, value);
      break;
    case 0x80:
      timers_.write(port & 3, value);
      break;
    case 0xA0:
      serial_.write(port >> 1 & 1, (port & 1) != 0, value);
      break;
    case 0xB0:
      if ((port & 4) != 0) {
        more_interrupts_.write(port & 1, value);
      } else {
        interrupts_.write(port & 1, value);
      }
      break;
    case 0xC0:
      video_.write(port & 15, value);
      if ((port & 15) == 8) {
        select_drive();
      }
      break;
    case 0xD0:
      write_floppy(port & 3, value);
      break;
    case 0xF0:
      if ((port & 8) != 0) {
        write_ppi(port & 3, value);
      } else {
        write_printer(port, value);
      }
      break;
    default:
      break;
    }
  }

  void update_floppy_lines() {
    floppy_dma_.set_dreq(kFloppyDma, floppy_.data_request());
    interrupts_.set_request(5, floppy_.int_request());
  }

  void update_lines() {
    update_floppy_lines();
    more_interrupts_.set_request(0, video_.interrupt());
    more_interrupts_.set_request(2, clock_chip_.irq());
    more_interrupts_.set_request(4, keyboard_port_.receive_ready());
    more_interrupts_.set_request(6, printer_done_at_ == 0 && printer_data_ >= 0);
    interrupts_.set_request(1, serial_.interrupt_request());
    if (has_hard_disk_) {
      const bool data = controller_card_.request() && !controller_card_.command();
      master_dma_.set_dreq(kHardDiskDma, data);
      interrupts_.set_request(3, controller_card_.request() && controller_card_.command() && controller_card_.input());
    }
    interrupts_.set_request(kSecondPic, more_interrupts_.interrupt());
    const bool interrupt = interrupts_.interrupt();
    z80_runs_ = z80_runs_ && !interrupt;
    unit_.cpu().set_intr(interrupt);
  }

  void run_refresh(std::int64_t now) {
    constexpr std::int64_t kPeriod = kClockHz / 64'000; // 128 rows in 2 ms; the board's own circuit isn't in the manual
    if (now >= refresh_at_) {
      refresh_at_ = now - now % kPeriod + kPeriod;
      refresh_wanted_ = true;
      master_dma_.set_dreq(kRefreshDma, true);
    }
  }

  // ---- the keyboard's 8251A, two of whose lines are the speaker's ----
  std::uint8_t read_keyboard_port(int port) {
    polled_ = true;
    return (port & 1) != 0 ? keyboard_port_.status() : keyboard_port_.read_data();
  }

  void write_keyboard_port(int port, std::uint8_t value) {
    if ((port & 1) == 0) {
      keyboard_port_.write_data(value); // the lamps in Caps Lock and Shift Lock
      return;
    }
    constexpr std::int64_t kBeep = kClockHz / 10;
    const bool before = (keyboard_port_.command() & devices::I8251::kRequestToSend) != 0;
    keyboard_port_.write_control(value);
    if (!before && (keyboard_port_.command() & devices::I8251::kRequestToSend) != 0) {
      beep_until_ = clock_ + kBeep;
    }
  }

  void run_keyboard(std::int64_t now) {
    constexpr std::int64_t kCharacter = std::int64_t{kClockHz} * 10 / 9600;
    keyboard_port_.run_to(now * 48 / 5'000); // 1200 bits a second, times 64
    static_cast<void>(keyboard_port_.take_sent());
    if (now >= key_at_ && keyboard_.waiting()) {
      key_at_ = now + kCharacter;
      keyboard_port_.receive(keyboard_.take());
    }
  }

  // ---- clocks, the serial ports and the speaker ----
  void run_timers(std::int64_t now) {
    const std::int64_t before = timer_clocks_;
    timer_clocks_ = now * 192 / 625; // 2.4576 MHz
    const int clocks = static_cast<int>(timer_clocks_ - before);
    for (int channel = 0; channel < 2; ++channel) {
      for (int edges = timers_.clock(channel, clocks); edges > 0; --edges) {
        serial_.clock(channel);
      }
    }
    static_cast<void>(timers_.clock(2, clocks));
  }

  void run_sound() {
    constexpr int kLoudness = 6000;
    const bool on = (keyboard_port_.command() & devices::I8251::kDataTerminalReady) != 0 || clock_ < beep_until_;
    const int level = on && timers_.output(2) ? kLoudness * volume_ / 100 : 0;
    if (level != sound_level_) {
      synth_.add_delta(sound_time(), level - sound_level_, level - sound_level_);
      sound_level_ = level;
    }
  }

  // ---- the 8255A: the clock chip, whose bus it makes, and the drives ----
  std::uint8_t read_ppi(int port) const {
    switch (port) {
    case 0:
      return port_a_input_;
    case 1:
      return port_b_;
    case 2:
      return port_c_;
    default:
      return 0xFF;
    }
  }

  void write_ppi(int port, std::uint8_t value) {
    switch (port) {
    case 0:
      port_a_ = value;
      break;
    case 1:
      write_port_b(value);
      break;
    case 2:
      write_port_c(value);
      break;
    default:
      if ((value & 0x80) != 0) { // a mode: every output goes low
        port_a_ = 0;
        write_port_b(0);
        write_port_c(0);
      } else { // one line of port C
        const int line = 1 << (value >> 1 & 7);
        write_port_c(static_cast<std::uint8_t>((value & 1) != 0 ? port_c_ | line : port_c_ & ~line));
      }
      break;
    }
  }

  void write_port_c(std::uint8_t value) {
    port_c_ = value;
    select_drive();
  }

  void write_port_b(std::uint8_t value) {
    const std::uint8_t rising = value & static_cast<std::uint8_t>(~port_b_);
    const std::uint8_t falling = port_b_ & static_cast<std::uint8_t>(~value);
    if ((falling & kClockAddress) != 0) {
      clock_chip_.set_address(port_a_);
    }
    if ((port_b_ & kClockOff) == 0 && (rising & kClockWrite) != 0) {
      clock_chip_.write(port_a_);
    }
    if ((value & kClockOff) == 0 && (falling & kClockRead) != 0) {
      port_a_input_ = clock_chip_.read();
    }
    port_b_ = value;
    select_drive();
  }

  void run_clock_chip(std::int64_t now) {
    constexpr std::int64_t kMicrosecond = kClockHz / 1'000'000;
    const std::int64_t micros = (now - clock_chip_time_) / kMicrosecond;
    clock_chip_.advance(static_cast<int>(micros));
    clock_chip_time_ += micros * kMicrosecond;
  }

  // Set as the systems expect it: running from its 32 kHz crystal, in binary and 24 hours.
  void start_clock_chip() {
    clock_chip_.set_address(0x0A);
    clock_chip_.write(0x2B);
    clock_chip_.set_address(0x0B);
    clock_chip_.write(0x06);
    clock_chip_.set_time(5, 1, 1, 3, 9, 0, 0); // years from 1980
  }

  // ---- floppy disks ----
  std::uint8_t read_floppy(int port) {
    switch (port) {
    case 0:
      return floppy_.read_status();
    case 1:
      return floppy_.read_track();
    case 2:
      return floppy_.read_sector();
    default:
      return floppy_.read_data();
    }
  }
  void write_floppy(int port, std::uint8_t value) {
    switch (port) {
    case 0:
      floppy_.write_command(value);
      break;
    case 1:
      floppy_.write_track(value);
      break;
    case 2:
      floppy_.write_sector(value);
      break;
    default:
      floppy_.write_data(value);
      break;
    }
  }

  // A drive's motor turns for as long as the drive is chosen. The display's control register has two lines of these.
  void select_drive() {
    constexpr int kSingleDensity = 0x04;
    constexpr int kFastClock = 0x08;
    constexpr int kNoDrive = 3;
    const int drive = (port_b_ & kDrive0) != 0 ? 0 : (port_b_ & kDrive1) != 0 ? 1 : kNoDrive;
    floppy_.set_rates((video_.control() & kFastClock) != 0, false);
    floppy_.set_system(drive, (port_c_ & kSide) != 0 ? 1 : 0, (video_.control() & kSingleDensity) == 0);
    slots_[0].drive().motor_on = (port_b_ & kDrive0) != 0;
    slots_[1].drive().motor_on = (port_b_ & kDrive1) != 0;
    absent_.motor_on = false;
  }

  void run_drives(std::int64_t now) {
    for (PcDriveSlot& slot : slots_) {
      slot.run_to(now);
    }
    floppy_.clock(static_cast<int>(now - floppy_time_));
    floppy_time_ = now;
  }

  // ---- the hard disk's SASI bus ----
  [[nodiscard]] std::uint8_t hard_disk_status() const {
    if (!has_hard_disk_) {
      return 0xFF;
    }
    return static_cast<std::uint8_t>((controller_card_.busy() ? 0x01 : 0) | (controller_card_.input() ? 0x02 : 0) |
                                     (controller_card_.command() ? 0x04 : 0) | (controller_card_.message() ? 0x08 : 0) |
                                     (controller_card_.request() ? 0x10 : 0));
  }
  std::uint8_t read_hard_disk_data() {
    const std::uint8_t value = controller_card_.data();
    controller_card_.acknowledge(0, clock_);
    master_dma_.set_dreq(kHardDiskDma, false);
    return value;
  }
  void write_hard_disk_data(std::uint8_t value) {
    controller_card_.acknowledge(value, clock_);
    master_dma_.set_dreq(kHardDiskDma, false);
  }
  void write_hard_disk(int port, std::uint8_t value) {
    if (!has_hard_disk_) {
      return;
    }
    if (port == 0x71 && (value & 1) != 0) {
      controller_card_.select(clock_);
    } else if (port == 0x73) {
      write_hard_disk_data(value);
    }
  }

  // ---- the printer ----
  static constexpr std::uint8_t kPrinterSelected = 0x20; // of port 21; the other bits are the languages' switches
  std::uint8_t read_printer(int port) const {
    constexpr std::uint8_t kBusy = 0x80;
    return (port & 1) != 0 ? (printer_done_at_ != 0 ? kBusy : std::uint8_t{0}) : std::uint8_t{0xFF};
  }
  void write_printer(int port, std::uint8_t value) {
    constexpr std::uint8_t kStrobe = 0x01;
    constexpr std::int64_t kPrinting = kClockHz / 10'000; // 0.1 ms
    if ((port & 1) == 0) {
      printer_data_ = value;
      return;
    }
    const bool strobe = (value & kStrobe) != 0;
    if (strobe_ && !strobe && printer_data_ >= 0) {
      printed_.push_back(static_cast<std::uint8_t>(printer_data_));
      printer_done_at_ = clock_ + kPrinting;
    }
    strobe_ = strobe;
  }

  // ---- services ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"octopus"}; }
  static void serial_sent(void* context, int channel, std::uint8_t character) {
    if (channel == 0) {
      static_cast<Octopus*>(context)->printed_.push_back(character);
    }
  }
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }
  // The clock chip's 50 bytes, which its battery keeps.
  [[nodiscard]] std::string save_ram_name() const override { return "Octopus-clock"; }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override {
    const auto bytes = clock_chip_.ram();
    return {bytes.begin(), bytes.end()};
  }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    if (data.size() == devices::Mc146818::kRamSize) {
      clock_chip_.set_ram(data);
    }
  }

  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> rom_;
  std::uint8_t switches_;

  octopus::Video video_;
  octopus::Keyboard keyboard_;
  devices::I8237A<> master_dma_;
  devices::I8237A<> floppy_dma_;
  devices::I8259 interrupts_;
  devices::I8259 more_interrupts_{false};
  devices::I8253 timers_;
  devices::Z80Dart serial_; // an SIO, used for its asynchronous half
  devices::I8251 keyboard_port_;
  devices::Mc146818 clock_chip_;

  SlotBay media_;
  std::array<PcDriveSlot, 2> slots_;
  devices::FloppyDrive absent_{devices::FloppyDriveProfile::kFloppy525Pc360};
  PcDriveReports reports_;
  devices::Wd1793 floppy_;
  bool has_hard_disk_;
  HardDiskSlot hard_disk_{{"hard_disk", "Hard disk", HardDiskSlot::extensions()}};
  devices::XebecS1410 controller_card_{kClockHz, devices::XebecS1410::Sectors::k512};

  bool z80_runs_ = false;
  bool z80_has_bus_ = false; // and gives it to the 8237As
  int z80_owed_ = 0;         // thirds of a clock
  std::uint8_t hard_bank_ = 0;
  std::uint8_t floppy_bank_ = 0;
  std::uint8_t z80_bank_ = 0; // and the refresh's
  bool dma_phase_ = false;
  bool refresh_wanted_ = false;
  std::int64_t refresh_at_ = 0;
  std::uint8_t port_a_ = 0;
  std::uint8_t port_a_input_ = 0xFF;
  std::uint8_t port_b_ = 0;
  std::uint8_t port_c_ = 0;
  std::int64_t floppy_time_ = 0;
  std::int64_t timer_clocks_ = 0;
  std::int64_t clock_chip_time_ = 0;
  std::int64_t key_at_ = 0;
  std::int64_t beep_until_ = 0;
  bool strobe_ = true;
  int printer_data_ = -1;            // -1: nothing has been sent
  std::int64_t printer_done_at_ = 0; // 0: it isn't busy
  std::vector<std::uint8_t> printed_;
  int sound_level_ = 0;
  int volume_ = 100;

  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain video_domain_{"Video RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain font_domain_{"Font RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
  devices::Z80<Z80Link> z80_;
  I8086Unit<Octopus, false> unit_;
};

class OctopusFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "octopus",
        "",
        "LSI Octopus",
        "LSI Octopus",
        "Barry Rodewald, Vitrine contributors",
        "LSI Computers' business machine from Woking: an 8088 and a Z80 on one bus, so that Concurrent DOS and MS-DOS "
        "run beside the older CP/M programs, on a screen of 80 or 132 columns.",
        "LSI Computers",
        1984};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"octopus", "Intel 8088, 8 MHz, and Zilog Z80B, 6 MHz", "Signetics SCN2674, 80 or 132 columns in 8 colours",
         "Beeper (Intel 8253)", "128K to 768K",
         "Two 5.25\" floppy disk drives (400K or 800K), hard disk of up to 40M (Xebec S1410)"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The Octopus.", "octopus", {{"octopus", "LSI Octopus"}});
      schema.add_enum("memory", "RAM", "Up to 256K is on the main board; the rest is on option boards.", "256",
                      {{"128", "128K"}, {"256", "256K"}, {"512", "512K"}, {"768", "768K"}});
      schema.add_enum("drives", "Floppy disk drives",
                      "Both are double-sided. A disk of 48 tracks an inch needs its own drive.", "48tpi",
                      {{"48tpi", "400K (48 tracks an inch)"}, {"96tpi", "800K (96 tracks an inch)"}});
      schema.add_enum("hard_disk", "Hard disk",
                      "It takes the place of the second floppy disk drive. The systems on disk can format it.", "none",
                      {{"none", "None"}, {"5", "5M"}, {"10", "10M"}, {"20", "20M"}, {"40", "40M"}});
      schema.add_enum("display", "Monitor socket", "A switch tells the machine which monitor it has.", "colour",
                      {{"colour", "Colour monitor"}, {"mono", "Monochrome monitor"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Volume", "The beeper.", 75, 0, 100);
      schema.add_enum("monitor", "Monitor", "A colour one, or one that shows the colours as shades.", "colour",
                      {{"colour", "Colour"}, {"white", "White"}, {"green", "Green"}, {"amber", "Amber"}});
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {kRomId, kRomName, true, {{"41b8729c4c9074914fd4ea181c8b6d4805ee2b93", kRomBytes, kRomName}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return octopus::Keyboard::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Octopus>(params);
  }
};

} // namespace

const emu::CoreFactory& octopus_factory() {
  static const OctopusFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
