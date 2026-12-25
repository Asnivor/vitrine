// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Miodrag Milanovic
// Derived from: MAME src/mame/iskradelta/idpartner.cpp and src/devices/bus/idpartner/sasi.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// Iskra Delta's Partner of 1983 to 1988, a Yugoslav computer for CP/M Plus. docs/idpartner.md has the details.
//
// The processor's board: the Z80 with 128K, two SIOs, a PIO, a CTC, a clock with a battery, a DMA controller and a
// uPD765A. The graphics card (graphics_card.h) and the hard disk's are in its slots, and the keyboard is on a serial
// port.

#include "cores/idpartner/idpartner.h"

#include "cores/cpm/cpm_machine.h"
#include "cores/cpm/daisy_chain.h"
#include "cores/idpartner/graphics_card.h"
#include "cores/idpartner/keyboard.h"
#include "devices/io/z80ctc/z80ctc.h"
#include "devices/io/z80dart/z80dart.h"
#include "devices/io/z80dma/z80dma.h"
#include "devices/io/z80pio/z80pio.h"
#include "devices/rtc/mm58167/mm58167.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/floppy/controllers/upd765/upd765.h"
#include "devices/storage/floppy/formats/cpm/cpm_disks.h"
#include "devices/storage/hard_disk/disk_image.h"
#include "devices/storage/scsi/xebec_s1410/xebec_s1410.h"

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
using idpartner::GraphicsCard;

constexpr std::int64_t kCpuHz = GraphicsCard::kCpuHz;
constexpr std::size_t kRomSize = 0x800;
constexpr std::uint16_t kRomEnd = 0x2000;
constexpr std::uint16_t kCommon = 0xC000; // from here on the memory is the same in both banks
constexpr std::size_t kBankSize = 0x10000;

constexpr devices::FloppyDriveProfile kDrive{80, 2, 300, 400, 3, 15, 0};

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model", "The machine and its drives.", "wfg",
               {{"wfg", "Partner WF/G (hard disk and a floppy drive)"}, {"2fg", "Partner 2F/G (two floppy drives)"}});
    s.add_bool("printer", "Printer", "A printer on the serial port for one. What it prints is kept in a file.", true);
    s.add_string("clock_start", "Clock start",
                 "The date and time the clock starts at, as YYYY-MM-DD HH:MM:SS. It counts emulated time from there, "
                 "never the computer's, so a run repeats.",
                 "1987-01-01 00:00:00");
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    cpm::add_phosphor_setting(s, "Green");
    s.add_int("beeper_volume", "Keyboard's beeper", "The volume of the keyboard's beeper and its clicks.", 50, 0, 100);
    return s;
  }();
  return schema;
}

std::vector<std::uint8_t> required_rom(const CoreCreateParams& params, const std::string& id, std::size_t size) {
  auto rom = params.firmware ? params.firmware(id) : std::nullopt;
  if (!rom || rom->size() != size) {
    throw std::runtime_error("The Partner needs its ROM \"" + id + "\": see the firmware manager");
  }
  return std::vector<std::uint8_t>(rom->begin(), rom->end());
}

// The floppy controller's place in the interrupt chain, which is made of gates.
struct FloppyInterrupt {
  bool line = false; // the controller's output, as last seen
  bool asks = false;
  bool in_service = false;
  std::uint8_t vector = 0;

  void follow(bool now) {
    asks = asks || (now && !line);
    line = now;
  }
  [[nodiscard]] bool interrupt_request() const { return asks && !in_service; }
  [[nodiscard]] bool ieo(bool iei) const { return iei && !in_service; }
  std::uint8_t acknowledge() {
    asks = false;
    in_service = true;
    return vector;
  }
  void reti() { in_service = false; }
};

class Partner final : public cpm::CpmMachine<Partner> {
  using Base = cpm::CpmMachine<Partner>;

public:
  explicit Partner(const CoreCreateParams& params)
      : Base("Partner Controller", static_cast<double>(kCpuHz), kDrive),
        winchester_(params.sync_settings.get_string("model") == "wfg"),
        rom_(required_rom(params, winchester_ ? "idpartner.wfg" : "idpartner.fg", kRomSize)),
        font_(required_rom(params, "idpartner.font", GraphicsCard::kFontBytes)),
        gdp_font_(required_rom(params, "idpartner.gdpfont", devices::Ef9367::kFontBytes)),
        keyboard_(controller_def_, kCpuHz), card_(font_, gdp_font_) {
    add_power_buttons();
    add_floppy_slots(winchester_ ? 1 : 2, {"imd", "td0", "dsk", "img", "hfe", "scp", "com"});
    if (winchester_) {
      media_slots_.push_back({"hard_disk", "Hard disk", {"hdd", "chd", "img"}});
    }
    has_printer_ = params.sync_settings.get_bool("printer");
    fdc_.drives = {&drives_[0], winchester_ ? nullptr : &drives_[1], nullptr, nullptr};
    fdc_.ready_all_units = true; // the 5.25-inch drives have no line for it
    fdc_.ready_tied = true;
    fdc_.ready_changes_share_irq = true;
    fdc_.configure_timing(kCpuHz);
    timers_.set_zero_count_listener(&Partner::timer_ended, this);
    timers_.set_trigger_clock(kDividerTimer, kSlowClockCycles, 0);
    serial_.set_transmit_listener(&Partner::serial_sent, this);
    if (!clock_.start(params.sync_settings.get_string("clock_start"))) {
      throw std::runtime_error("The clock's start isn't a date and time (YYYY-MM-DD HH:MM:SS)");
    }
    // The clock's battery keeps the terminal's settings too, which the SET UP key's screen changes. These are a new
    // machine's: ANSI codes and the Yugoslav letters, 80 columns, lines that wrap, and the keyboard's.
    constexpr std::array<std::uint8_t, 5> kTerminal = {0x08, 0x51, 0x00, 0x02, 0xD7};
    for (std::size_t i = 0; i < kTerminal.size(); ++i) {
      clock_.write(0x0B + static_cast<int>(i), kTerminal[i]);
    }
    put_settings(params.settings);
    power_on();
  }

  // ---- Core ----
  [[nodiscard]] VideoView video() const override { return card_.view(); }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{static_cast<std::uint64_t>(kCpuHz),
                    static_cast<std::uint64_t>(GraphicsCard::kLineCycles * GraphicsCard::kLines)};
  }
  void put_settings(const SettingsValues& settings) override {
    card_.set_phosphor(settings.get_string("phosphor"));
    beeper_.set_volume(static_cast<int>(settings.get_int("beeper_volume")));
  }
  void sync_state(StateArchive& ar) override {
    ar.section("idpartner", 1, [&] {
      sync_common(ar);
      ar.section("machine", 1, [&] {
        ar.sync("rom_in", rom_in_);
        ar.sync("second_bank", second_bank_);
        ar.sync("motors", motors_);
        ar.sync("reti_watch", reti_.last());
        ar.sync("dma_wait", dma_wait_);
        ar.sync("floppy_line", floppy_interrupt_.line);
        ar.sync("floppy_asks", floppy_interrupt_.asks);
        ar.sync("floppy_in_service", floppy_interrupt_.in_service);
        ar.sync("floppy_vector", floppy_interrupt_.vector);
        ar.sync("disk_port", disk_port_);
        ar.sync("floppy_time", floppy_time_);
        ar.sync("clock_time", clock_time_);
        ar.sync("serial_time", serial_time_);
        ar.sync("beep_at", beep_at_);
        ar.sync_array("ram", std::span(ram_));
      });
      keyboard_.sync_state(ar);
      timers_.sync_state(ar);
      serial_.sync_state(ar);
      second_serial_.sync_state(ar);
      pio_.sync_state(ar);
      dma_.sync_state(ar);
      clock_.sync_state(ar);
      beeper_.sync_state(ar);
      card_.sync_state(ar);
      fdc_.sync_state(ar);
      sync_disks(ar);
      ar.section("hard_disk", 1, [&] {
        hard_disks_.sync_state(ar, "Hard disk");
        for (auto& entry : hard_disks_.entries()) {
          entry.value->sync_writes(ar);
        }
        if (ar.is_reading()) {
          controller_.attach(hard_disk());
        }
        controller_.sync_state(ar);
      });
    });
  }

  // ---- the bus ----
  std::uint8_t fetch(std::uint16_t address) {
    const auto opcode = peek_bus(address);
    if (reti_.fetched(opcode)) {
      cpm::daisy_reti(timers_, serial_, second_serial_, pio_, floppy_interrupt_, card_.pio());
      next_sync_ = now();
    }
    return opcode;
  }
  std::uint8_t read(std::uint16_t address) { return peek_bus(address); }
  void write(std::uint16_t address, std::uint8_t value) { ram_[place(address)] = value; }
  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t address) const {
    return rom_in_ && address < kRomEnd ? rom_[address % kRomSize] : ram_[place(address)];
  }
  void poke_bus(std::uint16_t address, std::uint8_t value) { write(address, value); }

  std::uint8_t in(std::uint16_t port) {
    const auto time = now();
    catch_up(time);
    next_sync_ = time;
    const int low = port & 0xFF;
    if (low >= 0x20 && low < 0x40) {
      return card_.read(low, time);
    }
    if (low >= 0xA0 && low < 0xC0) {
      return clock_.read(low & 0x1F);
    }
    switch (low >> 3) {
    case 0x10 >> 3:
      return winchester_ ? read_disk(low & 7) : 0xFF;
    case 0x80 >> 3:
    case 0x88 >> 3:
    case 0x90 >> 3:
      map(low);
      return 0xFF;
    case 0x98 >> 3:
      return motors_ ? 0xFF : 0xFE;
    case 0xC0 >> 3:
      return dma_.read();
    case 0xC8 >> 3:
      return timers_.read(port & 3, time);
    case 0xD0 >> 3:
      return pio_.read_alt(port & 3);
    case 0xD8 >> 3:
      return read_serial(serial_, port);
    case 0xE0 >> 3:
      return read_serial(second_serial_, port);
    case 0xF0 >> 3:
      return (port & 1) == 0 ? fdc_.read_status() : fdc_.read_data();
    default:
      return 0xFF;
    }
  }
  void out(std::uint16_t port, std::uint8_t value) {
    const auto time = now();
    catch_up(time);
    next_sync_ = time;
    const int low = port & 0xFF;
    if (low >= 0x20 && low < 0x40) {
      card_.write(low, value, time);
      return;
    }
    if (low >= 0xA0 && low < 0xC0) {
      clock_.write(low & 0x1F, value);
      return;
    }
    switch (low >> 3) {
    case 0x10 >> 3:
      if (winchester_) {
        write_disk(low & 7, value);
      }
      break;
    case 0x80 >> 3:
    case 0x88 >> 3:
    case 0x90 >> 3:
      map(low);
      break;
    case 0x98 >> 3:
      set_motors(true);
      break;
    case 0xC0 >> 3:
      dma_.write(value);
      break;
    case 0xC8 >> 3:
      timers_.write(port & 3, value, time);
      break;
    case 0xD0 >> 3:
      pio_.write_alt(port & 3, value);
      break;
    case 0xD8 >> 3:
      serial_.write(port >> 1 & 1, (port & 1) != 0, value);
      break;
    case 0xE0 >> 3:
      second_serial_.write(port >> 1 & 1, (port & 1) != 0, value);
      break;
    case 0xE8 >> 3:
      floppy_interrupt_.vector = value;
      break;
    case 0xF0 >> 3:
      if ((port & 1) != 0) {
        fdc_.write_data(value);
      }
      break;
    default:
      break;
    }
  }
  std::uint8_t acknowledge() {
    next_sync_ = now();
    return cpm::daisy_acknowledge(timers_, serial_, second_serial_, pio_, floppy_interrupt_, card_.pio())
        .value_or(0xFF);
  }

  void catch_up_disks() { catch_up(now()); }

  // The DMA controller, for a T-state: true while it has the bus.
  bool bus_taken() {
    if (dma_wait_ > 0) {
      --dma_wait_;
      return true;
    }
    if (!dma_.ready(fdc_.data_request() || (disk_request() && controller_.request() && !controller_.command()))) {
      return false;
    }
    const std::uint8_t value = dma_.source_io() ? dma_in(dma_.source()) : read(dma_.source());
    if (dma_.transfers()) {
      if (dma_.destination_io()) {
        dma_out(dma_.destination(), value);
      } else {
        write(dma_.destination(), value);
      }
    }
    dma_wait_ = dma_.complete(value) - 1;
    if (dma_.interrupt()) { // the line goes to the floppy controller
      fdc_.terminal_count();
    }
    return true;
  }

  // Everything beside the CPU up to now.
  void sync() {
    const auto time = now();
    catch_up(time);
    if (time >= card_.next_event() && card_.run_to(time)) {
      frame_done_ = true;
    }
    run_beeper(time);
    if (const auto code = keyboard_.take(time)) {
      serial_.receive(kKeyboard, *code);
      polled_ = true;
    }
    cpu_.FlagI = cpm::daisy_request(timers_, serial_, second_serial_, pio_, floppy_interrupt_, card_.pio());
    constexpr std::int64_t kSliceCycles = 32;
    next_sync_ = std::min({time + kSliceCycles, card_.next_event(), controller_.next_event(), timers_.next_event()});
    next_sync_ = std::max(next_sync_, time + 1);
  }

private:
  static constexpr int kKeyboard = 0; // the first SIO's channels
  static constexpr int kPrinter = 1;

  static constexpr int kDividerTimer = 0;
  static constexpr int kMotorTimer = 1;
  static constexpr int kSecondDivider = 2;
  static constexpr int kCascadedTimer = 3;
  static constexpr int kSlowClockCycles = 2273; // 1760 Hz, from the baud rate generator

  static constexpr std::int64_t kBeepHertz = 2000; // not written down

  // The hard disk card's port 10.
  static constexpr std::uint8_t kSelect = 0x01;
  static constexpr std::uint8_t kRequestDma = 0x20;

  [[nodiscard]] std::size_t place(std::uint16_t address) const {
    return second_bank_ && address < kCommon ? kBankSize + address : address;
  }
  void map(int port) {
    switch (port >> 3) {
    case 0x80 >> 3:
      rom_in_ = false;
      break;
    case 0x88 >> 3:
      second_bank_ = false;
      break;
    default:
      second_bank_ = true;
      break;
    }
  }

  // ---- time ----
  void catch_up(std::int64_t time) {
    timers_.run_to(time);
    if (floppy_time_ < time) {
      fdc_.clock(static_cast<int>(time - floppy_time_));
      floppy_time_ = time;
    }
    floppy_interrupt_.follow(fdc_.int_pending());
    controller_.run_to(time);
    constexpr std::int64_t kCyclesPerMicrosecond = kCpuHz / 1'000'000;
    const std::int64_t microseconds = (time - clock_time_) / kCyclesPerMicrosecond;
    clock_.advance(microseconds);
    clock_time_ += microseconds * kCyclesPerMicrosecond;
    run_serial(time);
  }
  static void timer_ended(void* context, int channel, std::int64_t cycle) {
    auto& machine = *static_cast<Partner*>(context);
    if (channel == kDividerTimer) {
      machine.timers_.pulse_trigger(kMotorTimer, cycle);
    } else if (channel == kMotorTimer) {
      machine.set_motors(false);
    } else if (channel == kSecondDivider) {
      machine.timers_.pulse_trigger(kCascadedTimer, cycle);
    }
  }
  void set_motors(bool on) {
    motors_ = on;
    for (auto& drive : drives_) {
      drive.motor_on = on;
    }
  }

  // ---- the serial ports ----
  void run_serial(std::int64_t time) {
    constexpr std::array<std::int64_t, 2> kClocks = {std::int64_t{300} * 16, std::int64_t{9600} * 16};
    for (int channel = 0; channel < 2; ++channel) {
      const std::int64_t hertz = kClocks[static_cast<std::size_t>(channel)];
      std::int64_t clocks = time * hertz / kCpuHz - serial_time_ * hertz / kCpuHz;
      for (; clocks > 0 && serial_.tx_busy(channel); --clocks) {
        serial_.clock(channel);
      }
    }
    serial_time_ = time;
  }
  static void serial_sent(void* context, int channel, std::uint8_t character) {
    auto& machine = *static_cast<Partner*>(context);
    if (channel == kKeyboard) {
      machine.keyboard_.receive(character, machine.now());
    } else if (machine.has_printer_) {
      machine.print(character);
    }
  }
  static std::uint8_t read_serial(devices::Z80Dart& chip, int port) {
    return chip.read(port >> 1 & 1, (port & 1) != 0);
  }
  void run_beeper(std::int64_t time) {
    const bool on = time < keyboard_.beeps_until();
    if (!on) {
      beep_at_ = time;
      if (beeper_.level()) {
        beeper_.set_level(synth_, audio_time(), false);
      }
    } else if (time >= beep_at_) {
      beeper_.set_level(synth_, audio_time(), !beeper_.level());
      beep_at_ = time + kCpuHz / (2 * kBeepHertz);
    }
  }

  // ---- the hard disk's card, and the DMA controller's side of both controllers ----
  [[nodiscard]] bool disk_request() const { return (disk_port_ & kRequestDma) != 0; }
  std::uint8_t read_disk(int port) {
    if (port == 1) {
      const auto value = controller_.data();
      controller_.acknowledge(0, now());
      return value;
    }
    return static_cast<std::uint8_t>((controller_.request() ? 0x80 : 0) | (controller_.input() ? 0x40 : 0) |
                                     (controller_.message() ? 0x20 : 0) | (controller_.command() ? 0x10 : 0) |
                                     (controller_.busy() ? 0x08 : 0));
  }
  void write_disk(int port, std::uint8_t value) {
    if (port == 0) {
      if ((value & kSelect) != 0 && (disk_port_ & kSelect) == 0) {
        controller_.select(now());
      }
      disk_port_ = value;
    } else if (port == 1) {
      controller_.acknowledge(value, now());
    } else if (port == 2) {
      controller_.reset();
    }
  }
  std::uint8_t dma_in(std::uint16_t port) {
    if ((port & 0xF9) == 0xF1) {
      next_sync_ = now();
      return fdc_.dma_read();
    }
    return in(port);
  }
  void dma_out(std::uint16_t port, std::uint8_t value) {
    if ((port & 0xF9) == 0xF1) {
      next_sync_ = now();
      fdc_.dma_write(value);
    } else {
      out(port, value);
    }
  }

  // ---- CpmMachine's ----
  void power_on() override {
    for (std::size_t i = 0; i < ram_.size(); ++i) {
      ram_[i] = (i & 0x80) == 0 ? 0x00 : 0xFF;
    }
    keyboard_.reset();
    reset_machine();
  }
  void reset_button(bool down) override {
    if (down) {
      reset_machine();
    }
  }
  void reset_machine() {
    const auto time = now();
    catch_up(time);
    rom_in_ = true;
    second_bank_ = false;
    dma_wait_ = 0;
    disk_port_ = 0;
    floppy_interrupt_ = {};
    set_motors(false);
    timers_.reset();
    for (auto* chip : {&serial_, &second_serial_}) {
      chip->reset();
    }
    serial_.set_cts(kPrinter, has_printer_);
    serial_.set_dcd(kPrinter, has_printer_);
    serial_.set_cts(kKeyboard, true);
    pio_.reset();
    dma_.reset();
    card_.reset();
    controller_.reset();
    fdc_.reset();
    cpu_.Reset();
    next_sync_ = time;
  }
  void read_controls(const InputFrame& input) override { keyboard_.sample(input, now()); }

  // ---- MediaBay: the floppies, and the hard disk after them ----
  [[nodiscard]] devices::FluxDisk load_floppy(std::span<const std::uint8_t> image,
                                              const std::string& name) const override {
    return devices::load_cpm_disk(image, name, "idpartner", "idpartner");
  }
  [[nodiscard]] std::optional<Written> write_floppy(const devices::FluxDisk& disk,
                                                    const std::string& name) const override {
    auto file = devices::write_cpm_disk(disk, name, "idpartner", "img");
    if (!file) {
      return std::nullopt;
    }
    return Written{std::move(file->image), std::move(file->extension), file->converted, std::move(file->note)};
  }
  [[nodiscard]] bool hard_disk_slot(std::size_t slot) const { return winchester_ && slot == 1; }
  [[nodiscard]] devices::DiskImage* hard_disk() const {
    const auto* entry = hard_disks_.current_entry();
    return entry != nullptr ? entry->value.get() : nullptr;
  }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (!hard_disk_slot(slot)) {
      return Base::add(slot, std::move(image), std::move(name));
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    // A new image is all zeroes. CP/M's directory is empty only where it holds E5h.
    if (std::ranges::all_of(image, [](std::uint8_t value) { return value == 0; })) {
      std::ranges::fill(image, std::uint8_t{0xE5});
    }
    const auto index = hard_disks_.add(std::move(name), hash, devices::DiskImage::open(std::move(image)));
    if (!hard_disks_.current()) {
      select(slot, index);
    }
    return index;
  }
  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (!hard_disk_slot(slot)) {
      Base::select(slot, index);
      return;
    }
    catch_up_disks();
    hard_disks_.set_current(index);
    controller_.attach(hard_disk());
  }
  void remove(std::size_t slot, std::size_t index) override {
    if (!hard_disk_slot(slot)) {
      Base::remove(slot, index);
      return;
    }
    if (hard_disks_.current() == index) {
      select(slot, std::nullopt);
    }
    hard_disks_.remove(index);
  }
  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    return hard_disk_slot(slot) ? hard_disks_.names() : Base::queue(slot);
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    return hard_disk_slot(slot) ? hard_disks_.current() : Base::current(slot);
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (!hard_disk_slot(slot)) {
      return Base::written(slot, index);
    }
    if (index >= hard_disks_.size() || !hard_disks_.entries()[index].value->has_writes()) {
      return std::nullopt;
    }
    const auto& entry = hard_disks_.entries()[index];
    const bool compressed = entry.name.ends_with(".chd") || entry.name.ends_with(".CHD");
    return Written{entry.value->contents(), "img", compressed,
                   compressed ? "saved as a plain image: a CHD can't be written" : ""};
  }
  [[nodiscard]] bool light_on() const override { return Base::light_on() || controller_.busy(); }

  // ---- what the host sees ----
  void more_registers(std::vector<RegisterValue>& out) const override {
    out.push_back({"ROM in", rom_in_ ? 1u : 0u, 1});
    out.push_back({"Bank", second_bank_ ? 2u : 1u, 8});
  }
  void list_domains(std::vector<MemoryDomain*>& out) override {
    out.insert(out.end(), {&ram_domain_, &text_domain_, &graphics_domain_, &rom_domain_, &font_domain_});
  }
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"idpartner"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override { return keyboard_.lit(); }

  const bool winchester_;
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> font_;
  std::vector<std::uint8_t> gdp_font_;
  std::array<std::uint8_t, 2 * kBankSize> ram_{};
  idpartner::Keyboard keyboard_;
  GraphicsCard card_;
  devices::Z80Ctc timers_;
  devices::Z80Dart serial_; // SIOs, of which nothing here uses the synchronous modes
  devices::Z80Dart second_serial_;
  devices::Z80Pio pio_;
  devices::Z80Dma dma_;
  devices::Mm58167 clock_;
  devices::Upd765 fdc_;
  devices::XebecS1410 controller_{kCpuHz};
  emu::MediaQueue<std::shared_ptr<devices::DiskImage>> hard_disks_;
  devices::OneBitBeeper beeper_{"beeper"};
  FloppyInterrupt floppy_interrupt_;
  cpm::RetiWatch reti_;

  bool rom_in_ = true;
  bool second_bank_ = false;
  bool motors_ = false;
  std::int32_t dma_wait_ = 0;
  std::uint8_t disk_port_ = 0;
  std::int64_t floppy_time_ = 0;
  std::int64_t clock_time_ = 0;
  std::int64_t serial_time_ = 0;
  std::int64_t beep_at_ = 0;

  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain text_domain_{"Text RAM", card_.text_memory()};
  ByteSpanDomain graphics_domain_{"Graphics RAM", card_.graphics_memory()};
  ByteSpanDomain rom_domain_{"ROM", rom_, false};
  ByteSpanDomain font_domain_{"Character ROM", font_, false};
};

class PartnerFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return {{"wfg",
             "Partner WF/G",
             "Yugoslavia's business computer, with text, graphics and a hard disk.",
             {{"model", SettingValue(std::string("wfg"))}}},
            {"2fg",
             "Partner 2F/G",
             "The same computer with two floppy drives in place of the hard disk.",
             {{"model", SettingValue(std::string("2fg"))}}}};
  }
  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"idpartner",
                                "Iskra Delta Partner",
                                "Partner",
                                "Iskra Delta Partner",
                                "Vitrine contributors",
                                "A Yugoslav computer for CP/M Plus, with a graphics card.",
                                "Iskra Delta",
                                1983};
    return kInfo;
  }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr const char* kCpu = "Zilog Z80A, 4 MHz";
    static constexpr const char* kVideo =
        "80 or 132 columns by 26 (Signetics SCN2674) and 1024 by 512 dots (Thomson EF9367)";
    static constexpr ModelParts kParts[] = {
        {"wfg", kCpu, kVideo, "Beeper in the keyboard", "128K",
         "10M hard disk (Xebec S1410) and a 5.25-inch disk drive, 657K (Intel 8272A)"},
        {"2fg", kCpu, kVideo, "Beeper in the keyboard", "128K", "Two 5.25-inch disk drives, 657K (Intel 8272A)"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"idpartner.wfg",
         "Partner WF/G start-up ROM",
         true,
         {{"22b23969d38cf2b400be0042dbdd6f8cff2536be", 2048, "partnerwfg.e51", S::Ideal}}},
        {"idpartner.fg",
         "Partner 1F/G and 2F/G start-up ROM",
         false,
         {{"05379c75d6ceb338e49958576f3a1c844f202a00", 2048, "partner1fg.e51", S::Ideal}}},
        {"idpartner.font",
         "Partner graphics card character ROM",
         true,
         {{"7c7c2d855fdfb90c86ed47c1b33c354c922ed4d0", 4096, "gdp_chgi.ic46", S::Ideal}}},
        {"idpartner.gdpfont",
         "Thomson EF9365/EF9367 character ROM",
         true,
         {{"0f9a64d217a0f7f04ee0720d49c5b680ad0ae359", 480, "charset_ef9365.rom", S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Partner>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(idpartner::Keyboard::rows());
  }
};

} // namespace

const CoreFactory& idpartner_factory() {
  static const PartnerFactory factory;
  return factory;
}

} // namespace vitrine::cores
