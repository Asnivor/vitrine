// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/regnecentralen/rc702.cpp (BSD-3-Clause, copyright-holders Robbbert, Thorbjørn Ravn
// Andersen)

// Regnecentralen's RC702 Piccolo of 1979 and RC703 of 1982, Danish computers for CP/M and for schools. docs/rc702.md
// has the details.
//
// One board: the Z80 with 64K, an 8275 that a DMA controller feeds from the memory, a uPD765A on another of its
// channels, and a CTC, an SIO and a PIO in a daisy chain. The keyboard makes its own characters.

#include "cores/rc702/rc702.h"

#include "common/least.h"
#include "cores/cpm/cpm_machine.h"
#include "cores/cpm/daisy_chain.h"
#include "cores/cpm/mono_screen.h"
#include "cores/rc702/keyboard.h"
#include "devices/io/i8237/i8237.h"
#include "devices/io/z80ctc/z80ctc.h"
#include "devices/io/z80dart/z80dart.h"
#include "devices/io/z80pio/z80pio.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/floppy/controllers/upd765/upd765.h"
#include "devices/storage/floppy/formats/cpm/cpm_disks.h"
#include "devices/video/i8275/i8275.h"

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
constexpr int kFrameHz = 50; // the picture is kept in step with the mains
constexpr std::int64_t kFrameCycles = kCpuHz / kFrameHz;
constexpr int kFrameCharacters = 108 * 308; // of the 8275's clock, with the programs' settings
constexpr int kCellWidth = 7;
constexpr int kWidth = 80 * kCellWidth;
constexpr int kHeight = 25 * 11;
constexpr std::size_t kRomSize = 0x800;

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model", "The machine and its drives.", "rc702",
               {{"rc702", "RC702, 5.25-inch drives"}, {"rc702maxi", "RC702, 8-inch drives"}, {"rc703", "RC703"}});
    s.add_enum("rom", "ROM", "The start-up ROM of the RC703.", "rob357",
               {{"rob357", "ROB357 (RC703)"}, {"rob358", "ROB358 (RC700)"}});
    s.add_enum("printer", "Printer", "A printer on one of the two serial ports. What it prints is kept in a file.",
               "printer", {{"none", "None"}, {"printer", "Printer port"}, {"terminal", "Terminal port"}});
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    cpm::add_phosphor_setting(s, "Amber");
    s.add_int("bell_volume", "Bell", "The volume of the bell.", 50, 0, 100);
    return s;
  }();
  return schema;
}

std::vector<std::uint8_t> required_rom(const CoreCreateParams& params, const std::string& id) {
  auto rom = params.firmware ? params.firmware(id) : std::nullopt;
  if (!rom || rom->size() != kRomSize) {
    throw std::runtime_error("The Piccolo needs its ROM \"" + id + "\": see the firmware manager");
  }
  return std::vector<std::uint8_t>(rom->begin(), rom->end());
}

std::string rom_id(const SettingsValues& settings) {
  if (settings.get_string("model") != "rc703") {
    return "rc702.rom";
  }
  return settings.get_string("rom") == "rob358" ? "rc702.rob358" : "rc702.rob357";
}

devices::FloppyDriveProfile drive_for(const std::string& model) {
  if (model == "rc702maxi") {
    return {77, 2, 360, 1, 3, 15, 0};
  }
  return model == "rc703" ? devices::FloppyDriveProfile{80, 2, 300, 400, 3, 15, 0}
                          : devices::FloppyDriveProfile{40, 2, 300, 400, 6, 15, 0};
}

class Rc702 final : public cpm::CpmMachine<Rc702>, private devices::I8275Host {
  using Base = cpm::CpmMachine<Rc702>;

public:
  explicit Rc702(const CoreCreateParams& params)
      : Base("Piccolo Controller", static_cast<double>(kCpuHz), drive_for(params.sync_settings.get_string("model"))),
        rom_(required_rom(params, rom_id(params.sync_settings))), font_(required_rom(params, "rc702.font")),
        model_(params.sync_settings.get_string("model")),
        maxi_(params.sync_settings.get_string("model") == "rc702maxi"), keyboard_(controller_def_),
        crtc_(static_cast<devices::I8275Host&>(*this), kCellWidth) {
    const auto graphics = required_rom(params, "rc702.graphics");
    font_.insert(font_.end(), graphics.begin(), graphics.end());
    add_power_buttons();
    add_floppy_slots(2, {"imd", "td0", "dsk", "bin", "img", "hfe", "scp", "mfi", "com"});
    const auto& printer = params.sync_settings.get_string("printer");
    printer_channel_ = printer == "printer" ? 1 : printer == "terminal" ? 0 : -1;
    has_printer_ = printer_channel_ >= 0;
    fdc_.drives = {&drives_[0], &drives_[1], nullptr, nullptr};
    fdc_.clock_8mhz = maxi_;
    fdc_.ready_all_units = !maxi_; // the 5.25-inch drives have no line for it
    fdc_.ready_change_irq = false; // the ROM would take it for its first command's interrupt, and find no disk
    fdc_.configure_timing(kCpuHz);
    serial_.set_transmit_listener(&Rc702::serial_sent, this);
    timers_.set_zero_count_listener(&Rc702::timer_ended, this);
    timers_.set_trigger_clock(0, kSerialClockCycles, 0);
    timers_.set_trigger_clock(1, kSerialClockCycles, 0);
    pio_.in_pa = [this] { return key_; };
    pio_.in_pb = [] { return std::uint8_t{0xFF}; };
    put_settings(params.settings);
    power_on();
  }

  // ---- Core ----
  [[nodiscard]] VideoView video() const override { return screen_.view(); }
  [[nodiscard]] Rational refresh_rate() const override { return Rational{kFrameHz, 1}; }
  void put_settings(const SettingsValues& settings) override {
    screen_.set_phosphor(settings.get_string("phosphor"));
    bell_.set_volume(static_cast<int>(settings.get_int("bell_volume")));
  }
  void sync_state(StateArchive& ar) override {
    ar.section("rc702", 1, [&] {
      sync_common(ar);
      ar.section("machine", 1, [&] {
        ar.sync("rom_in", rom_in_);
        ar.sync("second_channel", second_channel_);
        ar.sync("key", key_);
        ar.sync("reti_watch", reti_.last());
        ar.sync("frame_at", frame_at_);
        ar.sync("floppy_time", floppy_time_);
        ar.sync("dma_time", dma_time_);
        ar.sync("bell_at", bell_at_);
        ar.sync("bell_end", bell_end_);
        ar.sync("bus_held", bus_held_);
        ar.sync_array("ram", std::span(ram_));
      });
      keyboard_.sync_state(ar);
      timers_.sync_state(ar);
      serial_.sync_state(ar);
      pio_.sync_state(ar);
      dma_.sync_state(ar);
      crtc_.sync_state(ar);
      bell_.sync_state(ar);
      fdc_.sync_state(ar);
      sync_disks(ar);
    });
  }

  // ---- the bus ----
  std::uint8_t fetch(std::uint16_t address) {
    const auto opcode = peek_bus(address);
    if (reti_.fetched(opcode)) {
      cpm::daisy_reti(timers_, serial_, pio_);
      next_sync_ = now();
    }
    return opcode;
  }
  std::uint8_t read(std::uint16_t address) { return peek_bus(address); }
  void write(std::uint16_t address, std::uint8_t value) { ram_[address] = value; }
  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t address) const {
    if (rom_in_ && (address & 0xD000) == 0) { // each of the two ROMs shows twice in 4K; the second's socket is empty
      return address < 0x1000 ? rom_[address % kRomSize] : 0xFF;
    }
    return ram_[address];
  }
  void poke_bus(std::uint16_t address, std::uint8_t value) { write(address, value); }

  std::uint8_t in(std::uint16_t port) {
    const auto time = now();
    catch_up(time);
    next_sync_ = time;
    switch (port >> 2 & 0x3F) {
    case 0x00 >> 2:
      return crtc_.read(port & 1);
    case 0x04 >> 2:
      return (port & 1) == 0 ? fdc_.read_status() : fdc_.read_data();
    case 0x08 >> 2:
      return serial_.read(port & 1, (port & 2) != 0);
    case 0x0C >> 2:
      return timers_.read(port & 3, time);
    case 0x10 >> 2:
      polled_ = polled_ || (port & 3) == 0;
      return pio_.read(port & 3);
    case 0x14 >> 2: // the switches, of which only the drives' size has a meaning
      return maxi_ ? 0x00 : 0x80;
    default:
      return (port & 0xF0) == 0xF0 ? dma_.read(port & 15) : 0xFF;
    }
  }
  void out(std::uint16_t port, std::uint8_t value) {
    const auto time = now();
    catch_up(time);
    next_sync_ = time;
    switch (port >> 2 & 0x3F) {
    case 0x00 >> 2:
      crtc_.write(port & 1, value);
      break;
    case 0x04 >> 2:
      if ((port & 1) != 0) {
        fdc_.write_data(value);
      }
      break;
    case 0x08 >> 2:
      serial_.write(port & 1, (port & 2) != 0, value);
      break;
    case 0x0C >> 2:
      timers_.write(port & 3, value, time);
      break;
    case 0x10 >> 2:
      pio_.write(port & 3, value);
      break;
    case 0x14 >> 2:
      set_motors((value & 1) != 0);
      break;
    case 0x18 >> 2:
      rom_in_ = false;
      break;
    case 0x1C >> 2:
      bell_at_ = std::min(bell_at_, time);
      bell_end_ = time + kBellCycles;
      break;
    default:
      if ((port & 0xF0) == 0xF0) {
        dma_.write(port & 15, value);
      }
      break;
    }
  }
  std::uint8_t acknowledge() {
    polled_ = polled_ || (pio_.interrupt_request() && !timers_.interrupt_request() && !serial_.interrupt_request());
    next_sync_ = now();
    return cpm::daisy_acknowledge(timers_, serial_, pio_).value_or(0xFF);
  }

  [[nodiscard]] bool bus_taken() const { return bus_held_; }
  void catch_up_disks() { run_dma(now()); }

  // Everything beside the CPU up to now.
  void sync() {
    const auto time = now();
    catch_up(time);
    if (time >= frame_at_) {
      frame_at_ += kFrameCycles;
      frame_done_ = true;
    }
    if (time >= bell_at_) {
      const bool on = time < bell_end_;
      bell_.set_level(synth_, audio_time(), on && !bell_.level());
      bell_at_ = on ? time + kCpuHz / (2 * kBellHertz) : INT64_MAX;
    }
    cpu_.FlagI = cpm::daisy_request(timers_, serial_, pio_);
    constexpr std::int64_t kSliceCycles = 32;
    next_sync_ = dma_.active() ? time + 1 : least(frame_at_, bell_at_, timers_.next_event(), time + kSliceCycles);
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
    } else if (channel >= kPictureChannel) {
      crtc_.dack_write(value);
    }
    request_dma();
  }
  void dma_end(int channel) {
    if (channel == kFloppyChannel) {
      fdc_.terminal_count();
    } else if (channel == kPictureChannel) {
      second_channel_ = !crtc_.irq(); // whose line holds the flip-flop clear
    }
  }

private:
  static constexpr int kFloppyChannel = 1;
  static constexpr int kPictureChannel = 2; // and the one after it, for the rest of a picture in two parts
  static constexpr int kPictureTimer = 2;
  static constexpr int kFloppyTimer = 3;
  static constexpr int kSerialClockCycles = 7; // of 614.4 kHz, for the timers that divide it for the serial ports: 6.5

  // The bell: neither its pitch nor its length is written down.
  static constexpr int kBellHertz = 1000;
  static constexpr std::int64_t kBellCycles = kCpuHz / 10;

  // ---- time ----
  void catch_up(std::int64_t time) {
    crtc_.run_to(time * (kFrameCharacters / 16) / (kFrameCycles / 16));
    timers_.run_to(time);
    run_dma(time);
  }
  static void timer_ended(void* context, int channel, std::int64_t /*cycle*/) {
    auto& serial = static_cast<Rc702*>(context)->serial_;
    if (channel < 2 && serial.tx_busy(channel)) {
      serial.clock(channel);
    }
  }
  static void serial_sent(void* context, int channel, std::uint8_t character) {
    auto& machine = *static_cast<Rc702*>(context);
    if (channel == machine.printer_channel_) {
      machine.print(character);
    }
  }

  // ---- the DMA controller, the disks and the 8275 ----
  void request_dma() {
    dma_.set_dreq(kFloppyChannel, fdc_.data_request());
    dma_.set_dreq(kPictureChannel, crtc_.drq() && !second_channel_);
    dma_.set_dreq(kPictureChannel + 1, crtc_.drq() && second_channel_);
  }
  void run_dma(std::int64_t time) {
    if (floppy_time_ < time) {
      fdc_.clock(static_cast<int>(time - floppy_time_));
      floppy_time_ = time;
    }
    request_dma();
    while (dma_time_ < time && dma_.active()) {
      dma_.set_hlda(dma_.hrq());
      dma_.clock(*this);
      ++dma_time_;
    }
    dma_time_ = dma_.active() ? dma_time_ : time;
    bus_held_ = dma_.active() && dma_.hrq();
    timers_.set_trigger(kFloppyTimer, fdc_.int_pending(), time);
  }
  void set_motors(bool on) {
    for (auto& drive : drives_) {
      drive.motor_on = on || maxi_; // an 8-inch drive turns all the time
    }
  }
  void crtc_drq(bool /*asserted*/) override {}
  void crtc_irq(bool asserted) override {
    second_channel_ = second_channel_ && !asserted;
    timers_.set_trigger(kPictureTimer, asserted, now());
  }
  void crtc_draw_character(int x, int y, int line_count, int char_code, int attr_code) override {
    using namespace devices::i8275_attributes;
    const auto has = [attr_code](int bit) { return (attr_code >> bit & 1) != 0; };
    if (x < 0 || x + kCellWidth > kWidth || y < 0 || y >= kHeight) {
      return;
    }
    const std::size_t set = has(kGpa0) ? kRomSize : 0;
    int dots = has(kVsp) ? 0 : font_[set + static_cast<std::size_t>((char_code & 0x7F) << 4 | (line_count & 15))];
    dots = has(kLten) ? 0xFF : dots;
    dots ^= has(kRvv) ? 0xFF : 0;
    std::uint32_t* out = screen_.line(y) + x;
    for (int dot = 0; dot < kCellWidth; ++dot) {
      *out++ = screen_.ink((dots >> dot & 1) != 0 ? cpm::MonoScreen::kBright : cpm::MonoScreen::kDark);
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
    second_channel_ = false;
    bell_at_ = INT64_MAX;
    bell_.set_level(synth_, audio_time(), false);
    set_motors(false);
    pio_.reset();
    timers_.reset();
    serial_.reset();
    for (int channel = 0; channel < 2; ++channel) {
      serial_.set_cts(channel, channel == printer_channel_);
      serial_.set_dcd(channel, channel == printer_channel_);
    }
    dma_.reset();
    bus_held_ = false;
    fdc_.reset();
    cpu_.Reset();
    next_sync_ = time;
  }
  void read_controls(const InputFrame& input) override {
    keyboard_.sample(input);
    if (const int code = keyboard_.take(); code >= 0) {
      key_ = static_cast<std::uint8_t>(code);
      pio_.strobe_a(false);
      pio_.strobe_a(true);
      next_sync_ = now();
    }
  }

  [[nodiscard]] devices::FluxDisk load_floppy(std::span<const std::uint8_t> image,
                                              const std::string& name) const override {
    return devices::load_cpm_disk(image, name, model_, model_);
  }
  [[nodiscard]] std::optional<Written> write_floppy(const devices::FluxDisk& disk,
                                                    const std::string& name) const override {
    auto file = devices::write_cpm_disk(disk, name, model_, "bin img");
    if (!file) {
      return std::nullopt;
    }
    return Written{std::move(file->image), std::move(file->extension), file->converted, std::move(file->note)};
  }
  void list_domains(std::vector<MemoryDomain*>& out) override {
    out.insert(out.end(), {&ram_domain_, &rom_domain_, &font_domain_});
  }

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"rc702"}; }

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> font_; // the letters, and then the blocks and lines
  bool maxi_;
  std::array<std::uint8_t, 0x10000> ram_{};
  rc702::Keyboard keyboard_;
  devices::I8275 crtc_;
  devices::Z80Ctc timers_;
  devices::Z80Dart serial_; // an SIO, of which nothing here uses the synchronous modes
  devices::Z80Pio pio_;
  devices::I8237A<> dma_;
  devices::Upd765 fdc_;
  devices::OneBitBeeper bell_{"bell"};
  cpm::MonoScreen screen_{kWidth, kHeight, 14, 10};
  cpm::RetiWatch reti_;
  int printer_channel_ = -1; // of the serial chip

  const std::string model_; // which the table of CP/M disks knows as well
  bool rom_in_ = true;
  bool second_channel_ = false;
  std::uint8_t key_ = 0;
  std::int64_t frame_at_ = 0;
  std::int64_t floppy_time_ = 0;
  std::int64_t dma_time_ = 0;
  std::int64_t bell_at_ = INT64_MAX; // when its level changes
  std::int64_t bell_end_ = 0;
  bool bus_held_ = false;

  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain rom_domain_{"ROM", rom_, false};
  ByteSpanDomain font_domain_{"Character ROMs", font_, false};
};

class Rc702Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return {{"rc702",
             "RC702 Piccolo",
             "Denmark's school and office computer, with 5.25-inch drives, for CP/M and COMAL.",
             {{"model", SettingValue(std::string("rc702"))}}},
            {"rc702maxi",
             "RC702 Piccolo, 8-inch drives",
             "The same computer with two drives of over a megabyte.",
             {{"model", SettingValue(std::string("rc702maxi"))}}},
            {"rc703",
             "RC703 Piccolo",
             "The later one, with drives of 80 tracks.",
             {{"model", SettingValue(std::string("rc703"))}}}};
  }
  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"rc702",
                                "Regnecentralen Piccolo",
                                "Piccolo",
                                "Regnecentralen RC702 Piccolo",
                                "Vitrine contributors",
                                "Regnecentralen's computers for Danish schools and offices.",
                                "Regnecentralen",
                                1979};
    return kInfo;
  }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr const char* kCpu = "Zilog Z80A, 4 MHz";
    static constexpr const char* kVideo = "80 columns by 25 with block graphics (Intel 8275)";
    static constexpr ModelParts kParts[] = {
        {"rc702", kCpu, kVideo, "Bell", "64K", "Two 5.25-inch disk drives, 321K (NEC uPD765A)"},
        {"rc702maxi", kCpu, kVideo, "Bell", "64K", "Two 8-inch disk drives, 1.1M (NEC uPD765A)"},
        {"rc703", kCpu, kVideo, "Bell", "64K", "Two 5.25-inch disk drives, 800K (NEC uPD765A)"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"rc702.rom",
         "RC702 start-up ROM (ROA375)",
         true,
         {{"306af9fc779e3d4f51645ba04f8a99b11b5e6084", 2048, "roa375.ic66", S::Ideal}}},
        {"rc702.font",
         "Piccolo character ROM (ROA296)",
         true,
         {{"efb8b1ece5f9eeca948202a6396865f26134ff2f", 2048, "roa296.rom", S::Ideal}}},
        {"rc702.graphics",
         "Piccolo block graphics ROM (ROA327)",
         true,
         {{"201ae9e4ac3812577244b9c9044fadd04fb2b82f", 2048, "roa327.rom", S::Ideal}}},
        {"rc702.rob357",
         "RC703 start-up ROM (ROB357)",
         false,
         {{"7190d3a898bcbfa212178a4d36afc32bbbc166ef", 2048, "rob357.rom", S::Ideal}}},
        {"rc702.rob358",
         "RC700 start-up ROM (ROB358)",
         false,
         {{"5fb1eb8df1b853b931e670a2ff8d062c1bd8d6bc", 2048, "rob358.rom", S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Rc702>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(rc702::Keyboard::rows());
  }
};

} // namespace

const CoreFactory& rc702_factory() {
  static const Rc702Factory factory;
  return factory;
}

} // namespace vitrine::cores
