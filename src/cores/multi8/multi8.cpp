// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Mitsubishi's MULTI 8 of 1983: a Z80A with 64K of RAM, 64K for the picture and M-BASIC in 32K of ROM.
//
//   &0000  ROM, or RAM            &8000  RAM, or the picture's planes      &C000  RAM
//
//   ports, by the low 8 bits
//   &00, &01  the keyboard's code and status       &24-&27  8253 timer: serial clock, 1 kHz, 1 Hz
//   &10, &14  printer data and strobe              &28-&2B  8255: status, picture, memory map
//   &18-&1A   AY-3-8912                            &2C, &2D 8259 interrupts
//   &1C, &1D  HD46505                              &30-&37  colours
//   &20, &21  8251 for the cassette                &40, &41 kanji ROM
//
// Its interrupt controller works as an 8080's: it puts a CALL on the bus, which the Z80 takes in mode 0. The maps are
// those of MAME's driver (src/mame/mitsubishi/multi8.cpp, BSD-3-Clause, Angelo Salese); the times and the rest were
// worked out from the ROM. See docs/multi8.md.

#include "cores/multi8/multi8.h"

#include "cores/multi8/keyboard.h"
#include "cores/multi8/tape_line.h"
#include "cores/multi8/video.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/parallel_printer.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/i8251/i8251.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/i8259/i8259.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/pc88_tape/pc88_tape.h"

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
using multi8::Keyboard;
using multi8::TapeLine;
using multi8::Video;

// The ROM's timer counts give exactly 1 kHz, and 9600 and 19200 Hz for the tape, at half of this.
constexpr int kClockHz = 3'993'600;
constexpr int kPsgHz = 1'789'773; // PLAY's A is then 439 Hz
// The dots come from another crystal, of 14.31818 MHz: 112 x 260 characters of 8 of them to 64976 cycles.
constexpr int kFrameCycles = 64'976;
constexpr int kCharactersPer = 1820;
constexpr int kCyclesPer = 4061;
static_assert(std::int64_t{kFrameCycles} * kCharactersPer == std::int64_t{Video::kFrameCharacters} * kCyclesPer);

constexpr int kDeviceCycles = 8; // how often the timer and the tape are run
constexpr int kTimerClocks = kDeviceCycles / 2;
static_assert(TapeLine::kStepHz * kDeviceCycles == kClockHz);
constexpr int kBellHalfWave = kClockHz / 4800; // 2400 Hz, a guess from the tones at hand

constexpr std::size_t kRomSize = 0x8000;
constexpr std::size_t kKanjiSize = 0x20000;
constexpr std::uint8_t kFloating = 0xFF;

// The timer's channels and the interrupts they make.
constexpr int kSerialTimer = 0;
constexpr int kMusicTimer = 1;
constexpr int kClockTimer = 2;
constexpr int kMusicInterrupt = 5;
constexpr int kClockInterrupt = 6;

// Port A of the 8255.
constexpr std::uint8_t kPrinterBusy = 0x01;
constexpr std::uint8_t kNoDiskRom = 0x02;
constexpr std::uint8_t kTapeCarrier = 0x04;
constexpr std::uint8_t kNoFactoryTest = 0x08; // low, the ROM tests itself for ever
constexpr std::uint8_t kUnknownHigh = 0x10;
constexpr std::uint8_t kFieldSync = 0x20;
constexpr std::uint8_t kNoKanjiRom = 0x40;
constexpr std::uint8_t kNoOptionRom = 0x80;
// Port C.
constexpr int kPlaneSelects = 0x0F;
constexpr std::uint8_t kPlanesAt8000 = 0x10;
constexpr std::uint8_t kRamAt0000 = 0x20;

// The sound chip's port A.
constexpr int kPsgPortA = 14;
constexpr int kCassetteLine = 0x01; // else the RS-232C plug
constexpr int kMotor = 0x02;
constexpr int k1200Baud = 0x04;
constexpr int kBell = 0x08;

// What waits for a byte from the tape: IN A,(&21); BIT 1,A and then a jump back, or BASIC's look at the BREAK key.
constexpr std::array<std::uint8_t, 4> kMonitorWait = {0xCB, 0x4F, 0x28, 0xFA};
constexpr std::array<std::uint8_t, 9> kBasicWait = {0xCB, 0x4F, 0x20, 0x08, 0xCD, 0x88, 0x54, 0x30, 0xF2};
constexpr int kHurriedSteps = 400'000; // in one frame, so that a frame never takes long

constexpr const char* kBasicRom = "multi8-basic.rom";
constexpr const char* kFontRom = "multi8-font.rom";
constexpr const char* kKanjiRom = "multi8-kanji.rom";

class Multi8;

struct Link {
  Multi8* machine_;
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

class Multi8 final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit Multi8(const CoreCreateParams& params)
      : MachineBase("Mitsubishi MULTI 8", kClockHz, kFrameCycles), cpu_(Link{this}),
        keys_(controller_, multi8::keyboard_rows()), keyboard_(keys_),
        cassette_(
            {"cas", "cmt"},
            [](std::span<const std::uint8_t> image, std::string_view name) {
              return devices::read_pc88_tape(image, name, false); // the same bytes and tones at 600 baud
            },
            clock_, kClockHz),
        ppi_(*this), debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { write(address, value); }) {
    load_rom(params, kBasicRom, rom_, true);
    load_rom(params, kFontRom, video_.font(), true);
    has_kanji_ = load_rom(params, kKanjiRom, kanji_, false);
    accelerate_ = params.sync_settings.get_bool("accelerate");

    cassette_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));

    psg_.set_variant(devices::Ay3891x::Variant::AY_3_8912);
    psg_.init_variable(kPsgHz, kClockHz);
    psg_.set_pan(devices::Ay3891x::Pan::Mono);

    add_domain(ram_domain_);
    add_domain(video_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(cassette_);
    offer<Printer>(printer_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keys_.sample(input);
    keyboard_.scan();
    cassette_.sample(input);
    printer_.begin_frame();
    hurry_left_ = kHurriedSteps;
    while (frame_cycle_ < kFrameCycles) {
      cpu_.FlagI = interrupt_;
      cpu_.ExecuteOne();
      advance_clock(1);
      ++device_cycles_;
      if (device_cycles_ == kDeviceCycles) {
        device_cycles_ = 0;
        run_devices();
      }
      video_.run_until(frame_cycle_ * kCharactersPer / kCyclesPer, flags.render_video);
    }
    video_.end_frame();
    psg_.end_frame(synth_, kFrameCycles);
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return video_.view(); }

  void put_settings(const SettingsValues& settings) override {
    psg_.set_volume(static_cast<int>(settings.get_int("volume")));
    bell_.set_volume(static_cast<int>(settings.get_int("bell_volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("multi8", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("memory_map", memory_map_);
      archive.sync("kanji_address", kanji_address_);
      archive.sync("interrupt", interrupt_);
      archive.sync("vector_left", vector_left_);
      archive.sync("device_cycles", device_cycles_);
      archive.sync("serial_clock", serial_clock_);
      cpu_.sync_state(archive);
      video_.sync_state(archive);
      keyboard_.sync_state(archive);
      cassette_.sync_state(archive);
      tape_.sync_state(archive);
      ppi_.sync_state(archive);
      timer_.sync_state(archive);
      interrupts_.sync_state(archive);
      serial_.sync_state(archive);
      psg_.sync_state(archive);
      bell_.sync_state(archive);
      printer_.sync_state(archive);
    });
  }

  // ---- the 8255's pins ----
  void ppi_port_a_output(int /*value*/) {}
  [[nodiscard]] int ppi_port_a_input() const {
    int value = kNoDiskRom | kNoFactoryTest | kUnknownHigh | kNoOptionRom;
    value |= tape_.carrier() ? kTapeCarrier : 0;
    value |= video_.vsync() ? kFieldSync : 0;
    value |= has_kanji_ ? 0 : kNoKanjiRom;
    return value & ~kPrinterBusy;
  }
  [[nodiscard]] int ppi_port_b_input() const { return kFloating; }
  void ppi_port_c_output(int /*latch*/, bool /*lower_out*/, bool /*upper_out*/) {}
  [[nodiscard]] int ppi_port_c_pins() const { return kFloating; }

private:
  // Whether it was there; throws if one that is needed wasn't.
  static bool load_rom(const CoreCreateParams& params, const std::string& name, std::span<std::uint8_t> rom,
                       bool needed) {
    const auto image = params.firmware ? params.firmware(name) : std::nullopt;
    if (image && image->size() == rom.size()) {
      std::ranges::copy(*image, rom.begin());
      return true;
    }
    if (needed) {
      throw std::runtime_error("The MULTI 8 needs its ROM " + name + ": see the firmware manager.");
    }
    return false;
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    video_.power_on();
    timer_.reset();
    for (const int channel : {kSerialTimer, kMusicTimer, kClockTimer}) {
      timer_.gate(channel, true); // nothing holds them
    }
    reset_line();
  }
  void reset_line() override {
    cpu_.ResetLine();
    cpu_.FlagI = false;
    ppi_.reset();
    memory_map_ = 0; // its pins are inputs until the ROM sets the 8255 up, and read low
    vector_left_ = 0;
    interrupts_.reset();
    interrupt_ = false;
    serial_.reset();
    tape_.reset();
    keyboard_.reset();
    video_.reset();
    psg_.update(synth_, static_cast<int>(sound_time()));
    psg_.reset();
    follow_psg_port();
  }

  // ---- memory ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < kRomSize && (memory_map_ & kRamAt0000) == 0) {
      return rom_[address];
    }
    if (planes_at(address)) {
      return video_.read(address, memory_map_ & kPlaneSelects);
    }
    return ram_[address];
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (address < kRomSize && (memory_map_ & kRamAt0000) == 0) {
      return;
    }
    if (planes_at(address)) {
      video_.write(address, memory_map_ & kPlaneSelects, value);
      return;
    }
    ram_[address] = value;
  }
  [[nodiscard]] bool planes_at(std::uint16_t address) const {
    return (memory_map_ & kPlanesAt8000) != 0 && address >= 0x8000 && address < 0xC000;
  }

  // The rest of the controller's CALL: it comes by reads that look like those of an instruction's operands, but the
  // address they show isn't the one to go on from.
  [[nodiscard]] std::uint8_t read_vector() {
    --vector_left_;
    cpu_.RegPC = static_cast<std::uint16_t>(cpu_.RegPC - 1);
    const std::uint8_t value = interrupts_.inta();
    interrupt_ = interrupts_.interrupt();
    return value;
  }
  [[nodiscard]] std::uint8_t acknowledge() {
    constexpr std::uint8_t kCall = 0xCD;
    const std::uint8_t value = interrupts_.inta();
    vector_left_ = value == kCall ? 2 : 0;
    interrupt_ = interrupts_.interrupt();
    return value;
  }

  // ---- the timer, the tape and the bell ----
  void run_devices() {
    serial_step(cassette_playing_line() && cassette_.ear());
    const int music_falls = timer_.clock(kMusicTimer, kTimerClocks);
    timer_.clock(kClockTimer, music_falls);
    interrupts_.set_request(kMusicInterrupt, timer_.output(kMusicTimer));
    interrupts_.set_request(kClockInterrupt, timer_.output(kClockTimer));
    interrupt_ = interrupts_.interrupt();

    const bool high = clock_ / kBellHalfWave % 2 != 0;
    bell_.set_level(synth_, sound_time(), (psg_port() & kBell) != 0 && high);
  }
  void serial_step(bool signal) {
    if (cassette_playing_line()) {
      tape_.step(signal);
    } else {
      tape_.silence();
    }
    const int clocks = timer_.clock(kSerialTimer, kTimerClocks);
    for (int count = 0; count < clocks; ++count) {
      ++serial_clock_;
      serial_.run_to(serial_clock_);
      tape_.clock(serial_);
      cassette_.output(tape_.output());
    }
  }
  [[nodiscard]] bool cassette_playing_line() const {
    return (psg_port() & (kCassetteLine | kMotor)) == (kCassetteLine | kMotor) && cassette_.playing();
  }

  [[nodiscard]] int psg_port() const { return psg_.registers()[kPsgPortA]; }
  void follow_psg_port() {
    const int port = psg_port();
    cassette_.motor((port & kMotor) != 0);
    tape_.set_fast((port & k1200Baud) != 0);
  }

  // The tape runs on by itself while a program does nothing but wait for its next byte. The program is told by its
  // code, as it reads the serial port's status with none there.
  void hurry_tape() {
    if (!accelerate_ || serial_.receive_ready() || !cassette_playing_line() || !waits_for_byte()) {
      return;
    }
    while (hurry_left_ > 0 && !serial_.receive_ready() && cassette_.playing()) {
      --hurry_left_;
      cassette_.deck().advance(clock_, kDeviceCycles);
      serial_step(cassette_.ear());
    }
  }
  [[nodiscard]] bool waits_for_byte() const {
    const auto next_is = [this](std::span<const std::uint8_t> code) {
      std::uint16_t address = cpu_.RegPC;
      for (const std::uint8_t byte : code) {
        if (peek(address) != byte) {
          return false;
        }
        ++address;
      }
      return true;
    };
    return next_is(kMonitorWait) || next_is(kBasicWait);
  }

  // ---- ports ----
  [[nodiscard]] std::uint8_t read_port(int port) {
    if (port >= 0x30 && port < 0x38) {
      return video_.colour(port & 7);
    }
    switch (port) {
    case 0x00:
      polled_ = true;
      return keyboard_.read_code();
    case 0x01:
      polled_ = true;
      return keyboard_.read_status();
    case 0x18:
    case 0x1A:
      psg_.update(synth_, static_cast<int>(sound_time()));
      return static_cast<std::uint8_t>(psg_.read());
    case 0x1D:
      return video_.read_data();
    case 0x20:
      return serial_.read_data();
    case 0x21:
      hurry_tape();
      return serial_.status();
    case 0x24:
    case 0x25:
    case 0x26:
      return timer_.read(port & 3);
    case 0x28:
    case 0x29:
    case 0x2A:
      return static_cast<std::uint8_t>(ppi_.read(port & 3));
    case 0x2C:
    case 0x2D:
      return interrupts_.read(port & 1);
    case 0x40:
    case 0x41:
      return has_kanji_ ? kanji_[static_cast<std::size_t>(kanji_address_ << 1 | (port & 1))] : kFloating;
    default:
      return kFloating;
    }
  }

  void write_port(std::uint16_t address, std::uint8_t value) {
    debug_.port_write(address, value);
    const int port = address & 0xFF;
    if (port >= 0x30 && port < 0x38) {
      video_.set_colour(port & 7, value);
      return;
    }
    switch (port) {
    case 0x10:
      printer_.data(value);
      break;
    case 0x14:
      // The ROM leaves it at 0 when it starts (0C02), then writes 0 and 1 for each byte (51FD): the rise takes the
      // byte.
      printer_.strobe((value & 1) != 0);
      break;
    case 0x18:
      psg_.select_register(value & 0x0F);
      break;
    case 0x19:
      psg_.update(synth_, static_cast<int>(sound_time()));
      psg_.write(value);
      follow_psg_port();
      break;
    case 0x1C:
      video_.write_index(value);
      break;
    case 0x1D:
      video_.write_data(value);
      break;
    case 0x20:
      serial_.write_data(value);
      break;
    case 0x21:
      serial_.write_control(value);
      break;
    case 0x24:
    case 0x25:
    case 0x26:
    case 0x27:
      timer_.write(port & 3, value);
      break;
    case 0x28:
    case 0x29:
    case 0x2A:
    case 0x2B:
      ppi_.write(port & 3, value);
      video_.set_control(ppi_.port_b_latch());
      memory_map_ = ppi_.port_c_latch();
      break;
    case 0x2C:
    case 0x2D:
      interrupts_.write(port & 1, value);
      interrupt_ = interrupts_.interrupt();
      break;
    case 0x40:
      kanji_address_ = static_cast<std::uint16_t>((kanji_address_ & 0xFF00) | value);
      break;
    case 0x41:
      kanji_address_ = static_cast<std::uint16_t>((kanji_address_ & 0x00FF) | value << 8);
      break;
    default:
      break;
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keys_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"multi8"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override { return keyboard_.lit_keys(); }

  bool accelerate_ = false;
  bool has_kanji_ = false;
  std::array<std::uint8_t, kRomSize> rom_{};
  std::array<std::uint8_t, kKanjiSize> kanji_{};
  std::array<std::uint8_t, 0x10000> ram_{};

  Cpu cpu_;
  Video video_;
  MatrixKeyboard keys_;
  Keyboard keyboard_;
  Cassette cassette_;
  SlotBay bay_;
  TapeLine tape_;
  devices::Ppi8255<Multi8> ppi_;
  devices::I8253 timer_;
  devices::I8259 interrupts_;
  devices::I8251 serial_;
  devices::Ay3891x psg_;
  devices::OneBitBeeper bell_{"bell"};
  ParallelPrinter printer_;

  std::uint8_t memory_map_ = 0; // the 8255's port C
  std::uint16_t kanji_address_ = 0;
  bool interrupt_ = false;
  int vector_left_ = 0; // bytes of the controller's CALL still to come
  int device_cycles_ = 0;
  std::int64_t serial_clock_ = 0;
  int hurry_left_ = 0; // steps the tape may still be hurried in this frame

  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain video_domain_{"Video RAM", video_.memory()};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>(rom_), false};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->peek(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  if (machine_->vector_left_ > 0) {
    return machine_->read_vector();
  }
  machine_->debug_.ram_access(address, false);
  return machine_->peek(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->write(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(port & 0xFF); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) { machine_->write_port(port, value); }
std::uint8_t Link::FetchDB() { return machine_->acknowledge(); }

class Multi8Factory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"multi8",
                                "",
                                "MULTI 8",
                                "Mitsubishi MULTI 8",
                                "Vitrine contributors",
                                "Mitsubishi's home computer of 1983: M-BASIC, 640x200 dots in 8 colours with the text "
                                "on a plane of its own, and three voices.",
                                "Mitsubishi",
                                1983};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"multi8", "Zilog Z80A, 3.99 MHz", "Hitachi HD46505, 640x200 in 8 colours, 64K",
         "General Instrument AY-3-8912; bell", "64K", "Cassette"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "", "multi8", {{"multi8", "MULTI 8 (MP-8081)"}});
      schema.add_bool("accelerate", "Accelerate cassette loading",
                      "The tape runs on while a loader only waits for its next byte; the memory loaded is identical. "
                      "Off, a tape loads in real time.",
                      true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "", 75, 0, 100);
      schema.add_int("bell_volume", "Bell volume", "", 50, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {kBasicRom, "MULTI 8 BASIC", true, {{"0f5a565ecfbf79237badbf9011dcb374abe74a57", kRomSize, "M-BASIC 80 1.0"}}},
        {kFontRom,
         "MULTI 8 characters (MAME marks it a bad dump)",
         true,
         {{"57480510fb30af1372df5a44b23066ca61c6f0d9", Video::kFontSize, "font.rom", KnownDump::Status::Bad}}},
        {kKanjiRom,
         "MULTI 8 kanji ROM (MAME marks it a bad dump)",
         false,
         {{"7173cc5053a281d73cfecfacd31442e21ee7474a", kKanjiSize, "kanji.rom", KnownDump::Status::Bad}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(multi8::keyboard_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Multi8>(params);
  }
};

} // namespace

const emu::CoreFactory& multi8_factory() {
  static const Multi8Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
