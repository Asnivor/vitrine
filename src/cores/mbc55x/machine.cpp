// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Phill Harvey-Smith
// Derived from: MAME @ db241df3f0
//               src/mame/sanyo/mbc55x.cpp and mbc55x_v.cpp (the memory, the ports, the planes, the game port)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The Sanyo MBC-550 family (1983): an 8088 whose picture is three planes of dots, one of them in its main memory, and
// which has no DMA. Its ports are at the even addresses, by the address lines A1 to A5:
//
//   00  8259                18  8255: the game port, the printer, the drives
//   08  WD1793              20  8253
//   10  the green plane's   30  HD46505 (a 6845)
//       place               38  8251: the keyboard, and the loudspeaker
//
// See docs/mbc55x.md.

#include "cores/mbc55x/machine.h"

#include "cores/mbc55x/keyboard.h"
#include "cores/shared/i8086_unit.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/parallel_printer.h"
#include "cores/shared/pc_drives.h"
#include "cores/shared/slot_bay.h"
#include "devices/io/i8251/i8251.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/i8259/i8259.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/storage/floppy/controllers/wd1793/wd1793.h"
#include "devices/video/crtc6845/crtc6845.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace vitrine::cores::mbc55x {
namespace {

using namespace vitrine::emu;

constexpr int kClockHz = 3'579'545; // 14.31818 MHz / 4
constexpr int kDotsPerClock = 4;
constexpr int kLineDots = 904; // as the ROM and MS-DOS set the 6845
constexpr int kLines = 264;
constexpr int kFrameClocks = kLineDots * kLines / kDotsPerClock;
constexpr int kWidth = 640;
constexpr int kHeight = 200;
constexpr int kCharacterClocks = 2; // eight dots

constexpr std::uint32_t kPlaneBytes = 0x4000;
constexpr std::uint32_t kRedPlane = 0xF0000; // and the blue one after it
constexpr std::uint32_t kRomStart = 0xFC000; // the ROM is there twice

std::vector<std::uint8_t> load_rom(const CoreCreateParams& params) {
  auto data = params.firmware ? params.firmware(kFirmwareId) : std::nullopt;
  if (!data || data->size() != kRomBytes) {
    throw std::runtime_error(std::string("The Sanyo MBC-550 needs its firmware (") + kFirmwareId +
                             "): see the firmware manager.");
  }
  return *std::move(data);
}

std::size_t ram_bytes(const CoreCreateParams& params) {
  return static_cast<std::size_t>(std::stoi(params.sync_settings.get_string("memory"))) * 1024;
}

// What the models differ by: their drives.
struct Drives {
  int count;
  devices::FloppyDriveProfile profile;
};

Drives drives_of(const std::string& model) {
  devices::FloppyDriveProfile one_sided = devices::FloppyDriveProfile::kFloppy525Pc360;
  one_sided.sides = 1;
  if (model == "mbc550") {
    return {1, one_sided};
  }
  if (model == "mbc555") {
    return {2, one_sided};
  }
  return {2,
          model == "mbc555-3" ? devices::FloppyDriveProfile::kFloppy525 : devices::FloppyDriveProfile::kFloppy525Pc360};
}

PcDriveSlot make_drive(const char* id, const char* label, const devices::FloppyDriveProfile& profile) {
  return PcDriveSlot({id, label, PcDriveSlot::extensions()}, profile, "5.25inch", kClockHz);
}

class Mbc55x final : public MachineBase, private OnScreenKeyboard {
public:
  explicit Mbc55x(const CoreCreateParams& params)
      : Mbc55x(params, drives_of(params.sync_settings.get_string("model"))) {}

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    printer_.begin_frame();
    begin_frame(input);
    keyboard_.sample(input);
    sample_sticks(input);
    unit_.run(clock_ - frame_cycle_ + frame_cycles_);
    run_to(unit_.now());
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    constexpr int kVirtualHeight = 480;
    return {picture_.data(), kWidth, kHeight, kWidth, kWidth, kVirtualHeight};
  }

  void put_settings(const SettingsValues& settings) override {
    volume_ = static_cast<int>(settings.get_int("volume"));
    monochrome_ = settings.get_string("socket") == "monochrome";
    half_intensity_ = settings.get_bool("half_intensity");
    blink_ = settings.get_bool("blink");
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("mbc55x", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("planes", std::span(planes_));
      archive.sync("green_page", green_page_);
      archive.sync("drive_lines", drive_lines_);
      archive.sync("port_b", port_b_);
      archive.sync("floppy_time", floppy_time_);
      archive.sync("serial_time", serial_time_);
      archive.sync("timer_time", timer_time_);
      archive.sync("timer_outputs", timer_outputs_);
      archive.sync("video_time", video_time_);
      archive.sync("fields", fields_);
      archive.sync("sound_level", sound_level_);
      archive.sync_array("paddle_ends", std::span(paddle_ends_));
      keyboard_.sync_state(archive);
      serial_.sync_state(archive);
      timers_.sync_state(archive);
      interrupts_.sync_state(archive);
      ports_.sync_state(archive);
      crtc_.sync_state(archive);
      printer_.sync_state(archive);
      for (PcDriveSlot& drive : drives_) {
        drive.sync_state(archive);
      }
      floppy_.sync_state(archive);
      unit_.sync_state(archive);
    });
  }

  // ---- the 8088's board (see I8086Unit) ----
  std::uint16_t read_memory(std::uint32_t address, bool /*word*/) { return peek(address); }
  void write_memory(std::uint32_t address, std::uint16_t value, bool /*word*/) {
    poke(address, static_cast<std::uint8_t>(value & 0xFF));
  }
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    if (address < ram_.size()) {
      return ram_[address];
    }
    if (address >= kRomStart) {
      return rom_[address % kRomBytes];
    }
    if (address >= kRedPlane && address < kRedPlane + 2 * kPlaneBytes) {
      return planes_[address - kRedPlane];
    }
    return 0xFF;
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    if (address < ram_.size()) {
      ram_[address] = value;
    } else if (address >= kRedPlane && address < kRedPlane + 2 * kPlaneBytes) {
      planes_[address - kRedPlane] = value;
    }
  }
  // The memory has a turn for the processor and one for the picture in every eight dots, and nothing holds READY.
  [[nodiscard]] static int memory_wait(std::uint32_t) { return 0; }
  [[nodiscard]] static int io_wait(std::uint16_t) { return 0; }

  std::uint16_t read_io(std::uint16_t port, bool /*word*/) {
    const int value = read_port(port);
    update_lines();
    return static_cast<std::uint16_t>(value);
  }
  void write_io(std::uint16_t port, std::uint16_t value, bool /*word*/) {
    write_port(port, static_cast<std::uint8_t>(value & 0xFF));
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
    run_timers();
    run_serial();
    run_video();
    run_disks();
    update_lines();
  }

  [[nodiscard]] std::int64_t next_event() const {
    constexpr std::int64_t kSlice = 32; // clocks: 9 us
    return clock_ + kSlice;
  }

  // ---- the 6845's lines (see Crtc6845) ----
  void crtc_hsync_on() {}
  void crtc_hsync_off() {}
  void crtc_vsync_on() { ++fields_; }
  void crtc_vsync_off() {}
  void crtc_hsync_final_character() {}
  [[nodiscard]] static int crtc_split_address(int, int) { return -1; }
  [[nodiscard]] static bool crtc_has_split() { return false; }

  // ---- the 8255's (see Ppi8255) ----
  void ppi_port_a_output(int) {}
  [[nodiscard]] int ppi_port_a_input() { return game_port(); }
  [[nodiscard]] int ppi_port_b_input() const { return 0xFF; }
  void ppi_port_b_output(int value) {
    constexpr int kStartTimers = 0x80;
    if ((value & ~port_b_ & kStartTimers) != 0) {
      start_paddles();
    }
    port_b_ = static_cast<std::uint8_t>(value);
    printer_.data(static_cast<std::uint8_t>(~value));
  }
  // The printer: ready (its busy line comes through an inverter), with paper, and selected. The last line is a
  // jumper's, open.
  [[nodiscard]] static int ppi_port_c_pins() { return 0xD0; }
  void ppi_port_c_output(int latch, bool, bool) {
    drive_lines_ = static_cast<std::uint8_t>(latch & 0x0F);
    printer_.strobe((latch & 0x08) != 0);
    select_drive();
  }

private:
  Mbc55x(const CoreCreateParams& params, const Drives& drives)
      : MachineBase("Sanyo MBC-550 Controller", kClockHz, kFrameClocks), ram_(ram_bytes(params)),
        rom_(load_rom(params)), planes_(std::size_t{2} * kPlaneBytes), keyboard_(controller_),
        crtc_(devices::Crtc6845<Mbc55x>::Type::Type0, *this), ports_(*this),
        drives_{make_drive("drive_a", "Drive A", drives.profile), make_drive("drive_b", "Drive B", drives.profile)},
        unit_(*this) {
    add_sticks();
    add_power_buttons();
    constexpr int kMotorMs = 1680; // a one-shot of 47 uF and 51K
    floppy_.head_time_ms = kMotorMs;
    floppy_.paced_reads = true;
    floppy_.paced_writes = true;
    floppy_.paced_addresses = true;
    for (std::size_t index = 0; index < static_cast<std::size_t>(drives.count); ++index) {
      floppy_.drives[index] = &drives_[index].drive();
      reports_.attach(drives_[index]);
      media_.attach(drives_[index]);
    }
    floppy_.configure_timing(kClockHz);
    ram_domain_.rebind(ram_);
    planes_domain_.rebind(planes_);
    rom_domain_.rebind(rom_);
    add_domain(ram_domain_);
    add_domain(unit_.bus_domain());
    add_domain(planes_domain_);
    add_domain(rom_domain_);
    offer_debugger(unit_);
    offer<MediaBay>(media_);
    offer<DriveActivity>(reports_);
    offer<DiskInfo>(reports_);
    offer<DriveLight>(reports_);
    offer<OnScreenKeyboard>(*this);
    offer<Printer>(printer_);
    picture_.assign(static_cast<std::size_t>(kWidth * kHeight), 0xFF000000);
    put_settings(params.settings);
    power_on();
  }

  void power_on() override {
    std::ranges::fill(ram_, std::uint8_t{0});
    std::ranges::fill(planes_, std::uint8_t{0});
    keyboard_.reset();
    crtc_.hard_reset();
    reset_line();
  }

  void reset_line() override {
    green_page_ = 0;
    drive_lines_ = 0;
    port_b_ = 0;
    timer_outputs_ = 0;
    interrupts_.reset();
    timers_.reset();
    for (int channel = 0; channel < 3; ++channel) {
      timers_.gate(channel, true);
    }
    ports_.reset();
    serial_.reset();
    crtc_.reset();
    floppy_.reset();
    select_drive();
    update_lines();
    unit_.reset();
  }

  // ---- ports ----
  enum Chip : std::uint8_t { kInterrupts, kFloppy, kGreenPage, kPorts, kTimers, kSerialCard, kCrtc, kKeyboard };
  static constexpr int kChipShift = 3;

  [[nodiscard]] int read_port(int port) {
    const int part = port >> 1 & 3;
    switch (port >> kChipShift & 7) {
    case kInterrupts:
      return interrupts_.read(part & 1);
    case kFloppy:
      switch (part) {
      case 0:
        return floppy_.read_status();
      case 1:
        return floppy_.read_track();
      case 2:
        return floppy_.read_sector();
      default:
        return floppy_.read_data();
      }
    case kPorts:
      return ports_.read(part);
    case kTimers:
      return timers_.read(part);
    case kCrtc:
      return (part & 1) != 0 ? crtc_.read_data() : 0xFF;
    case kKeyboard:
      polled_ = true;
      return (part & 1) != 0 ? serial_.status() : serial_.read_data();
    default:
      return 0xFF;
    }
  }

  void write_port(int port, std::uint8_t value) {
    const int part = port >> 1 & 3;
    switch (port >> kChipShift & 7) {
    case kInterrupts:
      interrupts_.write(part & 1, value);
      break;
    case kFloppy:
      write_floppy(part, value);
      break;
    case kGreenPage:
      green_page_ = value;
      break;
    case kPorts:
      ports_.write(part, value);
      break;
    case kTimers:
      timers_.write(part, value);
      note_outputs();
      break;
    case kCrtc:
      if ((part & 1) != 0) {
        crtc_.write_data(value);
      } else {
        crtc_.write_index(value);
      }
      break;
    case kKeyboard:
      if ((part & 1) != 0) {
        serial_.write_control(value);
      } else {
        serial_.write_data(value);
      }
      break;
    default:
      break;
    }
  }

  void write_floppy(int part, std::uint8_t value) {
    switch (part) {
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
    run_motors();
  }

  void update_lines() {
    constexpr int kKeyboardLine = 3;
    constexpr int kFloppyLine = 5;
    interrupts_.set_request(kKeyboardLine, serial_.receive_ready());
    interrupts_.set_request(kFloppyLine, floppy_.int_request());
    unit_.cpu().set_intr(interrupts_.interrupt());
  }

  // ---- the timers ----
  // Two of them give interrupts, and the first clocks the second; the third is the serial card's.
  void run_timers() {
    constexpr int kSerialTimerClocks = 2;
    constexpr int kSerialTimer = 2;
    timers_.clock(kSerialTimer, static_cast<int>(clock_ / kSerialTimerClocks - timer_time_));
    timer_time_ = clock_ / kSerialTimerClocks;
  }

  void note_outputs() {
    const bool first = timers_.output(0);
    if (!first && (timer_outputs_ & 1) != 0) {
      timers_.clock(1, 1);
    }
    interrupts_.set_request(0, first);
    interrupts_.set_request(1, timers_.output(1));
    timer_outputs_ = first ? 1 : 0;
  }

  // ---- 78.67 kHz: the first timer, the keyboard's serial chip and the loudspeaker, which is on its data line ----
  void run_serial() {
    constexpr std::int64_t kHalfClocks = 91; // 182 dots are 45.5 clocks
    while ((serial_time_ + 1) * kHalfClocks <= clock_ * 2) {
      ++serial_time_;
      timers_.clock(0, 1);
      note_outputs();
      keyboard_.clock();
      serial_.receive_clock(keyboard_.line());
      serial_.run_to(serial_time_);
      drive_speaker(serial_time_ * kHalfClocks / 2);
    }
  }

  void drive_speaker(std::int64_t time) {
    constexpr int kLoudest = 7000;
    const int level = serial_.transmit_line() ? 0 : kLoudest * volume_ / 100;
    if (level != sound_level_) {
      const auto at =
          static_cast<std::uint32_t>(std::clamp<std::int64_t>(frame_cycle_ - (clock_ - time), 0, frame_cycles_ - 1));
      synth_.add_delta(at, level - sound_level_, level - sound_level_);
      sound_level_ = level;
    }
  }

  // ---- the disks ----
  void select_drive() {
    const int drive = drive_lines_ & 3;
    floppy_.set_system(drive, drive_lines_ >> 2 & 1, true);
    run_motors();
  }
  // HLD turns the motors, and the controller's READY is the drive's own, which only wants a disk.
  void run_motors() {
    const std::size_t selected = drive_lines_ & 3;
    for (PcDriveSlot& drive : drives_) {
      drive.drive().motor_on = floppy_.head_loaded() && drive.drive().disk != nullptr;
    }
    floppy_.ready_tied = selected < drives_.size() && drives_[selected].drive().disk != nullptr;
  }
  void run_disks() {
    for (PcDriveSlot& drive : drives_) {
      drive.run_to(clock_);
    }
    run_motors();
    floppy_.clock(static_cast<int>(clock_ - floppy_time_));
    floppy_time_ = clock_;
  }

  // ---- the picture ----
  void run_video() {
    while (video_time_ + kCharacterClocks <= clock_) {
      video_time_ += kCharacterClocks;
      crtc_.clock();
      if (crtc_.disptmg()) {
        draw_character();
      }
    }
  }

  // What the 6845 shows goes in the middle of the screen. Programs differ in where they put the synchronising pulses,
  // by four characters, which a monitor has room for.
  void draw_character() {
    constexpr int kColumns = kWidth / 8;
    constexpr int kColumnsShown = 1; // the 6845's registers
    constexpr int kRowsShown = 6;
    constexpr int kLastRowLine = 9;
    const int row_lines = crtc_.reg(kLastRowLine) + 1;
    const int column = crtc_.c0() + (kColumns - crtc_.reg(kColumnsShown)) / 2;
    const int line = crtc_.c4() * row_lines + crtc_.c9() + (kHeight - crtc_.reg(kRowsShown) * row_lines) / 2;
    if (column < 0 || column >= kColumns || line < 0 || line >= kHeight) {
      return;
    }
    const auto counted = static_cast<std::uint32_t>((crtc_.vma() & 0xFFF) << 2 | (crtc_.ra() & 3));
    // A register gives the green plane's bank and half of it. It is in the upper 16K of that: the board has the
    // address line tied high.
    constexpr std::uint32_t kUpper = 0x4000;
    const std::uint32_t green =
        static_cast<std::uint32_t>((green_page_ & 3) << 16 | (green_page_ & 4) << 13) | kUpper | counted;
    const int greens = green < ram_.size() ? ram_[green] : 0xFF;
    const int reds = planes_[counted];
    const int blues = planes_[kPlaneBytes + counted];
    std::uint32_t* const out = &picture_[static_cast<std::size_t>(line * kWidth + column * 8)];
    for (int dot = 0; dot < 8; ++dot) {
      const int bit = 7 - dot;
      out[dot] = colour((reds >> bit & 1) != 0, (greens >> bit & 1) != 0, (blues >> bit & 1) != 0);
    }
  }

  // The colour socket has the planes as they are. The monochrome one has the green plane, which the red one makes blink
  // and the blue one brighter, each if its switch is on.
  [[nodiscard]] std::uint32_t colour(bool red, bool green, bool blue) const {
    if (!monochrome_) {
      return 0xFF000000 | (red ? 0xFF0000U : 0) | (green ? 0x00FF00U : 0) | (blue ? 0x0000FFU : 0);
    }
    constexpr std::uint32_t kBright = 0xFF30FF60;
    constexpr std::uint32_t kDim = 0xFF20A840;
    constexpr int kBlinkFields = 32; // half of the 64 that its counter has
    const bool dark = blink_ && red && (fields_ & kBlinkFields) != 0;
    if (!green || dark) {
      return 0xFF000000;
    }
    return half_intensity_ && !blue ? kDim : kBright;
  }

  // ---- the game port, wired as an Apple II's ----
  static constexpr std::size_t kSticks = 2;
  static constexpr std::size_t kPaddles = 2 * kSticks;

  void add_sticks() {
    for (std::size_t index = 0; index < kPaddles; ++index) {
      axes_[index] = controller_.add_axis("Paddle " + std::to_string(index), {0, 255, 127}, "Game port");
    }
    for (std::size_t stick = 0; stick < kSticks; ++stick) {
      const std::string player = "P" + std::to_string(stick + 1) + " ";
      directions_[stick] = {
          controller_.add_button(player + "Left", "Game port"), controller_.add_button(player + "Right", "Game port"),
          controller_.add_button(player + "Up", "Game port"), controller_.add_button(player + "Down", "Game port")};
      buttons_[stick * 2] = controller_.add_button(player + "Button 1", "Game port");
      buttons_[stick * 2 + 1] = controller_.add_button(player + "Button 2", "Game port");
    }
  }

  void sample_sticks(const InputFrame& input) {
    constexpr int kFarthest = 255;
    pressed_ = 0;
    for (std::size_t index = 0; index < kPaddles; ++index) {
      const std::size_t stick = index / 2;
      const std::size_t low = index % 2 * 2; // left and right, then up and down
      const bool back = input.pressed(directions_[stick][low]);
      const bool on = input.pressed(directions_[stick][low + 1]);
      paddles_[index] = back == on ? input.axis(axes_[index]) : on ? kFarthest : 0;
      pressed_ |= input.pressed(buttons_[index]) ? 1 << index : 0;
    }
  }

  // A one-shot for each: 0.45 x 47 nF x the resistance of the paddle, 150K at most, and of 1K.
  void start_paddles() {
    constexpr std::int64_t kOhmsPerStep = 588;
    constexpr std::int64_t kSeries = 1000;
    constexpr std::int64_t kPicosecondsPerOhm = 21'150;
    for (std::size_t index = 0; index < kPaddles; ++index) {
      const std::int64_t nanoseconds = (kSeries + paddles_[index] * kOhmsPerStep) * kPicosecondsPerOhm / 1000;
      paddle_ends_[index] = clock_ + nanoseconds * kClockHz / 1'000'000'000;
    }
  }

  [[nodiscard]] int game_port() {
    polled_ = true;
    int value = 0;
    for (std::size_t index = 0; index < kPaddles; ++index) {
      // The buttons are in the other order: the first stick's are PA3 and PA2.
      value |= (pressed_ >> (3 - index) & 1) << index;
      value |= (clock_ < paddle_ends_[index] ? 0x10 : 0) << index;
    }
    return value;
  }

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"mbc55x"}; }

  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> planes_; // red, then blue
  std::vector<std::uint32_t> picture_;

  Keyboard keyboard_;
  devices::I8251 serial_;
  devices::I8253 timers_;
  devices::I8259 interrupts_;
  devices::Crtc6845<Mbc55x> crtc_;
  devices::Ppi8255<Mbc55x> ports_;
  ParallelPrinter printer_;

  SlotBay media_;
  std::array<PcDriveSlot, 2> drives_;
  PcDriveReports reports_;
  devices::Wd1793 floppy_;

  std::uint8_t green_page_ = 0;
  std::uint8_t drive_lines_ = 0; // which drive, its side, the printer's strobe
  std::uint8_t port_b_ = 0;
  std::int64_t floppy_time_ = 0;
  std::int64_t serial_time_ = 0;
  std::int64_t timer_time_ = 0;
  std::uint8_t timer_outputs_ = 0;

  std::int64_t video_time_ = 0;
  int fields_ = 0;

  std::array<std::size_t, kPaddles> axes_{};
  std::array<std::array<std::size_t, 4>, kSticks> directions_{};
  std::array<std::size_t, kPaddles> buttons_{};
  std::array<int, kPaddles> paddles_{};
  std::array<std::int64_t, kPaddles> paddle_ends_{};
  int pressed_ = 0;

  int sound_level_ = 0;
  int volume_ = 75;
  bool monochrome_ = false;
  bool half_intensity_ = true;
  bool blink_ = true;

  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain planes_domain_{"Red and blue planes", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
  I8086Unit<Mbc55x, false> unit_;
};

} // namespace

std::unique_ptr<Core> make_machine(const CoreCreateParams& params) { return std::make_unique<Mbc55x>(params); }

} // namespace vitrine::cores::mbc55x
