// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Dirk Best
// Derived from: MAME @ db241df3f0 src/mame/act/apricotp.cpp (the ports, the video latch and the interrupts)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The Apricot Portable (1984): an 8086 at 5 MHz with a liquid crystal display of 640 by 200 dots, one disk drive and
// the F series' keyboard without a wire. All ports are even:
//
//   00  WD2797: floppy disk              2E  the display's latch, and the lights
//   08  8253: the tick, the serial line  30  eight lines, by address
//   10  the voice processor              40  8237A: DMA, on the bus's upper half
//   18  Z80 SIO                          60  the DMA's pages
//   20  printer, status, SN76489         68  8259: interrupts
//   28  contrast; 2A the palette         6C  6845
//
// What MAME doesn't have, the wiring of the display's memory first of all, was read from the machine's ROM, version
// 3.1. See docs/apricot.md.

#include "cores/apricot/portable.h"

#include "cores/apricot/f1_keyboard.h"
#include "cores/shared/i8086_unit.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/pc_drives.h"
#include "cores/shared/slot_bay.h"
#include "devices/io/i8237/i8237.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/i8259/i8259.h"
#include "devices/io/z80dart/z80dart.h"
#include "devices/sound/sn76489/sn76489.h"
#include "devices/storage/floppy/controllers/wd1793/wd1793.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace vitrine::cores::apricot {
namespace {

using namespace vitrine::emu;

constexpr int kClockHz = 5'000'000;
constexpr int kFrameClocks = kClockHz / 50;
constexpr int kWidth = 640;
constexpr int kHeight = 200;
constexpr std::size_t kKilobyte = 1024;

constexpr std::uint32_t kPictureStart = 0xE8000;
constexpr std::uint32_t kPictureEnd = 0xF0000;
constexpr std::uint32_t kRomStart = 0xF8000;

constexpr int kSerialChannel = 0;
constexpr int kKeyboardChannel = 1;
constexpr int kFloppyChannel = 1; // of the DMA

std::vector<std::uint8_t> load_rom(const CoreCreateParams& params) {
  std::vector<std::uint8_t> rom(kPortableRomBytes);
  for (std::size_t half = 0; half < kPortableFirmware.size(); ++half) {
    const auto data = params.firmware ? params.firmware(kPortableFirmware[half]) : std::nullopt;
    if (!data || data->size() != kPortableRomBytes / 2) {
      throw std::runtime_error(std::string("The Apricot Portable needs its firmware (") + kPortableFirmware[half] +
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

// The voice processor, an HD63B01 whose ROM has never been read. Only what the machine's own test needs is here: it
// takes a command of two bytes and answers with four.
class VoiceProcessor {
public:
  void reset(std::int64_t now) {
    commands_ = 0;
    answers_ = 0;
    answered_ = false;
    taken_ = false;
    taken_at_ = now + kClocksToTake;
  }
  void run_to(std::int64_t now) {
    if (taken_at_ == 0 || now < taken_at_) {
      return;
    }
    taken_at_ = 0;
    taken_ = true;
    if (commands_ == 2) {
      commands_ = 0;
      answers_ = kAnswer.size();
      answered_ = true;
    }
  }
  void write(std::int64_t now) {
    ++commands_;
    taken_at_ = now + kClocksToTake;
  }
  [[nodiscard]] std::uint8_t read() const {
    return answers_ > 0 ? kAnswer[kAnswer.size() - answers_] : std::uint8_t{0};
  }
  void acknowledge() { // of an answer's byte
    if (answered_) {
      --answers_;
      answered_ = answers_ > 0;
    }
  }
  void clear_taken() { taken_ = false; }
  [[nodiscard]] bool taken() const { return taken_; }
  [[nodiscard]] bool interrupt() const { return answered_; }

  void sync_state(StateArchive& archive) {
    archive.sync("commands", commands_);
    archive.sync("answers", answers_);
    archive.sync("answered", answered_);
    archive.sync("taken", taken_);
    archive.sync("taken_at", taken_at_);
  }

private:
  static constexpr std::int64_t kClocksToTake = 250; // the real time isn't known
  static constexpr std::array<std::uint8_t, 4> kAnswer = {0x0A, 0x02, 0x00, 0x00};

  std::uint8_t commands_ = 0;
  std::uint8_t answers_ = 0; // left to give
  bool answered_ = false;
  bool taken_ = false;
  std::int64_t taken_at_ = 0; // 0: nothing to take
};

class ApricotPortable final : public MachineBase, private OnScreenKeyboard, private Printer {
public:
  explicit ApricotPortable(const CoreCreateParams& params)
      : MachineBase("Apricot Portable Controller", kClockHz, kFrameClocks), ram_(ram_bytes(params)),
        rom_(load_rom(params)), dots_(kPictureEnd - kPictureStart), keyboard_(controller_),
        drive_({"drive_a", "Drive A", PcDriveSlot::extensions()}, devices::FloppyDriveProfile::kFloppy35, "3.5inch",
               kClockHz),
        unit_(*this) {
    add_power_buttons();
    floppy_.drives[0] = &drive_.drive();
    reports_.attach(drive_);
    media_.attach(drive_);
    floppy_.paced_reads = true;
    floppy_.configure_timing(kClockHz);
    floppy_.set_rates(true, false);

    ram_domain_.rebind(ram_);
    video_domain_.rebind(dots_);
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
    picture_.assign(static_cast<std::size_t>(kWidth * kHeight), kPaper);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    printed_.clear();
    begin_frame(input);
    keyboard_.sample(input);
    unit_.run(clock_ - frame_cycle_ + frame_cycles_);
    run_to(unit_.now());
    draw_picture();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    constexpr int kVirtualWidth = 640;
    constexpr int kVirtualHeight = 320; // a panel twice as wide as it is high
    return {picture_.data(), kWidth, kHeight, kWidth, kVirtualWidth, kVirtualHeight};
  }

  void put_settings(const SettingsValues& settings) override {
    sound_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("apricot_portable", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("dots", std::span(dots_));
      archive.sync_array("lines", std::span(lines_));
      archive.sync_array("pages", std::span(pages_));
      archive.sync("display", display_);
      archive.sync("contrast", contrast_);
      archive.sync("crtc_index", crtc_index_);
      archive.sync_array("crtc", std::span(crtc_));
      archive.sync("printer_data", printer_data_);
      archive.sync("printed_out", printed_out_);
      archive.sync("printer_done_at", printer_done_at_);
      archive.sync("disk_changed", disk_changed_);
      archive.sync("disk_present", disk_present_);
      archive.sync("side", side_);
      archive.sync("floppy_time", floppy_time_);
      archive.sync("timer_edges", timer_edges_);
      archive.sync("sound_ticks", sound_ticks_);
      archive.sync("key_time", key_time_);
      archive.sync("dma_clock", dma_clock_);
      voice_.sync_state(archive);
      keyboard_.sync_state(archive);
      interrupts_.sync_state(archive);
      timers_.sync_state(archive);
      serial_.sync_state(archive);
      dma_.sync_state(archive);
      sound_.sync_state(archive);
      drive_.sync_state(archive);
      floppy_.sync_state(archive);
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
  // The display's memory is on the lower half of the bus alone.
  [[nodiscard]] static bool shows(std::uint32_t address) {
    return address >= kPictureStart && address < kPictureEnd && (address & 1) == 0;
  }
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    if (address < ram_.size()) {
      return ram_[address];
    }
    if (address >= kRomStart) {
      return rom_[address % kPortableRomBytes];
    }
    return shows(address) ? dots_[address - kPictureStart] : std::uint8_t{0xFF};
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    if (address < ram_.size()) {
      ram_[address] = value;
    } else if (shows(address)) {
      dots_[address - kPictureStart] = value;
    }
  }
  [[nodiscard]] static int memory_wait(std::uint32_t) { return 0; }
  [[nodiscard]] static int io_wait(std::uint16_t) { return 0; }

  std::uint16_t read_io(std::uint16_t port, bool word) {
    int value = 0xFFFF;
    if (is_dma(port)) {
      const int data = dma_.read(port >> 1 & 0x0F);
      value = (port & 1) != 0 ? data : data << 8 | 0xFF;
    } else if ((port & 1) == 0) {
      value = read_port(port) | 0xFF00;
    }
    update_lines();
    return static_cast<std::uint16_t>(word ? value : value & 0xFF);
  }
  void write_io(std::uint16_t port, std::uint16_t value, bool word) {
    const auto low = static_cast<std::uint8_t>(value & 0xFF);
    const auto high = static_cast<std::uint8_t>(value >> 8);
    if (is_dma(port)) {
      // The ROM uses byte writes only where the value doesn't matter.
      const bool odd = (port & 1) != 0;
      dma_.write(port >> 1 & 0x0F, odd ? low : word ? high : std::uint8_t{0});
    } else if (port == kDisplayPort) {
      display_ = word ? value : static_cast<std::uint16_t>((display_ & 0xFF00) | low);
    } else if ((port & 1) == 0) {
      write_port(port, low);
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
    run_timers(now);
    run_sound(now);
    voice_.run_to(now);
    drive_.run_to(now);
    const bool present = drive_.drive().disk != nullptr;
    if (present != disk_present_) {
      disk_present_ = present;
      disk_changed_ = true;
    }
    drive_.drive().motor_on = present;
    floppy_.clock(static_cast<int>(now - floppy_time_));
    floppy_time_ = now;
    run_keyboard(now);
    if (printer_done_at_ != 0 && now >= printer_done_at_) {
      printer_done_at_ = 0;
      printed_out_ = true;
    }
    update_lines();
  }

  [[nodiscard]] std::int64_t next_event() const {
    constexpr std::int64_t kSlice = 32; // clocks: 6.4 us
    return clock_ + kSlice;
  }

  // The DMA controller, at half the processor's clock, takes the bus from it.
  bool clock_bus_master(bool granted) {
    dma_clock_ = !dma_clock_;
    if (dma_clock_ && dma_.active()) {
      dma_.set_hlda(granted);
      dma_.clock(*this);
    }
    return dma_.hrq();
  }

  // ---- the DMA's bus (see I8237A) ----
  std::uint8_t dma_memory_read(int channel, std::uint16_t address) { return peek(dma_address(channel, address)); }
  void dma_memory_write(int channel, std::uint16_t address, std::uint8_t value) {
    poke(dma_address(channel, address), value);
  }
  std::uint8_t dma_device_read(int channel) {
    if (channel != kFloppyChannel) {
      return 0xFF;
    }
    run_to(unit_.now());
    const std::uint8_t value = floppy_.read_data();
    update_lines();
    return value;
  }
  void dma_device_write(int channel, std::uint8_t value) {
    if (channel == kFloppyChannel) {
      run_to(unit_.now());
      floppy_.write_data(value);
      update_lines();
    }
  }
  void dma_end(int) {}

private:
  static constexpr int kDisplayPort = 0x2E;
  static constexpr std::uint32_t kPaper = 0xFFB3BFA0;
  static constexpr std::uint32_t kDark = 0xFF243048;

  // The eight lines by their addresses.
  enum Line : std::uint8_t { kDriveA, kHeadLoad, kChangeSeen = 4, kStrobe, kLineCount = 8 };

  void power_on() override {
    std::ranges::fill(ram_, std::uint8_t{0});
    std::ranges::fill(dots_, std::uint8_t{0});
    contrast_ = 0;
    disk_changed_ = true;
    keyboard_.power_on();
    reset_line();
  }

  void reset_line() override {
    lines_.fill(0);
    pages_.fill(0);
    display_ = 0;
    crtc_index_ = 0;
    crtc_.fill(0);
    printed_out_ = false;
    printer_done_at_ = 0;
    side_ = 0;
    dma_clock_ = false;
    voice_.reset(clock_);
    interrupts_.reset();
    timers_.reset();
    for (int channel = 0; channel < 3; ++channel) {
      timers_.gate(channel, true);
    }
    serial_.reset();
    serial_.set_dcd(kSerialChannel, false);
    serial_.set_cts(kSerialChannel, false);
    dma_.reset();
    sound_.reset(false);
    floppy_.reset();
    select_drive();
    update_lines();
    unit_.reset();
  }

  // ---- ports ----
  [[nodiscard]] static bool is_dma(int port) { return port >= 0x40 && port < 0x60; }

  [[nodiscard]] int read_port(int port) {
    const int function = port >> 1 & 3;
    switch (port >> 3) {
    case 0x00:
      switch (function) {
      case 0: return floppy_.read_status();
      case 1: return floppy_.read_track();
      case 2: return floppy_.read_sector();
      default: return floppy_.read_data();
      }
    case 0x01: return timers_.read(function);
    case 0x02: return read_voice(function);
    case 0x03: return serial_.read(function >> 1, (function & 1) != 0);
    case 0x04: return function == 2 ? status() : 0xFF;
    case 0x0D:
      if (function < 2) {
        return interrupts_.read(function);
      }
      return function == 3 ? crtc_[crtc_index_] : std::uint8_t{0xFF};
    default: return 0xFF;
    }
  }

  void write_port(int port, std::uint8_t value) {
    const int function = port >> 1 & 3;
    switch (port >> 3) {
    case 0x00: write_floppy(function, value); break;
    case 0x01: timers_.write(function, value); break;
    case 0x02:
      if (function == 0) {
        voice_.write(clock_);
      }
      break;
    case 0x03: serial_.write(function >> 1, (function & 1) != 0, value); break;
    case 0x04:
      if (function == 0) {
        printer_data_ = value;
      } else if (function == 1) {
        printed_out_ = false;
      } else if (function == 3) {
        sound_.write_byte(value);
      }
      break;
    case 0x05:
      if (function == 0) {
        contrast_ = value;
      }
      break;
    case 0x06:
    case 0x07: write_line(port >> 1 & 7, (value & 1) != 0); break;
    case 0x0C: pages_[static_cast<std::size_t>(function)] = value & 0x0F; break;
    case 0x0D: write_controllers(function, value); break;
    default: break;
    }
  }

  void write_controllers(int function, std::uint8_t value) {
    if (function < 2) {
      interrupts_.write(function, value);
    } else if (function == 2) {
      crtc_index_ = value % kCrtcRegisters;
    } else {
      crtc_[crtc_index_] = value;
    }
  }

  [[nodiscard]] std::uint8_t read_voice(int function) {
    switch (function) {
    case 0: return voice_.read();
    case 1: voice_.acknowledge(); break;
    case 2: voice_.reset(clock_); break;
    default: voice_.clear_taken(); break;
    }
    return 0xFF;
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

  // The printer (it is there and nothing is wrong with it), the voice processor, the disk and how much memory there is.
  [[nodiscard]] int status() const {
    constexpr int kBusy = 0x01;
    constexpr int kSelected = 0x02;
    constexpr int kNoFault = 0x04;
    constexpr int kVoiceTook = 0x10;
    constexpr int kSameDisk = 0x20;
    constexpr int kHalfMegabyte = 0x40;
    constexpr int kMore = 0x80;
    const int memory = ram_.size() > 512 * kKilobyte ? kMore : ram_.size() == 512 * kKilobyte ? kHalfMegabyte : 0;
    return (printer_done_at_ != 0 ? kBusy : 0) | kSelected | kNoFault | (voice_.taken() ? kVoiceTook : 0) |
           (disk_changed_ ? 0 : kSameDisk) | memory;
  }

  void write_line(int line, bool high) {
    constexpr int kPrinterClocks = 500; // 0.1 ms
    const auto index = static_cast<std::size_t>(line);
    if (line == kStrobe && high && lines_[index] == 0) {
      printed_.push_back(printer_data_);
      printer_done_at_ = clock_ + kPrinterClocks;
    }
    if (line == kChangeSeen && high) {
      disk_changed_ = false;
    }
    lines_[index] = high ? 1 : 0;
    if (line == kDriveA) {
      select_drive();
    }
  }

  void select_drive() { floppy_.set_system(lines_[kDriveA] != 0 ? 0 : 1, side_, true); }

  [[nodiscard]] std::uint32_t dma_address(int channel, std::uint16_t address) const {
    // The ROM writes the floppy disk's page to the third latch, so the first two channels' acknowledge lines, which are
    // low when active, seem to be what chooses one. Nothing here uses the other channels.
    const std::size_t latch = channel == kFloppyChannel ? 2 : channel == 0 ? 1 : 3;
    return static_cast<std::uint32_t>(pages_[latch]) << 16 | address;
  }

  void update_lines() {
    constexpr int kTimerInput = 0;
    constexpr int kFloppyInput = 1;
    constexpr int kVoiceInput = 2;
    constexpr int kSerialInput = 4;
    constexpr int kPrinterInput = 6;
    interrupts_.set_request(kTimerInput, timers_.output(0));
    interrupts_.set_request(kFloppyInput, floppy_.int_request());
    interrupts_.set_request(kVoiceInput, voice_.interrupt());
    interrupts_.set_request(kSerialInput, serial_.interrupt_request());
    interrupts_.set_request(kPrinterInput, printed_out_);
    unit_.cpu().set_intr(interrupts_.interrupt());
    dma_.set_dreq(kFloppyChannel, !floppy_.data_request()); // the ROM sets the controller for lines that are low
  }

  // ---- clocks ----
  void run_timers(std::int64_t now) {
    const std::int64_t before = timer_edges_;
    timer_edges_ = now * 2 / 5; // 2 MHz
    const auto edges = static_cast<int>(timer_edges_ - before);
    if (edges == 0) {
      return;
    }
    static_cast<void>(timers_.clock(0, edges));
    static_cast<void>(timers_.clock(1, edges));
    for (int pulses = timers_.clock(2, edges); pulses > 0; --pulses) {
      serial_.clock(kSerialChannel);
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
    constexpr std::int64_t kCharacterClocks = std::int64_t{kClockHz} * 8 * 260 / 1'000'000; // bits of 260 us
    keyboard_.run_clock_to(now / kClockHz * kCrystalHz + now % kClockHz * kCrystalHz / kClockHz);
    if (keyboard_.waiting() && now >= key_time_) {
      key_time_ = now + kCharacterClocks;
      polled_ = true;
      serial_.receive(kKeyboardChannel, keyboard_.take());
    }
  }

  // ---- the display ----
  // Every second byte is eight dots. The panel is slow, so it is drawn as it is at the frame's end.
  void draw_picture() {
    constexpr int kPanelOn = 0x08;
    constexpr int kLineBytes = 160;
    std::uint32_t* out = picture_.data();
    const bool on = (display_ & kPanelOn) != 0;
    for (int line = 0; line < kHeight; ++line) {
      for (int column = 0; column < kLineBytes; column += 2) {
        const int data = on ? dots_[static_cast<std::size_t>(line * kLineBytes + column)] : 0;
        for (int bit = 7; bit >= 0; --bit) {
          *out++ = (data >> bit & 1) != 0 ? kDark : kPaper;
        }
      }
    }
  }

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"apricot"}; }
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }

  static constexpr int kCrtcRegisters = 18;

  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> dots_;
  std::vector<std::uint32_t> picture_;

  F1Keyboard keyboard_;
  VoiceProcessor voice_;
  devices::I8259 interrupts_;
  devices::I8253 timers_;
  devices::Z80Dart serial_;
  devices::I8237A<> dma_;
  devices::Sn76489 sound_;

  SlotBay media_;
  PcDriveSlot drive_;
  PcDriveReports reports_;
  devices::Wd1793 floppy_;
  int side_ = 0;
  std::int64_t floppy_time_ = 0;
  bool disk_changed_ = true;
  bool disk_present_ = false;

  std::array<std::uint8_t, kLineCount> lines_{};
  std::array<std::uint8_t, 4> pages_{};
  std::uint16_t display_ = 0;
  std::uint8_t contrast_ = 0;
  std::uint8_t crtc_index_ = 0;
  std::array<std::uint8_t, kCrtcRegisters> crtc_{};
  std::uint8_t printer_data_ = 0;
  std::vector<std::uint8_t> printed_;
  bool printed_out_ = false;          // the printer's interrupt
  std::int64_t printer_done_at_ = 0; // 0: it isn't busy

  std::int64_t timer_edges_ = 0;
  std::int64_t sound_ticks_ = 0;
  std::int64_t key_time_ = 0;
  bool dma_clock_ = false;

  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain video_domain_{"Video RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
  I8086Unit<ApricotPortable> unit_;
};

} // namespace

std::unique_ptr<emu::Core> make_portable(const emu::CoreCreateParams& params) {
  return std::make_unique<ApricotPortable>(params);
}

} // namespace vitrine::cores::apricot
