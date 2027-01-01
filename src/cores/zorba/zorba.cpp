// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/skeleton/zorba.cpp (BSD-3-Clause, copyright-holders Robbbert, Vas Crabb)

// The Zorba, a portable computer for CP/M that Telcon, Modular Micros and Gemini sold in turn. docs/zorba.md has the
// details.
//
// One board: the Z80 with 64K, an 8275 whose characters the DMA controller fetches from that memory, a WD1793, three
// serial chips (a modem, a printer and the keyboard), and two PIAs. The start-up ROM lies over the first 16K until it
// has copied itself into the RAM.

#include "cores/zorba/zorba.h"

#include "cores/cpm/cpm_machine.h"
#include "cores/cpm/floppy_board.h"
#include "cores/cpm/mono_screen.h"
#include "cores/zorba/keyboard.h"
#include "devices/io/i8251/i8251.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/mc6821/pia6821.h"
#include "devices/io/z80dma/z80dma.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/floppy/formats/cpm/cpm_disks.h"
#include "devices/video/i8275/i8275.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;

constexpr std::int64_t kCpuHz = 4'000'000;
constexpr std::size_t kRamSize = 0x10000;
constexpr std::size_t kRomSize = 0x1000;
constexpr std::uint16_t kRomEnd = 0x4000; // the empty rest of its socket reads as FF
constexpr std::size_t kFontSize = 0x1000;

// The picture: the 8275 counts characters of eight dots at 14.31818 MHz, and the BIOS sets it to 80 columns by 25 of 11
// lines, in 110 by 27.
constexpr std::int64_t kDotHz = 14'318'180;
constexpr int kCellWidth = 8;
constexpr int kColumns = 80;
constexpr int kWidth = kColumns * kCellWidth;
constexpr int kHeight = 25 * 11;
constexpr std::int64_t kFrameCharacters = std::int64_t{110} * 27 * 11;
constexpr std::int64_t kFrameCycles = kFrameCharacters * kCellWidth * kCpuHz / kDotHz;

constexpr devices::FloppyDriveProfile kDrive{40, 2, 300, 400, 6, 15};

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("printer", "Printer", "Where a printer is. What it prints is kept in a file.", "serial",
               {{"none", "None"}, {"parallel", "Parallel port"}, {"serial", "Serial port"}});
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    cpm::add_phosphor_setting(s, "Green");
    s.add_int("speaker_volume", "Beeper", "The volume of the beeper.", 50, 0, 100);
    return s;
  }();
  return schema;
}

std::vector<std::uint8_t> required_rom(const CoreCreateParams& params, const std::string& id, std::size_t size) {
  auto rom = params.firmware ? params.firmware(id) : std::nullopt;
  if (!rom || rom->size() != size) {
    throw std::runtime_error("The Zorba needs its ROM \"" + id + "\": see the firmware manager");
  }
  return std::vector<std::uint8_t>(rom->begin(), rom->end());
}

class Zorba final : public cpm::CpmMachine<Zorba>, private devices::I8275Host {
  using Base = cpm::CpmMachine<Zorba>;

public:
  explicit Zorba(const CoreCreateParams& params)
      : Base("Zorba Controller", static_cast<double>(kCpuHz), kDrive),
        rom_(required_rom(params, "zorba.rom", kRomSize)), font_(required_rom(params, "zorba.font", kFontSize)),
        keyboard_(controller_def_, kCpuHz), crtc_(static_cast<devices::I8275Host&>(*this), kCellWidth),
        floppy_(drives_, kCpuHz) {
    add_power_buttons();
    add_floppy_slots(2, {"imd", "td0", "dsk", "img", "hfe", "scp", "mfi", "com"});
    add_serial_slot();
    const auto& printer = params.sync_settings.get_string("printer");
    parallel_printer_ = printer == "parallel";
    serial_printer_ = printer == "serial";
    has_printer_ = parallel_printer_ || serial_printer_;
    // nothing is on the IEEE-488 port, whose lines are pulled up
    ieee_pia_.a.in_source = ieee_pia_.b.in_source = 0xFF;
    put_settings(params.settings);
    power_on();
  }

  // ---- Core ----
  [[nodiscard]] VideoView video() const override { return screen_.view(); }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{static_cast<std::uint64_t>(kDotHz), static_cast<std::uint64_t>(kFrameCharacters * kCellWidth)};
  }
  void put_settings(const SettingsValues& settings) override {
    screen_.set_phosphor(settings.get_string("phosphor"));
    beeper_.set_volume(static_cast<int>(settings.get_int("speaker_volume")));
  }
  void sync_state(StateArchive& ar) override {
    ar.section("zorba", 2, [&] {
      sync_common(ar);
      ar.section("machine", 1, [&] {
        ar.sync("rom_in", rom_in_);
        ar.sync("interrupt_mask", interrupt_mask_);
        ar.sync("dma_wait", dma_wait_);
        ar.sync("picture_drq", picture_drq_);
        ar.sync("picture_irq", picture_irq_);
        ar.sync("retrace", retrace_);
        ar.sync("frame_at", frame_at_);
        ar.sync("timer_at", timer_at_);
        ar.sync("beep_at", beep_at_);
        ar.sync("strobe", strobe_);
        ar.sync_array("serial_clocks", std::span(serial_clocks_));
        ar.sync_array("ram", std::span(ram_));
      });
      keyboard_.sync_state(ar);
      crtc_.sync_state(ar);
      dma_.sync_state(ar);
      timer_.sync_state(ar);
      for (auto& chip : serial_) {
        chip.sync_state(ar);
      }
      port_pia_.sync_state(ar);
      ieee_pia_.sync_state(ar);
      beeper_.sync_state(ar);
      floppy_.sync_state(ar);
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
  void write(std::uint16_t address, std::uint8_t value) { ram_[address] = value; }
  std::uint8_t in(std::uint16_t port) {
    const auto time = now();
    next_sync_ = time;
    switch ((port & 0xFF) >> 2) {
    case 0x00 >> 2:
      catch_up_timer(time);
      return timer_.read(port & 3);
    case 0x04 >> 2:
      rom_in_ = (port & 3) == 0 || (rom_in_ && (port & 3) != 1);
      return 0;
    case 0x10 >> 2:
      return (port & 2) == 0 ? crtc_.read(port & 1) : 0xFF;
    case 0x20 >> 2:
    case 0x24 >> 2:
      return read_serial(port & 7);
    case 0x30 >> 2:
      return (port & 3) == 0 ? dma_.read() : 0xFF;
    case 0x40 >> 2:
      return floppy_.read(port & 3, time);
    case 0x50 >> 2:
      return port_pia_.read(port & 3, time);
    case 0x60 >> 2:
      return ieee_pia_.read(port & 3, time);
    default:
      return 0xFF;
    }
  }
  void out(std::uint16_t port, std::uint8_t value) {
    const auto time = now();
    next_sync_ = time;
    switch ((port & 0xFF) >> 2) {
    case 0x00 >> 2:
      catch_up_timer(time);
      timer_.write(port & 3, value);
      break;
    case 0x04 >> 2:
      rom_in_ = (port & 3) == 0 || (rom_in_ && (port & 3) != 1);
      break;
    case 0x10 >> 2:
      if ((port & 2) == 0) {
        crtc_.write(port & 1, value);
      }
      break;
    case 0x20 >> 2:
    case 0x24 >> 2:
      write_serial(port & 7, value);
      break;
    case 0x30 >> 2:
      if ((port & 3) == 0) {
        dma_.write(value);
      }
      break;
    case 0x40 >> 2:
      floppy_.write(port & 3, value, time);
      break;
    case 0x50 >> 2:
      port_pia_.write(port & 3, value, time);
      port_written();
      break;
    case 0x60 >> 2:
      ieee_pia_.write(port & 3, value, time);
      break;
    default:
      break;
    }
  }
  std::uint8_t acknowledge() {
    next_sync_ = now();
    constexpr std::uint8_t kFloppyVector = 0x80;
    constexpr std::uint8_t kOtherVector = 0x84; // the PROM's others aren't known: its only dump is bad
    constexpr std::uint8_t kModemVector = 0x88;
    if (floppy_.intrq() || floppy_.drq()) {
      return kFloppyVector;
    }
    return serial_request(kModem) ? kModemVector : kOtherVector;
  }
  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t address) const {
    if (rom_in_ && address < kRomEnd) {
      return address < kRomSize ? rom_[address] : 0xFF;
    }
    return ram_[address];
  }
  void poke_bus(std::uint16_t address, std::uint8_t value) { write(address, value); }

  void catch_up_disks() { floppy_.catch_up(now()); }

  // The DMA controller, for a T-state: true while it has the bus.
  bool bus_taken() {
    if (dma_wait_ > 0) {
      --dma_wait_;
      return true;
    }
    if (!dma_.ready(picture_drq_)) {
      return false;
    }
    const std::uint8_t value = dma_.source_io() ? in(dma_.source()) : read(dma_.source());
    if (dma_.transfers()) {
      if (!dma_.destination_io()) {
        write(dma_.destination(), value);
      } else if ((dma_.destination() & 0xFF) == kPicturePort) {
        crtc_.dack_write(value); // the transfer is the 8275's acknowledgement
      } else {
        out(dma_.destination(), value);
      }
    }
    dma_wait_ = dma_.complete(value) - 1;
    return true;
  }

  // Everything beside the CPU up to now.
  void sync() {
    const auto time = now();
    crtc_.run_to(time * (kDotHz / 20) / (kCpuHz / 20 * kCellWidth));
    const bool retrace = crtc_.vrtc();
    // a frame ends as the picture does, except while the 8275 isn't set up
    if ((retrace && !retrace_ && time >= frame_at_ + kFrameCycles / 2) || time >= frame_at_ + kLongestFrame) {
      frame_at_ = time;
      frame_done_ = true;
    }
    retrace_ = retrace;
    if (time >= timer_at_ + kTimerCycles) {
      catch_up_timer(time);
      run_serial(time);
    }
    if (time >= port_pia_.next_event()) {
      port_pia_.run_events(time);
      port_written();
    }
    if (time >= ieee_pia_.next_event()) {
      ieee_pia_.run_events(time);
    }
    if (time >= beep_at_) {
      const bool on = (port_pia_.value_a() & kBeep) != 0;
      beeper_.set_level(synth_, audio_time(), on && !beeper_.level());
      beep_at_ = on ? time + kCpuHz / (2 * kBeepHertz) : kNever;
    }
    polled_ = true; // the keyboard looks at its keys all the time, whatever the program does
    floppy_.catch_up(time);
    cpu_.FlagI = floppy_.intrq() || floppy_.drq() || dma_.interrupt() || picture_irq_ || ieee_pia_.irqa() ||
                 ieee_pia_.irqb() || serial_request(kModem) || serial_request(kPrinter) || serial_request(kKeyboard);
    next_sync_ = time + kSliceCycles;
  }

private:
  enum Serial : std::size_t { kModem, kPrinter, kKeyboard };

  // The first PIA's port A.
  static constexpr std::uint8_t kDriveA = 0x01; // low: chosen
  static constexpr std::uint8_t kDriveB = 0x02;
  static constexpr std::uint8_t kMotorsOff = 0x10;
  static constexpr std::uint8_t kFirstSide = 0x20;
  static constexpr std::uint8_t kSingleDensity = 0x40;
  static constexpr std::uint8_t kBeep = 0x80;

  static constexpr std::uint8_t kPicturePort = 0x10;
  static constexpr std::int64_t kNever = INT64_MAX;
  static constexpr std::int64_t kSliceCycles = 8;
  static constexpr std::int64_t kTimerCycles = 256;
  static constexpr int kTimerClocks = 2; // 8 MHz
  static constexpr std::int64_t kTimerHz = 8'000'000; // 8254's input clock
  static constexpr std::int64_t kLongestFrame = kFrameCycles * 5 / 4;
  static constexpr std::int64_t kBeepHertz = 800;

  void power_on() override {
    for (std::size_t i = 0; i < ram_.size(); ++i) {
      ram_[i] = (i & 0x80) == 0 ? 0x00 : 0xFF;
    }
    timer_.reset();
    for (int channel = 0; channel < 3; ++channel) {
      timer_.gate(channel, true);
    }
    keyboard_.reset();
    crtc_.reset();
    reset_machine();
  }
  void reset_button(bool down) override {
    if (down) {
      reset_machine();
    }
  }
  void reset_machine() {
    rom_in_ = true;
    interrupt_mask_ = 0;
    dma_wait_ = 0;
    dma_.reset();
    for (auto& chip : serial_) {
      chip.reset();
    }
    serial_file_.rewind();
    serial_plugged();
    port_pia_.reset();
    ieee_pia_.reset();
    strobe_ = port_pia_.cb2();
    beep_at_ = kNever;
    floppy_.reset(now());
    port_written();
    cpu_.Reset();
    next_sync_ = now();
  }

  // ---- the serial chips, clocked by the timer ----
  void catch_up_timer(std::int64_t time) {
    const auto clocks = static_cast<int>((time - timer_at_) * kTimerClocks);
    timer_at_ = time;
    for (std::size_t channel = 0; channel < serial_.size(); ++channel) {
      serial_clocks_[channel] += timer_.clock(static_cast<int>(channel), clocks);
    }
  }
  void run_serial(std::int64_t time) {
    receive_serial(time);
    for (std::size_t n = 0; n < serial_.size(); ++n) {
      serial_[n].run_to(serial_clocks_[n]);
      const int sent = serial_[n].take_sent();
      if ((n == kModem || n == kPrinter) && sent >= 0 && serial_printer_) {
        print(static_cast<std::uint8_t>(sent));
      }
      if ((n == kModem || n == kPrinter) && sent >= 0) {
        serial_file_.heard(static_cast<std::uint8_t>(sent));
      }
    }
    if (!serial_[kKeyboard].receive_ready() && (serial_[kKeyboard].command() & devices::I8251::kReceiveEnable) != 0) {
      if (const auto code = keyboard_.take(time)) {
        serial_[kKeyboard].receive(*code);
      }
    }
  }
  void receive_serial(std::int64_t time) {
    auto& modem = serial_[kModem];
    const auto clock_hz = timer_.output_hz(static_cast<int>(kModem), kTimerHz);
    if (clock_hz == 0) {
      return;
    }
    const auto byte_time = kCpuHz * modem.character_clocks() / clock_hz;
    if (const auto byte = serial_file_.next(
            time, byte_time, kCpuHz, (modem.command() & devices::I8251::kReceiveEnable) != 0, !modem.receive_ready())) {
      modem.receive(*byte);
    }
  }
  void serial_plugged() override {
    const bool connected = serial_file_.connected();
    serial_[kModem].set_data_set_ready(connected);
    serial_[kPrinter].set_data_set_ready(serial_printer_ || connected);
  }
  // Each asks for an interrupt when it can send or has received, as far as the mask lets it.
  [[nodiscard]] bool serial_request(Serial chip) const {
    const int mask = interrupt_mask_ >> (2 * chip) & 3;
    return ((mask & 1) != 0 && serial_[chip].transmit_ready()) || ((mask & 2) != 0 && serial_[chip].receive_ready());
  }
  std::uint8_t read_serial(int port) {
    if (port >= 6) {
      return 0xFF;
    }
    auto& chip = serial_[static_cast<std::size_t>(port >> 1)];
    return (port & 1) != 0 ? chip.status() : chip.read_data();
  }
  void write_serial(int port, std::uint8_t value) {
    if (port == 6) {
      interrupt_mask_ = value & 0x3F;
    } else if (port < 6) {
      auto& chip = serial_[static_cast<std::size_t>(port >> 1)];
      if ((port & 1) != 0) {
        chip.write_control(value);
      } else {
        chip.write_data(value);
      }
    }
  }

  // ---- the first PIA: the drives, the beeper and a parallel printer ----
  void port_written() {
    const auto time = now();
    const auto value = port_pia_.value_a();
    const int drive = (value & kDriveA) == 0 ? 0 : (value & kDriveB) == 0 ? 1 : -1;
    floppy_.select(drive, (value & kFirstSide) != 0 ? 0 : 1, (value & kSingleDensity) == 0, time);
    for (int d = 0; d < 2; ++d) {
      floppy_.set_motor(d, (value & kMotorsOff) == 0, time);
    }
    if ((value & kBeep) != 0 && beep_at_ == kNever) {
      beep_at_ = time;
    }
    const bool strobe = port_pia_.cb2();
    if (strobe_ && !strobe && parallel_printer_) {
      print(port_pia_.value_b());
    }
    strobe_ = strobe;
  }

  void read_controls(const InputFrame& input) override { keyboard_.sample(input, now()); }

  // ---- the picture ----
  void crtc_drq(bool asserted) override { picture_drq_ = asserted; }
  void crtc_irq(bool asserted) override { picture_irq_ = asserted; }
  void crtc_draw_character(int x, int y, int line_count, int character, int attribute) override {
    namespace attributes = devices::i8275_attributes;
    if (x >= kWidth || y >= kHeight) {
      return;
    }
    const auto has = [&](int bit) { return (attribute >> bit & 1) != 0; };
    constexpr std::size_t kHalf = 0x800;
    std::uint8_t dots = font_[(has(attributes::kGpa0) ? kHalf : 0) + static_cast<std::size_t>(character) * 16 +
                              static_cast<std::size_t>(line_count & 15)];
    if (has(attributes::kRvv)) {
      dots = static_cast<std::uint8_t>(~dots);
    }
    if (has(attributes::kVsp)) {
      dots = 0;
    }
    if (has(attributes::kLten)) {
      dots = 0xFF;
    }
    const auto lit = screen_.ink(has(attributes::kHlgt) ? cpm::MonoScreen::kBright : cpm::MonoScreen::kDim);
    const auto dark = screen_.ink(cpm::MonoScreen::kDark);
    std::uint32_t* const out = screen_.line(y) + x;
    for (int dot = 0; dot < kCellWidth; ++dot) {
      out[dot] = (dots << dot & 0x80) != 0 ? lit : dark;
    }
  }

  // ---- what the host sees ----
  [[nodiscard]] devices::FluxDisk load_floppy(std::span<const std::uint8_t> image,
                                              const std::string& name) const override {
    return devices::load_cpm_disk(image, name, "zorba", "zorba");
  }
  [[nodiscard]] std::optional<Written> write_floppy(const devices::FluxDisk& disk,
                                                    const std::string& name) const override {
    auto file = devices::write_cpm_disk(disk, name, "zorba", "img");
    if (!file) {
      return std::nullopt;
    }
    return Written{std::move(file->image), std::move(file->extension), file->converted, std::move(file->note)};
  }
  void more_registers(std::vector<RegisterValue>& out) const override {
    out.push_back({"ROM in", rom_in_ ? 1u : 0u, 1});
    out.push_back({"Interrupt mask", interrupt_mask_, 8});
  }
  void list_domains(std::vector<MemoryDomain*>& out) override {
    out.insert(out.end(), {&ram_domain_, &rom_domain_, &font_domain_});
  }
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"zorba"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override { return keyboard_.lit(); }

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> font_;
  std::array<std::uint8_t, kRamSize> ram_{};
  zorba::Keyboard keyboard_;
  devices::I8275 crtc_;
  devices::Z80Dma dma_;
  devices::I8253 timer_{devices::I8253::Part::k8254};
  std::array<devices::I8251, 3> serial_;
  devices::Pia6821 port_pia_;
  devices::Pia6821 ieee_pia_;
  devices::OneBitBeeper beeper_{"speaker"};
  cpm::FloppyBoard floppy_;
  cpm::MonoScreen screen_{kWidth, kHeight, 16, 8};

  bool parallel_printer_ = false;
  bool serial_printer_ = false;

  bool rom_in_ = true;
  std::uint8_t interrupt_mask_ = 0; // of the serial chips: each one's "can send", then its "has received"
  std::int32_t dma_wait_ = 0;
  bool picture_drq_ = false;
  bool picture_irq_ = false;
  bool retrace_ = false;
  std::int64_t frame_at_ = 0;
  std::int64_t timer_at_ = 0;
  std::int64_t beep_at_ = kNever;
  bool strobe_ = true;
  std::array<std::int64_t, 3> serial_clocks_{};

  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain rom_domain_{"ROM", rom_, false};
  ByteSpanDomain font_domain_{"Character ROM", font_, false};
};

class ZorbaFactory final : public CoreFactory {
public:
  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"zorba",
                                "Zorba",
                                "Zorba",
                                "Zorba",
                                "Vitrine contributors",
                                "The Zorba, a portable computer for CP/M with two disk drives and a screen of 80 "
                                "columns, whose COMPAT program reads the disks of many others.",
                                "Telcon",
                                1983};
    return kInfo;
  }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "Zilog Z80A, 4 MHz", "80 columns by 25 (Intel 8275)", "Beeper", "64K",
         "Two 5.25-inch disk drives, 400K (WD1793)"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"zorba.rom",
         "Zorba start-up ROM (U47)",
         true,
         {{"7763f08c801cd36e5a761c6dc9f30a50b3bc482d", 4096, "780000.u47", S::Ideal}}},
        {"zorba.font",
         "Zorba character ROM (U5)",
         true,
         {{"29aee7ee657778c46e9800abd4955e6d4b33ef68", 4096, "773000.u5", S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Zorba>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    return zorba::Keyboard::bindings();
  }
};

} // namespace

const CoreFactory& zorba_factory() {
  static const ZorbaFactory factory;
  return factory;
}

} // namespace vitrine::cores
