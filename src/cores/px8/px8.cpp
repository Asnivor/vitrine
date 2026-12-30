// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (C) Curt Coder, Dirk Best
//
// Derived from: MAME @ db241df3f0
//               src/mame/epson/px8.cpp (GPL-2.0-or-later): the gate array's registers, the interrupts, the DIP
//               switches' countries, the display's colours and the known ROMs.

// The Epson PX-8 (1984; the Geneva in the United States, the HC-80 in Japan): a CMOS Z80 with 64K of RAM that a battery
// keeps, CP/M in ROM, two ROM capsules that are its drives B: and C:, and an LCD of 80 by 8 characters. Two more
// processors do the rest (slave.h, ../shared/epson_sub_cpu.h):
//
//   port 00-01   the free-running counter; ROM or RAM at 0000-7FFF; the exchange with the uPD7508
//   port 02      the lights
//   port 04      which interrupts wait, and which are let through
//   port 05-06   the uPD7508's ready line and its data
//   port 0C-0D   the 8251 serial chip
//   port 0E-0F   the HD6303
//
// See docs/px8.md.

#include "cores/px8/px8.h"

#include "cores/px8/slave.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/disk_station.h"
#include "cores/shared/epson_drives.h"
#include "cores/shared/epson_keyboard.h"
#include "cores/shared/epson_sub_cpu.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/parallel_printer.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/i8251/i8251.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <iterator>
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

constexpr int kClockHz = 2'457'600; // a crystal of 9.8304 MHz
constexpr int kFramesPerSecond = 60;
constexpr int kFrameCycles = kClockHz / kFramesPerSecond;
constexpr int kServiceCycles = 32; // how often everything but the processor is brought up to date
constexpr int kCounterCycles = 4;  // to a count of the free-running counter, and to one of the HD6303's cycles
constexpr int kSerialCycles = 16;  // to a clock of the serial chip, at 9600 baud
constexpr int kMessageMs = 45;     // a record to or from a disk drive at 38,400 baud, with the protocol round it
constexpr std::size_t kRomSize = 32 * 1024;
constexpr std::size_t kFontSize = 2048;

// The interrupts' bits. The lowest that waits gives the vector.
constexpr std::uint8_t kSubCpuInterrupt = 0x01;
constexpr std::uint8_t kSerialInterrupt = 0x02;
constexpr std::uint8_t kOverflowInterrupt = 0x10;

struct SystemRom {
  const char* id;
  const char* firmware;
  const char* label;
  const char* sha1;
};
constexpr SystemRom kSystems[] = {
    {"840528", "px8.rom", "28 May 1984", "5c4545fcf1af9931b4699436294d9b6298052a7b"},
    {"830913", "px8.rom830913", "13 September 1983", "5bd48abd2a563a1ae31ff137280f40c8f756e969"},
};
constexpr const char* kFontSha1 = "38197edf301bb2843bea040536af545f76b3d44f";

struct Country {
  const char* id;
  const char* label;
  std::uint8_t switches;
};
constexpr Country kCountries[] = {
    {"ascii", "United States (ASCII)", 0x2F},
    {"uk", "United Kingdom", 0x2C},
    {"fr", "France", 0x2E},
    {"de", "Germany", 0x2D},
    {"dk", "Denmark", 0x2B},
    {"se", "Sweden", 0x2A},
    {"no", "Norway", 0x26},
    {"it", "Italy", 0x29},
    {"es", "Spain", 0x28},
    {"hasci", "HASCI keyboard", 0x60},
};

template <class Table>
const auto& find_by_id(const Table& table, const std::string& id) {
  const auto* found = std::find_if(std::begin(table), std::end(table), [&](const auto& one) { return id == one.id; });
  return found != std::end(table) ? *found : table[0];
}

// The display's glass, in MAME's colours.
constexpr int kMargin = 8;
constexpr int kWidth = px8::kLcdWidth + 2 * kMargin;
constexpr int kHeight = px8::kLcdHeight + 2 * kMargin;
constexpr std::uint32_t kGlass = 0xFFA5ADA5;
constexpr std::uint32_t kDark = 0xFF313910;

// A capsule's ROM as the HD6303 reads it. The images of 32K have their halves the other way round, as the capsule's
// highest address line is wired through an inverter.
void check_capsule(std::span<const std::uint8_t> image, const std::string&) {
  constexpr std::size_t kSmallest = 2 * 1024;
  if (image.size() < kSmallest || image.size() > px8::Slave::kCapsuleSpace || !std::has_single_bit(image.size())) {
    throw std::runtime_error("A PX-8 ROM capsule has 2K to 32K.");
  }
}
void put_capsule(px8::Slave::Capsule& capsule, std::span<const std::uint8_t> image) {
  constexpr std::size_t kHalf = 0x4000;
  capsule.clear();
  if (image.empty()) {
    return;
  }
  capsule.resize(px8::Slave::kCapsuleSpace);
  for (std::size_t address = 0; address < capsule.size(); ++address) {
    capsule[address] = image[(address ^ kHalf) & (image.size() - 1)];
  }
}

class PX8;

struct Link {
  PX8* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t) {}
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

class PX8 final : public MachineBase, private OnScreenKeyboard, private SaveRam {
  friend struct Link;

public:
  explicit PX8(const CoreCreateParams& params)
      : MachineBase("Epson PX-8", kClockHz, kFrameCycles), cpu_(Link{this}),
        keyboard_(controller_, epson_keyboard_rows(false)), sub_(EpsonSubCpu::Model::PX8, kClockHz),
        slave_(kCounterCycles, kClockHz, printer_), capsules_{capsule_slot(0), capsule_slot(1)},
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    const SystemRom& system = find_by_id(kSystems, sync.get_string("rom"));
    rom_ = load(params, system.firmware, kRomSize);
    slave_.set_font(load(params, "px8.font", kFontSize));
    clock_start_ = sync.get_string("clock");
    if (!sub_.power_on(clock_start_)) {
      throw std::runtime_error("The clock's start must be a date and time from 1980 to 2079, as 1984-06-01 09:00:00.");
    }
    const Country& country = find_by_id(kCountries, sync.get_string("country"));
    sub_.set_switches(country.switches);
    save_name_ = std::string("PX-8-") + system.id + "-" + country.id;
    pixels_.assign(static_cast<std::size_t>(kWidth) * kHeight, kGlass);

    power_switch_ = controller_.add_button("On/Off", "Power");
    add_power_buttons();
    for (ImageSlot& slot : capsules_) {
      bay_.attach(slot);
    }
    if (sync.get_string("drives") == "tf20") {
      drives_ = std::make_unique<EpsonDrives>(kClockHz, kMessageMs);
      drives_->attach(bay_);
      slave_.attach(drives_.get());
    }
    offer_services();
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    printer_.begin_frame();
    begin_frame(input);
    keyboard_.sample(input);
    move_switch(input.pressed(power_switch_));
    while (frame_cycle_ < kFrameCycles) {
      if (clock_ >= next_service_) {
        service();
      }
      if (on_ && !reset_held_) {
        cpu_.ExecuteOne();
      }
      advance_clock(1);
    }
    slave_.run_sound(synth_, clock_, clock_ - frame_cycle_);
    draw();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {pixels_.data(), kWidth, kHeight, kWidth, kWidth, kHeight, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    slave_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("px8", 1, [&] {
      archive.sync_vector("ram", ram_);
      archive.sync("on", on_);
      archive.sync("switch_held", switch_held_);
      archive.sync("ram_low", ram_low_);
      archive.sync("mask", mask_);
      archive.sync("overflow", overflow_);
      archive.sync("captured", captured_);
      archive.sync("sub_data", sub_data_);
      archive.sync("next_overflow", next_overflow_);
      archive.sync("next_service", next_service_);
      cpu_.sync_state(archive);
      uart_.sync_state(archive);
      printer_.sync_state(archive);
      sub_.sync_state(archive);
      slave_.sync_state(archive);
      for (ImageSlot& slot : capsules_) {
        slot.sync_state(archive);
      }
      if (drives_) {
        drives_->sync_state(archive);
      }
    });
  }

private:
  static std::vector<std::uint8_t> load(const CoreCreateParams& params, const char* id, std::size_t size) {
    auto rom = params.firmware ? params.firmware(id) : std::nullopt;
    if (!rom || rom->size() != size) {
      throw std::runtime_error(std::string("The PX-8 needs its firmware (") + id + "): see the firmware manager.");
    }
    return std::move(*rom);
  }

  ImageSlot capsule_slot(std::size_t index) {
    const std::string number = std::to_string(index + 1);
    const char* drive = index == 0 ? " (drive B:)" : " (drive C:)";
    return {{"capsule" + number, "ROM capsule " + number + drive, {"rom", "bin"}, true},
            check_capsule,
            [this, index](std::span<const std::uint8_t> image, const std::string&, bool) {
              put_capsule(slave_.capsule(index), image);
            }};
  }

  void offer_services() {
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<Printer>(printer_);
    offer<SaveRam>(*this);
    if (drives_) {
      light_.emplace(*drives_);
      offer<DriveLight>(*light_);
      offer<DriveActivity>(*drives_);
      offer<DiskInfo>(*drives_);
    }
    offer_debugger(debug_);
    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    rom_domain_.rebind(std::span<std::uint8_t>(rom_));
    slave_domain_.rebind(slave_.ram());
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(slave_domain_);
    add_domain(rom_domain_);
  }

  // ---- power and reset ----
  // The batteries out and in again: the memory and the clock start afresh.
  void power_on() override {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    slave_.power_on();
    reset_line();
    sub_.power_on(clock_start_);
  }

  void reset_line() override { start(false); }

  void start(bool woken) {
    on_ = true;
    ram_low_ = false;
    mask_ = 0;
    overflow_ = false;
    captured_ = 0;
    next_overflow_ = clock_ + kOverflowCycles;
    uart_.reset();
    slave_.reset();
    sub_.main_reset(woken);
    cpu_.ResetLine();
    update_interrupt();
  }

  // The slide switch, which a press moves to its other place. Off only tells the program, which puts things in order
  // and has the uPD7508 cut the power.
  void move_switch(bool held) {
    const bool moved = held && !switch_held_;
    switch_held_ = held;
    if (moved && on_) {
      sub_.switch_off();
    } else if (moved) {
      start(true);
    }
    polled_ = polled_ || !on_; // nothing else is looked at
  }

  void power_off() {
    on_ = false;
    slave_.run_sound(synth_, clock_, clock_ - frame_cycle_);
    slave_.reset();
  }

  // ---- time ----
  void service() {
    next_service_ = clock_ + kServiceCycles;
    polled_ = sub_.run_to(clock_, keyboard_) || polled_;
    if (clock_ >= next_overflow_) {
      next_overflow_ += kOverflowCycles;
      overflow_ = true;
    }
    uart_.run_to(clock_ / kSerialCycles);
    static_cast<void>(uart_.take_sent()); // nothing is on the RS-232 connector
    if (drives_) {
      drives_->run_to(clock_);
    }
    update_interrupt();
  }

  // ---- interrupts ----
  [[nodiscard]] std::uint8_t waiting() const {
    return static_cast<std::uint8_t>((sub_.interrupt() ? kSubCpuInterrupt : 0) |
                                     (uart_.receive_ready() ? kSerialInterrupt : 0) |
                                     (overflow_ ? kOverflowInterrupt : 0));
  }
  void update_interrupt() { cpu_.FlagI = (waiting() & mask_) != 0; }
  [[nodiscard]] std::uint8_t vector() const {
    const auto let_through = static_cast<std::uint8_t>(waiting() & mask_);
    return let_through == 0 ? std::uint8_t{0xFF} : static_cast<std::uint8_t>(0xF0 | std::countr_zero(let_through) << 1);
  }

  // ---- memory ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    return address < kRomSize && !ram_low_ ? rom_[address] : ram_[address];
  }
  // The RAM under the ROM can't be written while the ROM is there.
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address >= kRomSize || ram_low_) {
      ram_[address] = value;
    }
  }

  // ---- ports: the gate array decodes the lowest four bits ----
  [[nodiscard]] std::uint8_t read_port(std::uint8_t port) {
    switch (port & 0x0F) {
    case 0x0:
      captured_ = static_cast<std::uint16_t>(clock_ / kCounterCycles);
      return static_cast<std::uint8_t>(captured_);
    case 0x1:
      return static_cast<std::uint8_t>(captured_ >> 8);
    case 0x4:
      return waiting();
    case 0x5: {
      constexpr std::uint8_t kSubCpuReady = 0x08; // it always is
      return static_cast<std::uint8_t>(kSubCpuReady | (ram_low_ ? 1 : 0));
    }
    case 0x6:
      return sub_data_;
    case 0xC:
      return uart_.read_data();
    case 0xD:
      return uart_.status();
    case 0xE:
      return slave_.status(clock_);
    case 0xF:
      return slave_.read_data(clock_);
    default:
      return 0xFF;
    }
  }

  void write_port(std::uint8_t port, std::uint8_t value) {
    switch (port & 0x0F) {
    case 0x0:
      ram_low_ = (value & 0x01) != 0;
      break;
    case 0x1:
      write_command(value);
      break;
    case 0x4:
      mask_ = value;
      break;
    case 0x6:
      sub_data_ = value;
      break;
    case 0xC:
      uart_.write_data(value);
      break;
    case 0xD:
      uart_.write_control(value);
      break;
    case 0xE:
    case 0xF:
      slave_.run_sound(synth_, clock_, clock_ - frame_cycle_);
      if ((port & 1) != 0) {
        slave_.write_command(value, clock_);
      } else {
        slave_.write_data(value, clock_);
      }
      break;
    default:
      break;
    }
    update_interrupt();
  }

  void write_command(std::uint8_t value) {
    constexpr std::uint8_t kExchange = 0x02;
    constexpr std::uint8_t kClearOverflow = 0x04;
    if ((value & kExchange) != 0) {
      sub_data_ = sub_.exchange(sub_data_);
      if (sub_.take_power_off()) {
        power_off();
      }
    }
    if ((value & kClearOverflow) != 0) {
      overflow_ = false;
    }
  }

  // ---- the display ----
  void draw() {
    std::fill(pixels_.begin(), pixels_.end(), kGlass);
    if (on_) {
      constexpr int kBlinkCycles = 32 * kFrameCycles;
      slave_.draw(pixels_.data() + kMargin * kWidth + kMargin, kWidth, kDark, clock_ / kBlinkCycles % 2 != 0);
    }
  }

  // ---- services ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"px8"}; }

  // What the battery keeps. A machine that has it starts as with its power switch, with its programs and RAM disk as
  // they were. The clock itself starts at the settings' date.
  [[nodiscard]] std::string save_ram_name() const override { return save_name_; }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override { return ram_; }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    if (data.size() != ram_.size()) {
      power_on();
      return;
    }
    std::copy(data.begin(), data.end(), ram_.begin());
    start(true);
  }

  static constexpr int kOverflowCycles = 0x10000 * kCounterCycles;

  std::string clock_start_;
  std::string save_name_;
  Cpu cpu_;
  MatrixKeyboard keyboard_;
  ParallelPrinter printer_;
  devices::I8251 uart_;
  EpsonSubCpu sub_;
  px8::Slave slave_;
  std::unique_ptr<EpsonDrives> drives_;
  std::optional<DiskLight> light_;
  std::array<ImageSlot, 2> capsules_;
  SlotBay bay_;

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> ram_ = std::vector<std::uint8_t>(0x10000, 0);
  std::vector<std::uint32_t> pixels_;

  std::size_t power_switch_ = 0;
  bool switch_held_ = false;
  bool on_ = true;
  bool ram_low_ = false;       // RAM at 0000-7FFF, and not the ROM
  std::uint8_t mask_ = 0;      // port 4
  bool overflow_ = false;      // the free-running counter came round
  std::uint16_t captured_ = 0; // the counter when port 0 was read
  std::uint8_t sub_data_ = 0;  // port 6
  std::int64_t next_overflow_ = 0;
  std::int64_t next_service_ = 0;

  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain slave_domain_{"Slave RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->peek(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->peek(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->poke(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) {
  return machine_->read_port(static_cast<std::uint8_t>(port & 0xFF));
}
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  machine_->debug_.port_write(port, value);
  machine_->write_port(static_cast<std::uint8_t>(port & 0xFF), value);
}
std::uint8_t Link::FetchDB() { return machine_->vector(); }

class PX8Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return {
        {"px8", "Epson PX-8", "The CP/M laptop with its ROM capsules.", {{"model", std::string("PX8")}}},
        {"px8-tf20",
         "Epson PX-8 with a TF-20",
         "Two floppy drives on the serial line, as D: and E:.",
         {{"model", std::string("PX8")}, {"drives", std::string("tf20")}}},
    };
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "px8",
        "",
        "Epson PX-8",
        "Epson PX-8 (Geneva)",
        "Vitrine contributors",
        "Epson's CP/M laptop, with an 80-column display. Programs come in ROM capsules, which appear as drives B: and "
        "C:, and files are kept in battery-backed memory. Disks in the TF-20 drive unit are D: and E:.",
        "Epson",
        1984};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] emu::LcdDots lcd_dots(std::string_view /*model*/) const override { return emu::LcdDots::Light; }
  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"PX8", "Z80 (CMOS), 2.4576 MHz; HD6303; uPD7508", "480x64 LCD, 80x8 characters", "one-bit loudspeaker", "64K",
         "ROM capsules, 5.25\" disk (TF-20)"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The machine.", "PX8", {{"PX8", "Epson PX-8 (1984)"}});
      std::vector<SettingOption> systems;
      for (const auto& rom : kSystems) {
        systems.push_back({rom.id, rom.label});
      }
      schema.add_enum("rom", "System ROM", "The version of CP/M and the built-in programs.", kSystems[0].id,
                      std::move(systems));
      std::vector<SettingOption> countries;
      for (const auto& country : kCountries) {
        countries.push_back({country.id, country.label});
      }
      schema.add_enum(
          "country", "Country",
          "The switches that choose the characters and what the keys give. The keyboard on the screen shows the "
          "American one's.",
          kCountries[0].id, std::move(countries));
      schema.add_enum("drives", "Disk drives", "What is on the serial line.", "none",
                      {{"none", "None"}, {"tf20", "TF-20 (two 5.25\" drives, D: and E:)"}});
      schema.add_string("clock", "Clock start",
                        "The date and time the clock starts at, as YYYY-MM-DD HH:MM:SS (1980 to 2079). It counts "
                        "emulated time from there, never the computer's, so a run repeats.",
                        "1984-06-01 09:00:00");
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The loudspeaker.", 50, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const auto& rom : kSystems) {
        const std::string label = std::string("PX-8, ") + rom.label;
        list.push_back({rom.firmware, "The ROM of the " + label, false, {{rom.sha1, kRomSize, label}}});
      }
      list.push_back({"px8.font",
                      "The PX-8's characters, from its second processor",
                      false,
                      {{kFontSha1, kFontSize, "PX-8 characters"}}});
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = MatrixKeyboard::bindings(epson_keyboard_rows(false));
    bindings["On/Off"] = "Home";
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<PX8>(params); }
};

} // namespace

const emu::CoreFactory& px8_factory() {
  static const PX8Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
