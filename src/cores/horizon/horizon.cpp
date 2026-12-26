// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// North Star's Horizon (1977): a Z80 at 4 MHz on an S-100 motherboard that has the serial and parallel ports on it,
// North Star's double density disk controller with two 5.25-inch drives in the same wooden-topped box, and a terminal.
// Its systems are North Star DOS with its BASIC, and CP/M.
//
//   0000-E7FF  RAM
//   E800-E8FF  the disk controller's PROM, which starts the machine: a reset jumps to it
//   E900-EBFF  the disk controller (devices/storage/floppy/controllers/northstar_mdsad)
//   EC00-FFFF  RAM
//
//   00, 01  the parallel port's data
//   02, 03  the left serial port, an 8251: the terminal
//   04, 05  the right serial port
//   06      the motherboard's control and status
//
// The machine has no monitor of its own: the PROM reads the first sectors of the disk in drive 1 and runs them.
//
// See docs/horizon.md.

#include "cores/horizon/horizon.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/h19_console.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/sector_disk_slot.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "devices/cpu/z80/z80.h"
#include "devices/storage/floppy/controllers/northstar_mdsad/mdsad.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores {

class Horizon;

namespace {

using namespace vitrine::emu;

// The machine's clock is the terminal's crystal, of which the processor's 4 MHz is 125 parts in 384.
constexpr int kClockHz = devices::H19Terminal::kClockHz;
constexpr int kCpuHz = 4'000'000;
constexpr int kClockParts = 384;
constexpr int kCpuParts = 125;
static_assert(static_cast<std::int64_t>(kCpuHz) * kClockParts == static_cast<std::int64_t>(kClockHz) * kCpuParts);
constexpr int kTerminalClocks = 96;      // how often the terminal catches up
constexpr int kTerminalFirstFrames = 40; // it is switched on first, and has cleared its screen by then

constexpr std::uint16_t kController = 0xE800;
constexpr std::size_t kControllerSize = 0x400;
constexpr std::size_t kPromSize = 0x100;
constexpr std::size_t kDrives = 2;

// The 8251's status.
constexpr std::uint8_t kSendReady = 0x01, kReceived = 0x02, kSendEmpty = 0x04, kDataSetReady = 0x80;
constexpr std::int64_t kCharacterClocks = kClockHz / 960; // 9600 baud

struct Link {
  Horizon* machine_;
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

} // namespace

class Horizon final : public MachineBase,
                      private OnScreenKeyboard,
                      private DriveActivity,
                      private DiskInfo,
                      private DriveLight {
  using Cpu = devices::Z80<Link>;
  friend Link;

public:
  explicit Horizon(const CoreCreateParams& params)
      : MachineBase("Horizon", kClockHz, H19Console::frame_clocks(params.sync_settings)),
        single_(params.sync_settings.get_string("controller") == "single"),
        prom_(required_firmware(params, single_ ? "horizon.prom_single" : "horizon.prom", kPromSize)), link_{this},
        cpu_(link_), console_(controller_, params), disks_(kCpuHz, single_),
        slots_{SectorDiskSlot({"disk1", "Disk drive 1", {"nsi"}}, disks_.drive(0).disk, devices::read_nsi,
                              devices::write_nsi),
               SectorDiskSlot({"disk2", "Disk drive 2", {"nsi"}}, disks_.drive(1).disk, devices::read_nsi,
                              devices::write_nsi)},
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    for (SectorDiskSlot& slot : slots_) {
      bay_.attach(slot);
    }
    add_power_buttons();

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(terminal_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<DriveActivity>(*this);
    offer<DiskInfo>(*this);
    offer<DriveLight>(*this);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    console_.sample(input);
    polled_ = true; // the terminal takes a key at any time, whether the computer asks for it or not
    if (start_wait_ > 0) {
      --start_wait_;
    }
    while (frame_cycle_ < frame_cycles_) {
      if (start_wait_ == 0 && !reset_held_) {
        cpu_.ExecuteOne();
      }
      ++cpu_clock_;
      advance_clock(static_cast<int>(cpu_clock_ * kClockParts / kCpuParts - clock_));
      if (clock_ >= next_terminal_) {
        next_terminal_ += kTerminalClocks;
        console_.run_to(clock_, synth_, sound_time());
      }
    }
    console_.draw();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return console_.video(); }

  void put_settings(const SettingsValues& settings) override { console_.put_settings(settings); }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("horizon", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("cpu_clock", cpu_clock_);
      archive.sync("next_terminal", next_terminal_);
      archive.sync("start_wait", start_wait_);
      archive.sync("starting", starting_);
      archive.sync("received", received_);
      archive.sync("have_received", have_received_);
      archive.sync("next_received", next_received_);
      archive.sync("next_sent", next_sent_);
      cpu_.sync_state(archive);
      console_.sync_state(archive);
      for (SectorDiskSlot& slot : slots_) {
        slot.sync_state(archive);
      }
      disks_.sync_state(archive);
    });
  }

private:
  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    console_.terminal().power_on();
    console_.keyboard().set_caps_lock(true); // North Star DOS knows only capitals
    cpu_.Reset();
    start_wait_ = kTerminalFirstFrames;
    reset_line();
  }
  void reset_line() override {
    disks_.reset();
    have_received_ = false;
    starting_ = true;
    cpu_.ResetLine();
  }

  // ---- memory ----
  [[nodiscard]] static bool in_controller(std::uint16_t address) {
    return address >= kController && address < kController + kControllerSize;
  }
  // The single density controller's PROM answers in two quarters of its kilobyte.
  [[nodiscard]] std::uint16_t prom_span() const {
    return static_cast<std::uint16_t>(single_ ? 2 * kPromSize : kPromSize);
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (in_controller(address)) {
      return address < kController + prom_span() ? prom_[(address - kController) % kPromSize] : std::uint8_t{0xFF};
    }
    return ram_[address];
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (!in_controller(address)) {
      ram_[address] = value;
    }
  }
  // The motherboard's start: after a reset the processor is given a jump to the PROM in place of what is at 0000.
  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) {
    constexpr std::array<std::uint8_t, 3> kJump = {0xC3, static_cast<std::uint8_t>(kController & 0xFF),
                                                   static_cast<std::uint8_t>(kController >> 8)};
    if (starting_) {
      if (address < kJump.size()) {
        return kJump[address];
      }
      starting_ = false;
    }
    if (in_controller(address) && address >= kController + prom_span()) {
      return disks_.read(address - kController, cpu_clock_);
    }
    return peek(address);
  }

  // ---- the ports ----
  [[nodiscard]] std::uint8_t read_port(std::uint16_t port) {
    switch (port & 0xFF) {
    case 0x02:
      have_received_ = false;
      return received_;
    case 0x03: {
      std::uint8_t value = 0;
      if (!have_received_ && clock_ >= next_received_ && console_.terminal().take_sent(value)) {
        received_ = value;
        have_received_ = true;
        next_received_ = clock_ + kCharacterClocks;
      }
      // the terminal takes a character in the time that 9600 baud gives it
      const std::uint8_t sent = clock_ >= next_sent_ ? kSendReady | kSendEmpty : 0;
      return static_cast<std::uint8_t>(sent | kDataSetReady | (have_received_ ? kReceived : 0));
    }
    case 0x05:
      return kSendReady | kSendEmpty; // nothing on the second port
    default:
      return 0;
    }
  }
  void write_port(std::uint16_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    if ((port & 0xFF) == 0x02) {
      console_.terminal().receive(static_cast<std::uint8_t>(value & 0x7F));
      next_sent_ = clock_ + kCharacterClocks;
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return console_.keyboard().layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"altair"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override { return console_.keyboard().lit(); }

  // ---- emu::DriveActivity, emu::DiskInfo and emu::DriveLight ----
  [[nodiscard]] std::vector<Drive> drives() const override {
    constexpr int kStepMilliseconds = 40; // a Shugart SA-400's
    std::vector<Drive> list;
    for (std::size_t index = 0; index < kDrives; ++index) {
      Drive shown;
      shown.kind = "5.25inch";
      shown.disk = slots_[index].disk() != nullptr;
      shown.motor = shown.disk && disks_.motors_on(cpu_clock_);
      shown.steps = disks_.drive(index).steps;
      shown.step_ms = kStepMilliseconds;
      list.push_back(shown);
    }
    return list;
  }
  [[nodiscard]] int disk_drives() const override { return static_cast<int>(kDrives); }
  [[nodiscard]] Live disk_live(int drive) const override {
    const auto index = static_cast<std::size_t>(drive);
    return {disks_.drive(index).cylinder, slots_[index].disk() != nullptr && disks_.motors_on(cpu_clock_)};
  }
  [[nodiscard]] std::optional<Report> disk_report(int drive) const override {
    const SectorDiskSlot& slot = slots_[static_cast<std::size_t>(drive)];
    const int bytes = slot.disk() != nullptr ? slot.disk()->layout().sector_bytes : 0;
    return slot.report("10 hard sectors of " + std::to_string(bytes) + " bytes", 0, bytes);
  }
  [[nodiscard]] std::string drive_slot_id(int drive) const override {
    return slots_[static_cast<std::size_t>(drive)].slot().id;
  }
  [[nodiscard]] bool light_on() const override { return disks_.motors_on(cpu_clock_); }
  [[nodiscard]] std::string light_label() const override { return "Disk"; }

  const bool single_;
  std::vector<std::uint8_t> prom_;
  std::array<std::uint8_t, 0x10000> ram_{};
  Link link_;
  Cpu cpu_;
  H19Console console_;
  devices::NorthStarMdsad disks_;
  std::array<SectorDiskSlot, kDrives> slots_;
  SlotBay bay_;

  std::int64_t cpu_clock_ = 0;
  std::int64_t next_terminal_ = 0;
  int start_wait_ = 0;
  bool starting_ = true;
  std::uint8_t received_ = 0;
  bool have_received_ = false;
  std::int64_t next_received_ = 0;
  std::int64_t next_sent_ = 0;

  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain terminal_domain_{"Terminal RAM", console_.terminal().memory()};
};

namespace {

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->read_memory(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->read_memory(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->poke(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) { machine_->write_port(port, value); }

class HorizonFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"horizon",
                                "",
                                "North Star Horizon",
                                "Horizon",
                                "Howard M. Harte, Vitrine contributors",
                                "North Star's S-100 computer with its own 5.25-inch disks: North Star DOS and BASIC, "
                                "and CP/M, on a terminal.",
                                "North Star Computers",
                                1977};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Zilog Z80, 4 MHz", "a serial terminal (Heath H19), 80x24 characters", "the terminal's beeper", "64K",
         "two 5.25\" hard-sectored floppy disks, single and double density"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("controller", "Disk controller",
                      "Double density (MDS-A-D), which also reads single density disks but can't start from one; or "
                      "the older single density one (MDS-A), which the single density DOS disks want.",
                      "double", {{"double", "Double density"}, {"single", "Single density"}});
      H19Console::add_sync_settings(schema);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      H19Console::add_settings(schema);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      H19Console::add_firmware(list);
      list.push_back({"horizon.prom",
                      "Horizon: the disk controller's PROM",
                      true,
                      {{"bf1552c4818f30473798af4f54e65e1957e0db48", kPromSize, "MDS-A-D DPGM"}}});
      list.push_back({"horizon.prom_single",
                      "Horizon: the single density disk controller's PROM",
                      false,
                      {{"875e42942d639b972252b87d86c3dc2133304967", kPromSize, "MDS-A"}}});
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return H19Keyboard::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Horizon>(params);
  }
};

} // namespace

const emu::CoreFactory& horizon_factory() {
  static const HorizonFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
