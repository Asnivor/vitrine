// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/visual/v1050.cpp (BSD-3-Clause, copyright-holders Curt Coder)

// The Visual 1050 of Visual Technology, 1983: a CP/M Plus machine of a terminal maker, with a processor of its own for
// the display. docs/visual1050.md has the details.
//
// The Z80 has 128K, a WD1793 whose requests are NMIs, two 8251s, a clock and an 8214 that puts eight interrupts in
// order. The 6502 of the display (display.h) is reached through a pair of 8255s and nothing else.

#include "cores/v1050/v1050.h"

#include "cores/cpm/cpm_machine.h"
#include "cores/cpm/floppy_board.h"
#include "cores/cpm/mono_screen.h"
#include "cores/v1050/display.h"
#include "cores/v1050/keyboard.h"
#include "devices/io/i8251/i8251.h"
#include "devices/io/msm58321/msm58321.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/floppy/formats/cpm/cpm_disks.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;
using v1050::Display;

constexpr std::int64_t kCpuHz = 4'000'000;
constexpr std::int64_t kFrameCharacters = 100 * 320; // with the ROM's setting of the CRT controller
constexpr std::size_t kRomSize = 0x2000;
constexpr std::size_t kBankSize = 0x10000;

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model", "The machine.", "v1050", {{"v1050", "Visual 1050"}});
    s.add_bool("printer", "Printer",
               "A printer on the parallel port and one on the serial port. What they print is kept in a file.", true);
    s.add_string("clock_start", "Clock start",
                 "The date and time the clock starts at, as YYYY-MM-DD HH:MM:SS. It counts emulated time from there, "
                 "never the computer's, so a run repeats.",
                 "1984-01-01 00:00:00");
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    cpm::add_phosphor_setting(s, "Green");
    s.add_int("bell_volume", "Bell", "The volume of the keyboard's bell.", 50, 0, 100);
    return s;
  }();
  return schema;
}

std::vector<std::uint8_t> required_rom(const CoreCreateParams& params, const std::string& id) {
  auto rom = params.firmware ? params.firmware(id) : std::nullopt;
  if (!rom || rom->size() != kRomSize) {
    throw std::runtime_error("The Visual 1050 needs its ROM \"" + id + "\": see the firmware manager");
  }
  return std::vector<std::uint8_t>(rom->begin(), rom->end());
}

class Visual1050 final : public cpm::CpmMachine<Visual1050> {
  using Base = cpm::CpmMachine<Visual1050>;

public:
  explicit Visual1050(const CoreCreateParams& params)
      : Base("Visual 1050 Controller", static_cast<double>(kCpuHz), {80, 2, 300, 400, 3, 15}),
        rom_(required_rom(params, "v1050.rom")), display_(required_rom(params, "v1050.display"), screen_),
        keyboard_(controller_def_) {
    add_power_buttons();
    add_floppy_slots(2, {"imd", "td0", "dsk", "img", "hfe", "scp", "mfi", "com"});
    add_serial_slot();
    has_printer_ = params.sync_settings.get_bool("printer");
    if (!clock_.start(params.sync_settings.get_string("clock_start"))) {
      throw std::runtime_error("The clock's start isn't a date and time (YYYY-MM-DD HH:MM:SS)");
    }
    handshake_.connect(display_.handshake());
    display_.handshake().connect(handshake_);
    put_settings(params.settings);
    power_on();
  }

  // ---- Core ----
  [[nodiscard]] VideoView video() const override { return screen_.view(); }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{static_cast<std::uint64_t>(Display::kCharacterHz), static_cast<std::uint64_t>(kFrameCharacters)};
  }
  void put_settings(const SettingsValues& settings) override {
    screen_.set_phosphor(settings.get_string("phosphor"));
    bell_.set_volume(static_cast<int>(settings.get_int("bell_volume")));
  }
  void sync_state(StateArchive& ar) override {
    ar.section("v1050", 2, [&] {
      sync_common(ar);
      ar.section("machine", 1, [&] {
        ar.sync("bank", bank_);
        ar.sync("requests", requests_);
        ar.sync("mask", mask_);
        ar.sync("level", level_);
        ar.sync("accepting", accepting_);
        ar.sync("interrupt", interrupt_);
        ar.sync("synchronising", synchronising_);
        ar.sync("keyboard_at", keyboard_at_);
        ar.sync("clock_lines", clock_lines_);
        ar.sync("clock_data", clock_data_);
        ar.sync("strobe", strobe_);
        ar.sync("bell_at", bell_at_);
        ar.sync("bell_end", bell_end_);
        ar.sync("floppy_requests", floppy_requests_);
        ar.sync_array("ram", std::span(ram_));
      });
      handshake_.sync_state(ar);
      display_.sync_state(ar);
      keyboard_.sync_state(ar);
      keyboard_port_.sync_state(ar);
      serial_.sync_state(ar);
      clock_.sync_state(ar);
      board_.sync_state(ar);
      clock_port_.sync_state(ar);
      floppy_.sync_state(ar);
      bell_.sync_state(ar);
      sync_disks(ar);
      if (ar.section_version() >= 2) {
        serial_file_.sync_state(ar);
      } else {
        serial_file_.rewind();
      }
    });
  }

  // ---- the bus ----
  std::uint8_t fetch(std::uint16_t address) { return peek_bus(address); }
  std::uint8_t read(std::uint16_t address) { return peek_bus(address); }
  void write(std::uint16_t address, std::uint8_t value) {
    if (const auto at = place(address); at < ram_.size()) {
      ram_[at] = value;
    }
  }
  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t address) const {
    if (address < kRomSize && (bank_ & kRomOut) == 0) {
      return rom_[address];
    }
    const auto at = place(address);
    return at < ram_.size() ? ram_[at] : 0xFF;
  }
  void poke_bus(std::uint16_t address, std::uint8_t value) { write(address, value); }

  std::uint8_t in(std::uint16_t port) {
    const auto time = now();
    catch_up(time);
    next_sync_ = time;
    const int reg = port & 0xFF;
    switch (reg) {
    case 0x84:
    case 0x85:
    case 0x86:
    case 0x87:
      return handshake_.read(reg);
    case 0x88:
      polled_ = true;
      return keyboard_port_.read_data();
    case 0x89:
      polled_ = true;
      return keyboard_port_.status();
    case 0x8C:
      return serial_.read_data();
    case 0x8D:
      return serial_.status();
    case 0x90:
    case 0x91:
    case 0x92:
    case 0x93:
      return static_cast<std::uint8_t>(board_.read(reg & 3));
    case 0x94:
    case 0x95:
    case 0x96:
    case 0x97:
      return floppy_.read(reg & 3, time);
    case 0x9C:
    case 0x9D:
    case 0x9E:
    case 0x9F:
      return static_cast<std::uint8_t>(clock_port_.read(reg & 3));
    case 0xA0:
      request(kVerticalSync, false);
      return 0xFF;
    case 0xB0:
      request(kDisplay, false);
      return 0xFF;
    case 0xE1:
      return kNoHardDisk;
    default:
      return 0xFF;
    }
  }
  void out(std::uint16_t port, std::uint8_t value) {
    const auto time = now();
    catch_up(time);
    next_sync_ = time;
    const int reg = port & 0xFF;
    switch (reg) {
    case 0x84:
    case 0x85:
    case 0x86:
    case 0x87:
      handshake_.write(reg, value);
      break;
    case 0x88:
      keyboard_port_.write_data(value);
      break;
    case 0x89:
      keyboard_port_.write_control(value);
      break;
    case 0x8C:
      serial_.write_data(value);
      break;
    case 0x8D:
      serial_.write_control(value);
      break;
    case 0x90:
    case 0x91:
    case 0x92:
    case 0x93:
      board_.write(reg & 3, value);
      break;
    case 0x94:
    case 0x95:
    case 0x96:
    case 0x97:
      floppy_.write(reg & 3, value, time);
      break;
    case 0x9C:
    case 0x9D:
    case 0x9E:
    case 0x9F:
      clock_port_.write(reg & 3, value);
      break;
    case 0xA0:
      request(kVerticalSync, false);
      break;
    case 0xB0:
      request(kDisplay, false);
      break;
    case 0xC0:
      level_ = value;
      accepting_ = true;
      break;
    case 0xD0:
      bank_ = value;
      break;
    default:
      break;
    }
  }
  std::uint8_t acknowledge() {
    next_sync_ = now();
    interrupt_ = false;
    return static_cast<std::uint8_t>(0xF0 | highest() << 1);
  }

  void catch_up_disks() { floppy_.catch_up(now()); }

  // Everything beside the CPU up to now.
  void sync() {
    const auto time = now();
    catch_up(time);
    if (display_.take_frame()) {
      display_.draw();
      frame_done_ = true;
    }
    const bool enabled = floppy_requests_;
    request(kFloppy, enabled && floppy_.intrq());
    cpu_.SetNonMaskableInterrupt(enabled && floppy_.drq());
    if (time >= bell_at_) {
      const bool on = time < bell_end_;
      const bool level = on && !bell_.level();
      bell_.set_level(synth_, audio_time(), level);
      bell_at_ = !on ? INT64_MAX : time + (level ? kBellHigh : kBellLow);
    }
    if (accepting_ && highest() < allowed()) {
      accepting_ = false; // until the program writes the level again
      interrupt_ = true;
    }
    cpu_.FlagI = interrupt_;
    constexpr std::int64_t kSliceCycles = 40;
    constexpr std::int64_t kBusyCycles = 6; // the program may wait for every byte of a sector
    next_sync_ = std::max(time + 1, std::min(bell_at_, time + (floppy_.busy() ? kBusyCycles : kSliceCycles)));
  }

private:
  static constexpr std::uint8_t kRomOut = 0x01; // of the bank port
  static constexpr std::uint8_t kNoHardDisk = 0x11;
  static constexpr int kKeyboardClockCycles = 104; // 38.4 kHz: 600 baud with the ROM's setting
  static constexpr int kKeyboardCharacter = kKeyboardClockCycles * 64 * 10;

  // The keyboard's bell: a 555 with 6.8K, 3K and 0.1 uF, which gives 1125 Hz. How long its processor lets it ring isn't
  // known.
  static constexpr int kRing = 0x80; // of what is sent to the keyboard
  static constexpr std::int64_t kBellHigh = kCpuHz * 679 / 1'000'000;
  static constexpr std::int64_t kBellLow = kCpuHz * 208 / 1'000'000;
  static constexpr std::int64_t kBellCycles = kCpuHz / 5;

  // The requests by the numbers that the 8214 gives them in the vector, of which 0 has the highest priority. The mask
  // has them the other way round.
  enum Request : int { kExpansionA, kExpansionB, kDisplay, kVerticalSync, kFloppy, kKeyboard, kHardDisk, kSerial };
  void request(Request which, bool on) {
    requests_ = static_cast<std::uint8_t>(on ? requests_ | 1 << which : requests_ & ~(1 << which));
  }
  [[nodiscard]] int highest() const {
    for (int which = 0; which < 8; ++which) {
      if ((requests_ >> which & mask_ >> (7 - which) & 1) != 0) {
        return which;
      }
    }
    return 8;
  }
  // The 8214's current level: only what is more important is let through, or everything with the bit above it set.
  [[nodiscard]] int allowed() const { return (level_ & 0x10) != 0 ? 8 : level_ >> 1 & 7; }

  // The upper 16K are the same in every bank.
  [[nodiscard]] std::size_t place(std::uint16_t address) const {
    constexpr std::uint16_t kCommon = 0xC000;
    if (address >= kCommon) {
      return address;
    }
    switch (bank_ >> 1 & 3) {
    case 0:
      return address;
    case 1:
      return kBankSize + address;
    case 2:
      return address < 0x4000 ? kBankSize + kCommon + address : ram_.size(); // what lies under the common 16K
    default:
      return ram_.size();
    }
  }

  void catch_up(std::int64_t time) {
    // 1.92 MHz against the CPU's 4
    display_.run_to(time * 12 / 25);
    if (const bool sync = display_.vertical_sync(); sync != synchronising_) {
      synchronising_ = sync;
      request(kVerticalSync, sync);
    }
    if (display_.take_call()) {
      request(kDisplay, true);
    }
    keyboard_port_.run_to(time / kKeyboardClockCycles);
    if (time >= keyboard_at_) {
      if (const int code = keyboard_.take(); code >= 0) {
        keyboard_port_.receive(static_cast<std::uint8_t>(code));
        keyboard_at_ = time + kKeyboardCharacter;
      }
    }
    request(kKeyboard, keyboard_port_.receive_ready());
    if (const int sent = keyboard_port_.take_sent(); sent >= 0 && (sent & kRing) != 0) {
      bell_at_ = std::min(bell_at_, time);
      bell_end_ = time + kBellCycles;
    }
    serial_.run_to(time / kSerialClocks[static_cast<std::size_t>(board_.port_c_latch() >> 2 & 3)]);
    receive_serial(time);
    if (const int sent = serial_.take_sent(); sent >= 0) {
      serial_file_.heard(static_cast<std::uint8_t>(sent));
      if (has_printer_) {
        print(static_cast<std::uint8_t>(sent));
      }
    }
    request(kSerial, serial_.receive_ready() || serial_.transmit_ready());
    clock_.run_to(time * kClockHz / kCpuHz);
    floppy_.catch_up(time);
  }
  static constexpr std::array<std::int64_t, 4> kSerialClocks{208, 104, 8, 26}; // cycles in one of its clock's
  static constexpr std::int64_t kClockHz = 32'768;

  void receive_serial(std::int64_t time) {
    const auto clock = kSerialClocks[static_cast<std::size_t>(board_.port_c_latch() >> 2 & 3)];
    const auto byte_time = clock * serial_.character_clocks();
    const bool open = (serial_.command() & devices::I8251::kReceiveEnable) != 0;
    if (const auto byte = serial_file_.next(time, byte_time, kCpuHz, open, !serial_.receive_ready())) {
      serial_.receive(*byte);
    }
  }
  void serial_plugged() override { serial_.set_data_set_ready(has_printer_ || serial_file_.connected()); }

  // ---- the 8255 of the board: the drives, the printer and the serial port's speed ----
  struct BoardPort {
    Visual1050* m;
    int ppi_port_a_input() { return 0xFF; }
    int ppi_port_b_input() { return 0xFF; }
    // Not busy, and not out of paper: both lines are low when they are.
    int ppi_port_c_pins() { return m->has_printer_ ? 0xFF : 0xCF; }
    void ppi_port_a_output(int value) { m->select_drive(value); }
    void ppi_port_c_output(int value, bool /*lower*/, bool /*upper*/) { m->board_lines(value); }
  };
  void select_drive(int value) {
    constexpr int kSide = 0x10;
    constexpr int kMotorOff = 0x40;
    constexpr int kSingleDensity = 0x80;
    const auto time = now();
    const int drive = (value & 1) == 0 ? 0 : (value & 2) == 0 ? 1 : -1;
    floppy_.select(drive, (value & kSide) != 0 ? 1 : 0, (value & kSingleDensity) == 0, time);
    floppy_.set_motor(0, (value & kMotorOff) == 0, time);
    floppy_.set_motor(1, (value & kMotorOff) == 0, time);
  }
  void board_lines(int value) {
    const bool strobe = (value & 1) != 0;
    if (strobe_ && !strobe && has_printer_) {
      print(static_cast<std::uint8_t>(~board_.port_b_latch())); // through inverting drivers
    }
    strobe_ = strobe;
    floppy_requests_ = (value & 2) != 0;
  }

  // ---- the 8255 of the clock, whose port B is the interrupts' mask ----
  struct ClockPort {
    Visual1050* m;
    int ppi_port_a_input() { return m->clock_data_; }
    int ppi_port_b_input() { return 0xFF; }
    int ppi_port_c_pins() { return m->clock_.busy() ? 0xF7 : 0xFF; }
    void ppi_port_a_output(int value) { m->clock_data_ = static_cast<std::uint8_t>(value & 0x0F); }
    void ppi_port_b_output(int value) { m->mask_ = static_cast<std::uint8_t>(value); }
    void ppi_port_c_output(int value, bool /*lower*/, bool /*upper*/) { m->clock_lines(value); }
  };
  void clock_lines(int value) {
    constexpr int kAddress = 0x10;
    constexpr int kWrite = 0x20;
    constexpr int kRead = 0x40;
    constexpr int kSelected = 0x80;
    const int lines = (value & kSelected) != 0 ? value : 0;
    if ((lines & kAddress) != 0) {
      clock_.write_address(clock_data_);
    }
    if ((lines & kWrite) != 0 && (clock_lines_ & kWrite) == 0) {
      clock_.write(clock_data_);
    }
    if ((lines & kRead) != 0) {
      clock_data_ = clock_.read();
    }
    clock_lines_ = lines;
  }

  // ---- CpmMachine's ----
  void power_on() override {
    for (std::size_t i = 0; i < ram_.size(); ++i) {
      ram_[i] = (i & 0x80) == 0 ? 0x00 : 0xFF;
    }
    reset_machine();
  }
  void reset_button(bool down) override {
    if (down) {
      reset_machine();
    }
  }
  void reset_machine() {
    const auto time = now();
    bank_ = 0;
    requests_ = mask_ = 0;
    level_ = 0;
    accepting_ = interrupt_ = false;
    clock_lines_ = 0;
    bell_at_ = INT64_MAX;
    bell_.set_level(synth_, audio_time(), false);
    clock_data_ = 0x0F;
    strobe_ = floppy_requests_ = false;
    handshake_.reset();
    display_.reset();
    keyboard_.reset();
    keyboard_port_.reset();
    serial_.reset();
    serial_file_.rewind();
    serial_plugged();
    board_.reset();
    clock_port_.reset();
    floppy_.reset(time);
    select_drive(0xFF);
    cpu_.Reset();
    next_sync_ = time;
  }
  void read_controls(const InputFrame& input) override { keyboard_.sample(input); }

  [[nodiscard]] devices::FluxDisk load_floppy(std::span<const std::uint8_t> image,
                                              const std::string& name) const override {
    return devices::load_cpm_disk(image, name, "v1050", "v1050");
  }
  [[nodiscard]] std::optional<Written> write_floppy(const devices::FluxDisk& disk,
                                                    const std::string& name) const override {
    auto file = devices::write_cpm_disk(disk, name, "v1050", "dsk img");
    if (!file) {
      return std::nullopt;
    }
    return Written{std::move(file->image), std::move(file->extension), file->converted, std::move(file->note)};
  }
  void more_registers(std::vector<RegisterValue>& out) const override { out.push_back({"Bank", bank_, 8}); }
  void list_domains(std::vector<MemoryDomain*>& out) override {
    out.insert(out.end(), {&ram_domain_, &display_domain_, &rom_domain_});
  }

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"v1050"}; }

  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, 2 * kBankSize> ram_{};
  cpm::MonoScreen screen_{Display::kWidth, Display::kHeight, 16, 10};
  Display display_;
  v1050::Handshake handshake_{0x80, 0x40};
  v1050::Keyboard keyboard_;
  devices::I8251 keyboard_port_;
  devices::I8251 serial_;
  devices::Msm58321 clock_;
  BoardPort board_lines_to_{this};
  ClockPort clock_lines_to_{this};
  devices::Ppi8255<BoardPort> board_{board_lines_to_};
  devices::Ppi8255<ClockPort> clock_port_{clock_lines_to_};
  cpm::FloppyBoard floppy_{drives_, kCpuHz};
  devices::OneBitBeeper bell_{"bell"};

  std::uint8_t bank_ = 0;
  std::uint8_t requests_ = 0;
  std::uint8_t mask_ = 0;
  std::uint8_t level_ = 0;
  bool accepting_ = false; // the 8214 will take a request
  bool interrupt_ = false;
  bool synchronising_ = false;
  bool strobe_ = false;
  bool floppy_requests_ = false;
  std::uint8_t clock_data_ = 0x0F;
  std::int32_t clock_lines_ = 0;
  std::int64_t keyboard_at_ = 0;
  std::int64_t bell_at_ = INT64_MAX; // when the bell's output changes
  std::int64_t bell_end_ = 0;

  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain display_domain_{"Display RAM", display_.memory()};
  ByteSpanDomain rom_domain_{"ROM", rom_, false};
};

class V1050Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return {{"v1050",
             "Visual 1050",
             "A CP/M Plus machine with a sharp 640 by 300 display and two drives of 400K.",
             {{"model", SettingValue(std::string("v1050"))}}}};
  }
  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"v1050",
                                "Visual 1050",
                                "Visual 1050",
                                "Visual 1050",
                                "Vitrine contributors",
                                "Visual Technology's CP/M Plus computer, with a second processor for its display.",
                                "Visual Technology",
                                1983};
    return kInfo;
  }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"v1050", "Zilog Z80A, 4 MHz, and a MOS 6502 for the display",
         "80 columns by 25 or 640 by 300 dots (Hitachi HD46505SP)", "The keyboard's bell",
         "128K, and 32K for the display", "Two 5.25-inch disk drives, 400K (Mitsubishi MB8877)"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"v1050.rom",
         "Visual 1050 start-up ROM, 1.2",
         true,
         {{"374db7a38a9e9230834ce015006e2f1996b9609a", 8192, "e244-032.u86", S::Ideal}}},
        {"v1050.display",
         "Visual 1050 display ROM, 1.1",
         true,
         {{"bc0015f5b14f98110e652eef9f7c57c614683be5", 8192, "e244-033.u77", S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Visual1050>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(v1050::Keyboard::rows());
  }
};

} // namespace

const CoreFactory& v1050_factory() {
  static const V1050Factory factory;
  return factory;
}

} // namespace vitrine::cores
