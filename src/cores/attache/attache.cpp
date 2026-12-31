// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/skeleton/attache.cpp (BSD-3-Clause, copyright-holders Barry Rodewald)

// The Otrona Attache, a portable computer for CP/M of 1982 with a 5.5-inch tube and two drives. docs/attache.md has the
// details.
//
// One board: the Z80 with 64K in blocks of 8K that can lie anywhere, a CRT 5027 with memories of its own for the
// characters, their attributes and a picture of 320 by 240 dots, a uPD765A fed by a DMA controller, and a PIO behind
// which there are the keyboard, the sound chip, the clock and the battery's memory.

#include "cores/attache/attache.h"

#include "common/least.h"
#include "cores/attache/keyboard.h"
#include "cores/cpm/cpm_machine.h"
#include "cores/cpm/daisy_chain.h"
#include "cores/cpm/mono_screen.h"
#include "devices/io/i8237/i8237.h"
#include "devices/io/z80ctc/z80ctc.h"
#include "devices/io/z80dart/z80dart.h"
#include "devices/io/z80pio/z80pio.h"
#include "devices/rtc/msm5832/msm5832.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/storage/floppy/controllers/upd765/upd765.h"
#include "devices/storage/floppy/formats/cpm/cpm_disks.h"
#include "devices/video/crt5027/crt5027.h"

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

constexpr std::int64_t kCpuHz = 4'000'000;
constexpr std::int64_t kDotHz = 12'324'000;
constexpr int kFrameDots = 784 * 262; // with the ROM's setting of the CRT controller
constexpr int kColumns = 80;
constexpr int kRows = 24;
constexpr int kRowLines = 10;
constexpr int kWidth = kColumns * 8;
constexpr int kHeight = kRows * kRowLines;
constexpr std::size_t kRowBytes = 128; // of the display's memories
constexpr std::size_t kPlane = 32 * kRowBytes;
constexpr std::size_t kPlanes = 5;
constexpr std::size_t kBlock = 0x2000;
constexpr std::size_t kRomSize = 0x1000;

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model", "The machine.", "attache", {{"attache", "Otrona Attache"}});
    s.add_enum("rom", "ROM", "The revision of the start-up ROM.", "H", {{"H", "H"}, {"G", "G"}, {"F", "F"}});
    s.add_enum("printer", "Printer", "A printer on one of the two serial ports. What it prints is kept in a file.",
               "printer", {{"none", "None"}, {"printer", "Printer port"}, {"comm", "Communications port"}});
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
    s.add_int("sound_volume", "Sound", "The volume of the sound chip.", 60, 0, 100);
    return s;
  }();
  return schema;
}

std::vector<std::uint8_t> required_rom(const CoreCreateParams& params, const std::string& id, std::size_t size) {
  auto rom = params.firmware ? params.firmware(id) : std::nullopt;
  if (!rom || rom->size() != size) {
    throw std::runtime_error("The Attache needs its ROM \"" + id + "\": see the firmware manager");
  }
  return std::vector<std::uint8_t>(rom->begin(), rom->end());
}

std::string rom_id(const std::string& revision) {
  return revision == "G" ? "attache.romg" : revision == "F" ? "attache.romf" : "attache.rom";
}

class Attache final : public cpm::CpmMachine<Attache>, private SaveRam {
  using Base = cpm::CpmMachine<Attache>;

public:
  explicit Attache(const CoreCreateParams& params)
      : Base("Attache Controller", static_cast<double>(kCpuHz), {40, 2, 300, 400, 6, 15}),
        rom_(required_rom(params, rom_id(params.sync_settings.get_string("rom")), kRomSize)),
        font_(required_rom(params, "attache.font", 0x1000)), rows_(required_rom(params, "attache.attributes", 0x100)),
        keyboard_(controller_def_) {
    add_power_buttons();
    add_floppy_slots(2, {"imd", "td0", "dsk", "img", "hfe", "scp", "mfi", "com"});
    const auto& printer = params.sync_settings.get_string("printer");
    printer_channel_ = printer == "comm" ? 0 : printer == "printer" ? 1 : -1;
    has_printer_ = printer_channel_ >= 0;
    if (!clock_.start(params.sync_settings.get_string("clock_start"))) {
      throw std::runtime_error("The clock's start isn't a date and time (YYYY-MM-DD HH:MM:SS)");
    }
    fdc_.drives = {&drives_[0], &drives_[1], nullptr, nullptr};
    fdc_.configure_timing(kCpuHz);
    for (int channel = 0; channel < 4; ++channel) {
      dma_.set_dreq(channel, true);
    }
    pio_.in_pa = [this] { return read_port_a(); };
    pio_.in_pb = [this] { return read_port_b(); };
    pio_.out_pa = [this](std::uint8_t value) { port_a_ = value; };
    pio_.out_pb = [this](std::uint8_t value) { write_port_b(value); };
    serial_.set_transmit_listener(&Attache::serial_sent, this);
    timers_.set_zero_count_listener(&Attache::timer_ended, this);
    timers_.set_trigger_clock(0, kSerialClockCycles, 0);
    timers_.set_trigger_clock(1, kSerialClockCycles, 0);
    sound_.set_variant(devices::Ay3891x::Variant::AY_3_8912);
    sound_.set_pan(devices::Ay3891x::Pan::Mono);
    sound_.init_variable(static_cast<int>(kCpuHz / 2), static_cast<int>(kCpuHz));
    load_save_ram({});
    put_settings(params.settings);
    power_on();
  }

  // ---- Core ----
  [[nodiscard]] VideoView video() const override { return screen_.view(); }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{static_cast<std::uint64_t>(kDotHz), static_cast<std::uint64_t>(kFrameDots)};
  }
  void put_settings(const SettingsValues& settings) override {
    screen_.set_phosphor(settings.get_string("phosphor"));
    sound_.set_volume(static_cast<int>(settings.get_int("sound_volume")));
  }
  void sync_state(StateArchive& ar) override {
    ar.section("attache", 1, [&] {
      sync_common(ar);
      ar.section("machine", 1, [&] {
        ar.sync("latch", latch_);
        ar.sync("port_a", port_a_);
        ar.sync("port_b", port_b_);
        ar.sync("command", command_);
        ar.sync("reti_watch", reti_.last());
        ar.sync("frame_at", frame_at_);
        ar.sync("frame_part", frame_part_);
        ar.sync("floppy_time", floppy_time_);
        ar.sync("dma_time", dma_time_);
        ar.sync("clock_time", clock_time_);
        ar.sync("bus_held", bus_held_);
        ar.sync_array("blocks", std::span(blocks_));
        ar.sync_array("battery", std::span(battery_));
        ar.sync_array("ram", std::span(ram_));
        ar.sync_array("characters", std::span(characters_));
        ar.sync_array("attributes", std::span(attributes_));
        ar.sync_array("graphics", std::span(graphics_));
      });
      keyboard_.sync_state(ar);
      timers_.sync_state(ar);
      serial_.sync_state(ar);
      pio_.sync_state(ar);
      dma_.sync_state(ar);
      crt_.sync_state(ar);
      clock_.sync_state(ar, "clock");
      sound_.sync_state(ar);
      fdc_.sync_state(ar);
      sync_disks(ar);
    });
  }

  // ---- the bus ----
  std::uint8_t fetch(std::uint16_t address) {
    const auto opcode = peek_bus(address);
    if (reti_.fetched(opcode)) {
      cpm::daisy_reti(timers_, serial_);
      next_sync_ = now();
    }
    return opcode;
  }
  std::uint8_t read(std::uint16_t address) { return peek_bus(address); }
  void write(std::uint16_t address, std::uint8_t value) { ram_[place(address)] = value; }
  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t address) const {
    return address < kRomSize && (latch_ & kRomOut) == 0 ? rom_[address] : ram_[place(address)];
  }
  void poke_bus(std::uint16_t address, std::uint8_t value) { write(address, value); }

  std::uint8_t in(std::uint16_t port) {
    const auto time = now();
    catch_up(time);
    next_sync_ = time;
    const int reg = port & 0xFF;
    switch (reg) {
    case 0xEE:
      return 0xFF;
    case 0xEF:
      return dma_.read(0x0F);
    case 0xF0:
    case 0xF1:
    case 0xF2:
    case 0xF3:
      return serial_.read(reg >> 1 & 1, (reg & 1) != 0);
    case 0xF4:
    case 0xF5:
    case 0xF6:
    case 0xF7:
      return timers_.read(reg & 3, time);
    case 0xF8:
    case 0xF9:
    case 0xFA:
    case 0xFB:
      return pio_.read_alt(reg & 3);
    case 0xFC:
      return fdc_.read_status();
    case 0xFD:
      return fdc_.read_data();
    case 0xFE:
      return read_display(port >> 8);
    case 0xFF:
      return static_cast<std::uint8_t>((port >> 8 & 0xE0) | blocks_[port >> 13]);
    default:
      return reg >= 0xE0 && reg < 0xEE ? dma_.read(reg & 15) : 0xFF;
    }
  }
  void out(std::uint16_t port, std::uint8_t value) {
    const auto time = now();
    catch_up(time);
    next_sync_ = time;
    const int reg = port & 0xFF;
    switch (reg) {
    case 0xEE:
      command_ = value;
      break;
    case 0xEF:
      dma_.write(0x0F, value);
      break;
    case 0xF0:
    case 0xF1:
    case 0xF2:
    case 0xF3:
      serial_.write(reg >> 1 & 1, (reg & 1) != 0, value);
      break;
    case 0xF4:
    case 0xF5:
    case 0xF6:
    case 0xF7:
      timers_.write(reg & 3, value, time);
      break;
    case 0xF8:
    case 0xF9:
    case 0xFA:
    case 0xFB:
      pio_.write_alt(reg & 3, value);
      break;
    case 0xFD:
      fdc_.write_data(value);
      break;
    case 0xFE:
      write_display(port >> 8, value);
      break;
    case 0xFF: // which of the 8K blocks of the memory lies where; the place is in the port's upper address
      blocks_[port >> 13] = value & 7;
      break;
    default:
      if (reg >= 0xE0 && reg < 0xEE) {
        dma_.write(reg & 15, value);
      }
      break;
    }
  }
  std::uint8_t acknowledge() {
    next_sync_ = now();
    return cpm::daisy_acknowledge(timers_, serial_).value_or(0xFF);
  }

  [[nodiscard]] bool bus_taken() const { return bus_held_; }
  void catch_up_disks() { run_floppy(now()); }

  // Everything beside the CPU up to now.
  void sync() {
    const auto time = now();
    if (time >= frame_at_) {
      end_frame();
    }
    catch_up(time);
    cpu_.FlagI = cpm::daisy_request(timers_, serial_);
    constexpr std::int64_t kSliceCycles = 32;
    next_sync_ = dma_.active() ? time + 1 : least(frame_at_, timers_.next_event(), time + kSliceCycles);
    next_sync_ = std::max(next_sync_, time + 1);
  }

  // ---- the DMA controller's bus (devices/io/i8237/i8237.h) ----
  std::uint8_t dma_memory_read(int /*channel*/, std::uint16_t address) { return peek_bus(address); }
  void dma_memory_write(int /*channel*/, std::uint16_t address, std::uint8_t value) { write(address, value); }
  std::uint8_t dma_device_read(int channel) {
    if (channel != kFloppyChannel) {
      return 0xFF;
    }
    const auto value = fdc_.dma_read();
    request_dma();
    return value;
  }
  void dma_device_verify(int channel) { static_cast<void>(dma_device_read(channel)); }
  void dma_device_write(int channel, std::uint8_t value) {
    if (channel == kFloppyChannel) {
      fdc_.dma_write(value);
      request_dma();
    }
  }
  void dma_end(int /*channel*/) { fdc_.terminal_count(); }

private:
  static constexpr int kFloppyChannel = 0;
  static constexpr int kSerialClockCycles = 13; // 8 MHz / 26, for the timers that divide it for the serial ports
  static constexpr int kFrameTimer = 2;
  static constexpr int kFloppyTimer = 3;

  // The latch behind the PIO. Its upper five bits are the picture's brightness, which isn't modelled.
  static constexpr std::uint8_t kMotors = 0x01;
  static constexpr std::uint8_t kGraphicsOn = 0x02;
  static constexpr std::uint8_t kRomOut = 0x04;

  // What TIME notes in the battery's memory when the clock has been set, and where.
  static constexpr std::size_t kClockSetPlace = 3;
  static constexpr std::array<std::uint8_t, 2> kClockSet{0x0E, 0x05};

  // The PIO's port B: bits 0 and 1 are the upper address of the battery's memory, 2 to 4 say what port A is for, and
  // the others are below.
  static constexpr std::uint8_t kIdle = 0x20;
  static constexpr std::uint8_t kKeyboardLine = 0x40;
  static constexpr std::uint8_t kKeyboardClock = 0x80;
  enum class Use : std::uint8_t {
    kSoundRegister,
    kSoundData,
    kClockRead,
    kClockWrite,
    kBatteryWrite,
    kBatteryRead,
    kLatch,
    kNothing,
  };
  [[nodiscard]] Use use() const { return static_cast<Use>(port_b_ >> 2 & 7); }

  // The attributes of a character.
  enum Attribute : std::uint8_t {
    kReversed = 0x04,
    kBright = 0x08,
    kWide = 0x10,
    kUnderlined = 0x20,
    kRaised = 0x40,
    kLowered = 0x80, // with kRaised: struck through
  };

  [[nodiscard]] std::size_t place(std::uint16_t address) const {
    return blocks_[address / kBlock] * kBlock + address % kBlock;
  }

  // ---- time ----
  void catch_up(std::int64_t time) {
    clock_.advance(static_cast<std::uint64_t>(time - clock_time_));
    clock_time_ = time;
    timers_.run_to(time);
    run_floppy(time);
  }
  void end_frame() {
    draw();
    frame_done_ = true;
    const bool set_up = crt_.running() && crt_.line_characters() > kColumns && crt_.frame_lines() >= kHeight;
    const std::int64_t dots = set_up ? std::int64_t{crt_.line_characters()} * 8 * crt_.frame_lines() : kFrameDots;
    frame_part_ += dots * kCpuHz;
    frame_at_ += frame_part_ / kDotHz;
    frame_part_ %= kDotHz;
    timers_.pulse_trigger(kFrameTimer, now());
  }
  static void timer_ended(void* context, int channel, std::int64_t /*cycle*/) {
    auto& serial = static_cast<Attache*>(context)->serial_;
    if (channel < 2 && serial.tx_busy(channel)) {
      serial.clock(channel);
    }
  }
  static void serial_sent(void* context, int channel, std::uint8_t character) {
    auto& machine = *static_cast<Attache*>(context);
    if (channel == machine.printer_channel_) {
      machine.print(character);
    }
  }
  void before_audio(std::uint32_t cycles) override { sound_.end_frame(synth_, static_cast<int>(cycles)); }

  // ---- the PIO ----
  [[nodiscard]] std::size_t battery_place() const {
    return static_cast<std::size_t>((port_b_ & 3) << 4 | port_a_ >> 4);
  }
  std::uint8_t read_port_a() {
    constexpr std::uint8_t kPulledUp = 0xF0; // both memories have four bits
    if ((port_b_ & kIdle) == 0 && use() == Use::kClockRead) {
      return kPulledUp | clock_.data();
    }
    if ((port_b_ & kIdle) == 0 && use() == Use::kBatteryRead) {
      return kPulledUp | battery_[battery_place()];
    }
    return 0xFF;
  }
  std::uint8_t read_port_b() {
    polled_ = true;
    return static_cast<std::uint8_t>((port_b_ & ~kKeyboardLine) | (keyboard_.line() ? kKeyboardLine : 0));
  }
  void write_port_b(std::uint8_t value) {
    const bool was_idle = (port_b_ & kIdle) != 0;
    port_b_ = value;
    const bool idle = (value & kIdle) != 0;
    keyboard_.set_clock((value & kKeyboardClock) != 0);
    const bool reads_clock = !idle && use() == Use::kClockRead;
    const bool writes_clock = !idle && use() == Use::kClockWrite;
    clock_.set_data(port_a_ & 0x0F);
    clock_.set_lines(port_a_ >> 4, reads_clock || writes_clock, reads_clock, writes_clock);
    if (idle || !was_idle) {
      return;
    }
    switch (use()) {
    case Use::kSoundRegister:
      sound_.select_register(port_a_);
      break;
    case Use::kSoundData:
      sound_.update(synth_, static_cast<int>(audio_time()));
      sound_.write(port_a_);
      break;
    case Use::kBatteryWrite:
      battery_[battery_place()] = port_a_ & 0x0F;
      break;
    case Use::kLatch:
      set_latch(port_a_);
      break;
    default:
      break;
    }
  }
  void set_latch(std::uint8_t value) {
    latch_ = value;
    for (auto& drive : drives_) {
      drive.motor_on = (value & kMotors) != 0;
    }
  }

  // ---- the disks ----
  // The requests are active low, and the controller is set up for that.
  void request_dma() { dma_.set_dreq(kFloppyChannel, !fdc_.data_request()); }
  void run_floppy(std::int64_t time) {
    constexpr std::int64_t kDmaCycles = 2; // of the CPU, in one of the DMA controller's
    if (floppy_time_ < time) {
      fdc_.clock(static_cast<int>(time - floppy_time_));
      floppy_time_ = time;
    }
    request_dma();
    while (dma_time_ + kDmaCycles <= time && dma_.active()) {
      dma_.set_hlda(dma_.hrq());
      dma_.clock(*this);
      dma_time_ += kDmaCycles;
    }
    dma_time_ = dma_.active() ? dma_time_ : time;
    bus_held_ = dma_.active() && dma_.hrq();
    timers_.set_trigger(kFloppyTimer, fdc_.int_pending(), time);
  }

  // ---- the picture ----
  // The command's upper three bits choose a memory: the graphics' five planes, the CRT controller, the attributes or
  // the characters. The others are the row, and the column comes on the upper half of the port's address.
  std::uint8_t* display_byte(int column) {
    const std::size_t at = (command_ & 0x1F) * kRowBytes + static_cast<std::size_t>(column & 0x7F);
    switch (command_ >> 5) {
    case 5:
      return nullptr;
    case 6:
      return &attributes_[at];
    case 7:
      return &characters_[at];
    default:
      return &graphics_[(command_ >> 5) * kPlane + at];
    }
  }
  std::uint8_t read_display(int column) {
    const auto* byte = display_byte(column);
    return byte != nullptr ? *byte : crt_.read(command_ & 0x0F);
  }
  void write_display(int column, std::uint8_t value) {
    if (auto* byte = display_byte(column); byte != nullptr) {
      *byte = value;
    } else {
      crt_.write(command_ & 0x0F, value);
    }
  }

  // The line of the character ROM that is shown on a line of a row. A PROM says, from the attributes that raise and
  // lower a character by a line, and underline it or strike it through: the ROM's last line is full.
  [[nodiscard]] std::size_t font_line(int line, std::uint8_t attribute) const {
    const auto at = static_cast<std::size_t>((line & 7) << 5 | (attribute >> 4 & 0x0E) | line >> 3);
    return rows_[at] & 0x0F;
  }
  void draw() {
    const int top = crt_.top_row();
    for (int row = 0; row < kRows; ++row) {
      const auto memory_row = static_cast<std::size_t>((top + row) % kRows);
      for (int line = 0; line < kRowLines; ++line) {
        draw_line(row, memory_row, line);
      }
    }
  }
  void draw_line(int row, std::size_t memory_row, int line) {
    std::uint32_t* out = screen_.line(row * kRowLines + line);
    int wide = 0; // how many wide characters there are before this one: each fills two places
    for (std::size_t column = 0; column < kColumns; ++column) {
      const auto at = memory_row * kRowBytes + column;
      const auto attribute = attributes_[at];
      int dots = font_[characters_[at] * std::size_t{16} + font_line(line, attribute)];
      // the BIOS puts the cursor one further on than it is: the chip is ahead of the characters by as much
      if (crt_.cursor_row() == static_cast<int>(memory_row) && crt_.cursor_column() == static_cast<int>(column) + 1) {
        dots ^= 0xFF;
      }
      if ((attribute & kReversed) != 0) {
        dots ^= 0xFF;
      }
      wide = (attribute & kWide) != 0 ? wide + 1 : 0;
      if (wide != 0) {
        dots = widened((wide & 1) != 0 ? dots >> 4 : dots & 0x0F);
      }
      const auto shade = (attribute & kBright) != 0 ? cpm::MonoScreen::kBright : cpm::MonoScreen::kDim;
      const int picture = crt_.running() && (latch_ & kGraphicsOn) != 0 ? picture_dots(row, column, line) : 0;
      if (!crt_.running()) {
        dots = 0;
      }
      for (int dot = 7; dot >= 0; --dot) {
        const bool lit = (dots >> dot & 1) != 0;
        const bool drawn = (picture >> dot & 1) != 0;
        *out++ = screen_.ink(lit ? shade : drawn ? cpm::MonoScreen::kDim : cpm::MonoScreen::kDark);
      }
    }
  }
  // Four dots as eight.
  [[nodiscard]] static int widened(int dots) {
    int out = 0;
    for (int bit = 0; bit < 4; ++bit) {
      out |= (dots >> bit & 1) * 3 << (2 * bit);
    }
    return out;
  }
  // A byte of the graphics is two lines of four dots, which are twice as wide as the text's.
  [[nodiscard]] int picture_dots(int row, std::size_t column, int line) const {
    const auto byte =
        graphics_[static_cast<std::size_t>(line / 2) * kPlane + static_cast<std::size_t>(row) * kRowBytes + column];
    return widened((line & 1) == 0 ? byte >> 4 : byte & 0x0F);
  }

  // ---- CpmMachine's ----
  void power_on() override {
    for (std::size_t i = 0; i < ram_.size(); ++i) {
      ram_[i] = (i & 0x80) == 0 ? 0x00 : 0xFF;
    }
    characters_.fill(' ');
    attributes_.fill(0);
    graphics_.fill(0);
    crt_.reset();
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
    for (std::size_t i = 0; i < blocks_.size(); ++i) {
      blocks_[i] = static_cast<std::uint8_t>(i);
    }
    command_ = 0;
    port_a_ = port_b_ = 0xFF;
    set_latch(0);
    pio_.reset();
    timers_.reset();
    serial_.reset();
    for (int channel = 0; channel < 2; ++channel) {
      serial_.set_cts(channel, channel == printer_channel_);
      serial_.set_dcd(channel, channel == printer_channel_);
    }
    dma_.reset();
    bus_held_ = false;
    sound_.reset();
    fdc_.reset();
    cpu_.Reset();
    next_sync_ = time;
  }
  void read_controls(const InputFrame& input) override { keyboard_.sample(input); }

  [[nodiscard]] devices::FluxDisk load_floppy(std::span<const std::uint8_t> image,
                                              const std::string& name) const override {
    return devices::load_cpm_disk(image, name, "attache", "attache");
  }
  [[nodiscard]] std::optional<Written> write_floppy(const devices::FluxDisk& disk,
                                                    const std::string& name) const override {
    auto file = devices::write_cpm_disk(disk, name, "attache", "dsk img");
    if (!file) {
      return std::nullopt;
    }
    return Written{std::move(file->image), std::move(file->extension), file->converted, std::move(file->note)};
  }
  void more_registers(std::vector<RegisterValue>& out) const override { out.push_back({"Latch", latch_, 8}); }
  void list_domains(std::vector<MemoryDomain*>& out) override {
    out.insert(out.end(), {&ram_domain_, &characters_domain_, &attributes_domain_, &graphics_domain_, &battery_domain_,
                           &rom_domain_, &font_domain_});
  }
  [[nodiscard]] void* query_service(ServiceId id) override {
    return id == ServiceId::SaveRam ? static_cast<SaveRam*>(this) : Base::query_service(id);
  }

  // ---- SaveRam: what the battery keeps ----
  [[nodiscard]] std::string save_ram_name() const override { return "Attache-cmos"; }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override { return {battery_.begin(), battery_.end()}; }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    battery_.fill(0);
    std::ranges::copy(kClockSet, battery_.begin() + kClockSetPlace); // it is: from the setting
    if (data.size() == battery_.size()) {
      std::ranges::transform(data, battery_.begin(),
                             [](std::uint8_t v) { return static_cast<std::uint8_t>(v & 0x0F); });
    }
  }

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"attache"}; }

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> font_;
  std::vector<std::uint8_t> rows_;
  std::array<std::uint8_t, 0x10000> ram_{};
  std::array<std::uint8_t, kPlane> characters_{};
  std::array<std::uint8_t, kPlane> attributes_{};
  std::array<std::uint8_t, kPlanes * kPlane> graphics_{};
  std::array<std::uint8_t, 64> battery_{}; // four bits each
  attache::Keyboard keyboard_;
  devices::Crt5027 crt_;
  devices::Z80Ctc timers_;
  devices::Z80Dart serial_; // an SIO, of which nothing here uses the synchronous modes
  devices::Z80Pio pio_;
  devices::I8237A<> dma_;
  devices::Msm5832 clock_{static_cast<std::uint32_t>(kCpuHz)};
  devices::Ay3891x sound_;
  devices::Upd765 fdc_;
  cpm::MonoScreen screen_{kWidth, kHeight, 16, 10};
  cpm::RetiWatch reti_;
  int printer_channel_ = -1; // of the serial chip

  std::array<std::uint8_t, 8> blocks_{};
  std::uint8_t latch_ = 0;
  std::uint8_t port_a_ = 0xFF;
  std::uint8_t port_b_ = 0xFF;
  std::uint8_t command_ = 0;
  std::int64_t frame_at_ = 0;
  std::int64_t frame_part_ = 0;
  std::int64_t floppy_time_ = 0;
  std::int64_t dma_time_ = 0;
  std::int64_t clock_time_ = 0;
  bool bus_held_ = false;

  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain characters_domain_{"Characters", characters_};
  ByteSpanDomain attributes_domain_{"Attributes", attributes_};
  ByteSpanDomain graphics_domain_{"Graphics", graphics_};
  ByteSpanDomain battery_domain_{"CMOS RAM", battery_};
  ByteSpanDomain rom_domain_{"ROM", rom_, false};
  ByteSpanDomain font_domain_{"Character ROM", font_, false};
};

class AttacheFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return {{"attache",
             "Otrona Attache",
             "A small portable with a green 5.5-inch screen and two drives of 360K, for CP/M.",
             {{"model", SettingValue(std::string("attache"))}}}};
  }
  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"attache",
                                "Otrona Attache",
                                "Attache",
                                "Otrona Attache",
                                "Vitrine contributors",
                                "Otrona's portable CP/M computer, with graphics, a sound chip and a clock.",
                                "Otrona",
                                1982};
    return kInfo;
  }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"attache", "Zilog Z80A, 4 MHz", "80 columns by 24 and 320 by 240 dots (SMC CRT 5027)",
         "General Instrument AY-3-8912", "64K", "Two 5.25-inch disk drives, 360K (NEC uPD765A)"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"attache.rom",
         "Attache start-up ROM, revision H",
         true,
         {{"d526cf23bfe0f8f9bcde812cd864a2a4cbc8b673", 4096, "u252revh.bin", S::Ideal}}},
        {"attache.font",
         "Attache character ROM",
         true,
         {{"7b9e9db575e77ce2f479eb9ae913528e4f0d125d", 4096, "u416vid.bin", S::Ideal}}},
        {"attache.attributes",
         "Attache attribute PROM",
         true,
         {{"43450c747db1394466eabe5c26a61bf75a4f3b52", 256, "u413.bin", S::Ideal}}},
        {"attache.romg",
         "Attache start-up ROM, revision G",
         false,
         {{"845afd9ed2fd2b28c39921d8f2ba99e5295e0330", 4096, "u252revg.bin", S::Ideal}}},
        {"attache.romf",
         "Attache start-up ROM, revision F",
         false,
         {{"5b1b348301b2f76b1f250ba68bb8733fc15d18c2", 4096, "u252revf.bin", S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Attache>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(attache::Keyboard::rows());
  }
};

} // namespace

const CoreFactory& attache_factory() {
  static const AttacheFactory factory;
  return factory;
}

} // namespace vitrine::cores
