// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Tiki 100, sold as the Kontiki 100 at first: Norway's school computer of 1984. A Z80A with 64K of RAM, 32K more
// for a picture of 1024x256, an AY-3-8912 and one or two 5.25-inch drives.
//
//   VIRE ROME   &0000        &4000        &8000        &C000
//    0    0     ROM          RAM          RAM          RAM
//    0    1     RAM          RAM          RAM          RAM
//    1    0     ROM          picture      picture      RAM
//    1    1     picture      picture      RAM          RAM
//
//   ports, by their low byte
//   &00-&03  keyboard             &0C-&0F  the picture's mode    &16-&17  AY-3-8912
//   &04-&07  Z80 DART             &10-&13  FD1797                &18-&1B  Z80 CTC
//   &08-&0B  Z80 PIO              &14-&15  the palette's colour  &1C-&1F  the system register
//
// Written from the technical handbook (Kontiki Data, 1984) and MAME's driver (src/mame/tiki/tiki100.cpp, BSD-3-Clause,
// Curt Coder and Frode van der Meeren), for the memory's decoding PROM and what the handbook leaves out. See
// docs/tiki100.md.

#include "cores/tiki100/tiki100.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/flux_station.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/parallel_printer.h"
#include "cores/shared/serial_file_slot.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "cores/tiki100/keyboard.h"
#include "cores/tiki100/video.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/z80ctc/z80ctc.h"
#include "devices/io/z80dart/z80dart.h"
#include "devices/io/z80pio/z80pio.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/storage/floppy/formats/cpm/cpm_disks.h"
#include "devices/storage/floppy/formats/disk_formats.h"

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
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using tiki100::Video;

constexpr int kClockHz = 4'000'000;
constexpr int kPeripheralHz = 2'000'000; // the sound chip's clock, and what the CTC's channels 0 and 1 count
constexpr std::size_t kRomSize = 0x2000;
constexpr std::uint8_t kFloating = 0xFF;

// The system register. It is all zeroes after a reset.
constexpr std::uint8_t kDrive0 = 0x01;
constexpr std::uint8_t kDrive1 = 0x02;
constexpr std::uint8_t kRomOff = 0x04;    // ROME, active low
constexpr std::uint8_t kPictureIn = 0x08; // VIRE
constexpr std::uint8_t kSingleDensity = 0x10;
constexpr std::uint8_t kLockLampOff = 0x20; // LMP0, active low
constexpr std::uint8_t kMotor = 0x40;
constexpr std::uint8_t kGraphicsLampOff = 0x80; // LMP1, active low

// Port B of the PIO.
constexpr std::uint8_t kStrobe = 0x01;             // active low
constexpr std::uint8_t kPrinterAcknowledge = 0x10; // idle high; busy and paper out are low

// The sound chip's port A is the picture's scroll register.
constexpr int kSoundEnable = 7;
constexpr int kSoundPortA = 14;
constexpr int kPortAIsOutput = 0x40;

constexpr std::size_t kKeyboardColumns = 12; // of the 16 that the counter goes through
constexpr std::string_view kKontiki = "kontiki100";

constexpr std::size_t kPcDiskSize = 368'640; // the 8088 card's MS-DOS disks
constexpr devices::DiskGeometry kPcDisk{40, 2, 9, 512, 1, 80};

class Tiki100;

struct Link {
  Tiki100* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t /*address*/) {}
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback();
};
using Cpu = devices::Z80<Link>;

FluxStationSetup disk_setup() {
  FluxStationSetup setup;
  setup.clock_hz = kClockHz;
  setup.extensions = {"dsk", "img", "td0", "imd", "hfe", "scp", "mfi", "com"};
  setup.load = [](std::span<const std::uint8_t> image, std::string_view name) {
    if (image.size() == kPcDiskSize) {
      return devices::flux_from_raw_sectors(image, kPcDisk);
    }
    return devices::load_cpm_disk(image, name, "tiki100", "tiki-400k");
  };
  setup.written_as = "dsk";
  setup.save = [](const devices::FluxDisk& disk, std::string_view name) {
    return devices::write_cpm_disk(disk, name, "tiki100", "dsk img");
  };
  setup.profile = [](const devices::FluxDisk* disk) {
    // The machines had drives of one side or two and of 40 tracks or 80. A disk goes into one that suits it.
    constexpr int kMostTracksOf40 = 43;
    auto profile = devices::FloppyDriveProfile::kFloppy525;
    if (disk != nullptr && disk->cylinders() <= kMostTracksOf40) {
      profile.cylinders = 40;
    }
    return profile;
  };
  return setup;
}

class Tiki100 final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit Tiki100(const CoreCreateParams& params)
      : MachineBase("Tiki 100", kClockHz, Video::kFrameCycles),
        kontiki_(params.sync_settings.get_string("model") == kKontiki), cpu_(Link{this}),
        keyboard_(controller_, tiki100::keyboard_rows()), disks_(disk_setup()),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { store(address, value); }) {
    const std::string rom_id =
        kontiki_ ? "tiki100.130" : params.sync_settings.get_string("rom") == "1.35" ? "tiki100.135" : "tiki100.203w";
    const auto rom = params.firmware ? params.firmware(rom_id) : std::nullopt;
    if (!rom || rom->size() != rom_.size()) {
      throw std::runtime_error("The Tiki 100 needs its monitor ROM (" + rom_id + "): see the firmware manager.");
    }
    std::ranges::copy(*rom, rom_.begin());

    add_power_buttons();
    wire_chips();
    disks_.controller().set_2797(true); // the FD1797 is the same to a program: it picks the side itself
    disks_.attach(bay_);
    bay_.attach(serial_slot_);

    add_domain(ram_domain_);
    add_domain(picture_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<DriveLight>(disks_);
    offer<DriveActivity>(disks_);
    offer<DiskInfo>(disks_);
    offer<Printer>(printer_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    printer_.begin_frame();
    video_.set_render(flags.render_video);
    while (frame_cycle_ < frame_cycles_) {
      if (clock_ >= next_event_) {
        run_events();
      }
      if (stall_ > 0) {
        --stall_;
      } else {
        cpu_.FlagI = interrupt_;
        cpu_.ExecuteOne();
      }
      advance_clock(1);
    }
    video_.end_frame();
    sound_.end_frame(synth_);
    disks_.catch_up(clock_);
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return video_.view(); }

  void put_settings(const SettingsValues& settings) override {
    sound_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("tiki100", 2, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("system", system_);
      archive.sync("column", column_);
      archive.sync("stall", stall_);
      archive.sync("last_fetch", last_fetch_);
      archive.sync("vector", vector_);
      cpu_.sync_state(archive);
      video_.sync_state(archive);
      ctc_.sync_state(archive);
      dart_.sync_state(archive);
      pio_.sync_state(archive);
      sound_.sync_state(archive);
      disks_.sync_state(archive);
      printer_.sync_state(archive);
      if (archive.section_version() >= 2) {
        serial_slot_.file().sync_state(archive);
      } else {
        serial_slot_.file().rewind();
      }
    });
    if (archive.is_reading()) {
      chips_touched();
    }
  }

private:
  // ---- power and reset ----
  void wire_chips() {
    dart_.set_transmit_listener(
        [](void* context, int channel, std::uint8_t character) {
          auto& machine = *static_cast<Tiki100*>(context);
          if (channel == 1) {
            machine.serial_slot_.file().heard(character);
          }
          machine.printer_.print(character);
        },
        this);
    ctc_.set_trigger_clock(0, kClockHz / kPeripheralHz, 0);
    ctc_.set_trigger_clock(1, kClockHz / kPeripheralHz, 0);
    ctc_.set_zero_count_listener(
        [](void* context, int channel, std::int64_t cycle) {
          static_cast<Tiki100*>(context)->timer_output(channel, cycle);
        },
        this);
    pio_.out_pa = [this](std::uint8_t value) { printer_.data(value); };
    pio_.out_pb = [this](std::uint8_t value) { printer_.strobe((value & kStrobe) == 0); };
    pio_.in_pa = [] { return kFloating; };
    pio_.in_pb = [] { return kPrinterAcknowledge; };
    sound_.set_variant(devices::Ay3891x::Variant::AY_3_8912);
    sound_.set_pan(devices::Ay3891x::Pan::Mono);
    sound_.init(kPeripheralHz, kClockHz, Video::kFrameCycles);
  }

  void power_on() override {
    ram_.fill(0);
    video_.power_on();
    reset_line();
  }
  void reset_line() override {
    cpu_.ResetLine();
    ctc_.reset();
    dart_.reset();
    for (int channel = 0; channel < 2; ++channel) {
      dart_.set_cts(channel, true); // what is connected is always ready
      dart_.set_dcd(channel, true);
    }
    serial_slot_.file().rewind();
    pio_.reset();
    printer_.strobe(false); // the port drives nothing
    sound_.update(synth_, static_cast<int>(sound_time()));
    sound_.reset();
    update_scroll();
    disks_.catch_up(clock_);
    disks_.controller().reset();
    column_ = 0;
    stall_ = 0;
    last_fetch_ = 0;
    write_system(0);
    chips_touched();
  }

  // ---- the timers and the interrupts' chain: CTC, DART, PIO ----
  void timer_output(int channel, std::int64_t cycle) {
    switch (channel) {
    case 0:
      dart_.clock(0); // both of channel A's clocks
      ctc_.pulse_trigger(2, cycle);
      break;
    case 1:
      dart_.clock(1);
      receive_serial(cycle);
      break;
    default:
      ctc_.pulse_trigger(3, cycle);
      break;
    }
  }
  // The other computer is on channel B, which KP/M's terminal program uses. Its clock is the CTC's channel 1.
  void receive_serial(std::int64_t time) {
    const int prescale = (ctc_.control(1) & devices::Z80Ctc::kCounter) != 0       ? kClockHz / kPeripheralHz
                         : (ctc_.control(1) & devices::Z80Ctc::kPrescale256) != 0 ? 256
                                                                                  : 16;
    const std::int64_t byte_time = std::int64_t{ctc_.time_constant(1)} * prescale * dart_.character_clocks(1);
    if (const auto byte =
            serial_slot_.file().next(time, byte_time, kClockHz, dart_.receiver_on(1), dart_.receiver_empty(1))) {
      dart_.receive(1, *byte);
    }
  }
  void run_events() {
    ctc_.run_to(clock_);
    chips_touched();
  }
  // Something about the chips may have changed: when the next event is, and the interrupt line.
  void chips_touched() {
    next_event_ = ctc_.next_event();
    interrupt_ = ctc_.interrupt_request() ||
                 (ctc_.ieo(true) && (dart_.interrupt_request() || (dart_.ieo(true) && pio_.interrupt_request())));
  }
  void acknowledge_interrupt() {
    vector_ = kFloating;
    if (ctc_.interrupt_request()) {
      vector_ = ctc_.acknowledge();
    } else if (ctc_.ieo(true)) {
      if (dart_.interrupt_request()) {
        vector_ = dart_.acknowledge();
      } else if (dart_.ieo(true) && pio_.interrupt_request()) {
        vector_ = pio_.acknowledge();
      }
    }
    chips_touched();
  }
  void return_from_interrupt() {
    if (!ctc_.ieo(true)) {
      ctc_.reti();
    } else if (!dart_.ieo(true)) {
      dart_.reti();
    } else {
      pio_.reti();
    }
    chips_touched();
  }

  // ---- memory ----
  enum class Region { kRom, kPicture, kRam };
  [[nodiscard]] Region region(std::uint16_t address) const {
    const bool rom_in = (system_ & kRomOff) == 0;
    if (rom_in && address < 0x4000) {
      return Region::kRom;
    }
    const int picture_starts = rom_in ? 0x4000 : 0;
    if ((system_ & kPictureIn) != 0 && address >= picture_starts &&
        address < picture_starts + static_cast<int>(Video::kMemorySize)) {
      return Region::kPicture;
    }
    return Region::kRam;
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    switch (region(address)) {
    case Region::kRom:
      return address < kRomSize ? rom_[address] : kFloating; // the second socket is empty
    case Region::kPicture:
      return video_.read(address);
    default:
      return ram_[address];
    }
  }
  void store(std::uint16_t address, std::uint8_t value) {
    switch (region(address)) {
    case Region::kRom:
      break;
    case Region::kPicture:
      video_.write(frame_cycle_, address, value);
      break;
    default:
      ram_[address] = value;
      break;
    }
  }
  void wait_for_picture(std::uint16_t address) {
    if ((system_ & kPictureIn) != 0 && region(address) == Region::kPicture) {
      stall_ += Video::wait_cycles(frame_cycle_);
    }
  }
  std::uint8_t fetch(std::uint16_t address) {
    ++stall_; // the board lengthens every M1 by a cycle, so that slower memory will do
    wait_for_picture(address);
    const std::uint8_t opcode = peek(address);
    if (last_fetch_ == 0xED && opcode == 0x4D) {
      return_from_interrupt();
    }
    last_fetch_ = opcode;
    return opcode;
  }

  // ---- ports ----
  std::uint8_t read_port(std::uint16_t address) {
    const int reg = address & 3;
    switch ((address & 0xFF) >> 2) {
    case 0:
      return read_keyboard();
    case 1: {
      const std::uint8_t value = dart_.read(reg & 1, (reg & 2) != 0);
      chips_touched();
      return value;
    }
    case 2: {
      const std::uint8_t value = pio_.read(reg);
      chips_touched();
      return value;
    }
    case 4:
      disks_.catch_up(clock_);
      return disks_.controller().read(reg);
    case 5:
      return reg == 3 ? static_cast<std::uint8_t>(sound_.read()) : kFloating;
    case 6: {
      const std::uint8_t value = ctc_.read(reg, clock_);
      chips_touched();
      return value;
    }
    default:
      return kFloating;
    }
  }

  void write_port(std::uint16_t address, std::uint8_t value) {
    debug_.port_write(address, value);
    const int reg = address & 3;
    switch ((address & 0xFF) >> 2) {
    case 0:
      column_ = 0;
      break;
    case 1:
      dart_.write(reg & 1, (reg & 2) != 0, value);
      chips_touched();
      break;
    case 2:
      pio_.write(reg, value);
      chips_touched();
      break;
    case 3:
      video_.set_mode(frame_cycle_, value);
      break;
    case 4:
      disks_.catch_up(clock_);
      disks_.controller().write(reg, value);
      break;
    case 5:
      write_colour_or_sound(reg, value);
      break;
    case 6:
      ctc_.write(reg, value, clock_);
      chips_touched();
      break;
    case 7:
      write_system(value);
      break;
    default:
      break;
    }
  }

  // The picture draws the lines before a change of colour with the old one: its register is read once a line.
  void write_colour_or_sound(int reg, std::uint8_t value) {
    if (reg < 2) {
      video_.run_until(frame_cycle_);
      video_.set_colour(value);
    } else if (reg == 2) {
      sound_.select_register(value & 0x0F);
    } else {
      sound_.update(synth_, static_cast<int>(sound_time()));
      sound_.write(value);
      update_scroll();
    }
  }
  void update_scroll() {
    const auto& registers = sound_.registers();
    const bool driven = (registers[kSoundEnable] & kPortAIsOutput) != 0;
    video_.set_scroll(frame_cycle_, driven ? static_cast<std::uint8_t>(registers[kSoundPortA]) : kFloating);
  }

  // A counter steps to the next column at every read.
  std::uint8_t read_keyboard() {
    polled_ = true;
    const std::uint32_t down = column_ < kKeyboardColumns ? keyboard_.line(column_) : 0;
    column_ = static_cast<std::uint8_t>((column_ + 1) & 0x0F);
    return static_cast<std::uint8_t>(~down);
  }

  void write_system(std::uint8_t value) {
    system_ = value;
    disks_.catch_up(clock_);
    for (int drive = 0; drive < FluxStation::kDrives; ++drive) {
      disks_.drive(drive).motor_on = (value & kMotor) != 0;
    }
    const int selected = (value & kDrive0) != 0 ? 0 : (value & kDrive1) != 0 ? 1 : -1;
    disks_.controller().select(selected, 0, (value & kSingleDensity) == 0);
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"tiki100"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override {
    std::vector<std::string> lit;
    if ((system_ & kGraphicsLampOff) == 0) {
      lit.emplace_back("Key Grafikk");
    }
    if ((system_ & kLockLampOff) == 0) {
      lit.emplace_back("Key Lock");
    }
    return lit;
  }

  const bool kontiki_;
  std::array<std::uint8_t, kRomSize> rom_{};
  std::array<std::uint8_t, 0x10000> ram_{};

  SerialFileSlot serial_slot_;
  Cpu cpu_;
  Video video_;
  MatrixKeyboard keyboard_;
  FluxStation disks_;
  SlotBay bay_;
  ParallelPrinter printer_;
  devices::Z80Ctc ctc_;
  devices::Z80Dart dart_;
  devices::Z80Pio pio_;
  devices::Ay3891x sound_;

  std::uint8_t system_ = 0;
  std::uint8_t column_ = 0; // of the keyboard
  int stall_ = 0;           // cycles the CPU still waits
  std::uint8_t last_fetch_ = 0;
  std::uint8_t vector_ = kFloating;
  std::int64_t next_event_ = 0;
  bool interrupt_ = false;

  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain picture_domain_{"Picture", video_.memory()};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>(rom_), false};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->fetch(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  machine_->wait_for_picture(address);
  return machine_->peek(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->wait_for_picture(address);
  machine_->store(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) { machine_->write_port(port, value); }
std::uint8_t Link::FetchDB() { return machine_->vector_; }
void Link::IRQACKCallback() { machine_->acknowledge_interrupt(); }

class Tiki100Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"tiki100",
                                "",
                                "Tiki 100",
                                "Tiki Data Tiki 100 and Kontiki 100",
                                "Vitrine contributors",
                                "Norway's school computer: a CP/M machine of its own make with a colour picture of up to "
                                "1024 dots a line.",
                                "Tiki Data",
                                1984};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 4 MHz", "TTL, 1024x256 in 2 colours, 512x256 in 4 or 256x256 in 16, of 256; 32K",
         "General Instrument AY-3-8912", "64K", "5.25-inch disks"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The same machine, before and after Thor Heyerdahl's objection to its name.",
                      "tiki100", {{std::string(kKontiki), "Kontiki 100"}, {"tiki100", "Tiki 100"}});
      schema.add_enum("rom", "Monitor ROM", "The version of the ROM that starts the disk.", "2.03w",
                      {{"1.35", "1.35"}, {"2.03w", "2.03 W"}});
      schema.for_models({"tiki100"});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The AY-3-8912.", 75, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"tiki100.203w",
         "Tiki 100 monitor ROM 2.03 W",
         true,
         {{"96336633ecaf1b2190c36c43295ac9f785d1f83a", kRomSize, "Tiki 100 monitor ROM 2.03 W"}}},
        {"tiki100.135",
         "Tiki 100 monitor ROM 1.35",
         false,
         {{"14d622fd843833faec346bf5357d7576061f5a3d", kRomSize, "Tiki 100 monitor ROM 1.35"}}},
        {"tiki100.130",
         "Kontiki 100 monitor ROM 1.30",
         false,
         {{"d140706bb7fc8b1fbb37180d98921f5bdda73cf9", kRomSize, "Kontiki 100 monitor ROM 1.30"}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(tiki100::keyboard_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Tiki100>(params);
  }
};

} // namespace

const emu::CoreFactory& tiki100_factory() {
  static const Tiki100Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
