// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Casio's FP-1100 of 1982: a Z80 with 64K of RAM under a ROM of 36K, and a uPD7801G with the picture's 48K, the
// keyboard, the cassette and the printer. The two exchange bytes through a latch each way.
//
//   &0000  ROM for reading while it is selected, else RAM       &9000  RAM
//
//   ports, by all 16 bits
//   &0000-&FEFF  the selected expansion                &FF80-&FF9F  interrupt mask, write
//   &FF00-&FF7F  which expansion, write                &FFA0-&FFBF  ROM and slot, write
//                what it is, read                      &FFC0-&FFDF  a byte to the uPD7801, write
//                                                      &FF80-&FFFF  the byte from it, read
//
// In the first expansion of the first slot is Casio's disk controller, a uPD765 with its data request on one interrupt
// and its result on another. Written from MAME's driver (src/mame/casio/fp1100.cpp, BSD-3-Clause, Angelo Salese) and
// the ROMs' listing. See docs/fp1100.md.

#include "cores/fp1100/fp1100.h"

#include "cores/fp1100/keyboard.h"
#include "cores/fp1100/second_processor.h"
#include "cores/fp1100/tape_interface.h"
#include "cores/fp1100/video.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/disk_station.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/parallel_printer.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "devices/cpu/z80/z80.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>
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
using fp1100::SecondProcessor;
using fp1100::TapeInterface;
using fp1100::Video;

constexpr int kClockHz = Video::kClockHz; // the dots'
constexpr int kCycle = 4;                 // of the Z80, 3.9936 MHz
constexpr int kState = 8;                 // of the uPD7801, 1.9968 MHz
constexpr int kTapeTick = kClockHz / TapeInterface::kClockHz;
constexpr int kDiskTick = 16 * kCycle; // how often the disk controller's requests are looked at, 4 us

constexpr std::size_t kRomSize = 0x9000;
constexpr std::uint8_t kFloating = 0xFF;

// The interrupts to the Z80 by their mask bits, which aren't in the order of their priority.
constexpr std::uint8_t kFromSecond = 0x10;
constexpr std::uint8_t kDiskData = 0x01;
constexpr std::uint8_t kDiskResult = 0x02;
constexpr std::array<std::uint8_t, 5> kByPriority = {kFromSecond, kDiskData, kDiskResult, 0x04, 0x08};
constexpr std::uint8_t kFirstVector = 0xF0;
constexpr std::uint8_t kToSecond = 0x80; // in the mask register, the interrupt the other way

constexpr std::uint8_t kSecondSlot = 0x01;
constexpr std::uint8_t kRamForRom = 0x02;
constexpr std::uint8_t kExpansion = 0x0F;
constexpr std::uint8_t kDiskPackId = 0x04;

constexpr int kMotorSeconds = 5; // it runs on after each start; how long is a guess

// The switches on its back.
constexpr std::uint8_t k80Columns = 0x01;
constexpr std::uint8_t k400Lines = 0x02;
constexpr std::uint8_t kColourMachine = 0x04; // off on an FP-1000
constexpr std::uint8_t k300Baud = 0x08;
constexpr std::uint8_t kOtherSwitches = 0xF0; // the printer, the keyboard and two that do nothing

constexpr devices::DiskGeometry kDiskGeometry{40, 2, 16, 256, 1, 54};

bool is_fp1000(const SettingsValues& settings) { return settings.get_string("model") == "fp1000"; }

std::uint8_t switches_from(const SettingsValues& settings) {
  std::uint8_t switches = kOtherSwitches;
  switches |= is_fp1000(settings) ? std::uint8_t{0} : kColourMachine;
  switches |= settings.get_string("columns") == "80" ? k80Columns : std::uint8_t{0};
  switches |= settings.get_string("lines") == "400" ? k400Lines : std::uint8_t{0};
  switches |= settings.get_string("baud") == "300" ? k300Baud : std::uint8_t{0};
  return switches;
}

class Fp1100;

struct Link {
  Fp1100* machine_;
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

class Fp1100 final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit Fp1100(const CoreCreateParams& params)
      : MachineBase(is_fp1000(params.sync_settings) ? "Casio FP-1000" : "Casio FP-1100", kClockHz, Video::kFrameDots),
        cpu_(Link{this}), video_(is_fp1000(params.sync_settings)),
        keyboard_(controller_, is_fp1000(params.sync_settings) ? fp1100::spanish_rows() : fp1100::keyboard_rows()),
        cassette_(
            {},
            [](std::span<const std::uint8_t>, std::string_view) -> std::vector<devices::TapeBlock> {
              throw devices::TapeFormatError("The FP-1100 takes tapes as WAV or CSW.");
            },
            clock_, kClockHz),
        disks_(kDiskGeometry, {"d88", "dsk", "imd", "td0"}, kClockHz, {devices::FloppyDriveProfile::kFloppy525Pc360}),
        light_(cassette_, disks_),
        second_(video_, keyboard_, cassette_, printer_, clock_, switches_from(params.sync_settings)),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { ram_[address] = value; }) {
    load_rom(params, "fp1100-basic.rom", rom_);
    load_rom(params, "fp1100-sub1.rom", second_.inner_rom());
    const bool fp1000 = is_fp1000(params.sync_settings);
    load_rom(params, fp1000 ? "fp1000-sub2.rom" : "fp1100-sub2.rom", second_.rom());
    load_rom(params, fp1000 ? "fp1000-sub3.rom" : "fp1100-sub3.rom", second_.character_rom());
    accelerate_ = params.sync_settings.get_bool("accelerate") && second_.can_hurry_tape();

    cassette_.amend_with(fp1100::turn_upright);
    cassette_.add_buttons(controller_);
    add_power_buttons();
    disks_.attach(bay_);
    cassette_.set_slot_number(bay_.attach(cassette_));
    // Nothing its ROM does shows whether the drives' ready lines are watched while the controller is idle.
    disks_.controller().ready_change_irq = false;

    add_domain(ram_domain_);
    add_domain(video_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(light_);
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
    cassette_.sample(input);
    printer_.begin_frame();
    second_.scan_keys();
    while (frame_cycle_ < frame_cycles_) {
      cpu_.FlagI = (requests() & mask_) != 0;
      cpu_.ExecuteOne();
      advance_clock(kCycle);
      video_.run_until(frame_cycle_, flags.render_video);
      second_.picture_moved();
      second_left_ -= kCycle;
      while (second_left_ <= 0) {
        second_left_ += kState * second_.execute();
      }
      tape_left_ -= kCycle;
      if (tape_left_ <= 0) {
        tape_left_ += kTapeTick;
        tape_tick();
      }
      disk_left_ -= kCycle;
      if (disk_left_ <= 0) {
        disk_left_ += kDiskTick;
        run_disks();
      }
    }
    video_.end_frame();
    polled_ = second_.take_polled();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return video_.view(); }

  void put_settings(const SettingsValues& settings) override {
    bell_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("fp1100", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("bank", bank_);
      archive.sync("mask", mask_);
      archive.sync_array("expansions", std::span(expansions_));
      archive.sync("disk_requests", disk_requests_);
      archive.sync("motor_until", motor_until_);
      archive.sync("second_left", second_left_);
      archive.sync("tape_left", tape_left_);
      archive.sync("disk_left", disk_left_);
      cpu_.sync_state(archive);
      video_.sync_state(archive);
      second_.sync_state(archive);
      bell_.sync_state(archive);
      cassette_.sync_state(archive);
      disks_.sync_state(archive);
      printer_.sync_state(archive);
    });
  }

private:
  static void load_rom(const CoreCreateParams& params, const std::string& name, std::span<std::uint8_t> rom) {
    const auto image = params.firmware ? params.firmware(name) : std::nullopt;
    // the characters' chip has 4K, of which the uPD7801 sees all but the last &80
    if (!image || (image->size() != rom.size() && image->size() != ((rom.size() + 0xFFF) & ~std::size_t{0xFFF}))) {
      throw std::runtime_error("The FP-1100 needs its ROM " + name + ": see the firmware manager.");
    }
    std::ranges::copy(std::span(*image).first(rom.size()), rom.begin());
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    video_.power_on();
    second_.power_on();
    reset_line();
  }
  void reset_line() override {
    cpu_.ResetLine();
    cpu_.FlagI = false;
    second_.reset();
    bank_ = 0;
    mask_ = 0;
    expansions_.fill(0);
    motor_until_ = 0;
    disks_.reset(clock_);
    disk_requests_ = 0;
  }

  void tape_tick() {
    second_.tape_tick();
    if (accelerate_) {
      second_.hurry_tape();
    }
    bell_.set_level(synth_, sound_time(), second_.bell());
  }

  // ---- memory ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    return (bank_ & kRamForRom) == 0 && address < kRomSize ? rom_[address] : ram_[address];
  }

  // ---- interrupts ----
  // They are levels: each lasts as long as what asks for it.
  [[nodiscard]] std::uint8_t requests() const {
    return static_cast<std::uint8_t>(disk_requests_ | (second_.interrupts_main() ? kFromSecond : 0));
  }
  [[nodiscard]] std::uint8_t interrupt_vector() const {
    const int waiting = requests() & mask_;
    std::uint8_t vector = kFirstVector;
    for (const std::uint8_t source : kByPriority) {
      if ((waiting & source) != 0) {
        return vector;
      }
      vector += 2;
    }
    return kFloating;
  }

  // ---- the disk controller ----
  void run_disks() {
    disks_.set_motors(clock_ < motor_until_);
    disks_.catch_up(clock_);
    note_disk_requests();
  }
  void note_disk_requests() {
    const auto& controller = disks_.controller();
    disk_requests_ = static_cast<std::uint8_t>((controller.data_request() ? kDiskData : 0) |
                                               (controller.int_pending() ? kDiskResult : 0));
  }
  [[nodiscard]] bool disk_pack_selected() const { return (bank_ & kSecondSlot) == 0 && expansions_[0] == 0; }
  [[nodiscard]] std::uint8_t read_disk(int port) {
    run_disks();
    auto& controller = disks_.controller();
    std::uint8_t value = kFloating;
    switch (port) {
    case 4:
      value = controller.read_status();
      break;
    case 5:
      value = controller.read_data();
      break;
    case 6:
      value = controller.dma_read();
      break;
    default:
      break;
    }
    note_disk_requests();
    return value;
  }
  void write_disk(int port, std::uint8_t value) {
    run_disks();
    auto& controller = disks_.controller();
    switch (port) {
    case 0:
    case 1:
      motor_until_ = clock_ + std::int64_t{kClockHz} * kMotorSeconds;
      disks_.set_motors(true);
      break;
    case 2:
    case 3:
      controller.terminal_count();
      break;
    case 5:
      controller.write_data(value);
      break;
    case 6:
      controller.dma_write(value);
      break;
    default:
      break;
    }
    note_disk_requests();
  }

  // ---- ports ----
  [[nodiscard]] std::uint8_t read_port(std::uint16_t port) {
    if (port >= 0xFF80) {
      return second_.sent();
    }
    if (!disk_pack_selected()) {
      return kFloating;
    }
    return port >= 0xFF00 ? kDiskPackId : read_disk(port & 7);
  }

  void write_port(std::uint16_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    if (port < 0xFF00) {
      if (disk_pack_selected()) {
        write_disk(port & 7, value);
      }
      return;
    }
    if (port < 0xFF80) {
      expansions_[bank_ & kSecondSlot] = value & kExpansion;
      return;
    }
    switch (port >> 5 & 3) {
    case 0:
      mask_ = value;
      second_.interrupt((value & kToSecond) != 0);
      break;
    case 1:
      bank_ = value & (kSecondSlot | kRamForRom);
      break;
    case 2:
      second_.send(value);
      break;
    default:
      break;
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"fp1100"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override { return second_.lit_keys(); }

  bool accelerate_ = false;
  std::array<std::uint8_t, kRomSize> rom_{};
  std::array<std::uint8_t, 0x10000> ram_{};

  Cpu cpu_;
  Video video_;
  MatrixKeyboard keyboard_;
  Cassette cassette_;
  Upd765Station disks_;
  TapeAndDiskLight light_;
  SlotBay bay_;
  ParallelPrinter printer_;
  SecondProcessor second_;
  devices::OneBitBeeper bell_{"bell"};

  std::uint8_t bank_ = 0;
  std::uint8_t mask_ = 0;
  std::array<std::uint8_t, 2> expansions_{}; // the one selected in each slot
  std::uint8_t disk_requests_ = 0;
  std::int64_t motor_until_ = 0;
  int second_left_ = 0; // dots until the uPD7801's next instruction
  int tape_left_ = 0;   // and until the cassette interface's next clock
  int disk_left_ = 0;

  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain video_domain_{"Video RAM", std::span<std::uint8_t>(video_.memory()).first(video_.memory_size())};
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
std::uint8_t Link::FetchDB() { return machine_->interrupt_vector(); }

class Fp1100Factory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"fp1100",
                                "",
                                "FP-1100",
                                "Casio FP-1100",
                                "Vitrine contributors",
                                "Casio's home computer of 1982: a Z80, and a second processor with 48K of its own for "
                                "640x200 dots in 8 colours, the keyboard and the cassette.",
                                "Casio",
                                1982};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"fp1000", "Zilog Z80A, 3.99 MHz; NEC uPD7801G, 2.00 MHz", "Hitachi HD46505S, 640x200 without colours, 16K",
         "Bell of 2400 Hz", "64K", "Cassette, 5.25-inch disk"},
        {"fp1100", "Zilog Z80A, 3.99 MHz; NEC uPD7801G, 2.00 MHz",
         "Hitachi HD46505S, 640x200 in 8 colours or 640x400, 48K", "Bell of 2400 Hz", "64K",
         "Cassette, 5.25-inch disk"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "", "fp1100", {{"fp1000", "FP-1000"}, {"fp1100", "FP-1100"}});
      schema.add_enum("columns", "Columns at power-on", "A switch on its back. WIDTH changes it.", "40",
                      {{"40", "40"}, {"80", "80"}});
      schema
          .add_enum("lines", "Lines at power-on",
                    "A switch on its back: 200 lines in colour, or 400 interlaced without. SCREEN changes it.", "200",
                    {{"200", "200, in colour"}, {"400", "400"}})
          .for_models({"fp1100"});
      schema.add_enum("baud", "Cassette speed",
                      "A switch on its back, for a \"CAS0:\" that doesn't say. (F) is 1200 baud and (S) 300.", "300",
                      {{"300", "300 baud"}, {"1200", "1200 baud"}});
      schema.add_bool("accelerate", "Accelerate cassette loading",
                      "The tape runs on while the ROM only waits for it; the memory loaded is identical. Off, a tape "
                      "loads in real time.",
                      true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Bell volume", "", 50, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"fp1100-basic.rom",
         "FP-1100 BASIC",
         true,
         {{"985757b9c62abd17b0bd77db751d7782f2710ec3", kRomSize, "C82-BASIC 1.1"}}},
        {"fp1100-sub1.rom",
         "FP-1100 ROM inside the uPD7801G-101",
         true,
         {{"917d5b398b9e7b9a6bfa5e2f88c5b99923c3c2a3", SecondProcessor::kInnerRomSize, "uPD7801G-101"}}},
        {"fp1100-sub2.rom",
         "FP-1100 second processor's ROM",
         true,
         {{"0188d5a7b859075cb156ee55318611bd004128d7", SecondProcessor::kRomSize, "FP-1100"}}},
        {"fp1100-sub3.rom",
         "FP-1100 characters",
         true,
         {{"a9ae6b03e06ea2f5db30dfd51ebf5aede01d9672", SecondProcessor::kCharacterRomSize, "FP-1100"}}},
        {"fp1000-sub2.rom",
         "FP-1000 second processor's ROM",
         false,
         {{"37fb9308505b47db36f8c341144ca3fe3fec64af", SecondProcessor::kRomSize, "FP-1000, chip E21"}}},
        {"fp1000-sub3.rom",
         "FP-1000 characters",
         false,
         {{"b3cc5484426c19a7266d17ea5c4d55441b4e3be8", 0x1000, "FP-1000, chip E8"}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(fp1100::keyboard_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Fp1100>(params);
  }
};

} // namespace

const emu::CoreFactory& fp1100_factory() {
  static const Fp1100Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
