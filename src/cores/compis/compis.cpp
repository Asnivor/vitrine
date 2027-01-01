// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Curt Coder
// Derived from: MAME @ db241df3f0
//               src/mame/telenova/compis.cpp and src/devices/bus/isbx/compis_fdc.cpp (the ports and the wiring)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// TeleNova's Compis (1985), the computer that Sweden had made for its upper secondary schools: an 80186 at 7.68 MHz
// under Intel's iRMX 86, and later MS-DOS. Even and odd ports are often two different chips:
//
//   000  8255 (odd): printer, floppy control      310  8274's vector; 8251 (odd): the keyboard
//   080  8253                                     320  8274: two serial ports
//   100  MM58174: the clock                       330  the graphics board
//   280  80130: interrupts and timers             340  the floppy controller, and its DMA at 351
//
// See docs/compis.md.

#include "cores/compis/compis.h"

#include "common/least.h"
#include "cores/compis/keyboard.h"
#include "cores/compis/video.h"
#include "cores/shared/cassette.h"
#include "cores/shared/i80186_unit.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/pc_drives.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/x87/x87.h"
#include "devices/io/i80130/i80130.h"
#include "devices/io/i8251/i8251.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/io/z80dart/z80dart.h"
#include "devices/rtc/mm58174/mm58174.h"
#include "devices/storage/floppy/controllers/upd765/upd765.h"
#include "devices/storage/tape/formats/tape_formats.h"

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

constexpr int kClockHz = 7'680'000;
constexpr int kTimerClocks = 4; // the 8253's 1.92 MHz
constexpr std::size_t kKilobyte = 1024;
constexpr std::size_t kRomBytes = 0x20000;
constexpr std::uint32_t kRomStart = 0xE0000;
constexpr const char* kKeyboardRom = "compis.keyboard";
constexpr const char* kKeyboardRomSha1 = "c04e2d325b9c04818bc7c47c3bf32b13862b11ec";
constexpr std::size_t kKeyboardRomBytes = 0x800;

// A version's ROMs, each with its first address: even ones, and odd ones.
struct RomPart {
  const char* id;
  const char* description;
  const char* sha1;
  std::size_t start;
  std::size_t size;
};
struct RomVersion {
  const char* id;
  const char* label;
  std::array<RomPart, 4> parts;
};
constexpr std::array<RomVersion, 3> kVersions = {{
    {"2.0",
     "2.0 (May 1985)",
     {{{"compis.rom20.ic40", "Compis: ROM 2.0, IC40", "eaf8ae897e1a4b62d3038ff23777ce8741b766ef", 0x0000, 0x4000},
       {"compis.rom20.ic36", "Compis: ROM 2.0, IC36", "8ba33d206351c52f44f1aa76cc4d7f292dcef761", 0x0001, 0x4000},
       {"compis.rom20.ic39", "Compis: ROM 2.0, IC39", "cac36c9caa2f5bb42d7a6d5b84f419318628935f", 0x10000, 0x4000},
       {"compis.rom20.ic35", "Compis: ROM 2.0, IC35", "f32e43604107def2c2259898926d090f2ed62104", 0x10001, 0x4000}}}},
    {"3.02",
     "3.02 (September 1986)",
     {{{"compis.rom302.ic39", "Compis: ROM 3.02, IC39", "4cbd4ba6c6c915c04dfc913ec49f87c1dd7344e3", 0x0000, 0x8000},
       {"compis.rom302.ic35", "Compis: ROM 3.02, IC35", "572e45030de552bb1949a7facbc885b8bf033fc6", 0x0001, 0x8000},
       {},
       {}}}},
    {"3.03",
     "3.03 (March 1987)",
     {{{"compis.rom303.ic39", "Compis: ROM 3.03, IC39", "44ea20ef4008849af036c1a945bc4f27431048fb", 0x0000, 0x8000},
       {"compis.rom303.ic35", "Compis: ROM 3.03, IC35", "eb6b2e3cb0f42fd5ffdf44f70e652ecb9714ce30", 0x0001, 0x8000},
       {},
       {}}}},
}};
constexpr std::string_view kNewestVersion = "3.03";

std::vector<devices::TapeBlock> no_other_tape(std::span<const std::uint8_t> /*image*/, std::string_view /*name*/) {
  throw devices::TapeFormatError("The Compis's tapes are recordings: WAV or CSW files.");
}

std::vector<std::uint8_t> load_rom(const CoreCreateParams& params, const char* id, std::size_t size) {
  auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (!data || data->size() != size) {
    throw std::runtime_error(std::string("The Compis needs its firmware (") + id + "): see the firmware manager.");
  }
  return std::move(*data);
}

std::vector<std::uint8_t> load_system_rom(const CoreCreateParams& params) {
  const std::string wanted = params.sync_settings.get_string("rom");
  const auto found = std::ranges::find_if(kVersions, [&](const RomVersion& version) { return wanted == version.id; });
  const RomVersion& version = found != kVersions.end() ? *found : kVersions.back();
  std::vector<std::uint8_t> rom(kRomBytes, 0xFF);
  for (const RomPart& part : version.parts) {
    if (part.id == nullptr) {
      continue;
    }
    const auto data = load_rom(params, part.id, part.size);
    // Two chips of 32K are there twice. Of the older four of 16K each pair has half of the space, twice over.
    const std::size_t again = data.size() * 2;
    for (std::size_t i = 0; i < data.size(); ++i) {
      rom[part.start + i * 2] = data[i];
      rom[part.start + again + i * 2] = data[i];
    }
  }
  return rom;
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

class Compis final : public MachineBase, private OnScreenKeyboard, private Printer {
public:
  explicit Compis(const CoreCreateParams& params)
      : MachineBase("Compis Controller", kClockHz, compis::Video::kFrameClocks), ram_(ram_bytes(params)),
        rom_(load_system_rom(params)), video_(params.sync_settings.get_string("graphics") == "uhrg"),
        keyboard_(controller_, load_rom(params, kKeyboardRom, kKeyboardRomBytes)),
        drives_{PcDriveSlot({"drive_a", "Drive A", PcDriveSlot::extensions()}, devices::FloppyDriveProfile::kFloppy525,
                            "5.25inch", kClockHz),
                PcDriveSlot({"drive_b", "Drive B", PcDriveSlot::extensions()}, devices::FloppyDriveProfile::kFloppy525,
                            "5.25inch", kClockHz)},
        cassette_({}, no_other_tape, clock_, kClockHz), unit_(*this) {
    add_power_buttons();
    for (std::size_t i = 0; i < drives_.size(); ++i) {
      floppy_.drives[i] = &drives_[i].drive();
      reports_.attach(drives_[i]);
      media_.attach(drives_[i]);
    }
    cassette_.add_buttons(controller_);
    cassette_.set_slot_number(media_.attach(cassette_));
    floppy_.clock_8mhz = true;
    floppy_.configure_timing(kClockHz);
    if (params.sync_settings.get_bool("coprocessor")) {
      coprocessor_.emplace(devices::X87Model::k8087);
      unit_.set_coprocessor(&*coprocessor_);
    }

    ram_domain_.rebind(ram_);
    video_domain_.rebind(video_.memory());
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
    offer<TapeDeckStatus>(cassette_);
    offer<OnScreenKeyboard>(*this);
    offer<Printer>(*this);
    put_settings(params.settings);
    clock_chip_.set_time(1986, 1, 1, 4, 12, 0);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    printed_.clear();
    begin_frame(input);
    keyboard_.sample(input);
    cassette_.sample(input);
    unit_.run(clock_ - frame_cycle_ + frame_cycles_);
    run_to(unit_.now());
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    constexpr int kVirtualWidth = 640;
    constexpr int kVirtualHeight = 480;
    return {video_.picture().data(), video_.width(), video_.height(), video_.width(), kVirtualWidth, kVirtualHeight};
  }

  void put_settings(const SettingsValues& settings) override {
    volume_ = static_cast<int>(settings.get_int("volume"));
    const std::string monitor = settings.get_string("monitor");
    video_.set_colour(monitor == "amber" ? 0xFFFFB000 : monitor == "white" ? 0xFFF0F0F0 : 0xFF40FF70);
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("compis", 2, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("port_c", port_c_);
      archive.sync("timer_clock", timer_clock_);
      archive.sync("floppy_time", floppy_time_);
      archive.sync("keyboard_time", keyboard_time_);
      archive.sync("baud_count", baud_count_);
      archive.sync("receive_count", receive_count_);
      archive.sync("receive_bits", receive_bits_);
      archive.sync("receive_shift", receive_shift_);
      archive.sync("send_count", send_count_);
      archive.sync("send_bits", send_bits_);
      archive.sync("send_shift", send_shift_);
      archive.sync("speaker", speaker_);
      archive.sync("speaker_level", speaker_level_);
      if (archive.section_version() >= 2) {
        archive.sync("tape_output", tape_output_);
        archive.sync("tape_input", tape_input_);
      }
      video_.sync_state(archive);
      keyboard_.sync_state(archive);
      kernel_.sync_state(archive);
      timers_.sync_state(archive);
      parallel_.sync_state(archive);
      keyboard_port_.sync_state(archive);
      serial_.sync_state(archive);
      clock_chip_.sync_state(archive, "clock_chip");
      for (PcDriveSlot& drive : drives_) {
        drive.sync_state(archive);
      }
      floppy_.sync_state(archive);
      cassette_.sync_state(archive);
      if (coprocessor_) {
        coprocessor_->sync_state(archive);
      }
      unit_.sync_state(archive);
    });
  }

  // ---- the 80186's board (see I80186Unit) ----
  devices::X86Page page(std::uint32_t address) {
    if (address < ram_.size()) {
      return {&ram_[address], &ram_[address], 0};
    }
    if (address >= kRomStart) {
      return {&rom_[address - kRomStart], nullptr, 0};
    }
    return {nullptr, nullptr, 0};
  }
  std::uint8_t read_memory(std::uint32_t) { return 0xFF; }
  void write_memory(std::uint32_t, std::uint8_t) {}
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    if (address < ram_.size()) {
      return ram_[address];
    }
    return address >= kRomStart ? rom_[address - kRomStart] : std::uint8_t{0xFF};
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    if (address < ram_.size()) {
      ram_[address] = value;
    }
  }

  std::uint16_t read_io(std::uint16_t port, std::uint16_t mask) {
    const int low = (mask & 0x00FF) != 0 ? read_even(port) : 0xFF;
    const int high = (mask & 0xFF00) != 0 ? read_odd(port) : 0xFF;
    update_lines();
    return static_cast<std::uint16_t>(low | high << 8);
  }
  void write_io(std::uint16_t port, std::uint16_t value, std::uint16_t mask) {
    if ((mask & 0x00FF) != 0) {
      write_even(port, static_cast<std::uint8_t>(value));
    }
    if ((mask & 0xFF00) != 0) {
      write_odd(port, static_cast<std::uint8_t>(value >> 8));
    }
    update_lines();
  }

  std::uint8_t cascade_vector(int) {
    const std::uint8_t vector = kernel_.acknowledge();
    // The line falls with the acknowledge, so another interrupt that waits makes a new edge.
    unit_.peripherals().set_interrupt_pin(0, false);
    update_lines();
    return vector;
  }

  void run_to(std::int64_t now) {
    if (now < clock_) {
      return;
    }
    advance_clock(static_cast<int>(now - clock_));
    video_.run_to(now);
    kernel_.run_to(now);
    clock_chip_.run_to(now);
    run_timers(now);
    for (PcDriveSlot& drive : drives_) {
      drive.run_to(now);
    }
    if (now > floppy_time_) {
      floppy_.clock(static_cast<int>(now - floppy_time_));
      floppy_time_ = now;
    }
    run_keyboard(now);
    update_tape();
    update_lines();
  }

  [[nodiscard]] std::int64_t next_event() const {
    // How long the CPU may run before the keyboard's processor does: 8 us.
    constexpr std::int64_t kSlice = 64;
    std::int64_t next = least(clock_ + kSlice, video_.next_event(), kernel_.next_event());
    for (const PcDriveSlot& drive : drives_) {
      next = std::min(next, drive.next_event());
    }
    return next;
  }

  // ---- the 8255's pins (see Ppi8255) ----
  void ppi_port_a_output(int value) { printer_data_ = static_cast<std::uint8_t>(value); }
  int ppi_port_a_input() { return 0xFF; }
  // No test switches, nothing on the tape, a printer that is there and never busy, and timer 0's output.
  int ppi_port_b_input() {
    constexpr int kPrinterSelected = 0x40;
    constexpr int kTimer0 = 0x80;
    const bool cassette = (port_c_ & 0x04) == 0;
    return kPrinterSelected | (unit_.peripherals().timer_output(0) ? kTimer0 : 0) |
           (cassette && cassette_.ear() ? 0x04 : 0);
  }
  void ppi_port_c_output(int latch, bool, bool) {
    constexpr int kMotorOff = 0x10;
    constexpr int kStrobe = 0x20;
    constexpr int kFloppyReset = 0x40;
    constexpr int kTerminalCount = 0x80;
    const int changed = latch ^ port_c_;
    port_c_ = static_cast<std::uint8_t>(latch);
    update_tape_input();
    for (PcDriveSlot& drive : drives_) {
      drive.drive().motor_on = (latch & kMotorOff) == 0;
    }
    if ((changed & kStrobe) != 0 && (latch & kStrobe) == 0) {
      printed_.push_back(printer_data_);
    }
    if ((latch & kFloppyReset) != 0) {
      floppy_.reset();
    }
    if ((changed & latch & kTerminalCount) != 0) {
      floppy_.terminal_count();
    }
  }
  int ppi_port_c_pins() { return 0xFF; }

private:
  void power_on() override {
    std::ranges::fill(ram_, std::uint8_t{0});
    video_.clear();
    reset_line();
  }

  void reset_line() override {
    port_c_ = 0;
    tape_output_ = false;
    tape_input_ = false;
    cassette_.motor(false);
    cassette_.output(false);
    receive_count_ = -1;
    receive_bits_ = 0;
    receive_shift_ = 0;
    send_count_ = 0;
    send_bits_ = 0;
    send_shift_ = 0;
    video_.reset();
    keyboard_.reset();
    kernel_.reset();
    timers_.reset();
    for (int channel = 0; channel < 3; ++channel) {
      timers_.gate(channel, true);
    }
    parallel_.reset();
    keyboard_port_.reset();
    serial_.reset();
    floppy_.reset();
    if (coprocessor_) {
      coprocessor_.emplace(devices::X87Model::k8087);
    }
    unit_.reset();
    unit_.refresh_pages();
  }

  // ---- ports ----
  [[nodiscard]] int read_even(int port) {
    switch (port >> 7) {
    case 1:
      return timers_.read(port >> 1 & 3);
    case 2:
      return clock_chip_.read(port >> 1 & 15);
    case 5:
      return kernel_.read(port & 15);
    default:
      break;
    }
    switch (port >> 4) {
    case 0x31:
      return serial_.acknowledge();
    case 0x32:
      return serial_.read(port >> 1 & 1, (port & 4) != 0);
    case 0x33:
      return video_.read(port);
    case 0x34:
      return (port & 2) != 0 ? floppy_.read_data() : floppy_.read_status();
    default:
      return 0xFF;
    }
  }

  [[nodiscard]] int read_odd(int port) {
    if (port < 0x80) {
      return parallel_.read(port >> 1 & 3);
    }
    switch (port >> 4) {
    case 0x31:
      return (port & 2) != 0 ? keyboard_port_.status() : keyboard_port_.read_data();
    case 0x35:
      return floppy_.dma_read();
    default:
      return 0xFF;
    }
  }

  void write_even(int port, std::uint8_t value) {
    if (port >= 0x300 && port < 0x310) {
      cassette_.motor((value & 0x01) != 0);
      return;
    }
    switch (port >> 7) {
    case 1:
      timers_.write(port >> 1 & 3, value);
      return;
    case 2:
      clock_chip_.write(port >> 1 & 15, value);
      return;
    case 5:
      kernel_.write(port & 15, value);
      return;
    default:
      break;
    }
    switch (port >> 4) {
    case 0x32:
      serial_.write(port >> 1 & 1, (port & 4) != 0, value);
      break;
    case 0x33:
      video_.write(port, value);
      break;
    case 0x34:
      if ((port & 2) != 0) {
        floppy_.write_data(value);
      }
      break;
    default:
      break;
    }
  }

  void write_odd(int port, std::uint8_t value) {
    if (port < 0x80) {
      parallel_.write(port >> 1 & 3, value);
      return;
    }
    switch (port >> 4) {
    case 0x31:
      if ((port & 2) != 0) {
        keyboard_port_.write_control(value);
      } else {
        keyboard_port_.write_data(value);
      }
      break;
    case 0x35:
      floppy_.dma_write(value);
      break;
    default:
      break;
    }
  }

  void update_tape() {
    update_tape_output();
    update_tape_input();
  }

  void update_tape_output() {
    const bool level = unit_.peripherals().timer_output(0);
    if (level != tape_output_) {
      tape_output_ = level;
      cassette_.output(!level);
    }
  }

  void update_tape_input() {
    // Bit 2 of the 8255's port C chooses the tape or a pin of a serial socket.
    const bool level = (port_c_ & 0x04) == 0 && cassette_.ear();
    if (level != tape_input_) {
      tape_input_ = level;
      unit_.peripherals().set_timer_input(0, level);
    }
  }

  void update_lines() {
    constexpr int kFloppyInput = 0;
    constexpr int kKeyboardInput = 2;
    kernel_.set_request(kFloppyInput, floppy_.int_pending());
    kernel_.set_request(kKeyboardInput, keyboard_port_.receive_ready());
    auto& chip = unit_.peripherals();
    chip.set_interrupt_pin(0, kernel_.interrupt());
    // INT1 is the keyboard port's TxRDY, which never comes: its CTS isn't connected.
    // The ROM unmasks INT1 without a handler for it.
    chip.set_interrupt_pin(3, serial_.interrupt_request());
    chip.set_dma_request(0, floppy_.data_request());
  }

  // ---- the 8253: the serial ports' clocks ----
  void run_timers(std::int64_t now) {
    const auto clocks = static_cast<int>((now - timer_clock_) / kTimerClocks);
    if (clocks == 0) {
      return;
    }
    timer_clock_ += std::int64_t{clocks} * kTimerClocks;
    constexpr int kPortB = 0;
    constexpr int kSpare = 1;
    constexpr int kPortA = 2;
    static_cast<void>(timers_.clock(kSpare, clocks));
    for (int pulses = timers_.clock(kPortB, clocks); pulses > 0; --pulses) {
      serial_.clock(1);
    }
    for (int pulses = timers_.clock(kPortA, clocks); pulses > 0; --pulses) {
      serial_.clock(0);
    }
  }

  // ---- the keyboard ----
  // Its processor's machine cycle, fifteen clocks of 2.016 MHz, is 400/7 of the CPU's clocks. The serial line's clock
  // follows it step by step, as its bits are timed by its program.
  void run_keyboard(std::int64_t now) {
    constexpr std::int64_t kFineClocks = 7;
    constexpr std::int64_t kCycle = 400;
    while (keyboard_time_ < now * kFineClocks) {
      keyboard_time_ += keyboard_.step() * kCycle;
      const std::int64_t at = keyboard_time_ / kFineClocks;
      for (int pulses = kernel_.run_baud_to(at); pulses > 0; --pulses) {
        ++baud_count_;
        receive_pulse();
        send_pulse();
      }
      keyboard_port_.run_to(baud_count_);
      if (keyboard_.speaker() != speaker_) {
        speaker_ = !speaker_;
        set_speaker(now - at);
      }
    }
    polled_ = keyboard_.take_scanned() || polled_;
  }

  // From the keyboard: the start bit's middle, then the middle of each bit after it.
  void receive_pulse() {
    if (receive_count_ < 0) {
      if (!keyboard_.line()) {
        receive_count_ = keyboard_port_.clocks_per_bit() / 2;
        receive_bits_ = 0;
        receive_shift_ = 0;
      }
      return;
    }
    if (--receive_count_ > 0) {
      return;
    }
    receive_count_ = keyboard_port_.clocks_per_bit();
    const int data = keyboard_port_.data_bits();
    if (receive_bits_ == 0 && keyboard_.line()) {
      receive_count_ = -1; // it was no start bit
      return;
    }
    if (receive_bits_ >= 1 && receive_bits_ <= data && keyboard_.line()) {
      receive_shift_ = static_cast<std::uint16_t>(receive_shift_ | 1 << (receive_bits_ - 1));
    }
    ++receive_bits_;
    if (receive_bits_ == 1 + data + (keyboard_port_.parity() ? 1 : 0) + 1) {
      keyboard_port_.receive(static_cast<std::uint8_t>(receive_shift_));
      receive_count_ = -1;
    }
  }

  // To the keyboard, whose interrupt input the line is.
  void send_pulse() {
    if (send_bits_ == 0) {
      const int sent = keyboard_port_.take_sent();
      if (sent < 0) {
        return;
      }
      const int data = keyboard_port_.data_bits();
      send_shift_ = static_cast<std::uint16_t>(sent << 1 | 3 << (data + 1));
      send_bits_ = static_cast<std::uint8_t>(data + 3);
      send_count_ = 0;
    }
    if (send_count_ == 0) {
      keyboard_.set_input((send_shift_ & 1) != 0);
      send_shift_ = static_cast<std::uint16_t>(send_shift_ >> 1);
      --send_bits_;
      send_count_ = keyboard_port_.clocks_per_bit();
    }
    --send_count_;
  }

  // The little loudspeaker in the keyboard.
  void set_speaker(std::int64_t behind) {
    constexpr int kLoudness = 60; // for each percent of the volume
    const int level = speaker_ ? kLoudness * volume_ : 0;
    const std::int64_t time = std::clamp<std::int64_t>(std::int64_t{sound_time()} - behind, 0, frame_cycles_ - 1);
    synth_.add_delta(static_cast<std::uint32_t>(time), level - speaker_level_, level - speaker_level_);
    speaker_level_ = level;
  }

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"compis"}; }
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }

  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> rom_;
  std::optional<devices::X87> coprocessor_;

  compis::Video video_;
  compis::Keyboard keyboard_;
  devices::I80130 kernel_{3, 7};
  devices::I8253 timers_;
  devices::Ppi8255<Compis> parallel_{*this};
  devices::I8251 keyboard_port_;
  devices::Z80Dart serial_; // Intel's 8274 is NEC's uPD7201, and as good as Zilog's SIO in the asynchronous modes
  devices::Mm58174 clock_chip_{kClockHz / 10};
  Cassette cassette_;

  SlotBay media_;
  std::array<PcDriveSlot, 2> drives_;
  PcDriveReports reports_;
  devices::Upd765 floppy_;
  std::int64_t floppy_time_ = 0;

  std::uint8_t port_c_ = 0;
  std::uint8_t printer_data_ = 0;
  std::vector<std::uint8_t> printed_;
  bool tape_output_ = false;
  bool tape_input_ = false;

  std::int64_t timer_clock_ = 0;
  std::int64_t keyboard_time_ = 0; // in sevenths of a clock
  std::int64_t baud_count_ = 0;
  int receive_count_ = -1; // pulses to the next sample, or -1 while the line is idle
  std::uint8_t receive_bits_ = 0;
  std::uint16_t receive_shift_ = 0;
  int send_count_ = 0;
  std::uint8_t send_bits_ = 0;
  std::uint16_t send_shift_ = 0;

  bool speaker_ = true;
  int speaker_level_ = 0;
  int volume_ = 75;

  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain video_domain_{"Video RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
  I80186Unit<Compis> unit_;
};

class CompisFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "TeleNova ");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "compis",
        "",
        "Compis",
        "Compis",
        "Curt Coder, Vitrine contributors",
        "The computer that Sweden had made for its schools: an 80186 with a bitmap of 640 by 400 "
        "dots under iRMX 86, whose menus and programs are in Swedish.",
        "TeleNova",
        1985};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"compis", "Intel 80186, 7.68 MHz; Intel 8748", "NEC uPD7220, 640x400 in one colour",
         "a loudspeaker in the keyboard", "128K or 256K, 32K video", "5.25\" floppy disk (uPD765), cassette"},
        {"compis2", "Intel 80186, 7.68 MHz, Intel 8087; Intel 8748", "NEC uPD7220, 640x400 or 1280x800 in one colour",
         "a loudspeaker in the keyboard", "256K to 768K, 32K or 128K video", "5.25\" floppy disk (uPD765), cassette"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The Compis of 1985, or the Compis II of 1986 with more memory.", "compis",
                      {{"compis", "Compis"}, {"compis2", "Compis II"}});
      std::vector<SettingOption> versions;
      for (const RomVersion& version : kVersions) {
        versions.push_back({version.id, version.label});
      }
      schema.add_enum("rom", "ROM", "The version of the ROMs.", std::string(kNewestVersion), std::move(versions));
      schema.add_enum("memory", "RAM", "The Compis has 128K or 256K, and the Compis II 256K or more.", "256",
                      {{"128", "128K"}, {"256", "256K"}, {"512", "512K"}, {"768", "768K"}});
      schema.add_enum("graphics", "Graphics board",
                      "HRG shows 640 by 400 dots; UHRG can show 1280 by 800, for the programs that know it.", "hrg",
                      {{"hrg", "HRG"}, {"uhrg", "UHRG"}});
      schema.add_bool("coprocessor", "8087", "The arithmetic processor, for which the Compis II has a socket.", false);
      return schema;
    }();
    return kSync;
  }

  [[nodiscard]] std::vector<std::string> per_model_sync_keys() const override { return {"memory"}; }
  [[nodiscard]] std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    if (model == "compis2") {
      return {{"memory", std::string("512")}};
    }
    return {};
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Volume", "The keyboard's loudspeaker.", 50, 0, 100);
      schema.add_enum("monitor", "Monitor", "The colour of its phosphor.", "green",
                      {{"green", "Green"}, {"amber", "Amber"}, {"white", "White"}});
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const RomVersion& version : kVersions) {
        for (const RomPart& part : version.parts) {
          if (part.id != nullptr) {
            list.push_back(
                {part.id, part.description, version.id == kNewestVersion, {{part.sha1, part.size, part.description}}});
          }
        }
      }
      list.push_back({kKeyboardRom,
                      "Compis: keyboard processor (8748)",
                      true,
                      {{kKeyboardRomSha1, kKeyboardRomBytes, "Compis: keyboard processor, 1.3"}}});
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return compis::Keyboard::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Compis>(params);
  }
};

} // namespace

const emu::CoreFactory& compis_factory() {
  static const CompisFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
