// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Nathan Woods, R. Belmont
// Derived from: MAME @ db241df3f0 src/mame/apple/apple3.cpp and apple3_m.cpp (BSD-3-Clause)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

// The Apple III of 1980 and the III Plus of 1983: a 6502 whose memory is in banks of 32K, a picture with characters in
// RAM, a Disk II controller on the board, a clock chip, and an operating system, SOS, that is loaded from a disk. The
// 4K ROM only tests the machine and loads the disk's first block.
//
// Time is counted in cells of the 1 MHz clock, 65 a line: fourteen of the 14.318 MHz crystal's clocks each, the last
// one sixteen. The 6502 has two cycles a cell, and one while the picture is read, the memory refreshed or a device used.
// See docs/apple3.md.

#include "cores/apple3/apple3.h"

#include "cores/apple3/disk_drives.h"
#include "cores/apple3/game_port.h"
#include "cores/apple3/keyboard.h"
#include "cores/apple3/memory.h"
#include "cores/apple3/video.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/m6502_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/m6502/m6502.h"
#include "devices/io/mos6551/mos6551.h"
#include "devices/io/via6522/via6522.h"
#include "devices/rtc/mm58167/mm58167.h"
#include "devices/sound/beeper/one_bit_beeper.h"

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
using apple3::Memory;
using apple3::Video;

constexpr int kLineCells = 65;
constexpr int kLines = 262;
constexpr int kFrameCells = kLineCells * kLines;
constexpr int kLineClocks = 912; // of the crystal
constexpr unsigned kCellClocks = 14;
constexpr unsigned kLongCellClocks = 16;
constexpr double kExactClockHz = 157'500'000.0 / 11 * kLineCells / kLineClocks;
// A line lasts 912 / (157.5 / 11) microseconds, which is 20064 / 315: the clock chip counts them.
constexpr int kLineTime = kLineClocks * 11 * 2;
constexpr int kMicrosecond = 315;
constexpr int kClockHz = 1'020'484;
// The memory is refreshed in nine cells of each line, after the picture's forty.
constexpr int kRefreshStart = Video::kColumns;
constexpr int kRefreshEnd = kRefreshStart + 9;

// The bell at C040: a 1 kHz tone for a tenth of a second.
constexpr int kBellHalfPeriod = kClockHz / 2000;
constexpr int kBellHalves = 200;
constexpr int kSpeakerVolume = 50;
constexpr int kConverterStep = 85; // sixty-three of them are the speaker's own swing

constexpr std::int64_t kFlashCells = 1 << 18; // about a quarter of a second
constexpr int kKeyPulse = 64; // cells that the encoder's strobe lasts

// Port A of the second VIA reads two lines beside the bank it gives; port B has the 6-bit converter.
constexpr std::uint8_t kNoInterrupt = 0x80;
constexpr std::uint8_t kNoPicture = 0x40;
constexpr std::uint8_t kConverterBits = 0x3F;

constexpr const char* kPlusModel = "apple3plus";

class Apple3;

struct Link {
  Apple3& machine;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
};
using Cpu = devices::M6502<Link>;

class Apple3 final : public MachineBase, private OnScreenKeyboard, private Printer {
  friend struct Link;

public:
  explicit Apple3(const CoreCreateParams& params)
      : MachineBase("Apple III", kClockHz, kFrameCells), plus_(params.sync_settings.get_string("model") == kPlusModel),
        clock_start_(params.sync_settings.get_string("rtc_start")),
        clock_fitted_(params.sync_settings.get_bool("clock")),
        memory_(static_cast<std::size_t>(std::stoi(params.sync_settings.get_string("ram"))) * 1024),
        cpu_(link_, devices::M6502Variant::Nmos6502), keyboard_(controller_, plus_), game_port_(controller_),
        drives_(static_cast<unsigned>(std::stoi(params.sync_settings.get_string("drives")))),
        printer_fitted_(params.sync_settings.get_bool("printer")),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { memory_.poke(address, value); }) {
    load_roms(params);
    synth_.set_rates(kExactClockHz, kAudioSampleRate);
    speaker_.set_volume(kSpeakerVolume);
    if (!start_clock()) {
      throw std::runtime_error("The clock's start must be a date and time, such as 1984-01-24 10:00:00.");
    }
    add_power_buttons();
    drives_.attach(bay_);
    for (auto* via : {&environment_via_, &bank_via_}) {
      via->set_shift_register(true);
      via->set_external_shift_clock(true);
    }

    ram_domain_.rebind(memory_.ram());
    rom_domain_.rebind(memory_.rom());
    font_domain_.rebind(video_.font());
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
    add_domain(font_domain_);
    offer<MediaBay>(bay_);
    offer<DriveActivity>(drives_);
    offer<DiskInfo>(drives_);
    offer<DriveLight>(drives_);
    offer<OnScreenKeyboard>(*this);
    if (printer_fitted_) {
      printed_.reserve(devices::Mos6551::kSentRoom);
      offer<Printer>(*this);
    }
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
    video_.render();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    printed_.clear();
    begin_frame(input);
    read_keyboard(input);
    game_port_.sample(input);
    while (frame_cycle_ < kFrameCells) {
      run_cell();
    }
    if (printer_fitted_) {
      for (const std::uint8_t character : serial_.sent) {
        if (printed_.size() < printed_.capacity()) {
          printed_.push_back(character);
        }
      }
    }
    serial_.sent.clear();
    if (flags.render_video) {
      video_.render();
    }
    return end_frame(flags);
  }

  [[nodiscard]] Rational refresh_rate() const override { return {157'500'000, 11 * kLineClocks * kLines}; }
  [[nodiscard]] VideoView video() const override { return video_.view(); }

  void put_settings(const SettingsValues& settings) override { video_.set_monitor(settings.get_string("monitor")); }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("apple3", 1, [&] {
      memory_.sync_state(archive);
      cpu_.sync_state(archive);
      environment_via_.sync_state(archive);
      bank_via_.sync_state(archive);
      serial_.sync_state(archive);
      rtc_.sync_state(archive);
      video_.sync_state(archive);
      keyboard_.sync_state(archive);
      game_port_.sync_state(archive);
      drives_.sync_state(archive);
      speaker_.sync_state(archive);
      archive.sync("rtc_time", rtc_time_);
      archive.sync("held", held_);
      archive.sync("reset_key_held", reset_key_held_);
      archive.sync("interrupt_key", interrupt_key_);
      archive.sync("key_pulse", key_pulse_);
      archive.sync("speaker_level", speaker_level_);
      archive.sync("bell_halves", bell_halves_);
      archive.sync("bell_cells", bell_cells_);
      archive.sync("converter", converter_);
      if (archive.is_reading()) {
        video_.render();
      }
    });
  }

private:
  // ---- what is fitted ----
  void load_roms(const CoreCreateParams& params) {
    const auto rom = params.firmware ? params.firmware("apple3.rom") : std::nullopt;
    if (!rom || rom->size() != Memory::kRomSize) {
      throw std::runtime_error("The Apple III needs its ROM (apple3.rom): see the firmware manager.");
    }
    std::copy(rom->begin(), rom->end(), memory_.rom().begin());
    const auto sequencer = params.firmware ? params.firmware("apple3.sequencer") : std::nullopt;
    if (sequencer && sequencer->size() == apple3::DiskDrives::kSequencerSize) {
      drives_.set_sequencer(std::span<const std::uint8_t, apple3::DiskDrives::kSequencerSize>(
          sequencer->data(), apple3::DiskDrives::kSequencerSize));
    } else if (params.message) {
      params.message("The Disk II sequencer PROM is missing. Disk timing is approximate.");
    }
  }

  // ---- power and reset ----
  bool start_clock() {
    rtc_ = {};
    rtc_time_ = 0;
    if (!rtc_.start(clock_start_)) {
      return false;
    }
    // The chip has no year. SOS keeps its last two digits in the last two bytes of the chip's memory, which has a
    // battery: four of their bits in each, and the others set, which match anything when the chip compares.
    constexpr int kOthers = 0xCC;
    constexpr int kYearLow = 0x0E;
    constexpr int kYearHigh = 0x0F;
    const int year = (clock_start_[2] - '0') << 4 | (clock_start_[3] - '0');
    rtc_.write(kYearLow, static_cast<std::uint8_t>(year | kOthers));
    rtc_.write(kYearHigh, static_cast<std::uint8_t>(year >> 2 | kOthers));
    return true;
  }
  void power_on() override {
    memory_.power_on();
    video_.power_on();
    keyboard_.power_on();
    static_cast<void>(start_clock());
    speaker_level_ = false;
    cpu_.power_on();
    reset_devices();
  }
  void reset_line() override {
    cpu_.reset_now();
    reset_devices();
  }
  void reset_devices() {
    environment_via_.reset();
    bank_via_.reset();
    environment_via_.a.c1 = environment_via_.a.old_c1 = 1; // no card pulls its interrupt line
    serial_.reset();
    serial_.set_dcd(!printer_fitted_); // low when something answers
    serial_.set_dsr(!printer_fitted_);
    serial_.sent.clear();
    drives_.reset();
    game_port_.reset();
    held_ = false;
    interrupt_key_ = false;
    key_pulse_ = 0;
    bell_halves_ = 0;
    bell_cells_ = 0;
    update_registers();
  }

  // RESET alone is an interrupt and with CONTROL a reset, when the environment register lets it through.
  void read_keyboard(const InputFrame& input) {
    if (keyboard_.sample(input)) {
      key_pulse_ = kKeyPulse;
    }
    const bool down = keyboard_.reset_down();
    if (down && !reset_key_held_ && (memory_.environment() & apple3::kResetEnabled) != 0) {
      if (keyboard_.control_down()) {
        reset_line();
      } else {
        interrupt_key_ = true;
      }
    }
    if (!down) {
      interrupt_key_ = false;
    }
    reset_key_held_ = down;
  }

  // ---- the clock ----
  void run_cell() {
    const int line = frame_cycle_ / kLineCells;
    const int column = frame_cycle_ % kLineCells;
    const bool blank = line >= Video::kLines;
    const bool picture = !blank && column < Video::kColumns;
    if (frame_cycle_ == 0) {
      video_.end_blank(memory_.system());
    }

    drive_via_pins(blank, picture);
    static_cast<void>(environment_via_.phi2_leading());
    static_cast<void>(bank_via_.phi2_leading());
    cpu_.set_irq(interrupt());
    cpu_.set_nmi(interrupt_key_);

    const std::uint8_t environment = memory_.environment();
    const bool picture_on = (environment & apple3::kVideoEnabled) != 0;
    if (picture) {
      video_.cell(line, column, memory_.ram(), picture_on, memory_.emulating(), (clock_ / kFlashCells) % 2 != 0);
    }
    drives_.tick(column == kLineCells - 1 ? kLongCellClocks : kCellClocks);
    const bool refresh = column >= kRefreshStart && column < kRefreshEnd;
    run_cpu((environment & apple3::kSlowClock) == 0 && !(picture && picture_on) && !refresh);

    drive_via_pins(blank, picture);
    static_cast<void>(environment_via_.phi2_trailing());
    static_cast<void>(bank_via_.phi2_trailing());

    if (column == kLineCells - 1) {
      rtc_time_ += kLineTime;
      rtc_.advance(rtc_time_ / kMicrosecond);
      rtc_time_ %= kMicrosecond;
    }
    game_port_.tick();
    if (key_pulse_ > 0) {
      --key_pulse_;
    }
    ring_bell();
    advance_clock(1);
  }

  // The 6502's part of a cell. A device takes a whole one: an access that would begin in the middle waits for the next.
  void run_cpu(bool fast) {
    if (held_) {
      held_ = false;
      cpu_.access();
      return;
    }
    const auto uses_device = [this] {
      return memory_.device_at(cpu_.address(), cpu_.sync()) != Memory::Device::kNone;
    };
    debug_.decode();
    const bool whole = !fast || uses_device();
    cpu_.access();
    if (whole) {
      return;
    }
    debug_.decode();
    if (uses_device()) {
      held_ = true;
    } else {
      cpu_.access();
    }
  }

  void ring_bell() {
    if (bell_halves_ == 0 || --bell_cells_ > 0) {
      return;
    }
    bell_cells_ = kBellHalfPeriod;
    --bell_halves_;
    move_speaker();
  }

  // ---- the VIAs ----
  static std::uint8_t port_pins(const devices::Via6522::Port& port) {
    return static_cast<std::uint8_t>((port.or_ & port.ddr) | ~port.ddr);
  }

  [[nodiscard]] bool interrupt() const { return environment_via_.irq() || bank_via_.irq(); }

  void drive_via_pins(bool blank, bool picture) {
    environment_via_.a.p = port_pins(environment_via_.a);
    environment_via_.b.p = port_pins(environment_via_.b);
    environment_via_.a.c1 = 1; // no card asks for an interrupt
    bank_via_.a.p = port_pins(bank_via_.a);
    bank_via_.b.p = port_pins(bank_via_.b);
    if (interrupt()) {
      bank_via_.a.p &= static_cast<std::uint8_t>(~kNoInterrupt);
    }
    if (picture) {
      bank_via_.b.p &= static_cast<std::uint8_t>(~kNoPicture);
    }
    bank_via_.a.c1 = clock_fitted_ && rtc_.interrupt() ? 1 : 0;
    bank_via_.a.c2 = key_pulse_ > 0 ? 1 : 0;
    bank_via_.b.c1 = blank ? 1 : 0;
    bank_via_.b.c2 = blank ? 1 : 0;
  }

  void update_registers() {
    memory_.set_registers(port_pins(environment_via_.a), port_pins(environment_via_.b), port_pins(bank_via_.a));
    const int level = (port_pins(bank_via_.b) & kConverterBits) * kConverterStep;
    if (level != converter_) {
      synth_.add_delta(sound_time(), level - converter_, level - converter_);
      converter_ = level;
    }
  }

  // ---- the bus ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    switch (memory_.device_at(address, true)) {
    case Memory::Device::kVia0:
      return environment_via_.peek(address & 0xF);
    case Memory::Device::kVia1:
      return bank_via_.peek(address & 0xF);
    case Memory::Device::kIo:
    case Memory::Device::kSlots:
      return 0xFF; // looking at the devices would change them
    default:
      return memory_.peek(address);
    }
  }

  std::uint8_t read(std::uint16_t address) {
    const bool opcode = cpu_.sync();
    switch (memory_.device_at(address, opcode)) {
    case Memory::Device::kIo:
      return read_io(address & 0xFF);
    case Memory::Device::kSlots:
      return 0xFF; // no cards
    case Memory::Device::kVia0:
      return environment_via_.read(address & 0xF);
    case Memory::Device::kVia1:
      return bank_via_.read(address & 0xF);
    default:
      debug_.ram_access(address, false);
      return memory_.read(address, opcode);
    }
  }

  void write(std::uint16_t address, std::uint8_t value) {
    switch (memory_.device_at(address, false)) {
    case Memory::Device::kIo:
      debug_.port_write(address, value);
      write_io(address & 0xFF, value);
      return;
    case Memory::Device::kSlots:
      return;
    case Memory::Device::kVia0:
      debug_.port_write(address, value);
      environment_via_.write(address & 0xF, value);
      update_registers();
      return;
    case Memory::Device::kVia1:
      debug_.port_write(address, value);
      bank_via_.write(address & 0xF, value);
      update_registers();
      return;
    default:
      debug_.ram_access(address, true);
      memory_.write(address, value);
      return;
    }
  }

  std::uint8_t read_io(unsigned port) {
    constexpr std::uint8_t kNothing = 0xFF;
    constexpr std::uint8_t kBusy = 0x80;
    switch (port >> 4) {
    case 0x0:
      polled_ = true;
      return port < 0x8 ? keyboard_.data() : keyboard_.modifiers();
    case 0x6:
      switch (port & 7) {
      case 0:
      case 1:
      case 2:
      case 3:
        polled_ = true;
        return game_port_.button(port & 3);
      case 6:
        polled_ = true;
        return game_port_.busy() ? kBusy : 0;
      default:
        return kNothing; // no card asks for an interrupt
      }
    case 0x7:
      return clock_fitted_ ? rtc_.read(port_pins(environment_via_.b)) : kNothing;
    case 0xD:
      touch(port);
      return port < 0xD8 ? 0 : kNothing;
    case 0xE:
      touch(port);
      return drives_.access(port & 0xF);
    case 0xF:
      return port < 0xF4 ? serial_.read(static_cast<int>(port & 3)) : kNothing;
    default:
      touch(port);
      return kNothing;
    }
  }

  void write_io(unsigned port, std::uint8_t value) {
    switch (port >> 4) {
    case 0x7:
      if (clock_fitted_) {
        rtc_.write(port_pins(environment_via_.b), value);
      }
      return;
    case 0xE:
      static_cast<void>(drives_.access(port & 0xF, true, value));
      return;
    case 0xF:
      if (port < 0xF4) {
        serial_.write(static_cast<int>(port & 3), value);
      }
      return;
    default:
      touch(port);
      return;
    }
  }

  // The addresses that do something whether they are read or written.
  void touch(unsigned port) {
    const bool on = port % 2 != 0;
    switch (port >> 4) {
    case 0x1:
      keyboard_.clear_strobe();
      return;
    case 0x3:
      move_speaker();
      return;
    case 0x4:
      if (port < 0x4E) {
        bell_halves_ = kBellHalves;
        bell_cells_ = kBellHalfPeriod;
      }
      return;
    case 0x5:
      if (port < 0x58) {
        video_.set_switch(static_cast<int>(port & 7) / 2, on);
      } else {
        game_port_.control(port & 0xF);
      }
      return;
    case 0xD:
      if (port < 0xD8) {
        drives_.choose(port & 7);
      } else if (port < 0xDA) {
        video_.set_smooth_scroll(on);
      } else if (port < 0xDC) {
        video_.set_font_loading(on);
      }
      return;
    case 0xE:
      if (port < 0xE6) {
        video_.set_scroll_bit(static_cast<int>(port & 7) / 2, on);
      }
      return;
    default:
      return;
    }
  }

  void move_speaker() {
    speaker_level_ = !speaker_level_;
    speaker_.set_level(synth_, sound_time(), speaker_level_);
  }

  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {plus_ ? "apple3plus" : "apple3"}; }

  bool plus_;
  std::string clock_start_;
  bool clock_fitted_;
  bool printer_fitted_;
  Memory memory_;
  Link link_{*this};
  Cpu cpu_;
  devices::Via6522 environment_via_; // FFD0: the environment register and the zero page's
  devices::Via6522 bank_via_;        // FFE0: the bank, the sound converter and most interrupts
  devices::Mos6551 serial_{0x00};    // C0F0
  devices::Mm58167 rtc_;
  Video video_;
  apple3::Keyboard keyboard_;
  apple3::GamePort game_port_;
  apple3::DiskDrives drives_;
  SlotBay bay_;
  devices::OneBitBeeper speaker_{"speaker"};

  int rtc_time_ = 0;            // what is over of a microsecond, for the clock chip
  bool held_ = false;           // the 6502 waits for a whole cell to use a device in
  bool reset_key_held_ = false;
  bool interrupt_key_ = false;  // RESET holds the NMI line
  int key_pulse_ = 0;           // cells left of the encoder's strobe
  bool speaker_level_ = false;
  int bell_halves_ = 0;
  int bell_cells_ = 0;
  int converter_ = 0;
  std::vector<std::uint8_t> printed_;

  M6502Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
  ByteSpanDomain font_domain_{"Character RAM", std::span<std::uint8_t>{}};
};

std::uint8_t Link::read(std::uint16_t address) { return machine.read(address); }
void Link::write(std::uint16_t address, std::uint8_t value) { machine.write(address, value); }

class Apple3Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    auto presets = model_presets(sync_schema(), "model", "");
    presets.push_back({"apple3-1980",
                       "Apple III as first sold (128K)",
                       "128K, the built-in drive alone, and no clock: Apple left its chip out of the first ones.",
                       {{"model", std::string("apple3")},
                        {"ram", std::string("128")},
                        {"drives", std::string("1")},
                        {"clock", false}}});
    return presets;
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"apple3",
                                "",
                                "Apple III",
                                "Apple III",
                                "Vitrine contributors",
                                "Apple's business machine: 80 columns, sixteen colours, characters in RAM, up to 512K in "
                                "banks, and SOS, an operating system with drivers for everything. It can be an Apple II "
                                "too.",
                                "Apple",
                                1980};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"apple3", "MOS 6502, 2 MHz", "discrete logic, 80 columns, 560x192, 16 colours", "1-bit speaker and 6-bit DAC",
         "128K to 512K", "5.25\" disk"},
        {"apple3plus", "MOS 6502, 2 MHz", "discrete logic, 80 columns, 560x192, 16 colours",
         "1-bit speaker and 6-bit DAC", "256K to 512K", "5.25\" disk"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model",
                      "The III Plus of 1983 has a better main board, the clock in every one, and an Apple IIe's keys.",
                      "apple3", {{"apple3", "Apple III"}, {kPlusModel, "Apple III Plus"}});
      schema.add_enum("ram", "Memory",
                      "The first machines had 128K; 256K was soon the usual size, and On Three sold a board for 512K.",
                      "256", {{"128", "128K"}, {"256", "256K"}, {"512", "512K"}});
      schema.add_enum("drives", "Disk drives", "One is built in; up to three more stand beside it.", "2",
                      {{"1", "One"}, {"2", "Two"}, {"3", "Three"}, {"4", "Four"}});
      schema.add_bool("clock", "Clock chip",
                      "Apple left it out of most Apple IIIs, as few worked, and sold it later. SOS uses it when it is "
                      "there.",
                      true);
      schema.add_bool("printer", "Printer", "A serial printer on the 6551 ACIA. What it prints is kept in a file.",
                      true);
      schema.add_string("rtc_start", "Clock start", "The date and time when the power comes on (YYYY-MM-DD HH:MM:SS).",
                        "1984-01-24 10:00:00");
      return schema;
    }();
    return kSync;
  }
  [[nodiscard]] std::vector<std::string> per_model_sync_keys() const override { return {"ram"}; }
  [[nodiscard]] std::vector<std::string> check(const SettingsValues& sync) const override {
    if (!devices::Mm58167().start(sync.get_string("rtc_start"))) {
      return {"The clock's start must be a date and time, such as 1984-01-24 10:00:00."};
    }
    return {};
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_enum("monitor", "Monitor",
                      "A colour monitor, or one with a single phosphor, which shows the colours as sixteen shades. "
                      "Apple's own Monitor III was green.",
                      "colour",
                      {{"colour", "Colour"}, {"green", "Green"}, {"white", "White"}, {"amber", "Amber"}});
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"apple3.rom",
         "Apple III ROM",
         true,
         {{"579ee4cd2b208d62915a0aa482ddc2744ff5e967", 4096, "apple3.rom"},
          {"8043f914ebdcdab9838dbb78f8a2ee3867d210d2", 4096, "apple3.rom"}}},
        {"apple3.sequencer",
         "Disk II sequencer PROM (341-0028)",
         false,
         {{"e5c38009b679757b410809bc09a85008ab83212b", 256, "341-0028-a.rom"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = apple3::Keyboard::bindings();
    apple3::GamePort::add_bindings(bindings);
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Apple3>(params);
  }
};

} // namespace

const emu::CoreFactory& apple3_factory() {
  static const Apple3Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
