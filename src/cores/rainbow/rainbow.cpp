// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Miodrag Milanovic, Karl-Ludwig Deisenhofer
// Derived from: MAME @ db241df3f0 src/mame/dec/rainbow.cpp (the ROMs' places and the interrupts' order)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// Digital's Rainbow 100 of 1982, a terminal that is also a computer of two processors, which run at the same time: an
// 8088 with the screen, the keyboard and the serial ports, and a Z80 with the disks. They share 62K of memory and a
// mailbox each way. The 8088's ports:
//
//   00  the mailbox                        0C  DC012: how characters look (10C: with the watchdog off)
//   02  modem lines, lamps                 0E  printer's speed
//   04  DC011: the picture's timing        10  8251: keyboard
//   06  modem port's speeds                40  uPD7201: modem port and printer
//   08  what is fitted
//   0A  diagnostics, the Z80's reset, the settings' memory
//
// The Z80's: 00 the mailbox, 20 and 21 status and what is at its address 0, 40 the drives, 60 the FD1793.
// See docs/rainbow.md.

#include "cores/rainbow/rainbow.h"

#include "cores/ibmpc/serial_mouse.h"
#include "cores/ibmpc/time.h"
#include "cores/rainbow/graphics.h"
#include "cores/rainbow/keyboard.h"
#include "cores/rainbow/video.h"
#include "cores/shared/i8086_unit.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/pc_drives.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/i8251/i8251.h"
#include "devices/io/z80dart/z80dart.h"
#include "devices/storage/floppy/controllers/wd1793/wd1793.h"
#include "devices/storage/hard_disk/wd1002/wd1002.h"

#include <algorithm>
#include <array>
#include <bit>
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

constexpr int kClockHz = 4'814'680;                             // the 8088's: a fifth of 24.0734 MHz
constexpr int kFrameClocks = 262 * rainbow::Video::kLineClocks; // the Z80's clock is a sixth
constexpr std::size_t kKilobyte = 1024;

struct Firmware {
  const char* id;
  const char* description;
  const char* sha1;
  std::size_t bytes;
  std::uint32_t address; // of the 8088, or 0 for the character generator
};
constexpr std::array<Firmware, 4> kRoms100A = {{
    {"rainbow.23-176e4", "DEC Rainbow 100-A: ROM at FA000 (23-176E4)", "86604dccea84b46e05d705abeda25b12f7cc8c59",
     0x2000, 0xFA000},
    {"rainbow.23-177e4", "DEC Rainbow 100-A: ROM at FC000 (23-177E4)", "ed19944ae711e97d6bec34c885be04c4c3c95852",
     0x2000, 0xFC000},
    {"rainbow.23-092e4", "DEC Rainbow 100-A: ROM at FE000 (23-092E4)", "e82cf69b811f1e376621277f81db28e299fe06f0",
     0x2000, 0xFE000},
    {"rainbow.23-020e3", "DEC Rainbow 100-A: characters (23-020E3)", "8e940e32f39ec5c51cae0351ddd59ab06416d5c6", 0x1000,
     0},
}};
constexpr Firmware kCharacters = {"rainbow.23-037e3", "DEC Rainbow 100-B and 190: characters (23-037E3)",
                                  "bc299ff1cb74afcededf1a7beb9001188fdcf02f", 0x1000, 0};
constexpr std::array<Firmware, 3> kRoms100B = {{
    {"rainbow.23-022e5", "DEC Rainbow 100-B: ROM at F0000 (23-022E5)", "736306d2a36bd44f95a39b36ebbab211cc8fea6e",
     0x4000, 0xF0000},
    {"rainbow.23-020e5", "DEC Rainbow 100-B: ROM at F8000 (23-020E5)", "8269b0d95dc6efbe67d500dac3999df4838625d8",
     0x4000, 0xF8000},
    kCharacters,
}};
constexpr std::array<Firmware, 3> kRoms190 = {{
    {"rainbow.190-rom0", "DEC Rainbow 190: ROM at F0000", "4aff5b1e031d3b5eafc568b23e68235270bb34de", 0x4000, 0xF0000},
    {"rainbow.190-rom1", "DEC Rainbow 190: ROM at F8000", "d29793f7014c57a4e7cb77bbf6e84f9113635ed2", 0x4000, 0xF8000},
    kCharacters,
}};

std::string model_of(const CoreCreateParams& params) { return params.sync_settings.get_string("model"); }

std::span<const Firmware> roms_of(const std::string& model) {
  if (model == "100a") {
    return kRoms100A;
  }
  return model == "190" ? std::span<const Firmware>(kRoms190) : std::span<const Firmware>(kRoms100B);
}

std::vector<std::uint8_t> load_firmware(const CoreCreateParams& params, const Firmware& wanted) {
  auto data = params.firmware ? params.firmware(wanted.id) : std::nullopt;
  if (!data || data->size() != wanted.bytes) {
    throw std::runtime_error(std::string("The Rainbow needs its firmware (") + wanted.id +
                             "): see the firmware manager.");
  }
  return *std::move(data);
}

std::size_t ram_bytes(const CoreCreateParams& params) {
  return static_cast<std::size_t>(std::stoi(params.sync_settings.get_string("memory"))) * kKilobyte;
}

class Rainbow final : public MachineBase, private OnScreenKeyboard, private Printer, private SaveRam {
public:
  explicit Rainbow(const CoreCreateParams& params)
      : MachineBase("DEC Rainbow Controller", kClockHz, kFrameClocks), first_(model_of(params) == "100a"),
        ram_(ram_bytes(params)), rom_(kRomBytes, 0xFF),
        characters_(load_firmware(params, roms_of(model_of(params)).back())), video_(characters_),
        keyboard_(controller_), slots_{drive_slot("drive_a", "Drive A"), drive_slot("drive_b", "Drive B"),
                                       drive_slot("drive_c", "Drive C"), drive_slot("drive_d", "Drive D")},
        second_(Link{this}), unit_(*this) {
    add_power_buttons();
    for (const Firmware& file : roms_of(model_of(params))) {
      if (file.address == 0) {
        continue;
      }
      const std::vector<std::uint8_t> data = load_firmware(params, file);
      // The sockets are of 32K, half of which is seen twice.
      constexpr std::size_t kSocket = 0x8000;
      const std::size_t copies = file.bytes == kSocket / 2 ? 2 : 1;
      for (std::size_t copy = 0; copy < copies; ++copy) {
        std::ranges::copy(data,
                          rom_.begin() + static_cast<std::ptrdiff_t>(file.address - kRomStart + copy * file.bytes));
      }
    }
    const std::size_t drives = params.sync_settings.get_string("drives") == "4" ? 4 : 2;
    for (std::size_t index = 0; index < slots_.size(); ++index) {
      floppy_.drives[index] = &slots_[index].drive();
      slots_[index].set_own_disk({80, 1, 10, 512, 1, 34}); // as Digital's RX50 has them
      if (index < drives) {
        reports_.attach(slots_[index]);
        media_.attach(slots_[index]);
      }
    }
    if (params.sync_settings.get_string("hard_disk") == "fitted") {
      hard_disk_fitted_ = !first_;
    }
    if (hard_disk_fitted_) {
      media_.attach(hard_disk_);
      hard_controller_.set_buffer_by_hand(true);
    }
    if (params.sync_settings.get_string("modem_port") == "mouse") {
      // Windows' driver takes some 13 ms over each report and loses the characters that come meanwhile.
      constexpr std::int64_t kPause = ibmpc::kTicksPerSecond / 100;
      mouse_.emplace(controller_, kPause);
    }
    if (params.sync_settings.get_string("graphics") == "fitted") {
      graphics_ = std::make_unique<rainbow::Graphics>(first_);
    }
    floppy_.paced_reads = true;
    floppy_.exact_steps = true; // the self-test has little patience
    floppy_.head_time_ms = 500; // the RX50's motor comes to speed in it
    floppy_.unread_address_ends = true;
    floppy_.configure_timing(kClockHz);
    serial_.set_transmit_listener(&Rainbow::serial_sent, this);
    keep_first_settings();
    serial_.set_receive_fifo(true);
    serial_.set_upd7201(true);

    ram_domain_.rebind(ram_);
    private_domain_.rebind(private_ram_);
    video_domain_.rebind(video_.memory());
    rom_domain_.rebind(rom_);
    if (graphics_) {
      graphics_domain_.rebind(graphics_->memory());
    }
    add_domain(ram_domain_);
    add_domain(unit_.bus_domain());
    add_domain(private_domain_);
    add_domain(video_domain_);
    add_domain(rom_domain_);
    if (graphics_) {
      add_domain(graphics_domain_);
    }
    offer_debugger(unit_);
    offer<MediaBay>(media_);
    offer<DriveActivity>(reports_);
    offer<DiskInfo>(reports_);
    offer<DriveLight>(reports_);
    offer<OnScreenKeyboard>(*this);
    offer<Printer>(*this);
    offer<SaveRam>(*this);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    printed_.clear();
    begin_frame(input);
    keyboard_.sample(input);
    if (mouse_) {
      mouse_->update(input);
    }
    const std::int64_t end = clock_ - frame_cycle_ + frame_cycles_;
    unit_.settle();
    while (unit_.now() < end) {
      if (held_until_ == 0) [[likely]] {
        unit_.cpu().step();
      } else if (unit_.now() < held_until_) {
        unit_.tick();
      } else {
        held_until_ = 0;
        unit_.cpu().reset();
      }
    }
    run_to(unit_.now());
    polled_ = keyboard_.device().take_scanned();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    const bool chosen = (diagnostic_ & kGraphicsChosen) != 0 || (both_monitors_ && graphics_ && graphics_->shown());
    return graphics_ && chosen ? graphics_->view() : video_.view();
  }

  void put_settings(const SettingsValues& settings) override {
    volume_ = static_cast<int>(settings.get_int("volume"));
    const std::string monitor = settings.get_string("monitor");
    both_monitors_ = monitor == "both";
    const auto show = [&](rainbow::Graphics::Monitor kind, int red, int green, int blue) {
      video_.set_colour(red, green, blue);
      if (graphics_) {
        graphics_->set_monitor(kind, red, green, blue);
      }
    };
    using enum rainbow::Graphics::Monitor;
    if (monitor == "green") {
      show(Monochrome, 86, 255, 118);
    } else if (monitor == "amber") {
      show(Monochrome, 255, 184, 64);
    } else if (monitor == "colour") {
      show(Colour, 0, 255, 0);
    } else {
      show(both_monitors_ ? Both : Monochrome, 255, 255, 255);
    }
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("rainbow", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("private_ram", std::span(private_ram_));
      archive.sync_array("settings", std::span(settings_));
      archive.sync_array("kept", std::span(kept_));
      archive.sync("diagnostic", diagnostic_);
      archive.sync("to_z80", to_z80_);
      archive.sync("to_8088", to_8088_);
      archive.sync("z80_called", z80_called_);
      archive.sync("i8088_called", i8088_called_);
      archive.sync("flipped", flipped_);
      archive.sync("z80_clocks", z80_clocks_);
      archive.sync("z80_waits", z80_waits_);
      archive.sync("modem_control", modem_control_);
      archive.sync("modem_speeds", modem_speeds_);
      archive.sync("printer_speed", printer_speed_);
      archive.sync("serial_clocks", serial_clocks_);
      archive.sync("keyboard_clocks", keyboard_clocks_);
      archive.sync("keyboard_bits", keyboard_bits_);
      archive.sync("drive_control", drive_control_);
      archive.sync_vector("recording", recording_);
      archive.sync("picture_heard_from", picture_heard_from_);
      archive.sync("floppy_time", floppy_time_);
      archive.sync_array("cylinder", std::span(cylinder_));
      archive.sync("stepped", stepped_);
      archive.sync("outwards", outwards_);
      archive.sync("watchdog", watchdog_);
      archive.sync("answered_at", answered_at_);
      archive.sync("held_until", held_until_);
      archive.sync("sound_level", sound_level_);
      video_.sync_state(archive);
      if (graphics_) {
        graphics_->sync_state(archive);
      }
      keyboard_.device().sync_state(archive);
      if (mouse_) {
        mouse_->sync_state(archive);
      }
      usart_.sync_state(archive);
      serial_.sync_state(archive);
      for (PcDriveSlot& slot : slots_) {
        slot.sync_state(archive);
      }
      floppy_.sync_state(archive);
      if (hard_disk_fitted_) {
        hard_disk_.sync_state(archive);
        if (archive.is_reading()) {
          hard_disk_in_ = hard_disk_.disk();
          hard_controller_.reattach(hard_disk_in_);
          shape_hard_disk();
        }
        hard_controller_.sync_state(archive);
        archive.sync("index_cleared", index_cleared_);
        archive.sync("steps_seen", steps_seen_);
        archive.sync("inwards", inwards_);
      }
      second_.sync_state(archive);
      unit_.sync_state(archive);
    });
    if (archive.is_reading()) {
      select_drive();
    }
  }

  // ---- the 8088's board (see I8086Unit) ----
  std::uint16_t read_memory(std::uint32_t address, bool) { return peek(address); }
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
    if (address >= kVideoStart) {
      return video_.read(address - kVideoStart);
    }
    if (address >= kSettingsStart) {
      return static_cast<std::uint8_t>(settings_[address & 0xFF] | 0xF0); // it is of four bits
    }
    return 0;
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    if (address < ram_.size()) {
      ram_[address] = value;
    } else if (address >= kVideoStart && address < kRomStart) {
      video_.write(address - kVideoStart, value);
    } else if (address >= kSettingsStart && address < kVideoStart) {
      settings_[address & 0xFF] = value & 0x0F;
    }
  }
  [[nodiscard]] int memory_wait(std::uint32_t address) const {
    return address >= kVideoStart && address < kRomStart ? video_.wait(unit_.now()) : 0;
  }
  [[nodiscard]] static int io_wait(std::uint16_t) { return 0; }
  std::uint16_t read_io(std::uint16_t port, bool) {
    const std::uint8_t value = read_port(port & 0xFF);
    update_lines();
    return value;
  }
  void write_io(std::uint16_t port, std::uint16_t value, bool) {
    write_port(port, static_cast<std::uint8_t>(value & 0xFF));
    update_lines();
  }
  // The highest of those that ask; the board has no interrupt controller.
  std::uint8_t acknowledge_interrupt() {
    constexpr std::uint8_t kFirstVector = 0x20;
    constexpr std::uint8_t kMoved = 0x80;
    const int which = std::countr_zero(static_cast<unsigned>(interrupts() | 0x80));
    if (which == kVertical) {
      answered_at_ = clock_;
      if (sends_recording() && picture_heard_from_ == 0) {
        picture_heard_from_ = clock_ + kPictureStart;
      }
    }
    return static_cast<std::uint8_t>((kFirstVector + which) | (vectors_moved() ? kMoved : 0));
  }

  void run_to(std::int64_t now) {
    if (now <= clock_) {
      return;
    }
    advance_clock(static_cast<int>(now - clock_));
    video_.run_to(now);
    if (graphics_) {
      graphics_->run_to(now);
    }
    run_second(now);
    run_drives(now);
    run_hard_disk(now);
    run_keyboard(now);
    run_serial(now);
    run_mouse();
    run_watchdog(now);
    update_lines();
  }

  [[nodiscard]] std::int64_t next_event() const {
    constexpr std::int64_t kSlice = 32; // clocks: 6.6 us
    return clock_ + kSlice;
  }

private:
  static constexpr std::int64_t kPatience = std::int64_t{kClockHz} * 108 / 1000; // the watchdog's
  static constexpr std::uint32_t kRomStart = 0xF0000;
  static constexpr std::size_t kRomBytes = 0x10000;
  static constexpr std::uint32_t kVideoStart = 0xEE000;
  static constexpr std::uint32_t kSettingsStart = 0xED000;
  static constexpr std::size_t kSettings = 256;
  static constexpr std::uint16_t kPrivateBytes = 0x800;

  // The interrupts, highest first.
  static constexpr int kVertical = 0;
  static constexpr int kGraphics = 2;
  static constexpr int kSerial = 4;
  static constexpr int kHardDisk = 5;
  static constexpr int kKeyboard = 6;
  static constexpr int kMailbox = 7;

  // Bits of the diagnostic port.
  static constexpr int kZ80Runs = 0x01;
  static constexpr int kVideoShown = 0x02;
  static constexpr int kGraphicsChosen = 0x04;
  static constexpr int kRecordingSent = 0x10;
  static constexpr int kPortsLooped = 0x20;
  static constexpr int kKeepSettings = 0x40;
  static constexpr int kRecallSettings = 0x80;

  // The Z80's pins.
  struct Link {
    Rainbow* machine;
    std::uint8_t FetchMemory(std::uint16_t address) {
      if (!machine->is_private(address)) {
        ++machine->z80_waits_;
      }
      return machine->z80_memory(address);
    }
    std::uint8_t ReadMemory(std::uint16_t address) { return machine->z80_memory(address); }
    void WriteMemory(std::uint16_t address, std::uint8_t value) { machine->z80_memory(address) = value; }
    std::uint8_t ReadHardware(std::uint16_t port) { return machine->z80_read(port & 0x7F); }
    void WriteHardware(std::uint16_t port, std::uint8_t value) { machine->z80_write(port & 0x7F, value); }
    std::uint8_t FetchDB() { return 0xF7; } // RST 30
    void OnExecFetch(std::uint16_t) {}
    void IRQCallback() {}
    void NMICallback() {}
    void IRQACKCallback() {}
  };

  [[nodiscard]] static PcDriveSlot drive_slot(const char* id, const char* name) {
    devices::FloppyDriveProfile rx50 = devices::FloppyDriveProfile::kFloppy525;
    rx50.sides = 1;
    // MS-DOS wants to see the index hole twice in the 528 ms after it starts the motor: the disk turns as it speeds up.
    rx50.spin_up_ms = 100;
    return {{id, name, PcDriveSlot::extensions()}, rx50, "5.25inch", kClockHz};
  }

  void power_on() override {
    std::ranges::fill(ram_, std::uint8_t{0});
    private_ram_.fill(0);
    std::ranges::fill(video_.memory(), std::uint8_t{0});
    if (graphics_) {
      graphics_->power_on();
    }
    settings_.fill(0);
    keyboard_.device().power_on();
    reset_line();
  }

  void reset_line() override {
    diagnostic_ = 0;
    to_z80_ = 0;
    to_8088_ = 0;
    z80_called_ = false;
    i8088_called_ = false;
    flipped_ = true;
    z80_waits_ = 0;
    modem_control_ = 0;
    power_mouse();
    modem_speeds_ = 0;
    printer_speed_ = 0;
    watchdog_ = false;
    answered_at_ = clock_;
    held_until_ = 0;
    video_.reset();
    usart_.reset();
    serial_.reset();
    constexpr int kModem = 0;
    serial_.set_cts(kModem, false); // no cable
    serial_.set_dcd(kModem, false);
    floppy_.reset();
    hard_controller_.reset();
    drive_control_ = 0;
    select_drive();
    second_.ResetLine();
    update_lines();
    unit_.reset();
  }

  // ---- ports of the 8088 ----
  [[nodiscard]] std::uint8_t read_port(int port) {
    switch (port) {
    case 0x00:
      i8088_called_ = false;
      return to_8088_;
    case 0x02:
      return modem_status();
    case 0x08:
      return fitted();
    case 0x0A: {
      constexpr int kStraps = 0x0E;
      return static_cast<std::uint8_t>((diagnostic_ & 0xF1) | kStraps);
    }
    case 0x10:
      return usart_.read_data();
    case 0x11:
      return usart_.status();
    case 0x40:
    case 0x41:
    case 0x42:
    case 0x43:
      return serial_.read(port & 1, (port & 2) != 0);
    default:
      if (graphics_ && port >= 0x50 && port <= 0x57) {
        return graphics_->read(port);
      }
      return hard_disk_fitted_ && port >= 0x60 && port <= 0x69 ? read_hard_disk(port - 0x60) : std::uint8_t{0xFF};
    }
  }

  void write_port(std::uint16_t port, std::uint8_t value) {
    switch (port & 0xFF) {
    case 0x00:
      to_z80_ = value;
      z80_called_ = true;
      break;
    case 0x02:
      modem_control_ = value;
      power_mouse();
      break;
    case 0x04:
      video_.write_timing(value);
      break;
    case 0x06:
      modem_speeds_ = value;
      break;
    case 0x0A:
      write_diagnostic(value);
      break;
    case 0x0C:
      watchdog_ = (port & 0x100) == 0;
      video_.write_control(value);
      answered_at_ = clock_;
      break;
    case 0x0E:
      printer_speed_ = value;
      break;
    case 0x10:
      usart_.write_data(value);
      break;
    case 0x11:
      usart_.write_control(value);
      break;
    case 0x40:
    case 0x41:
    case 0x42:
    case 0x43:
      serial_.write(port & 1, (port & 2) != 0, value);
      break;
    default:
      if (graphics_ && (port & 0xF8) == 0x50) {
        graphics_->write(port, value);
      } else if (const int place = (port & 0xFF) - 0x60; hard_disk_fitted_ && place >= 0 && place <= 8) {
        write_hard_disk(place, value);
      }
      break;
    }
  }

  // Bits of what is there are low.
  [[nodiscard]] std::uint8_t fitted() const {
    constexpr int kHardDiskCard = 0x01;
    constexpr int kGraphicsCard = 0x04;
    constexpr int kMoreMemory = 0x08;
    const bool more = first_ && ram_.size() > 64 * kKilobyte;
    return static_cast<std::uint8_t>(
        0xFF & ~((more ? kMoreMemory : 0) | (graphics_ ? kGraphicsCard : 0) | (hard_disk_fitted_ ? kHardDiskCard : 0)));
  }

  [[nodiscard]] std::uint8_t modem_status() const {
    return static_cast<std::uint8_t>((watchdog_ ? 0 : 0x20) | (i8088_called_ ? 0 : 0x40) | (z80_called_ ? 0 : 0x80));
  }

  void write_diagnostic(std::uint8_t value) {
    const int before = diagnostic_;
    diagnostic_ = value;
    if (((before ^ value) & kZ80Runs) != 0) {
      floppy_.reset();
      second_.ResetLine();
      z80_waits_ = 0;
      flipped_ = true;
    }
    if (!sends_recording()) {
      recording_.clear();
      picture_heard_from_ = 0;
    }
    video_.show((value & kVideoShown) != 0);
    if ((before & kKeepSettings) != 0 && (value & kKeepSettings) == 0) {
      kept_ = settings_;
    }
    if ((before & kRecallSettings) == 0 && (value & kRecallSettings) != 0) {
      settings_ = kept_;
    }
  }

  // The keyboard chip's DTR pin, on all but the first machine.
  [[nodiscard]] bool vectors_moved() const {
    return !first_ && (usart_.command() & devices::I8251::kDataTerminalReady) == 0;
  }

  [[nodiscard]] int interrupts() const {
    const bool keyboard = usart_.receive_ready() || usart_.transmit_ready();
    return (video_.interrupt() ? 1 << kVertical : 0) | (graphics_ && graphics_->interrupt() ? 1 << kGraphics : 0) |
           (serial_.interrupt_request() ? 1 << kSerial : 0) |
           (hard_disk_fitted_ && hard_controller_.interrupt() ? 1 << kHardDisk : 0) | (keyboard ? 1 << kKeyboard : 0) |
           (i8088_called_ ? 1 << kMailbox : 0);
  }
  void update_lines() {
    unit_.cpu().set_intr(interrupts() != 0);
    unit_.cpu().set_busy(sends_recording() && !serial_.interrupt_request()); // the self-test paces itself by it
  }

  // An 8088 that has long not answered an interrupt of the picture's is reset. The watchdog stays on, which tells the
  // ROM why it starts.
  void run_watchdog(std::int64_t now) {
    if (watchdog_ && now - answered_at_ > kPatience) {
      answered_at_ = now + kPatience;
      held_until_ = now + kPatience;
    }
  }

  // ---- the Z80 ----
  [[nodiscard]] bool is_private(std::uint16_t address) const {
    return static_cast<std::uint16_t>(flipped_ ? address ^ 0x8000 : address) < kPrivateBytes;
  }
  [[nodiscard]] std::uint8_t& z80_memory(std::uint16_t address) {
    const auto place = static_cast<std::uint16_t>(flipped_ ? address ^ 0x8000 : address);
    return place < kPrivateBytes ? private_ram_[place] : ram_[place];
  }

  void run_second(std::int64_t now) {
    const std::int64_t end = now * 5 / 6;
    if ((diagnostic_ & kZ80Runs) == 0) {
      z80_clocks_ = end;
      return;
    }
    second_.FlagI = z80_called_;
    while (z80_clocks_ < end) {
      ++z80_clocks_;
      if (z80_waits_ > 0) {
        --z80_waits_;
      } else {
        second_.ExecuteOne();
      }
    }
  }

  [[nodiscard]] std::uint8_t z80_read(int port) {
    switch (port) {
    case 0x00:
      z80_called_ = false;
      second_.FlagI = false;
      return to_z80_;
    case 0x20:
    case 0x21:
      return drives_and_mailboxes();
    case 0x40:
      return drive_status();
    case 0x60:
      return floppy_.read_status();
    case 0x61:
      return floppy_.read_track();
    case 0x62:
      return floppy_.read_sector();
    case 0x63:
      return floppy_.read_data();
    default:
      return 0xFF;
    }
  }

  void z80_write(int port, std::uint8_t value) {
    switch (port) {
    case 0x00:
      to_8088_ = value;
      i8088_called_ = true;
      break;
    case 0x20:
      flipped_ = true;
      break;
    case 0x21:
      flipped_ = false;
      break;
    case 0x40:
      drive_control_ = value;
      select_drive();
      break;
    case 0x60:
      floppy_.write_command(value);
      break;
    case 0x61:
      floppy_.write_track(value);
      break;
    case 0x62:
      floppy_.write_sector(value);
      break;
    case 0x63:
      floppy_.write_data(value);
      break;
    default:
      break;
    }
  }

  // ---- floppy disks ----
  [[nodiscard]] std::size_t drive() const { return drive_control_ & 3; }
  [[nodiscard]] const devices::FloppyDrive& selected() const { return slots_[drive()].drive(); }

  // The drive's READY, with its motor on or off.
  [[nodiscard]] bool disk_in_drive() const {
    const auto& disk = selected().disk;
    return disk && disk->cylinders() > 0;
  }

  void select_drive() {
    constexpr int kSetReady = 0x04; // the line is held (DEC's manual; MAME has it the other way round)
    floppy_.ready_tied = disk_in_drive() || (drive_control_ & kSetReady) != 0;
    floppy_.set_system(static_cast<int>(drive()), 0, true);
    run_motors();
  }

  // An RX50 is two drives with one motor, which loading the heads starts as well.
  void run_motors() {
    for (std::size_t index = 0; index < slots_.size(); ++index) {
      const int bit = index < 2 ? 0x08 : 0x10;
      const bool loaded = floppy_.head_loaded() && index / 2 == drive() / 2;
      slots_[index].drive().motor_on = loaded || (drive_control_ & bit) != 0;
    }
  }

  [[nodiscard]] std::uint8_t drive_status() const {
    constexpr int kKept = 0x03;
    constexpr int kMotors = 0x18;
    constexpr int kLastWide = 43;
    return static_cast<std::uint8_t>((drive_control_ & kKept) | (~drive_control_ & kMotors) |
                                     (floppy_.read_track() > kLastWide ? 0 : 0x04) |
                                     (floppy_.int_request() ? 0x40 : 0) | (floppy_.data_request() ? 0x80 : 0));
  }

  [[nodiscard]] std::uint8_t drives_and_mailboxes() {
    const devices::FloppyDrive& now = selected();
    const auto value = static_cast<std::uint8_t>(
        (flipped_ ? 0 : 0x01) | (z80_called_ ? 0 : 0x02) | (i8088_called_ ? 0 : 0x04) | (disk_in_drive() ? 0 : 0x08) |
        (outwards_ ? 0x10 : 0) | (now.track0() ? 0x20 : 0) | 0x40 | (stepped_ ? 0 : 0x80));
    stepped_ = false;
    return value;
  }

  void run_drives(std::int64_t now) {
    for (PcDriveSlot& slot : slots_) {
      slot.run_to(now);
    }
    floppy_.clock(static_cast<int>(now - floppy_time_));
    floppy_time_ = now;
    select_drive(); // a disk may have come or gone
    // It also has one carriage for the heads of both.
    const std::size_t pair = drive() / 2;
    const int cylinder = selected().current_cylinder();
    if (cylinder != cylinder_[pair]) {
      stepped_ = true;
      outwards_ = cylinder < cylinder_[pair];
      cylinder_[pair] = cylinder;
      slots_[drive() ^ 1].drive().seek_to(cylinder);
    }
  }

  // ---- the hard disk ----
  [[nodiscard]] static std::int64_t microseconds(std::int64_t clocks) { return clocks * 1'000'000 / kClockHz; }

  // Tracks of 16 sectors: DEC's RD50, RD51 (the card's own), RD31, RD52, RD32 and RD53, by their size.
  void shape_hard_disk() {
    constexpr int kSectors = 16;
    constexpr std::array<devices::DiskShape, 6> kDrives = {{{153, 4, kSectors},
                                                            {306, 4, kSectors},
                                                            {615, 4, kSectors},
                                                            {512, 8, kSectors},
                                                            {820, 6, kSectors},
                                                            {1024, 8, kSectors}}};
    if (hard_disk_in_ == nullptr || hard_disk_in_->shape().sectors == kSectors) {
      return;
    }
    for (const devices::DiskShape& drive : kDrives) {
      const auto sectors = static_cast<std::uint64_t>(drive.cylinders * drive.heads * drive.sectors);
      if (hard_disk_in_->sectors() <= sectors || &drive == &kDrives.back()) {
        hard_controller_.set_shape(drive);
        return;
      }
    }
  }

  void run_hard_disk(std::int64_t now) {
    if (!hard_disk_fitted_) {
      return;
    }
    if (hard_disk_.disk() != hard_disk_in_) {
      hard_disk_in_ = hard_disk_.disk();
      hard_controller_.attach(hard_disk_in_);
      shape_hard_disk();
    }
    const int before = hard_controller_.current_cylinder();
    hard_controller_.run_to(microseconds(now));
    note_steps(before);
    reports_.set_hard_disk_busy(hard_controller_.busy());
  }
  void note_steps(int before) {
    const int after = hard_controller_.current_cylinder();
    if (after != before) {
      inwards_ = after > before;
    }
  }

  // The WD1010's eight registers, and two of the card's own.
  std::uint8_t read_hard_disk(int port) {
    constexpr int kSecondStatus = 8;
    constexpr int kStatus = 7;
    constexpr int kHead = 6;
    if (port < kSecondStatus) {
      return hard_controller_.read(port, microseconds(clock_));
    }
    constexpr std::int64_t kRevolution = kClockHz / 60;
    if (port == kSecondStatus) {
      constexpr int kCard = 0xA0;
      const std::uint8_t status = hard_controller_.peek(kStatus);
      const bool index = hard_disk_in_ != nullptr && clock_ / kRevolution != index_cleared_ / kRevolution;
      return static_cast<std::uint8_t>(kCard | (status & 0x10) | (inwards_ ? 0x08 : 0) |
                                       (hard_controller_.steps_taken() != steps_seen_ ? 0x04 : 0) | (index ? 0x02 : 0) |
                                       ((status & 0x80) != 0 ? 0x01 : 0));
    }
    const bool there = hard_disk_in_ != nullptr;
    const int head = hard_controller_.peek(kHead);
    return static_cast<std::uint8_t>(((head & 0x18) == 0 ? 0x01 : 0) | (head & 7) << 1 | (there ? 0x40 : 0) |
                                     (there && hard_controller_.current_cylinder() == 0 ? 0x80 : 0));
  }
  void write_hard_disk(int port, std::uint8_t value) {
    constexpr int kCommand = 8;
    const int before = hard_controller_.current_cylinder();
    if (port != kCommand) {
      hard_controller_.write(port, value, microseconds(clock_));
      note_steps(before);
      return;
    }
    if ((value & 0x02) != 0) {
      hard_controller_.reset();
    }
    if ((value & 0x04) != 0) {
      index_cleared_ = clock_;
    }
    if ((value & 0x08) != 0) {
      steps_seen_ = hard_controller_.steps_taken();
    }
    if ((value & 0x01) != 0) {
      hard_controller_.buffer_ready(microseconds(clock_));
      note_steps(before);
    }
  }

  // ---- the keyboard and the serial ports ----
  void run_keyboard(std::int64_t now) {
    devices::Lk201& keyboard = keyboard_.device();
    constexpr int kKeyboardSpeed = 6; // of the printer's, 4800 bits a second
    keyboard_clocks_ = printer_clocks(now, kKeyboardSpeed);
    usart_.run_to(keyboard_clocks_);
    const int sent = usart_.take_sent();
    if (sent >= 0) {
      if (looped()) {
        receive(kPrinter, sent, devices::Lk201::kBitsPerSecond, printer_rate());
      } else {
        keyboard.receive(static_cast<std::uint8_t>(sent));
      }
    }
    // It has a clock of its own.
    const std::int64_t end = now * devices::Lk201::kBitsPerSecond / kClockHz;
    for (; keyboard_bits_ < end; ++keyboard_bits_) {
      keyboard.clock();
      const int code = keyboard.take_sent();
      if (code >= 0 && !looped()) {
        usart_.receive(static_cast<std::uint8_t>(code));
      }
    }
    run_sound(now);
  }

  void run_sound(std::int64_t now) {
    constexpr std::int64_t kHalves = 2 * devices::Lk201::kBellHz;
    constexpr int kStep = 1000; // of its eight
    const bool high = (now * kHalves / kClockHz & 1) != 0;
    const int level = high ? keyboard_.device().loudness() * kStep * volume_ / 100 : 0;
    if (level != sound_level_) {
      synth_.add_delta(sound_time(), level - sound_level_, level - sound_level_);
      sound_level_ = level;
    }
  }

  static constexpr std::int64_t kPictureStart = kClockHz / 500; // after its interrupt
  static constexpr int kModem = 0;
  static constexpr int kPrinter = 1;

  [[nodiscard]] bool looped() const { return (diagnostic_ & kPortsLooped) != 0; }
  [[nodiscard]] int printer_rate() const { return 75 << (printer_speed_ & 7); }
  // The printer's and the keyboard's bits are cut in 16 by the Z80's clock divided by 13, half a percent too fast.
  [[nodiscard]] static std::int64_t printer_clocks(std::int64_t at, int speed) {
    constexpr int kDivider = 13;
    return at * 5 / (std::int64_t{6} * kDivider << (8 - speed));
  }
  [[nodiscard]] int modem_rate(bool sending) const {
    constexpr std::array<int, 16> kRates = {50,   75,   110,  134,  150,  200,  300,  600,
                                            1200, 1800, 2000, 2400, 3600, 4800, 9600, 19200};
    return kRates[static_cast<std::size_t>((sending ? modem_speeds_ >> 4 : modem_speeds_) & 0x0F)];
  }

  // The printer's port clocked at the disk controller's speed, a bit a clock.
  [[nodiscard]] bool sends_recording() const { return (diagnostic_ & kRecordingSent) != 0; }

  void run_serial(std::int64_t now) {
    constexpr int kClocksABit = 16;
    constexpr std::int64_t kRecordingHz = 500'000;
    const std::int64_t before = serial_clocks_;
    serial_clocks_ = now;
    if (sends_recording() && picture_heard_from_ != 0 && now >= picture_heard_from_) {
      // It hears the video chip's output then, from the characters in it that it takes for a synchronous line's start.
      // What the chip puts out bit by bit isn't known: this only gives the dark, which the test takes.
      constexpr std::int64_t kBytesASecond = kRecordingHz / 8;
      for (std::int64_t n = now * kBytesASecond / kClockHz - before * kBytesASecond / kClockHz; n > 0; --n) {
        serial_.receive(kPrinter, 0);
      }
    }
    for (const int channel : {kModem, kPrinter}) {
      if (!serial_.tx_busy(channel)) {
        continue;
      }
      const std::int64_t rate = channel == kPrinter ? kRecordingHz : std::int64_t{modem_rate(true)} * kClocksABit;
      const auto clocks = [&](std::int64_t at) {
        const bool divided = channel == kPrinter && !sends_recording();
        return divided ? printer_clocks(at, printer_speed_ & 7) : at * rate / kClockHz;
      };
      for (std::int64_t pulses = clocks(now) - clocks(before); pulses > 0; --pulses) {
        serial_.clock(channel);
      }
    }
  }

  // The mouse lives on the port's RTS, which is on when its bit is low: the driver sets it so for as long as it
  // listens.
  void power_mouse() {
    constexpr int kNoRequestToSend = 0x08;
    if (mouse_) {
      mouse_->set_power((modem_control_ & kNoRequestToSend) == 0, mouse_time());
    }
  }
  [[nodiscard]] std::int64_t mouse_time() const {
    return clock_ / kClockHz * ibmpc::kTicksPerSecond + clock_ % kClockHz * ibmpc::kTicksPerSecond / kClockHz;
  }
  void run_mouse() {
    constexpr int kMouseRate = 1200;
    if (!mouse_) {
      return;
    }
    const std::int64_t time = mouse_time();
    while (mouse_->next_event() <= time) {
      const int character = mouse_->send(time);
      if (character >= 0 && !looped() && modem_rate(false) == kMouseRate) {
        serial_.receive(kModem, static_cast<std::uint8_t>(character));
      }
    }
  }

  // For a test each port hears another: a different speed spoils what comes.
  void receive(int channel, int value, int sent_at, int received_at) {
    serial_.receive(channel, static_cast<std::uint8_t>(sent_at == received_at ? value : ~value));
  }

  static void serial_sent(void* context, int channel, std::uint8_t value) {
    static_cast<Rainbow*>(context)->sent(channel, value);
  }
  void sent(int channel, std::uint8_t value) {
    if (channel == kPrinter && sends_recording()) {
      record(value);
      return;
    }
    if (!looped()) {
      if (channel == kPrinter) {
        printed_.push_back(value);
      }
      return;
    }
    if (channel == kModem) {
      receive(kModem, value, modem_rate(true), modem_rate(false));
    } else {
      const bool same = printer_rate() == devices::Lk201::kBitsPerSecond;
      usart_.receive(same ? value : static_cast<std::uint8_t>(~value), !same);
    }
  }

  // The self-test has the 8088 send a track of a disk to the controller, which the Z80 reads a sector of.
  void record(std::uint8_t value) {
    constexpr std::size_t kLook = 256;
    constexpr std::size_t kMost = 0x8000; // several tracks
    recording_.push_back(value);
    if (recording_.size() % kLook == 0 &&
        (recording_.size() >= kMost ||
         floppy_.read_signal(devices::MfmTrack(recording_, static_cast<int>(recording_.size() * 8))))) {
      recording_.clear();
    }
  }

  // What the later ROMs keep once they were told the keyboard's country, the United States, and found the memory: a new
  // machine starts there, as they'd ask for it at every first start. A CRC-16 of the rest is at the end.
  void keep_first_settings() {
    constexpr std::size_t kCheck = kSettings - 4;
    constexpr std::size_t kMemory = 219; // in 64K beyond the first 128K
    if (first_) {
      return;
    }
    kept_[136] = kept_[157] = 1;
    kept_[kMemory] = static_cast<std::uint8_t>(ram_.size() / (64 * kKilobyte) - 2);
    unsigned crc = 0;
    for (std::size_t index = 0; index < kCheck; ++index) {
      crc ^= kept_[index];
      for (int bit = 0; bit < 8; ++bit) {
        crc = (crc & 1) != 0 ? crc >> 1 ^ 0xA001 : crc >> 1;
      }
    }
    for (std::size_t digit = 0; digit < 4; ++digit) {
      kept_[kCheck + digit] = crc >> (4 * digit) & 0x0F;
    }
  }

  // ---- services ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"rainbow"}; }
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }
  // What the set-up screen was told to keep.
  [[nodiscard]] std::string save_ram_name() const override { return "Rainbow-settings"; }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override { return {kept_.begin(), kept_.end()}; }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    if (data.size() == kept_.size()) {
      std::ranges::copy(data, kept_.begin());
    }
  }

  const bool first_; // a 100-A
  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, kPrivateBytes> private_ram_{};
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> characters_;
  std::array<std::uint8_t, kSettings> settings_{};
  std::array<std::uint8_t, kSettings> kept_{};

  rainbow::Video video_;
  std::unique_ptr<rainbow::Graphics> graphics_;
  std::optional<ibmpc::SerialMouse> mouse_;
  bool both_monitors_ = false;
  rainbow::Keyboard keyboard_;
  devices::I8251 usart_; // the keyboard's
  devices::Z80Dart serial_;

  SlotBay media_;
  std::array<PcDriveSlot, 4> slots_;
  PcDriveReports reports_;
  devices::Wd1793 floppy_;
  std::uint8_t drive_control_ = 0;
  std::int64_t picture_heard_from_ = 0; // by the printer's port, in the self-test
  std::vector<std::uint8_t> recording_; // what the self-test sent to the controller so far
  std::int64_t floppy_time_ = 0;
  std::array<int, 2> cylinder_{}; // of each pair of drives
  bool stepped_ = false;          // since the status was last read
  bool outwards_ = false;

  bool hard_disk_fitted_ = false;
  HardDiskSlot hard_disk_{{"hard_disk", "Hard disk", HardDiskSlot::extensions()}};
  devices::Wd1002 hard_controller_{1};
  devices::DiskImage* hard_disk_in_ = nullptr;
  std::int64_t index_cleared_ = 0;
  std::uint64_t steps_seen_ = 0;
  bool inwards_ = false;

  std::uint8_t diagnostic_ = 0;
  std::uint8_t to_z80_ = 0;
  std::uint8_t to_8088_ = 0;
  bool z80_called_ = false;
  bool i8088_called_ = false;
  bool flipped_ = true; // the Z80 sees the other half of its memory first
  std::int64_t z80_clocks_ = 0;
  int z80_waits_ = 0;
  std::uint8_t modem_control_ = 0;
  std::uint8_t modem_speeds_ = 0;
  std::uint8_t printer_speed_ = 0;
  std::int64_t serial_clocks_ = 0;
  std::int64_t keyboard_clocks_ = 0;
  std::int64_t keyboard_bits_ = 0;
  bool watchdog_ = false;
  std::int64_t answered_at_ = 0;
  std::int64_t held_until_ = 0; // in reset, by the watchdog; 0: it runs
  std::vector<std::uint8_t> printed_;
  int sound_level_ = 0;
  int volume_ = 100;

  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain private_domain_{"Z80 RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain video_domain_{"Video RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain graphics_domain_{"Graphics RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
  devices::Z80<Link> second_;
  I8086Unit<Rainbow, false> unit_;
};

class RainbowFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"rainbow",
                                "",
                                "DEC Rainbow 100",
                                "DEC Rainbow",
                                "Miodrag Milanovic, Karl-Ludwig Deisenhofer, Vitrine contributors",
                                "Digital's personal computer, based on its VT100 terminal. It has an 8088 and a Z80, "
                                "and runs its own versions of CP/M and MS-DOS.",
                                "Digital Equipment Corporation",
                                1982};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"100a", "Intel 8088, 4.81 MHz; Zilog Z80A, 4.01 MHz",
         "DC011 and DC012, text of 80 or 132 columns; NEC uPD7220 with the graphics option",
         "Bell and key clicks of the LK201 keyboard", "64K to 832K", "RX50 5.25\" floppy disks (400K)"},
        {"100b|190", "Intel 8088, 4.81 MHz; Zilog Z80A, 4.01 MHz",
         "DC011 and DC012, text of 80 or 132 columns; NEC uPD7220 with the graphics option",
         "Bell and key clicks of the LK201 keyboard", "128K to 896K",
         "RX50 5.25\" floppy disks (400K); hard disk (WD1010)"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The machine.", "100b",
                      {{"100a", "Rainbow 100 (PC100-A)"}, {"100b", "Rainbow 100-B"}, {"190", "Rainbow 190"}});
      schema.add_enum("memory", "RAM", "The processors share the first 64K.", "256",
                      {{"64", "64K"},
                       {"128", "128K"},
                       {"256", "256K"},
                       {"384", "384K"},
                       {"640", "640K"},
                       {"832", "832K"},
                       {"896", "896K"}});
      schema.option_models("memory", "64", {"100a"});
      schema.option_models("memory", "896", {"100b", "190"});
      schema.add_enum("drives", "Floppy drives", "They come in pairs.", "2", {{"2", "Two"}, {"4", "Four"}});
      schema
          .add_enum("hard_disk", "Hard disk",
                    "Digital's controller card with a drive (10 MB: an image of 10,027,008 bytes, all zeros for a new "
                    "one). The Rainbow 190 came with it.",
                    "none", {{"none", "None"}, {"fitted", "Fitted"}})
          .for_models({"100b", "190"});
      schema.add_enum(
          "graphics", "Graphics option",
          "Digital's card: 384 by 240 in 16 colours or 800 by 240 in 4. Choose a colour monitor to see them.", "none",
          {{"none", "None"}, {"fitted", "Fitted"}});
      schema.add_enum("modem_port", "Modem port", "Digital's Windows takes a Microsoft mouse on it.", "none",
                      {{"none", "Nothing"}, {"mouse", "Microsoft mouse"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Volume", "The keyboard's bell and clicks.", 75, 0, 100);
      schema.add_enum(
          "monitor", "Monitor",
          "Digital sold the monochrome VR201 with three phosphors. The colour VR241 shows text in green, by "
          "itself, and takes the graphics option's colours. With both, the colour one is shown while it has "
          "a picture.",
          "white",
          {{"white", "White"}, {"green", "Green"}, {"amber", "Amber"}, {"colour", "Colour"}, {"both", "Both"}});
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      const auto add = [&](const Firmware& file, bool wanted) {
        list.push_back({file.id, file.description, wanted, {{file.sha1, file.bytes, file.description}}});
      };
      for (const Firmware& file : kRoms100B) {
        add(file, true);
      }
      for (const Firmware& file : kRoms100A) {
        add(file, false);
      }
      for (const Firmware& file : std::span(kRoms190).first(2)) {
        add(file, false);
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = rainbow::Keyboard::bindings();
    bindings["Mouse Left"] = "Mouse Left";
    bindings["Mouse Right"] = "Mouse Right";
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Rainbow>(params);
  }
};

} // namespace

const emu::CoreFactory& rainbow_factory() {
  static const RainbowFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
