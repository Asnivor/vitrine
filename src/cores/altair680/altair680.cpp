// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Miodrag Milanovic, Robbbert
// Derived from: MAME @ db241df3f0 src/mame/mits/mits680b.cpp (the memory map and the processor's clock)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// MITS' Altair 680b of 1975, the Altair's small sister with a 6800 at 500 kHz: a PROM of 256 bytes that talks to a
// terminal through a 6850, and RAM.
//
//   0000-7FFF  RAM, 1K on the board and more on cards
//   F000-F001  6850; F002 the straps that say what kind of terminal there is
//   FF00-FFFF  the monitor
// See docs/altair680.md.

#include "cores/altair680/altair680.h"

#include "cores/altair/acia_port.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/h19_console.h"
#include "cores/shared/m6800_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/m6801/m6801.h"

#include <algorithm>
#include <charconv>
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

// The machine's clock is the terminal's crystal, of which the processor's 500 kHz is 125 parts in 3072.
constexpr int kClockHz = devices::H19Terminal::kClockHz;
constexpr int kCpuHz = 500'000; // a quarter of a 2 MHz crystal
constexpr int kClockParts = 3072;
constexpr int kCpuParts = 125;
static_assert(static_cast<std::int64_t>(kCpuHz) * kClockParts == static_cast<std::int64_t>(kClockHz) * kCpuParts);
constexpr int kTerminalClocks = 96;      // how often the terminal catches up
constexpr int kTerminalFirstFrames = 40; // it is switched on first, and has cleared its screen by then

constexpr std::size_t kKilobyte = 1024;
constexpr std::uint16_t kAcia = 0xF000;
constexpr std::uint16_t kStraps = 0xF002;
constexpr std::uint16_t kRom = 0xFF00;
constexpr std::size_t kRomSize = 0x100;

// Motorola's S-records, as the monitor's L takes them from a tape: where each run of bytes goes.
struct Record {
  std::uint16_t address = 0;
  std::vector<std::uint8_t> bytes;
};
std::vector<Record> read_records(std::span<const std::uint8_t> image) {
  const std::string_view text(reinterpret_cast<const char*>(image.data()), image.size());
  std::vector<Record> records;
  const auto byte_at = [&](std::size_t at) -> std::optional<int> {
    int value = 0;
    if (at + 2 > text.size() ||
        std::from_chars(text.data() + at, text.data() + at + 2, value, 16).ptr != text.data() + at + 2) {
      return std::nullopt;
    }
    return value;
  };
  for (std::size_t at = text.find("S1"); at != std::string_view::npos; at = text.find("S1", at + 2)) {
    const auto count = byte_at(at + 2);
    const auto high = byte_at(at + 4);
    const auto low = byte_at(at + 6);
    if (!count || !high || !low || *count < 3) {
      throw std::runtime_error("This isn't a tape of S-records.");
    }
    Record record{static_cast<std::uint16_t>(*high << 8 | *low), {}};
    int sum = *count + *high + *low;
    for (int index = 0; index < *count - 3; ++index) {
      const auto value = byte_at(at + 8 + static_cast<std::size_t>(index) * 2);
      if (!value) {
        throw std::runtime_error("An S-record ends too early.");
      }
      record.bytes.push_back(static_cast<std::uint8_t>(*value));
      sum += *value;
    }
    const auto check = byte_at(at + 8 + static_cast<std::size_t>(*count - 3) * 2);
    if (!check || ((sum + *check) & 0xFF) != 0xFF) {
      throw std::runtime_error("An S-record's checksum is wrong.");
    }
    records.push_back(std::move(record));
  }
  if (records.empty()) {
    throw std::runtime_error("This isn't a tape of S-records.");
  }
  return records;
}

class Altair680 final : public MachineBase, private OnScreenKeyboard {
  using Cpu = devices::M6800<Altair680>;
  friend Cpu;

public:
  explicit Altair680(const CoreCreateParams& params)
      : MachineBase("Altair 680b", kClockHz, H19Console::frame_clocks(params.sync_settings)),
        rom_(required_firmware(params, "altair680.monitor", kRomSize)), cpu_(*this), console_(controller_, params),
        acia_(std::stoi(params.sync_settings.get_string("baud"))),
        program_slot_(
            {"program", "Program (straight into memory)", {"s19"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) { static_cast<void>(read_records(image)); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              set_program(image, restored);
            }),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    ram_.resize(static_cast<std::size_t>(std::stoi(params.sync_settings.get_string("ram"))) * kKilobyte);
    bay_.attach(program_slot_);
    add_power_buttons();

    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(terminal_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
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
      cpu_clock_ += start_wait_ > 0 || reset_held_ ? 1 : cpu_.step();
      advance_clock(static_cast<int>(cpu_clock_ * kClockParts / kCpuParts - clock_));
      if (clock_ >= next_terminal_) {
        next_terminal_ += kTerminalClocks;
        console_.run_to(clock_, synth_, sound_time());
        acia_.run_to(clock_, &console_.terminal());
      }
    }
    console_.draw();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return console_.video(); }

  void put_settings(const SettingsValues& settings) override { console_.put_settings(settings); }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("altair680", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("cpu_clock", cpu_clock_);
      archive.sync("next_terminal", next_terminal_);
      archive.sync("start_wait", start_wait_);
      cpu_.sync_state(archive);
      console_.sync_state(archive);
      acia_.sync_state(archive);
      program_slot_.sync_state(archive);
    });
  }

private:
  // ---- power and reset ----
  void power_on() override {
    std::ranges::fill(ram_, std::uint8_t{0});
    load_program();
    console_.terminal().power_on();
    console_.keyboard().set_caps_lock(true); // the monitor and BASIC know only capitals
    acia_.power_on();
    cpu_.power_on();
    start_wait_ = kTerminalFirstFrames;
    reset_line();
  }
  void reset_line() override { cpu_.reset(); }

  // ---- a tape's bytes put where the monitor's L would put them ----
  void set_program(std::span<const std::uint8_t> image, bool restored) {
    program_.assign(image.begin(), image.end());
    if (!restored) {
      load_program();
      reset_line();
    }
  }
  void load_program() {
    if (program_.empty()) {
      return;
    }
    for (const Record& record : read_records(program_)) {
      for (std::size_t index = 0; index < record.bytes.size(); ++index) {
        poke(static_cast<std::uint16_t>(record.address + index), record.bytes[index]);
      }
    }
  }

  // ---- the processor's bus ----
  [[nodiscard]] static bool is_acia(std::uint16_t address) { return (address & 0xFFFE) == kAcia; }

  [[nodiscard]] std::uint8_t read(std::uint16_t address) {
    if (is_acia(address)) {
      return acia_.read(address & 1);
    }
    if (!cpu_.opcode_fetch()) {
      debug_.ram_access(address, false);
    }
    return peek(address);
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (is_acia(address)) {
      debug_.port_write(address, value);
      acia_.write(address & 1, value);
      return;
    }
    debug_.ram_access(address, true);
    poke(address, value);
  }
  void instruction_start(std::uint16_t address) { debug_.instruction(address); }
  void interrupt_taken(std::uint16_t) { debug_.interrupt(); }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < ram_.size()) {
      return ram_[address];
    }
    if (address >= kRom) {
      return rom_[address - kRom];
    }
    return address == kStraps ? std::uint8_t{0} : std::uint8_t{0xFF}; // a terminal, and two stop bits not asked for
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address < ram_.size()) {
      ram_[address] = value;
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return console_.keyboard().layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"altair"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override { return console_.keyboard().lit(); }

  std::vector<std::uint8_t> rom_;
  Cpu cpu_;
  H19Console console_;
  altair::AciaPort acia_;
  SlotBay bay_;
  ImageSlot program_slot_;

  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> program_;
  std::int64_t cpu_clock_ = 0;
  std::int64_t next_terminal_ = 0;
  int start_wait_ = 0;

  M6800Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain terminal_domain_{"Terminal RAM", console_.terminal().memory()};
};

class Altair680Factory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"altair680",
                                "",
                                "Altair 680b",
                                "Altair 680b",
                                "Miodrag Milanovic, Robbbert, Vitrine contributors",
                                "MITS' small Altair with a 6800: a monitor of 256 bytes, a terminal, and Altair "
                                "680 BASIC from a tape.",
                                "MITS",
                                1975};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Motorola 6800, 0.5 MHz", "a serial terminal (Heath H19), 80x24 characters", "the terminal's beeper",
         "1K to 32K", "programs from tape (S-records)"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("ram", "Memory", "1K on the board; BASIC wants 8K at least, on cards.", "16",
                      {{"1", "1K"}, {"8", "8K"}, {"16", "16K"}, {"32", "32K"}});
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
      list.push_back({"altair680.monitor",
                      "Altair 680b: PROM monitor",
                      true,
                      {{"257d3eb1343b8611dc05455aeed33615d581f29c", kRomSize, "MITS 680b monitor"}}});
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return H19Keyboard::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Altair680>(params);
  }
};

} // namespace

const emu::CoreFactory& altair680_factory() {
  static const Altair680Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
