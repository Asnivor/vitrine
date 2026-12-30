// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Sandro Ronco
// Derived from: MAME @ db241df3f0
//               src/mame/psion/psion.cpp (the Organiser I's address map, the banks and the display's layout)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The Psion Organisers: the first (1984) and the Organiser II (1986 to 1989), pocket computers with a line or a few of
// text, a sliding cover over their keys, and slots for Datapaks, memory that a program or a diary is kept in.
//
//   Organiser II                             Organiser I
//   &0000  the processor's ports and RAM     &0000  the same
//   &0180  display                           &2000  display
//   &01C0  switches the machine off          &2800  resets the counter
//   &0200  the voltage pump on, &0240 off    &2E00  switches the machine off
//   &0280  buzzer up, &02C0 down             &3000  clocks the counter
//   &0300  resets the counter, &0340 clocks  &4000  2K of RAM
//   &0380  seconds interrupt, &03C0 count    &F000  the processor's own ROM
//   &0400 or &2000  RAM
//   &8000  ROM, its first half in banks
//
// There is no clock chip: the system counts the seconds, the gate array while it is off. Written from Psion's technical
// reference manual, with MAME's driver for what the first model has where. See docs/psion.md.

#include "cores/psion2/psion2.h"

#include "cores/psion2/control_chip.h"
#include "cores/psion2/keyboard.h"
#include "cores/psion2/models.h"
#include "cores/psion2/pack_slot.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/hd6301_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/m6801/m6801.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/video/hd44780/hd44780.h"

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
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using devices::PsionDatapack;
using psion2::Display;

constexpr int kClockHz = 921'600; // 3.6864 MHz / 4
constexpr int kFrameCycles = kClockHz / 50;
constexpr int kFirstTickCycles = kClockHz / 2; // the Organiser I's, which nobody has measured

constexpr std::uint16_t kRomBase = 0x8000;
constexpr std::uint16_t kFixedRom = 0xC000;
constexpr std::uint16_t kFirstRom = 0xF000; // the Organiser I's
constexpr std::uint16_t kRamStart = 0x0400; // under it are the ports
constexpr std::uint16_t kBankedRam = 0x4000;
constexpr std::size_t kBank = 0x4000;

constexpr int kMargin = 4;
constexpr int kCellWidth = 6;
constexpr int kCellHeight = 9;
constexpr std::uint32_t kPaper = 0xFF97A292;
constexpr std::uint32_t kInk = 0xFF2C3440;

constexpr std::size_t kSlots = 3;
constexpr std::size_t kTopSlot = 2;
constexpr std::size_t kFittedSlots = 2;
constexpr const char* kFittedSettings[kFittedSlots] = {"packb", "packc"};

constexpr std::uint8_t kLinesAtRest = 0xFF; // port 6: no slot has power or is selected

std::vector<std::uint8_t> load_firmware(const CoreCreateParams& params, const char* id, std::size_t size) {
  auto rom = params.firmware ? params.firmware(id) : std::nullopt;
  if (!rom || rom->size() != size) {
    throw std::runtime_error(std::string("The Psion Organiser needs its firmware (") + id +
                             "): see the firmware manager.");
  }
  return std::move(*rom);
}

class Psion2;

struct Link {
  Psion2* machine_;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  void io_write(std::uint16_t address, std::uint8_t value);
  std::uint8_t port_in(int port);
  void port_out(int port, std::uint8_t value, std::uint8_t direction);
  void instruction_start(std::uint16_t pc);
  void interrupt_taken(std::uint16_t vector);
};
using Cpu = devices::Hd6303x<Link>;

class Psion2 final : public MachineBase, private OnScreenKeyboard, private SaveRam {
  friend struct Link;

public:
  explicit Psion2(const CoreCreateParams& params)
      : MachineBase("Psion Organiser", kClockHz, kFrameCycles),
        model_(psion2::find_model(params.sync_settings.get_string("model"))), link_{this}, cpu_(link_),
        chip_(model_.first() ? kFirstTickCycles : kClockHz), lcd_(kClockHz),
        keyboard_(controller_, model_.first()),
        slots_{psion2::PackSlot(slot("b", "Datapak slot B:"), [this] { packs_changed(); }),
               psion2::PackSlot(slot("c", "Datapak slot C:"), [this] { packs_changed(); }),
               psion2::PackSlot(slot("top", "Top slot"), [this] { packs_changed(); })},
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    const auto& rom = psion2::find_rom(model_, sync.get_string("rom"));
    rom_ = load_firmware(params, rom.firmware, rom.size);
    const auto& font = model_.display == Display::FourLines ? psion2::kFourLineFont : psion2::kStandardFont;
    lcd_.set_font(load_firmware(params, font.firmware, devices::Hd44780::kFontSize));
    ram_.assign(model_.ram, 0);
    save_name_ = "Organiser-" + std::string(model_.id) + "-" + std::string(rom.version);
    for (std::size_t index = 0; index < kFittedSlots; ++index) {
      const std::string kind = sync.get_string(kFittedSettings[index]);
      save_name_ += "-" + kind;
      if (kind != "none") {
        fitted_[index] = PsionDatapack::from_setting(kind);
      }
    }

    columns_ = model_.display == Display::FourLines ? 20 : 16;
    rows_ = model_.display == Display::FourLines ? 4 : model_.first() ? 1 : 2;
    width_ = columns_ * kCellWidth - 1 + 2 * kMargin;
    height_ = rows_ * kCellHeight - 1 + 2 * kMargin;
    pixels_.assign(static_cast<std::size_t>(width_ * height_), kPaper);

    add_power_buttons();
    bay_.attach(slots_[0]);
    bay_.attach(slots_[1]);
    if (!model_.first()) {
      bay_.attach(slots_[kTopSlot]);
    }
    offer_services();
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    if (keyboard_.on() && !powered_) {
      wake();
    }
    while (frame_cycle_ < kFrameCycles) {
      step();
    }
    if (!powered_) {
      polled_ = true; // it waits for its ON key
    }
    draw();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {pixels_.data(), width_, height_, width_, width_, height_, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    beeper_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    sync_machine(archive);
    for (auto& pack_slot : slots_) {
      pack_slot.sync_state(archive);
    }
    if (archive.is_reading()) {
      find_packs();
    }
  }

private:
  static MediaSlot slot(const std::string& id, const std::string& label) { return {id, label, {"opk", "op1"}, true}; }

  // Everything but the frame's own and the packs that came as files.
  void sync_machine(StateArchive& archive) {
    archive.section("psion2", 1, [&] {
      const std::size_t size = ram_.size();
      archive.sync_vector("ram", ram_);
      if (ram_.size() != size) {
        ram_.resize(size);
        throw StateError("state: the Organiser has another amount of memory");
      }
      archive.sync("ram_bank", ram_bank_);
      archive.sync("rom_bank", rom_bank_);
      archive.sync("powered", powered_);
      archive.sync("pump", pump_);
      archive.sync("charged", charged_);
      archive.sync("buzzer", buzzer_);
      archive.sync("control", control_);
      archive.sync("data", data_);
      archive.sync("direction", direction_);
      cpu_.sync_state(archive);
      chip_.sync_state(archive);
      lcd_.sync_state(archive);
      beeper_.sync_state(archive);
      for (auto& pack : fitted_) {
        if (pack) {
          pack->sync_state(archive);
        }
      }
      if (archive.is_reading() && (ram_bank_ >= ram_banks() || rom_bank_ >= rom_banks())) {
        ram_bank_ = 0;
        rom_bank_ = 0;
        throw StateError("state: the Organiser's banks are out of range");
      }
    });
  }

  void offer_services() {
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<SaveRam>(*this);
    offer_debugger(debug_);
    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    rom_domain_.rebind(std::span<std::uint8_t>(rom_));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
  }

  // ---- power ----
  // The battery out and in again: the memory is lost.
  void power_on() override {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    chip_.power_on();
    ram_bank_ = 0;
    rom_bank_ = 0;
    release_lines();
    lcd_.reset();
    chip_.set_interrupts(model_.first()); // which always has them
    cpu_.power_on();
    powered_ = true;
  }

  // It has no reset button: as if it were switched off and on.
  void reset_line() override {
    switch_off();
    wake();
  }

  // Its memory, the processor's and the gate array's counter stay alive.
  void switch_off() {
    powered_ = false;
    chip_.set_interrupts(false);
    release_lines();
  }
  void wake() {
    lcd_.reset();
    chip_.set_interrupts(model_.first());
    cpu_.reset();
    powered_ = true;
  }

  void release_lines() {
    pump_ = false;
    charged_ = false;
    data_ = 0;
    direction_ = 0;
    control_ = kLinesAtRest;
    set_buzzer(false);
    find_packs();
    drive_packs();
  }

  // ---- the clock ----
  void step() {
    if (!powered_) {
      constexpr int kOffCycles = 64;
      advance_clock(kOffCycles);
      const bool before = chip_.overflow();
      chip_.advance(kOffCycles);
      if (chip_.overflow() && !before) {
        wake(); // for an alarm, or only to count on
      }
      return;
    }
    const int cycles = cpu_.step();
    advance_clock(cycles);
    lcd_.advance(cycles);
    if (chip_.advance(cycles)) {
      cpu_.set_nmi(true);
      cpu_.set_nmi(false);
    }
  }

  // ---- memory ----
  [[nodiscard]] std::uint32_t ram_banks() const {
    return ram_.size() > 2 * kBank ? static_cast<std::uint32_t>(ram_.size() / kBank - 1) : 1;
  }
  [[nodiscard]] std::uint32_t rom_banks() const {
    return rom_.size() > 2 * kBank ? static_cast<std::uint32_t>(rom_.size() / kBank - 1) : 1;
  }

  [[nodiscard]] std::optional<std::size_t> ram_at(std::uint16_t address) const {
    if (address < kRamStart || address < model_.ram_base || address >= kRomBase) {
      return std::nullopt;
    }
    auto at = static_cast<std::size_t>(address - model_.ram_base);
    if (address >= kBankedRam) {
      at += ram_bank_ * kBank;
    }
    return at < ram_.size() ? std::optional<std::size_t>(at) : std::nullopt;
  }
  [[nodiscard]] std::uint8_t read_rom(std::uint16_t address) const {
    if (model_.first()) {
      return address >= kFirstRom ? rom_[address - kFirstRom] : 0;
    }
    if (address >= kFixedRom || rom_bank_ == 0) {
      return rom_[address - kRomBase];
    }
    return rom_[address - kRomBase + (rom_bank_ + 1) * kBank]; // the second bank follows the fixed one
  }

  // The debugger's view, which changes nothing.
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    std::uint8_t value = 0;
    if (cpu_.peek_internal(address, value)) {
      return value;
    }
    if (const auto at = ram_at(address)) {
      return ram_[*at];
    }
    return address >= kRomBase ? read_rom(address) : 0;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (cpu_.poke_internal(address, value)) {
      return;
    }
    if (const auto at = ram_at(address)) {
      ram_[*at] = value;
    }
  }

  std::uint8_t read(std::uint16_t address) {
    if (const auto at = ram_at(address)) {
      return ram_[*at];
    }
    if (address >= kRomBase) {
      return read_rom(address);
    }
    if (is_display(address)) {
      return lcd_.read((address & 1) != 0);
    }
    touch(address);
    return 0;
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (const auto at = ram_at(address)) {
      ram_[*at] = value;
    } else if (is_display(address)) {
      lcd_.write((address & 1) != 0, value);
    } else if (address < kRomBase) {
      touch(address);
    }
  }

  [[nodiscard]] bool is_display(std::uint16_t address) const {
    return model_.first() ? (address & 0xF800) == 0x2000 : (address & 0xFFC0) == 0x0180;
  }

  // An access to a port of the gate array, a read or a write.
  void touch(std::uint16_t address) {
    if (model_.first()) {
      switch (address) {
      case 0x2800: chip_.reset_counter(); break;
      case 0x2E00: switch_off(); break;
      case 0x3000: chip_.clock_counter(); break;
      default: break;
      }
      return;
    }
    if (ram_banks() > 1 || rom_banks() > 1) {
      switch (address) {
      case 0x0360:
        ram_bank_ = 0;
        rom_bank_ = 0;
        return;
      case 0x03A0: ram_bank_ = std::min(ram_bank_ + 1, ram_banks() - 1); return;
      case 0x03E0: rom_bank_ = std::min(rom_bank_ + 1, rom_banks() - 1); return;
      default: break;
      }
    }
    switch (address & 0xFFC0) {
    case 0x01C0: switch_off(); break;
    case 0x0200:
      pump_ = true;
      charged_ = true;
      break;
    case 0x0240: pump_ = false; break;
    case 0x0280: set_buzzer(true); break;
    case 0x02C0: set_buzzer(false); break;
    case 0x0300: chip_.reset_counter(); break;
    case 0x0340: chip_.clock_counter(); break;
    case 0x0380: chip_.set_interrupts(true); break;
    case 0x03C0: chip_.set_interrupts(false); break;
    default: break;
    }
  }

  // The buzzer's line also puts the pump's 21 volts on the packs, while their outputs are off.
  void set_buzzer(bool up) {
    if (buzzer_ && !up) {
      charged_ = false;
    }
    buzzer_ = up;
    beeper_.set_level(synth_, sound_time(), up);
    drive_packs();
  }

  // ---- ports ----
  [[nodiscard]] std::uint8_t port_in(int port) {
    constexpr int kPackData = 1;
    constexpr int kKeys = 4;
    if (port == kPackData) {
      std::uint8_t value = 0;
      for (const PsionDatapack* pack : packs_) {
        value = static_cast<std::uint8_t>(value | (pack != nullptr ? pack->output() : 0));
      }
      return value;
    }
    if (port == kKeys) {
      constexpr std::uint8_t kReady = 0x02; // the pump's, or the counter's last bit
      constexpr std::uint8_t kOn = 0x80;
      polled_ = true;
      return static_cast<std::uint8_t>(keyboard_.columns(chip_.rows()) | (keyboard_.on() ? kOn : 0) |
                                       (pump_ || chip_.overflow() ? kReady : 0));
    }
    return control_;
  }

  void port_out(int port, std::uint8_t value, std::uint8_t direction) {
    constexpr int kPackData = 1;
    constexpr int kPackControl = 5;
    if (port == kPackData) {
      data_ = static_cast<std::uint8_t>(value & direction);
      direction_ = direction;
      drive_packs();
    } else if (port == kPackControl) {
      control_ = value;
      drive_packs();
    }
  }

  // ---- packs ----
  void find_packs() {
    for (std::size_t index = 0; index < kSlots; ++index) {
      packs_[index] = slots_[index].pack();
      if (packs_[index] == nullptr && index < kFittedSlots && fitted_[index]) {
        packs_[index] = &*fitted_[index];
      }
    }
  }
  void packs_changed() {
    find_packs();
    drive_packs();
  }

  void drive_packs() {
    constexpr std::uint8_t kShared = PsionDatapack::kClock | PsionDatapack::kReset | PsionDatapack::kProgram |
                                     PsionDatapack::kOutput | PsionDatapack::kPower;
    constexpr int kFirstSelect = 4;
    const bool volts = charged_ && buzzer_ && (control_ & PsionDatapack::kOutput) != 0;
    for (std::size_t index = 0; index < kSlots; ++index) {
      PsionDatapack* pack = packs_[index];
      if (pack == nullptr) {
        continue;
      }
      const bool idle = ((control_ >> (kFirstSelect + index)) & 1) != 0;
      pack->set_control(static_cast<std::uint8_t>((control_ & kShared) | (idle ? PsionDatapack::kSelect : 0)));
      pack->set_data(data_, direction_ != 0);
      pack->set_programming(volts && index != kTopSlot);
    }
  }

  // ---- the picture ----
  // Where on the glass the display's memory is: the LZ's one chip has two lines of forty characters for its four of
  // twenty, and the Organiser I's two of eight for its one of sixteen.
  [[nodiscard]] std::pair<int, int> memory_place(int row, int column) const {
    if (model_.first()) {
      return {column / 8, column % 8};
    }
    if (model_.display == Display::TwoLines) {
      return {row, column};
    }
    // On each row four from one part, then sixteen from the other line's.
    static constexpr std::array<std::array<std::uint8_t, 20>, 4> kFourLines = {{
        {0x00, 0x01, 0x02, 0x03, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D,
         0x1E, 0x1F},
        {0x40, 0x41, 0x42, 0x43, 0x48, 0x49, 0x4A, 0x4B, 0x4C, 0x4D, 0x4E, 0x4F, 0x58, 0x59, 0x5A, 0x5B, 0x5C, 0x5D,
         0x5E, 0x5F},
        {0x04, 0x05, 0x06, 0x07, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25,
         0x26, 0x27},
        {0x44, 0x45, 0x46, 0x47, 0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x60, 0x61, 0x62, 0x63, 0x64, 0x65,
         0x66, 0x67},
    }};
    constexpr int kSecondLine = 0x40;
    const int at = kFourLines[static_cast<std::size_t>(row)][static_cast<std::size_t>(column)];
    return {at / kSecondLine, at % kSecondLine};
  }

  void draw() {
    std::fill(pixels_.begin(), pixels_.end(), kPaper);
    if (!powered_) {
      return;
    }
    for (int row = 0; row < rows_; ++row) {
      for (int column = 0; column < columns_; ++column) {
        draw_character(row, column);
      }
    }
  }
  void draw_character(int row, int column) {
    constexpr int kDotRows = 8;
    constexpr int kLeftDot = devices::Hd44780::kCharacterWidth - 1;
    const auto [line, position] = memory_place(row, column);
    for (int y = 0; y < kDotRows; ++y) {
      const int dots = lcd_.dots(line, position, y);
      std::uint32_t* out = pixels_.data() + (kMargin + row * kCellHeight + y) * width_ + kMargin + column * kCellWidth;
      for (int x = 0; x <= kLeftDot; ++x) {
        if (((dots >> (kLeftDot - x)) & 1) != 0) {
          out[x] = kInk;
        }
      }
    }
  }

  // ---- services ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {model_.first() ? "psion1" : "psion2"}; }

  // The battery keeps the whole machine, off or on: it comes back as it was left.
  [[nodiscard]] std::string save_ram_name() const override { return save_name_; }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override {
    std::vector<std::byte> kept;
    auto archive = StateArchive::writer(kept);
    const_cast<Psion2*>(this)->sync_machine(archive); // a writer only reads
    std::vector<std::uint8_t> bytes(kept.size());
    std::transform(kept.begin(), kept.end(), bytes.begin(),
                   [](std::byte value) { return std::to_integer<std::uint8_t>(value); });
    return bytes;
  }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    try {
      auto archive = StateArchive::reader(std::as_bytes(data));
      sync_machine(archive);
      find_packs();
    } catch (const StateError&) {
      power_on();
    }
  }

  const psion2::Model& model_;
  Link link_;
  Cpu cpu_;
  psion2::ControlChip chip_;
  devices::Hd44780 lcd_;
  psion2::Keyboard keyboard_;
  std::array<psion2::PackSlot, kSlots> slots_;
  SlotBay bay_;
  devices::OneBitBeeper beeper_{"buzzer"};

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> ram_;
  std::array<std::optional<PsionDatapack>, kFittedSlots> fitted_; // the packs the settings chose
  std::array<PsionDatapack*, kSlots> packs_{};                    // those in the slots now
  std::string save_name_;
  std::uint32_t ram_bank_ = 0;
  std::uint32_t rom_bank_ = 0;
  bool powered_ = true;
  bool pump_ = false;    // charging the 21 volts' capacitor
  bool charged_ = false;
  bool buzzer_ = false;
  std::uint8_t control_ = kLinesAtRest; // port 6
  std::uint8_t data_ = 0;               // port 2
  std::uint8_t direction_ = 0;

  int columns_ = 0;
  int rows_ = 0;
  int width_ = 0;
  int height_ = 0;
  std::vector<std::uint32_t> pixels_;

  Hd6301Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
};

std::uint8_t Link::read(std::uint16_t address) {
  if (!machine_->cpu_.opcode_fetch()) {
    machine_->debug_.ram_access(address, false);
  }
  return machine_->read(address);
}
void Link::write(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->write(address, value);
}
void Link::io_write(std::uint16_t address, std::uint8_t value) { machine_->debug_.port_write(address, value); }
std::uint8_t Link::port_in(int port) { return machine_->port_in(port); }
void Link::port_out(int port, std::uint8_t value, std::uint8_t direction) {
  machine_->port_out(port, value, direction);
}
void Link::instruction_start(std::uint16_t pc) { machine_->debug_.instruction(pc); }
void Link::interrupt_taken(std::uint16_t /*vector*/) { machine_->debug_.interrupt(); }

class Psion2Factory final : public CoreFactory {
public:
  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "psion2",
        "",
        "Organiser",
        "Psion Organiser",
        "Vitrine contributors",
        "Psion's first pocket computers: the Organiser of 1984 and the Organiser II (CM, XP, LA, LZ and LZ64), with a "
        "diary, a calculator, the OPL language and Datapaks for programs. Press ON/CLEAR to turn them on.",
        "Psion",
        1984};
    return kInfo;
  }

  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    auto presets = model_presets(sync_schema(), "model", "Psion ");
    presets.push_back({"lz64-packs",
                       "Psion Organiser II LZ64 with two Datapaks",
                       "A new 128K Datapak in slot B: and a 32K Rampak in slot C:, to save on.",
                       {{"model", std::string("LZ64")},
                        {"rom", std::string("4.5")},
                        {"packb", std::string("eprom128")},
                        {"packc", std::string("ram32")}}});
    return presets;
  }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] emu::LcdDots lcd_dots(std::string_view /*model*/) const override { return emu::LcdDots::Light; }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "HD6303X (a 6801), 0.92 MHz", "HD44780, 2 lines of 16 characters", "piezo buzzer", "32K",
         "Datapaks, two slots and a top slot"},
        {"CM", "", "", "", "8K", ""},
        {"XP", "", "", "", "16K", ""},
        {"LZ|LZ64", "", "HD44780 kind, 4 lines of 20 characters", "", "", ""},
        {"LZ64", "", "", "", "64K", ""},
        {"ORG1", "HD6301X (a 6801), 0.92 MHz", "HD44780, 16 characters", "", "2K", "Datapaks, two slots"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      std::vector<SettingOption> models;
      for (const auto& model : psion2::models()) {
        models.push_back({std::string(model.id), std::string(model.label)});
      }
      schema.add_enum("model", "Model", "The machine.", "LZ", std::move(models));
      std::vector<SettingOption> versions;
      std::map<std::string, std::vector<std::string>> made_for;
      for (const auto& rom : psion2::roms()) {
        const std::string version(rom.version);
        if (!made_for.contains(version)) {
          versions.push_back({version, rom.label});
        }
        made_for[version].emplace_back(rom.model);
      }
      schema.add_enum("rom", "System ROM", "The version, and the languages it speaks.", "4.6", std::move(versions));
      for (const auto& [version, on] : made_for) {
        schema.option_models("rom", version, on);
      }
      schema.group("Datapaks");
      const std::vector<SettingOption> packs = {{"none", "Empty"},
                                                {"ram32", "Rampak, 32K"},
                                                {"eprom16", "New Datapak, 16K"},
                                                {"eprom32", "New Datapak, 32K"},
                                                {"eprom128", "New Datapak, 128K"}};
      schema.add_enum("packb", "Slot B:", "A pack inserted from a file takes the place of the one chosen here.", "none",
                      packs);
      schema.for_models({"CM", "XP", "LA", "LZ", "LZ64"});
      schema.add_enum("packc", "Slot C:", "The other one at the back.", "none", packs);
      schema.for_models({"CM", "XP", "LA", "LZ", "LZ64"});
      return schema;
    }();
    return kSync;
  }

  [[nodiscard]] std::vector<std::string> per_model_sync_keys() const override { return {"rom"}; }
  [[nodiscard]] std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    for (const auto& known : psion2::models()) {
      if (known.id == model) {
        return {{"rom", std::string(known.default_rom)}};
      }
    }
    return {};
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The buzzer.", 50, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const auto& font : {psion2::kStandardFont, psion2::kFourLineFont}) {
        list.push_back({font.firmware,
                        std::string("Organiser: ") + font.label,
                        false,
                        {{font.sha1, devices::Hd44780::kFontSize, font.label}}});
      }
      for (const auto& rom : psion2::roms()) {
        const auto& model = psion2::find_model(rom.model);
        const std::string name = std::string(model.label) + ": " + rom.label;
        list.push_back({rom.firmware, name, false, {{rom.sha1, rom.size, name}}});
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return psion2::Keyboard::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Psion2>(params);
  }
};

} // namespace

const emu::CoreFactory& psion2_factory() {
  static const Psion2Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
