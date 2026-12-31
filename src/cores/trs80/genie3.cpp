// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME src/mame/eaca/genie3.cpp, commit 774a180df2b6ef9c53e48337792256817c50f768
// (BSD-3-Clause, copyright-holders: Dirk Best): the memory map, the ports, the character codes and the keyboard's matrix.

// EACA's Genie III, as sold in Germany (docs/trs80.md). A Z80A at 4 MHz with 64K, a 6845 for 64 or 80 columns with 64
// characters that programs may draw, a disk controller, a serial port, a printer port and a clock with a battery.
//
// The boot ROM and the devices lie over the RAM, each until a bit of port &FA takes it away:
//
//   &0000  bit 0: the boot ROM, 2K
//   &37E0  bit 3: the interrupts, the drives, the disk controller, and from &3800 the keyboard
//   &3C00  bit 1: the video RAM, 1K
//   &4000  bit 2: the video RAM's second 1K, and at &4400 the programmable characters

#include "cores/trs80/genie3.h"

#include "common/least.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/flux_station.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/text_crtc.h"
#include "cores/shared/z80_debug.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/ins8250/ins8250.h"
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

// Time is counted in the 16 MHz crystal: a T-state is four of its cycles.
constexpr int kClockHz = 16'000'000;
constexpr int kTicksPerState = 4;
// 103 characters by 312 lines of a 12.875 MHz dot clock: 50.08 Hz.
constexpr int kFrameTicks = 319'488;
constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();

constexpr int kViewWidth = 640;
constexpr int kViewHeight = 256;
constexpr int kVirtualHeight = 480;
constexpr std::uint32_t kGreen = 0xFF40FF60;
constexpr std::uint32_t kBlack = 0xFF000000;

constexpr std::size_t kRomBytes = 0x800;
constexpr std::size_t kCharacterRomBytes = 0x800;
constexpr std::size_t kRamBytes = 0x10000;
constexpr std::size_t kVideoRamBytes = 0x800;
constexpr std::size_t kCharacterRamBytes = 0x400;

// Port &FA: a bit is 0 while its part lies over the RAM.
constexpr std::uint8_t kNoRom = 0x01;
constexpr std::uint8_t kNoVideo = 0x02;
constexpr std::uint8_t kNoSecondVideo = 0x04;
constexpr std::uint8_t kNoDevices = 0x08;
constexpr std::uint8_t kBanksAtReset = 0xF4;

// The heartbeat, a 555 timer: every 25 ms, high for two thirds of the time, in which it holds the clock chip still.
constexpr std::int64_t kHeartbeatTicks = 400'000;
constexpr std::int64_t kHeartbeatHigh = kHeartbeatTicks * 67 / 100;
constexpr std::uint8_t kHeartbeat = 0x80;
constexpr std::uint8_t kDiskDone = 0x40;

constexpr std::uint8_t kSide = 0x10;
constexpr std::int64_t kMotorTicks = 3 * std::int64_t{kClockHz};

// An access to &3860 pulls the loudspeaker for a moment. The boot ROM makes its beep of bursts of eight such accesses, 35
// T-states apart, and pauses as long. How long a pull lasts isn't known: here it bridges the gaps inside a burst.
constexpr std::int64_t kSpeakerPull = 40 * std::int64_t{kTicksPerState};

// The serial chip's crystal, 3.072 MHz, is 24 of its cycles for 125 of ours.
constexpr std::int64_t kSerialClocks = 24;
constexpr std::int64_t kSerialTicks = 125;

constexpr std::uint8_t kPrinterReady = 0x3F;
constexpr std::uint8_t kPrinterMissing = 0xFF;
constexpr std::size_t kPrintedRoom = 32768;

constexpr std::uint8_t kInverseMode = 0x01;

FluxStationSetup station_setup() {
  return {kClockHz,
          {"imd", "dmk", "dsk", "jv1", "jv3", "td0", "hfe"},
          [](std::span<const std::uint8_t> image, std::string_view name) {
            return devices::load_trs80_disk(image, name);
          },
          "dmk",
          [](const devices::FluxDisk*) { return devices::FloppyDriveProfile{80, 2, 300, 1, 6, 0, 0}; }};
}

class Genie3;

struct Link {
  Genie3* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t /*address*/) {}
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

class Genie3 final : public MachineBase, private OnScreenKeyboard, private Printer {
  friend struct Link;

public:
  explicit Genie3(const CoreCreateParams& params)
      : MachineBase("TRS-80 Controller", kClockHz, kFrameTicks), cpu_(Link{this}),
        keyboard_(controller_, genie3_keyboard_rows()), reset_key_(keyboard_.key_index("Key Reset")),
        disks_(station_setup()), rtc_(kClockHz), printer_fitted_(params.sync_settings.get_bool("printer")),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    rom_ = firmware(params, "trs80.genie3", kRomBytes, "boot ROM");
    character_rom_ = firmware(params, "trs80.genie3_chargen", kCharacterRomBytes, "character generator");
    if (!rtc_.start(params.sync_settings.get_string("max80_clock"))) {
      throw std::runtime_error("The Genie III's clock setting must be a date and time: YYYY-MM-DD HH:MM:SS.");
    }
    ram_.resize(kRamBytes);
    printed_.reserve(kPrintedRoom);
    disks_.controller().set_1791(true); // its bus is the wrong way round, and the board turns it back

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
    // the key that says RESET is the processor's NMI
    const bool reset_key = keyboard_.pressed(reset_key_);
    if (reset_key != cpu_.NonMaskableInterrupt()) {
      cpu_.SetNonMaskableInterrupt(reset_key);
    }
    while (frame_cycle_ < kFrameTicks) {
      if (!reset_held_) {
        cpu_.ExecuteOne();
      }
      advance_clock(kTicksPerState);
      if (disks_.controller().busy()) {
        catch_up_disks();
      }
      if (clock_ >= next_event_) {
        run_events();
      }
    }
    catch_up_disks();
    catch_up_rtc();
    catch_up_serial();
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
    archive.section("genie3", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("video_ram", std::span(video_ram_));
      archive.sync_array("character_ram", std::span(character_ram_));
      archive.sync("banks", banks_);
      archive.sync("screen_mode", screen_mode_);
      archive.sync("drives", drives_);
      archive.sync("double_density", double_density_);
      archive.sync("fast", fast_);
      archive.sync("motor_until", motor_until_);
      archive.sync("heartbeat", heartbeat_);
      archive.sync("heartbeat_at", heartbeat_at_);
      archive.sync("hold_ends", hold_ends_);
      archive.sync("speaker_until", speaker_until_);
      archive.sync("clock_address", clock_address_);
      archive.sync("clock_lines", clock_lines_);
      archive.sync("rtc_at", rtc_at_);
      archive.sync("serial_at", serial_at_);
      archive.sync("next_event", next_event_);
      cpu_.sync_state(archive);
      crtc_.sync_state(archive);
      serial_.sync_state(archive);
      rtc_.sync_state(archive, "rtc");
      beeper_.sync_state(archive);
      disks_.sync_state(archive);
    });
  }

private:
  static std::vector<std::uint8_t> firmware(const CoreCreateParams& params, const std::string& id, std::size_t bytes,
                                            const std::string& what) {
    auto rom = params.firmware ? params.firmware(id) : std::nullopt;
    if (!rom || rom->size() != bytes) {
      throw std::runtime_error("The Genie III needs its " + what + ", firmware " + id + " (see the firmware manager): " +
                               std::to_string(bytes) + " bytes expected.");
    }
    return std::move(*rom);
  }

  // ---- emu::OnScreenKeyboard and emu::Printer ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"genie3"}; }
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }

  // ---- power and reset ----
  void power_on() override {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    video_ram_.fill(0);
    character_ram_.fill(0);
    crtc_.reset();
    cpu_.Reset();
    reset_line();
  }

  void reset_line() override {
    disks_.catch_up(clock_);
    catch_up_rtc();
    catch_up_serial();
    cpu_.ResetLine();
    banks_ = kBanksAtReset;
    screen_mode_ = 0;
    serial_.reset();
    clock_address_ = 0;
    clock_lines_ = 0;
    heartbeat_ = false;
    heartbeat_at_ = clock_ + kHeartbeatTicks;
    hold_ends_ = kNever;
    update_rtc_lines();
    speaker_until_ = kNever;
    beeper_.set_level(synth_, sound_time(), false);
    disks_.controller().reset();
    drives_ = 0;
    double_density_ = false;
    fast_ = false;
    motor_until_ = kNever;
    turn_motors(false);
    select_drive();
    update_interrupt();
    plan_events();
  }

  // ---- memory ----
  // The byte that a program reads at an address, or null for a device.
  [[nodiscard]] const std::uint8_t* readable(std::uint16_t address) const {
    if (address < kRomBytes && (banks_ & kNoRom) == 0) {
      return &rom_[address];
    }
    return const_cast<Genie3*>(this)->writable(address, true);
  }
  // The byte that it writes. Under the ROM and the keyboard that is the RAM.
  [[nodiscard]] std::uint8_t* writable(std::uint16_t address, bool reading = false) {
    if (address >= 0x37E0 && address < 0x4800) {
      if (address < 0x3C00) {
        const bool device = is_register(address) || (reading && address >= 0x3800);
        return device && (banks_ & kNoDevices) == 0 ? nullptr : &ram_[address];
      }
      if (address < 0x4000) {
        return (banks_ & kNoVideo) == 0 ? &video_ram_[address & 0x3FFU] : &ram_[address];
      }
      if ((banks_ & kNoSecondVideo) == 0) {
        return address < 0x4400 ? &video_ram_[0x400U + (address & 0x3FFU)] : &character_ram_[address & 0x3FFU];
      }
    }
    return &ram_[address];
  }
  [[nodiscard]] static bool is_register(std::uint16_t address) {
    return (address >= 0x37E0 && address < 0x37E4) || (address >= 0x37EC && address < 0x37F0);
  }
  [[nodiscard]] bool is_speaker(std::uint16_t address) const {
    return (banks_ & kNoDevices) == 0 && address >= 0x3800 && address < 0x3C00 && (address & 0xE0) == 0x60;
  }

  std::uint8_t read(std::uint16_t address) {
    if (const std::uint8_t* const byte = readable(address); byte != nullptr) [[likely]] {
      return *byte;
    }
    if (is_speaker(address)) {
      pull_speaker();
    }
    return address >= 0x3800 ? read_keyboard(address) : read_register(address);
  }

  void write(std::uint16_t address, std::uint8_t value) {
    if (is_speaker(address)) {
      pull_speaker();
    }
    if (std::uint8_t* const byte = writable(address); byte != nullptr) [[likely]] {
      *byte = value;
    } else {
      write_register(address, value);
    }
  }

  // The bus as tools see it: a device's register is &FF, so that looking changes nothing.
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    const std::uint8_t* const byte = readable(address);
    return byte != nullptr ? *byte : std::uint8_t{0xFF};
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (std::uint8_t* const byte = writable(address); byte != nullptr) {
      *byte = value;
    }
  }

  // The low five address lines each pick a row; the next three, through a decoder, one of seven more.
  std::uint8_t read_keyboard(std::uint16_t address) {
    polled_ = true;
    std::uint32_t contacts = 0;
    for (std::size_t line = 0; line < 5; ++line) {
      if ((address & (1U << line)) != 0) {
        contacts |= keyboard_.line(line);
      }
    }
    constexpr std::array<int, 8> kDecoded = {-1, 5, 6, -1, 7, 8, 9, 10};
    if (const int line = kDecoded[(address >> 5) & 7U]; line >= 0) {
      contacts |= keyboard_.line(static_cast<std::size_t>(line));
    }
    return static_cast<std::uint8_t>(contacts);
  }

  // ---- the disks and the interrupts ----
  std::uint8_t read_register(std::uint16_t address) {
    catch_up_disks();
    if (address >= 0x37EC) {
      const std::uint8_t value = disks_.controller().read(address & 3);
      update_interrupt();
      return value;
    }
    const auto state =
        static_cast<std::uint8_t>((heartbeat_ ? kHeartbeat : 0) | (disks_.controller().intrq() ? kDiskDone : 0));
    heartbeat_ = false; // reading it is the answer
    update_interrupt();
    return state;
  }

  void write_register(std::uint16_t address, std::uint8_t value) {
    catch_up_disks();
    if (address < 0x37E4) {
      drives_ = value;
      if ((value & 0x0F) != 0) {
        motor_until_ = clock_ + kMotorTicks;
        turn_motors(true);
        plan_events();
      }
      select_drive();
      return;
    }
    if (address == 0x37EC && (value & 0xF8) == 0xF8) { // no command of the chip's: the density
      double_density_ = (value & 1) != 0;
      select_drive();
      return;
    }
    if (address == 0x37EE && (value & 0x80) != 0) { // no sector either: the chip's clock, for 8-inch drives
      fast_ = (value & 0x40) != 0;
      select_drive();
      return;
    }
    disks_.controller().write(address & 3, value);
    update_interrupt();
  }

  void select_drive() {
    int drive = -1;
    for (int number = 0; number < FluxStation::kDrives; ++number) {
      if ((drives_ & (1 << number)) != 0) {
        drive = number;
      }
    }
    auto& controller = disks_.controller();
    controller.set_high_density(fast_);
    controller.select(drive, (drives_ & kSide) != 0 ? 1 : 0, double_density_);
  }

  void turn_motors(bool on) {
    for (int drive = 0; drive < FluxStation::kDrives; ++drive) {
      disks_.drive(drive).motor_on = on;
    }
  }

  void catch_up_disks() {
    disks_.catch_up(clock_);
    update_interrupt();
  }

  void update_interrupt() { cpu_.FlagI = heartbeat_ || disks_.controller().intrq(); }

  // ---- the ports ----
  std::uint8_t read_port(std::uint8_t port) {
    if (port >= 0xE8 && port < 0xF0) {
      catch_up_serial();
      return serial_.read(port & 7);
    }
    switch (port) {
    case 0xE0:
      catch_up_rtc();
      return static_cast<std::uint8_t>(0xF0 | rtc_.data());
    case 0xF7:
      return crtc_.read();
    case 0xFD:
      return printer_fitted_ ? kPrinterReady : kPrinterMissing;
    default:
      return 0xFF;
    }
  }

  void write_port(std::uint8_t port, std::uint8_t value) {
    if (port >= 0xE8 && port < 0xF0) {
      catch_up_serial();
      serial_.write(port & 7, value);
      return;
    }
    switch (port) {
    case 0xE0:
      catch_up_rtc();
      rtc_.set_data(value);
      clock_address_ = static_cast<std::uint8_t>(value >> 4);
      update_rtc_lines();
      break;
    case 0xE1:
      catch_up_rtc();
      clock_lines_ = value;
      update_rtc_lines();
      break;
    case 0xF5:
      screen_mode_ = value;
      break;
    case 0xF6:
      crtc_.select(value);
      break;
    case 0xF7:
      crtc_.write(value);
      break;
    case 0xFA:
      banks_ = value;
      break;
    case 0xFD:
      if (printer_fitted_ && printed_.size() < kPrintedRoom) {
        printed_.push_back(value);
      }
      break;
    default:
      break;
    }
  }

  void update_rtc_lines() {
    rtc_.set_lines(clock_address_, hold_ends_ != kNever, (clock_lines_ & 0x40) != 0, (clock_lines_ & 0x80) != 0);
  }
  void catch_up_rtc() {
    rtc_.advance(static_cast<std::uint64_t>(clock_ - rtc_at_));
    rtc_at_ = clock_;
  }
  // Nothing is plugged into the serial port.
  void catch_up_serial() {
    const std::int64_t steps = (clock_ - serial_at_) / kSerialTicks;
    serial_at_ += steps * kSerialTicks;
    serial_.clock(steps * kSerialClocks);
    std::uint8_t sent = 0;
    serial_.take_sent(sent);
  }

  void pull_speaker() {
    beeper_.set_level(synth_, sound_time(), true);
    speaker_until_ = clock_ + kSpeakerPull;
    plan_events();
  }

  // ---- what happens at a time of its own ----
  void run_events() {
    if (clock_ >= heartbeat_at_) {
      catch_up_rtc();
      heartbeat_ = true;
      hold_ends_ = heartbeat_at_ + kHeartbeatHigh;
      heartbeat_at_ += kHeartbeatTicks;
      update_rtc_lines();
      update_interrupt();
    }
    if (clock_ >= hold_ends_) {
      catch_up_rtc();
      hold_ends_ = kNever;
      update_rtc_lines();
    }
    if (clock_ >= speaker_until_) {
      speaker_until_ = kNever;
      beeper_.set_level(synth_, sound_time(), false);
    }
    if (clock_ >= motor_until_) {
      catch_up_disks();
      motor_until_ = disks_.controller().busy() ? clock_ + kMotorTicks : kNever;
      turn_motors(motor_until_ != kNever);
    }
    plan_events();
  }
  void plan_events() { next_event_ = least(heartbeat_at_, hold_ends_, speaker_until_, motor_until_); }

  // ---- the picture ----
  void draw() {
    picture_.fill(kBlack);
    const int columns = std::min(crtc_.columns(), kViewWidth / 8);
    const int lines = crtc_.lines();
    const int left = (kViewWidth - columns * 8) / 2;
    const int top = std::max(0, (kViewHeight - crtc_.rows() * lines) / 2);
    const int cursor = crtc_.cursor();
    for (int y = 0; y < crtc_.rows() * lines && top + y < kViewHeight; ++y) {
      const int line = y % lines;
      std::uint32_t* pixel = &picture_[static_cast<std::size_t>((top + y) * kViewWidth + left)];
      for (int column = 0; column < columns; ++column) {
        const int address = crtc_.start() + y / lines * crtc_.columns() + column;
        const bool on_cursor = address == cursor && crtc_.cursor_on_line(line);
        const unsigned dots = on_cursor ? 0xFFU : character_line(address, line);
        for (int bit = 7; bit >= 0; --bit) {
          *pixel++ = (dots & (1U << bit)) != 0 ? kGreen : kBlack;
        }
      }
    }
  }

  // A line of the character at an address: the ROM's, or with the code's top bit one that programs draw or, in blocks of
  // two by three, a graphic. In the inverse mode the top bit turns light into dark instead.
  [[nodiscard]] unsigned character_line(int address, int line) const {
    const unsigned place = static_cast<unsigned>(address) & 0xFFFU; // 2K of codes, and then the characters' RAM
    const unsigned code = place < kVideoRamBytes ? video_ram_[place] : character_ram_[place % kCharacterRamBytes];
    const auto row = static_cast<unsigned>(line) & 0x0FU;
    const bool inverse = (screen_mode_ & kInverseMode) != 0;
    if (code < 0x80 || inverse) {
      const unsigned dots = character_rom_[(code & 0x7FU) << 4 | row] & 0xFEU;
      return code < 0x80 ? dots : dots ^ 0xFFU;
    }
    if (code >= 0xC0) {
      return character_ram_[(code & 0x3FU) << 4 | row];
    }
    const unsigned pair = code >> (row / 4 * 2);
    return ((pair & 1U) != 0 ? 0xF0U : 0U) | ((pair & 2U) != 0 ? 0x0FU : 0U);
  }

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> character_rom_;
  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, kVideoRamBytes> video_ram_{};
  std::array<std::uint8_t, kCharacterRamBytes> character_ram_{};
  Cpu cpu_;
  MatrixKeyboard keyboard_;
  const std::size_t reset_key_;
  TextCrtc crtc_;
  FluxStation disks_;
  devices::Ins8250 serial_{devices::Ins8250::Model::k8250};
  devices::Msm5832 rtc_;
  devices::OneBitBeeper beeper_{"Genie III"};
  const bool printer_fitted_;

  std::uint8_t banks_ = kBanksAtReset;
  std::uint8_t screen_mode_ = 0;
  std::uint8_t drives_ = 0; // what was last written to &37E0
  bool double_density_ = false;
  bool fast_ = false;
  std::int64_t motor_until_ = kNever;
  bool heartbeat_ = false;
  std::int64_t heartbeat_at_ = 0;
  std::int64_t hold_ends_ = kNever; // the heartbeat's high part, while the clock chip is held
  std::int64_t speaker_until_ = kNever;
  std::uint8_t clock_address_ = 0;
  std::uint8_t clock_lines_ = 0;
  std::int64_t rtc_at_ = 0;
  std::int64_t serial_at_ = 0;
  std::int64_t next_event_ = 0;

  std::vector<std::uint8_t> printed_;
  std::array<std::uint32_t, static_cast<std::size_t>(kViewWidth) * kViewHeight> picture_{};
  SlotBay bay_;
  Z80Debug<Cpu> debug_;
  ByteSpanDomain ram_domain_{"RAM", {}};
  BusDomain bus_;
  ByteSpanDomain video_domain_{"Video RAM", {}};
  ByteSpanDomain character_domain_{"Character RAM", {}};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->read(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->read(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->write(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(static_cast<std::uint8_t>(port)); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  machine_->debug_.port_write(port, value);
  machine_->write_port(static_cast<std::uint8_t>(port), value);
}

MatrixKey key(int line, int bit, const char* control, const char* label, const char* shifted = "", float width = 1.0f,
              std::uint8_t look = MatrixKey::kPlain) {
  return {control, label, shifted, "", line, bit, "", width, look};
}
MatrixKey letter(int line, int bit, const char* control) { return key(line, bit, control, control + 4); }
MatrixKey dark_key(int line, int bit, const char* control, const char* label, float width = 1.0f) {
  return key(line, bit, control, label, "", width, MatrixKey::kModifier);
}
MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

} // namespace

std::unique_ptr<Core> make_genie3(const CoreCreateParams& params) { return std::make_unique<Genie3>(params); }

// (The host keys are the core's: Trs80Factory::default_bindings.)
std::vector<MatrixRow> genie3_keyboard_rows() {
  constexpr float kPadGap = 0.75f;
  const auto shift = [](float width) { return key(7, 0, "Key Shift", "SHIFT", "", width, MatrixKey::kShift); };
  return {
      {{gap(1.0f), dark_key(8, 0, "Key F1", "F1", 1.5f), dark_key(8, 1, "Key F2", "F2", 1.5f),
        dark_key(8, 2, "Key F3", "F3", 1.5f), dark_key(8, 3, "Key F4", "F4", 1.5f),
        dark_key(8, 4, "Key F5", "F5", 1.5f), dark_key(8, 5, "Key F6", "F6", 1.5f),
        dark_key(8, 6, "Key F7", "F7", 1.5f), dark_key(8, 7, "Key F8", "F8", 1.5f), gap(1.0f),
        dark_key(-1, 0, "Key Reset", "RESET", 1.5f)}},
      {{dark_key(6, 2, "Key Break", "BREAK"), key(4, 1, "Key 1", "1", "!"), key(4, 2, "Key 2", "2", "\""),
        key(4, 3, "Key 3", "3", "#"), key(4, 4, "Key 4", "4", "$"), key(4, 5, "Key 5", "5", "%"),
        key(4, 6, "Key 6", "6", "&"), key(4, 7, "Key 7", "7", "'"), key(5, 0, "Key 8", "8", "("),
        key(5, 1, "Key 9", "9", ")"), key(4, 0, "Key 0", "0"), letter(5, 2, "Key ß"),
        key(5, 5, "Key Minus", "-", "="), dark_key(6, 1, "Key Clear", "CLEAR", 1.5f), gap(kPadGap),
        key(9, 7, "Key Keypad 7", "7"), key(10, 0, "Key Keypad 8", "8"), key(10, 1, "Key Keypad 9", "9"),
        key(10, 5, "Key Keypad Minus", "-")}},
      {{dark_key(6, 3, "Key Up", "↑", 1.5f), letter(2, 1, "Key Q"), letter(2, 7, "Key W"), letter(0, 5, "Key E"),
        letter(2, 2, "Key R"), letter(2, 4, "Key T"), letter(3, 1, "Key Z"), letter(2, 5, "Key U"),
        letter(1, 1, "Key I"), letter(1, 7, "Key O"), letter(2, 0, "Key P"), letter(0, 0, "Key Ü"),
        key(3, 5, "Key Colon", ":", "*"), dark_key(6, 5, "Key Left", "←"), dark_key(6, 6, "Key Right", "→"),
        gap(kPadGap - 0.5f), key(9, 4, "Key Keypad 4", "4"), key(9, 5, "Key Keypad 5", "5"),
        key(9, 6, "Key Keypad 6", "6"), key(10, 4, "Key Keypad Comma", ",")}},
      {{dark_key(6, 4, "Key Down", "↓"), key(7, 1, "Key Control", "CTRL", "", 1.0f, MatrixKey::kShift),
        letter(0, 1, "Key A"), letter(2, 3, "Key S"), letter(0, 4, "Key D"), letter(0, 6, "Key F"),
        letter(0, 7, "Key G"), letter(1, 0, "Key H"), letter(1, 2, "Key J"), letter(1, 3, "Key K"),
        letter(1, 4, "Key L"), letter(5, 3, "Key Ö"), letter(3, 4, "Key Ä"),
        dark_key(6, 0, "Key Enter", "NEW LINE", 2.5f), gap(kPadGap - 0.5f), key(9, 1, "Key Keypad 1", "1"),
        key(9, 2, "Key Keypad 2", "2"), key(9, 3, "Key Keypad 3", "3"), dark_key(6, 0, "Key Enter", "NEW LINE")}},
      {{dark_key(10, 3, "Key Lock", "LOCK"), shift(1.5f), letter(3, 2, "Key Y"), letter(3, 0, "Key X"),
        letter(0, 3, "Key C"), letter(2, 6, "Key V"), letter(0, 2, "Key B"), letter(1, 6, "Key N"),
        letter(1, 5, "Key M"), key(5, 4, "Key Comma", ",", "<"), key(5, 6, "Key Period", ".", ">"),
        key(5, 7, "Key Slash", "/", "?"), key(3, 3, "Key Semicolon", ";", "+"), key(3, 6, "Key @", "@", "`"),
        shift(1.0f), gap(kPadGap - 0.5f), key(9, 0, "Key Keypad 0", "0"), key(10, 2, "Key Keypad 00", "00"),
        key(10, 6, "Key Keypad Period", ".")}},
      {{gap(4.0f), key(6, 7, "Key Space", "", "", 8.0f)}},
  };
}

} // namespace vitrine::cores::trs80
