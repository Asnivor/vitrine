// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Juku, the school computer that the EKTA bureau of Estonia's Academy of Sciences designed and the Baltijets works
// in Narva made: a KR580VM80A (an 8080) at 2 MHz, 64K of RAM with the picture in its last 10K, and disks on a WD1793.
//
//   mode 0   &0000 the ROM, 16K
//   mode 1   &D800 the ROM without its first 6K, over the picture's memory
//   mode 2   the same, and the expansion cartridge at &4000, 32K
//   mode 3   RAM everywhere
//
// Writes always reach the RAM. The wiring is documented by MAME's Juku driver (src/mame/ussr/juku.cpp, BSD-3-Clause,
// Dirk Best and Märt Põder). See docs/juku.md.

#include "cores/juku/juku.h"

#include "cores/juku/keyboard.h"
#include "cores/juku/mouse.h"
#include "cores/juku/video.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/disk_station.h"
#include "cores/shared/i8080_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/i8080/i8080.h"
#include "devices/io/i8251/i8251.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/i8259/i8259.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/storage/floppy/formats/disk_formats.h"

#include <algorithm>
#include <array>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;

constexpr int kClockHz = 2'000'000;
constexpr int kLineStates = juku::Video::kLineCharacters * 2; // a character takes 1 us
constexpr int kFrameStates = juku::Video::kLines * kLineStates;

constexpr std::size_t kRamSize = 0x10000;
constexpr std::size_t kRomSize = 0x4000;
constexpr std::uint16_t kPicture = 0xD800;
constexpr std::uint16_t kHighRom = 0x1800; // what the ROM shows at &D800
constexpr std::uint16_t kCartridgeBase = 0x4000;
constexpr std::uint16_t kCartridgeEnd = 0xC000;

// The interrupt controller's inputs.
constexpr int kReceiverInterrupt = 2;
constexpr int kTransmitterInterrupt = 3;
constexpr int kFrameInterrupt = 5;
constexpr int kMouseInterrupt = 6;

// The first PPI's ports.
constexpr int kLoud = 0x10; // A
constexpr int kColumn = 0x0F;
constexpr int kMode = 0x03; // C
constexpr int kMotor = 0x04;
constexpr int kSingleDensity = 0x10;
constexpr int kSecondDrive = 0x20;
constexpr int kSecondSide = 0x40;

// The third timer: 0 the serial port's clock, 1 the speaker, 2 counts frames.
constexpr int kBaudChannel = 0;
constexpr int kSoundChannel = 1;
constexpr int kFrameChannel = 2;
// The baud rate's timer runs at 16 MHz / 13, thus 8 clocks to 13 T-states.
constexpr int kBaudClocks = 8;
constexpr int kBaudStates = 13;

// The disk controller on a card of its own, for the monitors that look for it there: ports &30 to &33 are the chip's,
// &34 is a latch, and &35 is the data register without the wait for a byte. Nothing documents the card: this is how the
// monitor no. 32 uses it (&E5C0 to &E7E6, as it runs).
constexpr int kCardLatch = 4;
constexpr int kCardDataNoWait = 5;
constexpr int kCardMotor = 0x04;
constexpr int kCardSingleDensity = 0x10;
constexpr int kCardSecondDrive = 0x20;
constexpr int kCardSecondSide = 0x40;

constexpr int kMouseLines = 26; // it looks at the ball 600 times a second

constexpr int kHeldStates = 16; // one step while Reset is down

constexpr const char* kDefaultModel = "e5104";
constexpr const char* kFirstModel = "e5101";

// The disk controllers a monitor may expect.
enum class DiskPlace : std::uint8_t {
  MainBoard,
  MainBoardInverted, // a KR1818VG91 (1791) or a 1792, whose data lines are the other way up: these monitors turn every
                     // byte
  Card,
};

struct RomFile {
  const char* id; // its firmware's, and a setting's value
  const char* label;
  std::size_t size;
  const char* sha1;
  DiskPlace disk = DiskPlace::MainBoard; // where it looks for the disk controller
};
constexpr std::array<RomFile, 7> kMonitors = {{
    {"3.43m-37", "RomBios 3.43m, no. 37 (E5104)", kRomSize, "29366d74c0e27129f2484a973f7a6de659b90cf4"},
    {"2.43-32", "RomBios 2.43, no. 32 (tape and disk)", kRomSize, "57311d53f6fe1e87e0755990f400253caccd4795",
     DiskPlace::Card},
    {"3.3", "Monitor 3.3, with BASIC", kRomSize, "76407d99bf83035ef526d980c9468cb04972608c",
     DiskPlace::MainBoardInverted},
    {"3.42-24", "RomBios 3.42, no. 24 (for another keyboard)", kRomSize, "a7185d747c94cd519868692ed3d10fade90dd6d5",
     DiskPlace::MainBoardInverted},
    {"3.43-31", "RomBios 3.43, no. 31", kRomSize, "73d62c032be1de06c0dd5618f4abccd4d0f3a329"},
    {"3.43m-35", "RomBios 3.43m, no. 35", kRomSize, "7aa03497d88cfab9315aa3987765bc06ecb70013"},
    {"2.43m-43", "RomBios 2.43m, no. 43 (for a PC's keyboard)", kRomSize, "a7419bfd8249871cc7dbf5c6ea85022d6963fc9a",
     DiskPlace::Card},
}};
constexpr RomFile kBasic = {"jbasic", "JBASIC 1.1 cartridge", 0x2000, "27e40395e8b49e2f9febf2b23773fbfe251befcf"};

std::string firmware_id(const RomFile& rom) { return "juku." + std::string(rom.id); }

// The E6502 disk unit: two sides of 80 tracks.
constexpr devices::DiskGeometry kDiskGeometry = {80, 2, 10, 512, 1, 24};

class Juku;

struct Link {
  Juku* machine_;
  std::uint8_t fetch(std::uint16_t address);
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t input(std::uint8_t port);
  void output(std::uint8_t port, std::uint8_t value);
  void instruction_start(std::uint16_t pc, bool interrupt);
  std::uint8_t interrupt_acknowledge();
};
using Cpu = devices::I8080<Link>;

std::vector<std::uint8_t> load_rom(const CoreCreateParams& params, const RomFile& rom) {
  const std::string id = firmware_id(rom);
  auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (!data || data->size() != rom.size) {
    throw std::runtime_error("The Juku needs its firmware (" + id + ", " + rom.label + "): see the firmware manager.");
  }
  return std::move(*data);
}

const RomFile& monitor_rom(std::string_view id) {
  for (const RomFile& rom : kMonitors) {
    if (rom.id == id) {
      return rom;
    }
  }
  throw std::runtime_error("Juku: no such monitor: " + std::string(id));
}

class Juku final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit Juku(const CoreCreateParams& params)
      : MachineBase("Juku", kClockHz, kFrameStates), link_{this}, cpu_(link_), ppi_(lines_),
        printer_ppi_(printer_lines_), keyboard_(controller_), mouse_(controller_),
        monitor_(load_rom(params, monitor_rom(params.sync_settings.get_string("monitor")))),
        disk_place_(monitor_rom(params.sync_settings.get_string("monitor")).disk),
        disks_(kDiskGeometry, {"juk", "imd", "td0", "hfe", "scp", "mfi"}, kClockHz), light_(disks_),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { ram_[address] = value; }) {
    if (params.sync_settings.get_bool("basic")) {
      cartridge_ = load_rom(params, kBasic);
    }
    add_power_buttons();
    disks_.attach(bay_);

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<DriveActivity>(disks_);
    offer<DiskInfo>(disks_);
    offer<DriveLight>(light_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    mouse_.sample(input);
    next_line_ = 0;
    pass_lines();
    while (frame_cycle_ < kFrameStates) {
      state_ = 0;
      const int states = reset_held_ ? kHeldStates : static_cast<int>(cpu_.step());
      run_sound(states);
      advance_clock(states);
      pass_lines();
    }
    disks_.catch_up(clock_);
    video_.render();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return video_.view(); }

  void put_settings(const SettingsValues& settings) override {
    constexpr int kFullScale = 32767 / 3; // as devices::OneBitBeeper's, for the louder of the two levels
    sound_step_ = static_cast<int>(settings.get_int("volume")) * kFullScale / 100 / kLoudLevel;
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("juku", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("mode", mode_);
      archive.sync("sound_level", sound_level_);
      archive.sync("disk_command", disk_command_);
      archive.sync("baud_states", baud_states_);
      archive.sync("serial_clock", serial_clock_);
      cpu_.sync_state(archive);
      interrupts_.sync_state(archive);
      video_.sync_state(archive);
      mouse_.sync_state(archive);
      serial_.sync_state(archive);
      timer_.sync_state(archive);
      archive.section("system_ppi", 1, [&] { ppi_.sync_state(archive); });
      archive.section("printer_ppi", 1, [&] { printer_ppi_.sync_state(archive); });
      disks_.sync_state(archive);
    });
  }

private:
  static constexpr int kSoftLevel = 1;
  static constexpr int kLoudLevel = 2;

  struct Lines {
    Juku& machine;
    void ppi_port_a_output(int /*value*/) { machine.update_sound(); }
    void ppi_port_b_output(int /*value*/) {}
    void ppi_port_c_output(int latch, bool lower_out, bool upper_out) {
      // a pin that is still an input counts as low: the ROM is at &0000 after a reset
      machine.port_c_changed((lower_out ? latch & 0x0F : 0) | (upper_out ? latch & 0xF0 : 0));
    }
    [[nodiscard]] int ppi_port_a_input() { return 0xFF; }
    [[nodiscard]] int ppi_port_b_input() {
      machine.polled_ = true;
      return machine.keyboard_.read(machine.ppi_.port_a_bus() & kColumn);
    }
    [[nodiscard]] int ppi_port_c_pins() { return 0xFF; }
  };
  // The other PPI goes to the printer's socket, with nothing on it.
  struct PrinterLines {
    void ppi_port_a_output(int /*value*/) {}
    void ppi_port_b_output(int /*value*/) {}
    void ppi_port_c_output(int /*latch*/, bool /*lower_out*/, bool /*upper_out*/) {}
    [[nodiscard]] int ppi_port_a_input() { return 0xFF; }
    [[nodiscard]] int ppi_port_b_input() { return 0xFF; }
    [[nodiscard]] int ppi_port_c_pins() { return 0xFF; }
  };

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    video_.power_on();
    timer_.reset();
    for (const int channel : {kBaudChannel, kSoundChannel, kFrameChannel}) {
      timer_.gate(channel, true);
    }
    baud_states_ = 0;
    reset_line();
  }
  void reset_line() override {
    ppi_.reset();
    printer_ppi_.reset();
    interrupts_.reset();
    serial_.reset();
    mouse_.reset();
    disk_command_ = 0;
    disks_.reset(clock_);
    port_c_changed(0);
    cpu_.reset();
    update_interrupt();
  }

  // ---- time ----
  // Where the CPU is, within its instruction.
  [[nodiscard]] std::int64_t now() const { return clock_ + state_; }

  void pass_lines() {
    while (next_line_ * kLineStates <= frame_cycle_ && next_line_ < juku::Video::kLines) {
      const bool picture = video_.picture_output();
      video_.run_line(std::span(ram_).subspan(kPicture));
      if (picture && !video_.picture_output()) {
        timer_.clock(kFrameChannel);
      }
      interrupts_.set_request(kFrameInterrupt, video_.picture_output());
      if (next_line_ % kMouseLines == 0) {
        interrupts_.set_request(kMouseInterrupt, false);
        interrupts_.set_request(kMouseInterrupt, mouse_.pending());
      }
      run_serial();
      update_interrupt();
      ++next_line_;
    }
  }

  // Nothing is on the serial port, which the school's network used; it still sends into the air.
  void run_serial() {
    baud_states_ += kLineStates * kBaudClocks;
    const int clocks = baud_states_ / kBaudStates;
    baud_states_ -= clocks * kBaudStates;
    serial_clock_ += timer_.clock(kBaudChannel, clocks);
    serial_.run_to(serial_clock_);
    update_serial();
  }
  void update_serial() {
    interrupts_.set_request(kReceiverInterrupt, serial_.receive_ready());
    interrupts_.set_request(kTransmitterInterrupt, serial_.transmit_ready());
  }
  void update_interrupt() { cpu_.set_interrupt(interrupts_.interrupt()); }

  // ---- sound ----
  void run_sound(int states) {
    const int start = frame_cycle_;
    int left = states;
    while (left > 0) {
      const int step = std::min(left, timer_.clocks_to_change(kSoundChannel));
      timer_.clock(kSoundChannel, step);
      left -= step;
      change_sound(static_cast<std::uint32_t>(std::min(start + states - left, kFrameStates - 1)));
    }
  }
  void change_sound(std::uint32_t time) {
    const int loudness = (ppi_.port_a_bus() & kLoud) != 0 ? kLoudLevel : kSoftLevel;
    const int level = timer_.output(kSoundChannel) ? loudness : 0;
    if (level != sound_level_) {
      const int delta = (level - sound_level_) * sound_step_;
      synth_.add_delta(time, delta, delta);
      sound_level_ = level;
    }
  }
  void update_sound() { change_sound(sound_time()); }

  // ---- memory ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (mode_ == 0 && address < kRomSize) {
      return monitor_[address];
    }
    if ((mode_ == 1 || mode_ == 2) && address >= kPicture) {
      return monitor_[static_cast<std::size_t>(address - kPicture + kHighRom)];
    }
    if (mode_ == 2 && address >= kCartridgeBase && address < kCartridgeEnd) {
      const auto offset = static_cast<std::size_t>(address - kCartridgeBase);
      return offset < cartridge_.size() ? cartridge_[offset] : 0xFF;
    }
    return ram_[address];
  }
  // Each access of an instruction, in order: the opcode's takes four states and the others three.
  void access() { state_ += state_ == 0 ? 4 : 3; }

  void port_c_changed(int value) {
    mode_ = value & kMode;
    if (disk_place_ != DiskPlace::Card) {
      disks_.catch_up(now());
      disks_.select((value & kSecondDrive) != 0 ? 1 : 0, (value & kSecondSide) != 0 ? 1 : 0,
                    (value & kSingleDensity) == 0, (value & kMotor) != 0);
    }
  }

  // ---- ports ----
  [[nodiscard]] std::uint8_t main_board_inversion() const {
    return disk_place_ == DiskPlace::MainBoardInverted ? 0xFF : 0;
  }
  // The disk controller's data register stops the CPU until it wants the byte: here the instruction runs again.
  [[nodiscard]] bool wait_for_disk(bool reading) {
    bool waits = false;
    switch (disk_command_ & 0xE0) {
    case 0x80: // Read Sector
    case 0xC0: // Read Address
      waits = reading;
      break;
    case 0xA0: // Write Sector
      waits = !reading;
      break;
    case 0xE0: // Read Track, and with bit 4 Write Track
      waits = reading == ((disk_command_ & 0x10) == 0);
      break;
    default:
      break;
    }
    if (!waits || disks_.controller().data_request() || !disks_.controller().active()) {
      return false;
    }
    cpu_.PC = static_cast<std::uint16_t>(cpu_.PC - 2);
    return true;
  }

  [[nodiscard]] std::uint8_t read_port(std::uint8_t port) {
    switch (port & 0xFC) {
    case 0x00: {
      if (port > 1) {
        return 0xFF;
      }
      const std::uint8_t value = interrupts_.read(port);
      update_interrupt();
      return value;
    }
    case 0x04:
      return static_cast<std::uint8_t>(ppi_.read(port & 3));
    case 0x08: {
      if ((port & 1) != 0) {
        return serial_.status();
      }
      const std::uint8_t value = serial_.read_data();
      update_serial();
      update_interrupt();
      return value;
    }
    case 0x0C:
      return static_cast<std::uint8_t>(printer_ppi_.read(port & 3));
    case 0x10:
      return video_.line_timer().read(port & 3);
    case 0x14:
      return video_.frame_timer().read(port & 3);
    case 0x18:
      return timer_.read(port & 3);
    case 0x1C:
      return disk_place_ == DiskPlace::Card ? std::uint8_t{0xFF}
                                            : static_cast<std::uint8_t>(read_disk(port & 3) ^ main_board_inversion());
    case 0x30:
      return disk_place_ == DiskPlace::Card ? read_disk(port & 3) : std::uint8_t{0xFF};
    default:
      if (port == 0x80) {
        polled_ = true;
        return mouse_.read();
      }
      return 0xFF;
    }
  }

  void write_port(std::uint8_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    switch (port & 0xFC) {
    case 0x00:
      if (port <= 1) {
        interrupts_.write(port, value);
        update_interrupt();
      }
      break;
    case 0x04:
      ppi_.write(port & 3, value);
      break;
    case 0x08:
      if ((port & 1) != 0) {
        serial_.write_control(value);
      } else {
        serial_.write_data(value);
      }
      update_serial();
      update_interrupt();
      break;
    case 0x0C:
      printer_ppi_.write(port & 3, value);
      break;
    case 0x10:
      video_.line_timer().write(port & 3, value);
      break;
    case 0x14:
      video_.frame_timer().write(port & 3, value);
      break;
    case 0x18:
      timer_.write(port & 3, value);
      update_sound();
      break;
    case 0x1C:
      if (disk_place_ != DiskPlace::Card) {
        write_disk(port & 3, static_cast<std::uint8_t>(value ^ main_board_inversion()));
      }
      break;
    case 0x30:
    case 0x34:
      if (disk_place_ == DiskPlace::Card) {
        write_disk(port & 7, value);
      }
      break;
    default:
      break;
    }
  }

  [[nodiscard]] std::uint8_t read_disk(int index) {
    disks_.catch_up(now());
    auto& controller = disks_.controller();
    switch (index) {
    case 0:
      return controller.read_status();
    case 1:
      return controller.read_track();
    case 2:
      return controller.read_sector();
    default:
      return wait_for_disk(true) ? 0 : controller.read_data();
    }
  }
  void write_disk(int index, std::uint8_t value) {
    disks_.catch_up(now());
    auto& controller = disks_.controller();
    switch (index) {
    case 0:
      disk_command_ = value;
      controller.write_command(value);
      break;
    case 1:
      controller.write_track(value);
      break;
    case 2:
      controller.write_sector(value);
      break;
    case kCardLatch:
      disks_.select((value & kCardSecondDrive) != 0 ? 1 : 0, (value & kCardSecondSide) != 0 ? 1 : 0,
                    (value & kCardSingleDensity) == 0, (value & kCardMotor) != 0);
      break;
    case kCardDataNoWait:
      controller.write_data(value);
      break;
    default:
      if (!wait_for_disk(false)) {
        controller.write_data(value);
      }
      break;
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"juku"}; }

  Link link_;
  Cpu cpu_;
  Lines lines_{*this};
  PrinterLines printer_lines_;
  devices::Ppi8255<Lines> ppi_;
  devices::Ppi8255<PrinterLines> printer_ppi_;
  devices::I8259 interrupts_;
  devices::I8251 serial_;
  devices::I8253 timer_;
  juku::Keyboard keyboard_;
  juku::Mouse mouse_;
  juku::Video video_;
  std::vector<std::uint8_t> monitor_;
  std::vector<std::uint8_t> cartridge_; // empty without one
  const DiskPlace disk_place_;
  DiskStation disks_;
  DiskLight light_;
  SlotBay bay_;

  std::array<std::uint8_t, kRamSize> ram_{};
  int mode_ = 0;
  int sound_step_ = 0;
  int sound_level_ = 0;
  std::uint8_t disk_command_ = 0;
  int baud_states_ = 0; // what is left of a division by kBaudStates
  std::int64_t serial_clock_ = 0;
  int next_line_ = 0;
  int state_ = 0; // T-states into the instruction

  I8080Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain rom_domain_{"Monitor ROM", std::span(monitor_), false};
};

std::uint8_t Link::fetch(std::uint16_t address) {
  machine_->access();
  return machine_->peek(address);
}
std::uint8_t Link::read(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  machine_->access();
  return machine_->peek(address);
}
void Link::write(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->access();
  machine_->ram_[address] = value;
}
std::uint8_t Link::input(std::uint8_t port) { return machine_->read_port(port); }
void Link::output(std::uint8_t port, std::uint8_t value) { machine_->write_port(port, value); }
void Link::instruction_start(std::uint16_t pc, bool interrupt) { machine_->debug_.instruction(pc, interrupt); }
std::uint8_t Link::interrupt_acknowledge() {
  const std::uint8_t value = machine_->interrupts_.inta();
  machine_->update_interrupt();
  return value;
}

class JukuFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "juku",
        "",
        "Juku",
        "Juku",
        "Vitrine contributors",
        "Estonia's school computer, designed by EKTA in Tallinn and made in Narva: an 8080 with "
        "a black-and-white picture, a mouse and CP/M on its disks.",
        "Estonia",
        1988};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {kDefaultModel, "KR580VM80A (an Intel 8080A), 2 MHz", "320x240 in black and white, from two KR580VI53 timers",
         "a tone from a timer (KR580VI53)", "64K", "two 5.25-inch disk drives (KR1818VG93, a WD1793)"},
        {kFirstModel, "KR580VM80A (an Intel 8080A), 2 MHz", "320x240 in black and white, from two KR580VI53 timers",
         "a tone from a timer (KR580VI53)", "64K", "two 5.25-inch disk drives (KR1818VG93, a WD1793)"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The one that Baltijets made in number, or the first.", kDefaultModel,
                      {{kDefaultModel, "Juku E5104"}, {kFirstModel, "Juku E5101"}});
      std::vector<SettingOption> monitors;
      for (const RomFile& rom : kMonitors) {
        monitors.push_back({rom.id, rom.label});
      }
      schema.add_enum("monitor", "Monitor ROM", "", kMonitors[0].id, std::move(monitors));
      schema.add_bool("basic", "BASIC cartridge", "JBASIC, which A at the monitor's prompt starts. Not for the monitor 3.3.", true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The speaker.", 50, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const RomFile& rom : kMonitors) {
        const std::string label = "Juku " + std::string(rom.label);
        list.push_back({firmware_id(rom), label, list.empty(), {{rom.sha1, rom.size, label}}});
      }
      const std::string label = "Juku " + std::string(kBasic.label);
      list.push_back({firmware_id(kBasic), label, true, {{kBasic.sha1, kBasic.size, label}}});
      return list;
    }();
    return kFirmware;
  }

  std::vector<std::string> per_model_sync_keys() const override { return {"monitor"}; }
  std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    return {{"monitor", std::string(model == kFirstModel ? "2.43-32" : "3.43m-37")}};
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = juku::Keyboard::bindings();
    juku::Mouse::add_bindings(bindings);
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Juku>(params); }
};

} // namespace

const emu::CoreFactory& juku_factory() {
  static const JukuFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
