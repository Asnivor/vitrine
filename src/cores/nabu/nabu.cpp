// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The NABU Personal Computer of 1982: a Z80A with 64K of RAM, a TMS9918A and an AY-3-8910, that had its programs from
// a cable TV network, through an adapter, or from the disks of a floppy unit.
//
//   &0000-&0FFF (&1FFF)  the ROM, until it is turned off; what is written goes to the RAM below
//
//   ports, by their low byte
//   &00       control               &80       6402, to the network adapter      &B0       the printer's data
//   &40, &41  AY-3-8910             &90, &91  8251, from the keyboard           &C0-&FF   the four option slots
//   &A0, &A1  TMS9918A                                                          &C0-&CF   the floppy unit's WD2797
//
// Written from the machine's ROMs and MAME's drivers (src/mame/misc/nabupc.cpp, src/devices/bus/nabupc/fdc.cpp,
// BSD-3-Clause, Brian Johnson). See docs/nabu.md.

#include "cores/nabu/nabu.h"

#include "cores/nabu/hard_disk_card.h"
#include "cores/nabu/keyboard.h"
#include "cores/nabu/network_adapter.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/flux_station.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/parallel_printer.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/i8251/i8251.h"
#include "devices/io/im6402/im6402.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/nabu/nabu_disk.h"
#include "devices/video/tms9918/tms9918.h"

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
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using devices::Tms9918;
using nabu::Cycle;
using nabu::NetworkAdapter;

constexpr int kClockHz = NetworkAdapter::kClockHz;
constexpr int kFrameCycles = 262 * Tms9918::kLineDots * 2 / 3; // three of the VDP's dots to two cycles
constexpr int kDeviceCycles = 64;                              // how often the slow devices are run
constexpr int kSerialDivider = 2;                              // the serial chips' clock is half the processor's
constexpr std::uint8_t kFloating = 0xFF;

constexpr std::size_t kSmallRom = 0x1000;
constexpr std::size_t kLargeRom = 0x2000;

// Port &00.
constexpr std::uint8_t kRomOff = 0x01;
constexpr std::uint8_t kPrinterStrobe = 0x04; // low when active

// The lines that interrupt, by their bits in the mask (the AY's port A). The highest goes first.
constexpr int kReceiveInterrupt = 0x80;
constexpr int kTransmitInterrupt = 0x40;
constexpr int kKeyboardInterrupt = 0x20;
constexpr int kPictureInterrupt = 0x10;
constexpr std::size_t kMaskRegister = 14;

// The AY's port B: the line's number from the highest, whether there is one, and the 6402's error.
constexpr int kInterrupting = 0x01;
constexpr int kVectorBits = 0x0E;
constexpr int kOverrun = 0x40;

// The floppy unit's card.
constexpr std::uint8_t kDiskCard = 0x10; // what it says it is
constexpr int kSingleDensity = 0x01;
constexpr int kDriveA = 0x02;
constexpr int kDriveB = 0x04;

constexpr int kHardDiskSlot = 0xD0; // the second option slot's ports

FluxStationSetup disk_setup() {
  FluxStationSetup setup;
  setup.clock_hz = kClockHz;
  setup.extensions = {"img", "dsk", "td0", "imd", "hfe"};
  setup.load = [](std::span<const std::uint8_t> image, std::string_view /*name*/) {
    return devices::is_nabu_disk_size(image.size()) ? devices::flux_from_nabu(image) : devices::load_disk_image(image);
  };
  setup.written_as = "img";
  setup.profile = [](const devices::FluxDisk* disk) {
    constexpr int kMost40TrackCylinders = 42;
    // CP/M gives the motor 0.6 s from its start to the first index hole.
    constexpr int kSpinUp = 250;
    devices::FloppyDriveProfile profile = disk != nullptr && disk->cylinders() > kMost40TrackCylinders
                                              ? devices::FloppyDriveProfile::kFloppy35
                                              : devices::FloppyDriveProfile::kFloppy525Pc360;
    profile.spin_up_ms = kSpinUp;
    return profile;
  };
  setup.save = [](const devices::FluxDisk& disk, std::string_view /*name*/) {
    MediaBay::Written written;
    written.image = devices::nabu_from_flux(disk);
    written.extension = "img";
    return std::optional(std::move(written));
  };
  return setup;
}

class NabuPc;

struct Link {
  NabuPc* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t /*address*/) {}
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

std::vector<std::uint8_t> find_rom(const CoreCreateParams& params, const std::string& id, bool required) {
  auto rom = params.firmware ? params.firmware(id) : std::nullopt;
  if (rom && (rom->size() == kSmallRom || rom->size() == kLargeRom)) {
    return std::move(*rom);
  }
  if (required) {
    throw std::runtime_error("The NABU PC needs its firmware (" + id + "): see the firmware manager.");
  }
  return {};
}

std::vector<std::uint8_t> find_keyboard_rom(const CoreCreateParams& params) {
  auto rom = params.firmware ? params.firmware("nabu.keyboard") : std::nullopt;
  if (!rom || rom->size() != nabu::Keyboard::kRomSize) {
    throw std::runtime_error("The NABU PC needs its keyboard's firmware (nabu.keyboard): see the firmware manager.");
  }
  return std::move(*rom);
}

class NabuPc final : public MachineBase, private OnScreenKeyboard, private DriveLight {
  friend struct Link;

public:
  explicit NabuPc(const CoreCreateParams& params)
      : MachineBase("NABU PC", kClockHz, kFrameCycles), cpu_(Link{this}), vdp_(Tms9918::Model::Tms9918A, 0x4000),
        keyboard_(controller_, find_keyboard_rom(params)), disks_(disk_setup()),
        network_slot_(
            {"network", "Network cycle", {"nabu", "pak", "npz"}},
            [](std::span<const std::uint8_t> image, const std::string& name) {
              static_cast<void>(Cycle::read(image, name));
            },
            [this](std::span<const std::uint8_t> image, const std::string& name, bool /*restored*/) {
              adapter_.set_cycle(image.empty() ? Cycle{} : Cycle::read(image, name));
            }),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { ram_[address] = value; }) {
    const std::string& rom = params.sync_settings.get_string("rom");
    if (rom == "auto") {
      rom_ = find_rom(params, "nabu.reva", true);
      disk_rom_ = find_rom(params, "nabu.ver14", false);
    } else {
      rom_ = find_rom(params, "nabu." + rom, true);
    }

    rom_domain_.rebind(rom_);
    add_power_buttons();
    disks_.controller().set_2797(true);
    sound_.set_variant(devices::Ay3891x::Variant::AY_3_8910);
    sound_.init_variable(kClockHz / 2, kClockHz);
    sound_.set_pan(devices::Ay3891x::Pan::Mono);
    sound_.port_b_input = [this] { return status_; };

    bay_.attach(network_slot_);
    disks_.attach(bay_);
    bay_.attach(hard_disk_.slot());

    add_domain(ram_domain_);
    add_domain(picture_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<DriveLight>(*this);
    offer<DriveActivity>(disks_);
    offer<DiskInfo>(disks_);
    offer<Printer>(printer_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    if (clock_ == 0) {
      choose_rom(); // a disk may have been put in before the machine is first on
    }
    begin_frame(input);
    keyboard_.sample(input);
    printer_.begin_frame();
    while (frame_cycle_ < frame_cycles_) {
      if (clock_ % kDeviceCycles == 0) {
        run_devices();
      }
      if (dot() >= next_picture_event_) {
        run_picture();
      }
      cpu_.FlagI = interrupt_;
      cpu_.ExecuteOne();
      advance_clock(1);
    }
    run_picture();
    disks_.catch_up(clock_);
    polled_ = keyboard_.take_polled();
    sound_.end_frame(synth_, frame_cycles_);
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    const int width = Tms9918::kVisibleWidth;
    const int height = vdp_.visible_lines();
    return {vdp_.pixels(), width, height, width, width * 16 / 7, height * 2}; // an NTSC set's shape for its dots
  }

  void put_settings(const SettingsValues& settings) override {
    sound_.set_volume(static_cast<int>(settings.get_int("volume")));
    const std::string& palette = settings.get_string("palette");
    if (palette == "memu") {
      vdp_.set_palette(Tms9918::Palette::Memu);
    } else if (palette == "monochrome") {
      vdp_.set_palette(Tms9918::Palette::Monochrome);
    } else {
      vdp_.set_palette(Tms9918::Palette::Datasheet);
    }
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("nabu", 2, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("control", control_);
      archive.sync("disk_rom", disk_rom_in_);
      archive.sync("status", status_);
      archive.sync("interrupt", interrupt_);
      cpu_.sync_state(archive);
      vdp_.sync_state(archive);
      sound_.sync_state(archive);
      line_.sync_state(archive);
      keyboard_serial_.sync_state(archive);
      keyboard_.sync_state(archive);
      network_slot_.sync_state(archive);
      adapter_.sync_state(archive);
      disks_.sync_state(archive);
      printer_.sync_state(archive);
      if (archive.section_version() >= 2) {
        hard_disk_.sync_state(archive);
      }
    });
    if (archive.is_reading()) {
      next_picture_event_ = vdp_.next_event();
    }
  }

private:
  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    vdp_.run_to(dot());
    vdp_.power_on();
    keyboard_.power_on(clock_);
    reset_line();
  }
  void reset_line() override {
    constexpr std::uint8_t kEightBitsNoParity = 0x1C;
    cpu_.ResetLine();
    vdp_.run_to(dot());
    vdp_.reset();
    next_picture_event_ = vdp_.next_event();
    sound_.update(synth_, frame_cycle_);
    sound_.reset();
    line_.reset();
    line_.write_control(kEightBitsNoParity);
    line_.run_to(clock_ / kSerialDivider);
    keyboard_serial_.reset();
    adapter_.reset();
    disks_.catch_up(clock_);
    disks_.controller().reset();
    select_drives(0);
    hard_disk_.reset();
    control_ = kPrinterStrobe; // the strobe at rest, so that no byte is printed
    printer_.strobe(false);
    choose_rom();
    update_interrupts();
  }

  // With a disk in the first drive or a hard disk, a ROM that can start from it.
  void choose_rom() { disk_rom_in_ = !disk_rom_.empty() && (disks_.disk(0) != nullptr || hard_disk_.fitted()); }
  [[nodiscard]] const std::vector<std::uint8_t>& rom() const { return disk_rom_in_ ? disk_rom_ : rom_; }

  // ---- time ----
  [[nodiscard]] std::int64_t dot() const { return clock_ * 3 / 2; }

  void run_picture() {
    vdp_.run_to(dot());
    picture_changed();
  }
  void picture_changed() {
    next_picture_event_ = vdp_.next_event();
    update_interrupts();
  }

  void run_devices() {
    keyboard_.run_to(clock_);
    if (const auto character = keyboard_.take_character()) {
      keyboard_serial_.receive(*character);
    }
    keyboard_serial_.run_to(clock_ / kSerialDivider);
    line_.run_to(clock_ / kSerialDivider);
    if (const int sent = line_.take_sent(); sent >= 0) {
      adapter_.receive(static_cast<std::uint8_t>(sent), clock_);
    }
    if (const auto character = adapter_.send(clock_)) {
      line_.receive(*character);
    }
    if (disks_.controller().busy()) {
      disks_.catch_up(clock_);
    }
    if (hard_disk_.busy()) {
      hard_disk_.run_to(clock_);
    }
    update_interrupts();
  }

  // A 74348 finds the highest of the lines that the mask lets through.
  void update_interrupts() {
    int lines = 0;
    if (line_.data_ready()) {
      lines |= kReceiveInterrupt;
    }
    if (line_.buffer_empty()) {
      lines |= kTransmitInterrupt;
    }
    if (keyboard_serial_.receive_ready()) {
      lines |= kKeyboardInterrupt;
    }
    if (vdp_.interrupt()) {
      lines |= kPictureInterrupt;
    }
    const auto let_through = static_cast<std::uint8_t>(lines & sound_.registers()[kMaskRegister]);
    interrupt_ = let_through != 0;
    int status = line_.overrun() ? kOverrun : 0;
    if (interrupt_) {
      status |= kInterrupting | (std::countl_zero(let_through) << 1);
    } else {
      status |= kVectorBits;
    }
    status_ = static_cast<std::uint8_t>(status);
  }

  // ---- memory ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if ((control_ & kRomOff) == 0 && address < rom().size()) {
      return rom()[address];
    }
    return ram_[address];
  }

  // ---- ports ----
  std::uint8_t read_port(std::uint16_t address) {
    const int port = address & 0xFF;
    std::uint8_t value = kFloating;
    switch (port) {
    case 0x40:
      value = static_cast<std::uint8_t>(sound_.read());
      break;
    case 0x80:
      value = line_.read_data();
      update_interrupts();
      break;
    case 0x90:
      value = keyboard_serial_.read_data();
      update_interrupts();
      break;
    case 0x91:
      value = keyboard_serial_.status();
      break;
    case 0xA0:
      value = vdp_.read_data(dot());
      picture_changed();
      break;
    case 0xA1:
      value = vdp_.read_status(dot());
      picture_changed();
      break;
    case 0xC0:
    case 0xC1:
    case 0xC2:
    case 0xC3:
      disks_.catch_up(clock_);
      value = disks_.controller().read(port & 3);
      break;
    case 0xCF:
      value = kDiskCard;
      break;
    default:
      if ((port & 0xF0) == kHardDiskSlot) {
        value = hard_disk_.read(port & 0x0F, clock_);
      }
      break;
    }
    return value;
  }

  void write_port(std::uint16_t address, std::uint8_t value) {
    debug_.port_write(address, value);
    const int port = address & 0xFF;
    switch (port) {
    case 0x00:
      control_ = value;
      printer_.strobe((value & kPrinterStrobe) == 0);
      break;
    case 0x40:
      sound_.update(synth_, frame_cycle_);
      sound_.write(value);
      update_interrupts(); // the mask is one of its registers
      break;
    case 0x41:
      sound_.select_register(value);
      break;
    case 0x80:
      line_.write_data(value);
      update_interrupts();
      break;
    case 0x90:
      keyboard_serial_.write_data(value);
      break;
    case 0x91:
      keyboard_serial_.write_control(value);
      update_interrupts();
      break;
    case 0xA0:
      vdp_.write_data(value, dot());
      picture_changed();
      break;
    case 0xA1:
      vdp_.write_control(value, dot());
      picture_changed();
      break;
    case 0xB0:
      printer_.data(value);
      break;
    case 0xC0:
    case 0xC1:
    case 0xC2:
    case 0xC3:
      disks_.catch_up(clock_);
      disks_.controller().write(port & 3, value);
      break;
    case 0xCF:
      disks_.catch_up(clock_);
      select_drives(value);
      break;
    default:
      if ((port & 0xF0) == kHardDiskSlot) {
        hard_disk_.write(port & 0x0F, value, clock_);
      }
      break;
    }
  }

  // Both motors run while either drive is chosen.
  void select_drives(std::uint8_t value) {
    int drive = -1;
    if ((value & kDriveB) != 0) {
      drive = 1;
    } else if ((value & kDriveA) != 0) {
      drive = 0;
    }
    disks_.controller().select(drive, 0, (value & kSingleDensity) == 0);
    for (int index = 0; index < FluxStation::kDrives; ++index) {
      disks_.drive(index).motor_on = drive >= 0;
    }
  }

  // ---- emu::DriveLight ----
  [[nodiscard]] bool light_on() const override { return disks_.light_on() || hard_disk_.busy(); }
  [[nodiscard]] std::string light_label() const override { return "Disk"; }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"nabu"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override {
    return keyboard_.caps() ? std::vector<std::string>{"Key Caps"} : std::vector<std::string>{};
  }

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> disk_rom_; // the one for disks, where the machine is to choose
  std::array<std::uint8_t, 0x10000> ram_{};

  Cpu cpu_;
  Tms9918 vdp_;
  devices::Ay3891x sound_;
  devices::Im6402 line_; // to the adapter
  devices::I8251 keyboard_serial_;
  nabu::Keyboard keyboard_;
  NetworkAdapter adapter_;
  FluxStation disks_;
  nabu::HardDiskCard hard_disk_{kClockHz};
  ParallelPrinter printer_;
  ImageSlot network_slot_;
  SlotBay bay_;

  std::uint8_t control_ = 0;
  bool disk_rom_in_ = false;
  std::uint8_t status_ = 0; // the AY's port B
  bool interrupt_ = false;
  std::int64_t next_picture_event_ = 0;

  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain picture_domain_{"VRAM", std::span<std::uint8_t>(vdp_.vram())};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>(rom_), false};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->peek(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->peek(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->ram_[address] = value;
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) { machine_->write_port(port, value); }
std::uint8_t Link::FetchDB() { return static_cast<std::uint8_t>(machine_->status_ & kVectorBits); }

class NabuFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "nabu",
        "",
        "NABU PC",
        "NABU Personal Computer",
        "Vitrine contributors",
        "A Canadian home computer that downloaded its games and programs over a cable TV "
        "network. Vitrine loads them from files, and can run CP/M from the floppy unit or a hard disk.",
        "NABU",
        1982};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 3.58 MHz; Motorola MC6803 in the keyboard", "TMS9918A, 256x192, 15 colours, 32 sprites",
         "General Instrument AY-3-8910", "64K + 16K video, 4K ROM",
         "Cable network, 5.25-inch disks, hard disk (WD1000)"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The NABU Personal Computer.", "nabu", {{"nabu", "NABU PC"}});
      schema.add_enum(
          "rom", "ROM",
          "Automatic: the first ROM, which starts from the network at once, or version 14 when drive A has a "
          "disk, or there is a hard disk, at power-on or reset. The later ones ask where to load from.",
          "auto",
          {{"auto", "Automatic"},
           {"reva", "Revision A (network only)"},
           {"ver14", "Version 14"},
           {"ver17", "Version 17"},
           {"revb", "Revision B, 8K"},
           {"ver29", "Version 29, 8K"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The AY-3-8910's volume.", 75, 0, 100);
      schema.add_enum("palette", "Palette",
                      "The VDP's colours: from TI's data manual's levels, MEMU's, or black and white (the luminance).",
                      "datasheet",
                      {{"datasheet", "TMS9918A data manual"}, {"memu", "MEMU"}, {"monochrome", "Black and white"}});
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"nabu.reva",
         "NABU PC ROM, revision A",
         true,
         {{"57e5f34645df06d7cb6c202a6d35a442776af2cb", 0x1000, "NABU PC ROM, revision A"}}},
        {"nabu.keyboard",
         "NABU PC keyboard ROM",
         true,
         {{"2f6ff63ca2f2ac90f3e03ef4f2b79883205e8a4e", 0x800, "NABU PC keyboard ROM, revision A"},
          {"5b0cb3da5b4afcae321c2a557e328c416b107dd7", 0x800, "NABU PC keyboard ROM, revision B"}}},
        {"nabu.ver14",
         "NABU PC ROM, version 14 (disks)",
         false,
         {{"d713abd5d387a63a287d4ea51196ba5de42db052", 0x1000, "NABU PC ROM, version 14"},
          {"18bded296a53719e808375510c9aedcdfb370d5c", 0x1000, "NABU PC ROM, version 14, patched"}}},
        {"nabu.ver17",
         "NABU PC ROM, version 17",
         false,
         {{"1b9533c709604a21aa5fcc32071d0b0630e89c20", 0x1000, "NABU PC ROM, version 17"}}},
        {"nabu.revb",
         "NABU PC ROM, revision B",
         false,
         {{"bf2f1eb5d9f5a8e9d022ce0056f2a5a8526b830e", 0x2000, "NABU PC ROM, revision B"}}},
        {"nabu.ver29",
         "NABU PC ROM, version 29",
         false,
         {{"dd10ad6e0a59c54561335272d3c808b0543ba0ef", 0x2000, "NABU PC ROM, version 29"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return nabu::Keyboard::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<NabuPc>(params);
  }
};

} // namespace

const emu::CoreFactory& nabu_factory() {
  static const NabuFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
