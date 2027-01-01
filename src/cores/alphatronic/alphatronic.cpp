// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Triumph-Adler's alphaTronic PC of 1983: a Z80A with 64K of RAM, 4K for the picture, Microsoft's BASIC in ROM, a
// cassette port, a cartridge slot and a unit of two floppy drives.
//
//   &0000-&5FFF  BASIC, or RAM       &A000-&DFFF  the cartridge, or RAM      &F000-&FFFF  one half of the monitor ROM
//                                                                                        or the other, or the picture
//
//   ports, by their low byte
//   &00-&03  BiCom's graphics board           &40, &41  8251, for the recorder       &70, &71  8259
//   &10      status, control                  &50, &51  HD46505                      &F0       floppy drives' motor
//   &20-&2B  the keyboard; &20 control        &60-&68   8257, for the floppy drives  &F8, &F9  uPD765
//   &30      the printer
//
// Written from the machine's ROMs and MAME's driver (src/mame/triumph/alphatro.cpp, BSD-3-Clause, Robbbert and Dirk
// Best). See docs/alphatronic.md.

#include "cores/alphatronic/alphatronic.h"

#include "cores/alphatronic/keyboard.h"
#include "cores/alphatronic/tape_line.h"
#include "cores/alphatronic/video.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/disk_station.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/parallel_printer.h"
#include "cores/shared/serial_file_slot.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/i8251/i8251.h"
#include "devices/io/i8257/i8257.h"
#include "devices/io/i8259/i8259.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/floppy/formats/cpm/cpm_disks.h"
#include "devices/storage/tape/formats/tape_formats.h"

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
using alphatronic::TapeLine;
using alphatronic::Video;

constexpr int kClockHz = 4'000'000;
constexpr int kDeviceCycles = 8;       // how often the slow devices are run
constexpr int kSerialCycles = 13 * 16; // a period of the tape's serial clock, 19.2 kHz
constexpr int kBeepHalfWave = 13 * 64; // of 2.4 kHz
constexpr int kTapeSpeed = 8;          // frames run for one while a tape is read, with loader acceleration
static_assert(kSerialCycles == TapeLine::kStepsPerClock * kDeviceCycles);

constexpr std::size_t kBasicSize = 0x6000;
constexpr std::size_t kMonitorSize = 0x2000;
constexpr std::size_t kCartridgeSize = 0x4000;
constexpr std::uint8_t kFloating = 0xFF;

// Port &10, written.
constexpr std::uint8_t kEightyColumns = 0x01;
constexpr std::uint8_t kPictureOff = 0x02;
constexpr std::uint8_t kTapeMotor = 0x08;
constexpr std::uint8_t kSerialLine = 0x04; // the 8251 is on the serial line, not the recorder
constexpr std::uint8_t kBeep = 0x10;
constexpr std::uint8_t kCartridgeIn = 0x40;
constexpr std::uint8_t kBasicOff = 0x80;
// and read.
constexpr std::uint8_t kDisksFitted = 0x01;
constexpr std::uint8_t kGraphicsFitted = 0x02;
constexpr int kCountryShift = 2;
constexpr std::uint8_t kSixtyHertz = 0x40;
constexpr std::uint8_t kNotDisplaying = 0x80;

// Port &20, written.
constexpr std::uint8_t kPrinterStrobe = 0x04;
constexpr std::uint8_t kPictureIn = 0x08;
constexpr std::uint8_t kGraphLamp = 0x10;
constexpr std::uint8_t kLockLamp = 0x20;
constexpr std::uint8_t kUpperMonitor = 0x40;

constexpr std::uint8_t kVerticalSync = 0x02; // of port &30
constexpr std::uint8_t kDiskMotor = 0x01;    // of port &F0
constexpr std::uint8_t kDiskRun = 0x80;      // 0 holds the uPD765 in reset
constexpr std::uint8_t kMotorsStopped = 0x80; // of port &F0, read: CP/M gives the motors time first
// CP/M lets the motors go with &80 after every read and looks at that bit before the next, so they must run on for a
// while. How long isn't known.
constexpr std::int64_t kMotorRunOn = std::int64_t{2} * kClockHz;
constexpr std::uint8_t kDiskWaits = 0x40;    // of port &F0, read: no interrupt from the uPD765

constexpr std::size_t kKeyboardLines = 12;
constexpr int kDiskChannel = 2; // of the 8257

// The 8259's inputs.
constexpr int kReceiveInterrupt = 1;
constexpr int kTransmitInterrupt = 2;
constexpr int kFrameInterrupt = 7;

// The floppy unit's disks: 40 cylinders, two sides, 16 sectors of 256 bytes.
constexpr devices::DiskGeometry kDiskGeometry{40, 2, 16, 256, 1, 50};

devices::FluxDisk load_disk(std::span<const std::uint8_t> image, std::string_view name) {
  return devices::load_cpm_disk(image, name, "alphatronic", "alphatronic");
}

enum class DiskUnit { kAutomatic, kOn, kOff };

class AlphatronicPc;

struct Link {
  AlphatronicPc* machine_;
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

Video::Standard standard_of(const SettingsValues& sync) {
  const std::string& model = sync.get_string("model");
  return model == "ntsc" ? Video::Standard::kNtsc : model == "bicom" ? Video::Standard::kBicom : Video::Standard::kPal;
}

std::vector<devices::TapeBlock> read_no_tape(std::span<const std::uint8_t> /*image*/, std::string_view /*name*/) {
  throw devices::TapeFormatError("The alphaTronic PC's tapes are WAV or CSW recordings.");
}

class AlphatronicPc final : public MachineBase, private OnScreenKeyboard, private DriveLight, private devices::I8257Host {
  friend struct Link;

public:
  explicit AlphatronicPc(const CoreCreateParams& params)
      : MachineBase("alphaTronic PC", kClockHz, Video::frame_cycles(standard_of(params.sync_settings))),
        standard_(standard_of(params.sync_settings)), german_(params.sync_settings.get_string("keyboard") == "german"),
        accelerate_(params.sync_settings.get_bool("accelerate")),
        has_printer_(params.sync_settings.get_bool("printer")), cpu_(Link{this}), video_(standard_),
        keyboard_(controller_, alphatronic::keyboard_rows(german_)), cassette_({}, read_no_tape, clock_, kClockHz),
        disks_(kDiskGeometry, {"dsk", "img", "td0", "imd", "hfe", "com"}, kClockHz, {}, load_disk), dma_(*this),
        cartridge_slot_({"cartridge", "Cartridge", {"bin", "rom"}}, check_cartridge,
                        [this](std::span<const std::uint8_t> image, const std::string& /*name*/, bool /*restored*/) {
                          put_cartridge(image);
                        }),
        serial_slot_([this] { serial_plugged(); }),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { store(address, value); }) {
    load_firmware(params);
    const std::string& country = params.sync_settings.get_string("keyboard");
    country_ = german_ ? 1 : country == "american" ? 2 : 0;
    const std::string& unit = params.sync_settings.get_string("disks");
    disk_unit_ = unit == "on" ? DiskUnit::kOn : unit == "off" ? DiskUnit::kOff : DiskUnit::kAutomatic;

    add_power_buttons();
    cassette_.add_buttons(controller_);
    put_cartridge({});
    bay_.attach(cartridge_slot_);
    cassette_.set_slot_number(bay_.attach(cassette_));
    disks_.attach(bay_);
    bay_.attach(serial_slot_);

    add_domain(ram_domain_);
    add_domain(picture_domain_);
    if (standard_ == Video::Standard::kBicom) {
      add_domain(graphics_domain_);
    }
    add_domain(bus_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(*this);
    offer<DriveActivity>(disks_);
    offer<DiskInfo>(disks_);
    offer<Printer>(printer_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    if (clock_ == 0) {
      look_for_disks(); // one may have been put in before the machine is first on
    }
    begin_frame(input);
    keyboard_.sample(input);
    cassette_.sample(input);
    printer_.begin_frame();
    video_.set_render(flags.render_video);
    run_whole_frame();
    for (int extra = 1; extra < kTapeSpeed && accelerate_ && cassette_.playing() && tape_on_line(); ++extra) {
      frame_cycle_ -= frame_cycles_;
      run_whole_frame();
    }
    disks_.catch_up(clock_);
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return video_.view(); }

  void put_settings(const SettingsValues& settings) override {
    beeper_.set_volume(static_cast<int>(settings.get_int("volume")));
    video_.set_amber(settings.get_string("monitor") == "amber");
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("alphatronic", 2, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("control", control_);
      archive.sync("banks", banks_);
      archive.sync("disk_control", disk_control_);
      archive.sync("motors", motors_);
      archive.sync("motors_stop_at", motors_stop_at_);
      archive.sync("disks_fitted", disks_fitted_);
      archive.sync("vector_left", vector_left_);
      archive.sync("serial_clock", serial_clock_);
      cpu_.sync_state(archive);
      video_.sync_state(archive);
      interrupts_.sync_state(archive);
      dma_.sync_state(archive);
      serial_.sync_state(archive);
      tape_.sync_state(archive);
      cassette_.sync_state(archive);
      disks_.sync_state(archive);
      beeper_.sync_state(archive);
      printer_.sync_state(archive);
      cartridge_slot_.sync_state(archive);
      if (archive.section_version() >= 2) {
        serial_slot_.file().sync_state(archive);
      } else {
        serial_slot_.file().rewind();
      }
    });
    if (archive.is_reading()) {
      interrupt_ = interrupts_.interrupt();
    }
  }

private:
  // ---- firmware and the cartridge ----
  template <std::size_t Size>
  static void load_rom(const CoreCreateParams& params, const std::string& id, std::array<std::uint8_t, Size>& into) {
    const auto rom = params.firmware ? params.firmware(id) : std::nullopt;
    if (!rom || rom->size() < Size) {
      throw std::runtime_error("The alphaTronic PC needs its firmware (" + id + "): see the firmware manager.");
    }
    std::copy_n(rom->begin(), Size, into.begin());
  }
  void load_firmware(const CoreCreateParams& params) {
    const bool bicom = standard_ == Video::Standard::kBicom;
    load_rom(params, bicom ? "alphatronic.bicom_basic" : "alphatronic.basic", basic_);
    load_rom(params, bicom ? "alphatronic.bicom_monitor" : "alphatronic.monitor", monitor_);
    std::array<std::uint8_t, Video::kCharacterRomSize> characters{};
    load_rom(params,
             bicom     ? "alphatronic.bicom_characters"
             : german_ ? "alphatronic.german_characters"
                       : "alphatronic.characters",
             characters);
    video_.set_characters(characters);
  }

  static void check_cartridge(std::span<const std::uint8_t> image, const std::string& /*name*/) {
    if (image.size() != kCartridgeSize && image.size() != kCartridgeSize / 2) {
      throw std::runtime_error("An alphaTronic PC cartridge has 8 or 16 KB");
    }
  }
  // One of 8K is at &C000 (the monitor looks for a program there too).
  void put_cartridge(std::span<const std::uint8_t> image) {
    cartridge_.fill(kFloating);
    const auto from = image.size() == kCartridgeSize ? 0 : static_cast<std::ptrdiff_t>(kCartridgeSize / 2);
    std::copy_n(image.begin(), std::min(image.size(), kCartridgeSize), cartridge_.begin() + from);
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    video_.power_on();
    reset_line();
  }
  void reset_line() override {
    cpu_.ResetLine();
    interrupts_.reset();
    dma_.reset();
    serial_.reset();
    serial_slot_.file().rewind();
    serial_plugged();
    tape_.reset();
    disks_.reset(clock_);
    video_.reset();
    vector_left_ = 0;
    interrupt_ = false;
    look_for_disks();
    write_control(0);
    write_banks(0);
    write_disk_control(0);
  }

  void look_for_disks() {
    disks_fitted_ = disk_unit_ == DiskUnit::kOn ||
                    (disk_unit_ == DiskUnit::kAutomatic && disks_.controller().drives[0]->disk != nullptr);
  }

  void run_whole_frame() {
    while (frame_cycle_ < frame_cycles_) {
      if (clock_ % kDeviceCycles == 0) {
        run_devices();
      }
      if (dma_.active()) {
        dma_.set_hlda(dma_.hrq());
        dma_.clock();
      }
      if (!dma_.hrq()) {
        cpu_.FlagI = interrupt_;
        cpu_.ExecuteOne();
      }
      advance_clock(1);
    }
    video_.end_frame();
  }

  void run_devices() {
    if (motors_ && (disk_control_ & kDiskMotor) == 0 && clock_ >= motors_stop_at_) {
      disks_.catch_up(clock_);
      turn_motors(false);
    }
    if (disks_.busy()) {
      disks_.catch_up(clock_);
      request_transfer();
    }
    const bool listening = tape_on_line() && cassette_.playing();
    if (listening) {
      tape_.step(cassette_.ear());
    } else {
      tape_.silence();
    }
    if (clock_ % kSerialCycles == 0) {
      ++serial_clock_;
      serial_.run_to(serial_clock_);
      const auto byte_time = std::int64_t{kSerialCycles} * serial_.character_clocks();
      const bool open = (serial_.command() & devices::I8251::kReceiveEnable) != 0;
      if (const auto byte = serial_slot_.file().next(clock_, byte_time, kClockHz, open, !serial_.receive_ready())) {
        serial_.receive(*byte);
      }
      if (tape_on_line()) {
        tape_.clock(serial_);
      } else {
        const int sent = serial_.take_sent();
        if (sent >= 0) {
          const auto character = static_cast<std::uint8_t>(sent);
          serial_slot_.file().heard(character);
          if (has_printer_) {
            printer_.print(character);
          }
        }
      }
      cassette_.output(tape_.output());
      interrupts_.set_request(kReceiveInterrupt, serial_.receive_ready());
      interrupts_.set_request(kTransmitInterrupt, serial_.transmit_ready());
    }
    interrupts_.set_request(kFrameInterrupt, video_.vertical_sync(frame_cycle_));
    interrupt_ = interrupts_.interrupt();

    const bool high = clock_ / kBeepHalfWave % 2 != 0;
    beeper_.set_level(synth_, sound_time(), (control_ & kBeep) != 0 && high);
  }
  [[nodiscard]] bool tape_on_line() const { return (control_ & (kSerialLine | kTapeMotor)) == kTapeMotor; }
  void serial_plugged() {
    serial_.set_data_set_ready(has_printer_ || serial_slot_.file().connected()); // DSR: data set ready
  }

  // ---- the floppy drives' DMA (devices::I8257Host) ----
  void request_transfer() { dma_.set_dreq(kDiskChannel, disks_.controller().data_request()); }
  std::uint8_t dma_memory_read(std::uint16_t address) override { return ram_[address]; }
  void dma_memory_write(std::uint16_t address, std::uint8_t value) override { ram_[address] = value; }
  std::uint8_t dma_io_read(int channel, std::uint16_t /*address*/) override {
    if (channel != kDiskChannel) {
      return kFloating;
    }
    const std::uint8_t value = disks_.controller().dma_read();
    request_transfer();
    return value;
  }
  void dma_io_write(int channel, std::uint16_t /*address*/, std::uint8_t value) override {
    if (channel == kDiskChannel) {
      disks_.controller().dma_write(value);
      request_transfer();
    }
  }
  void dma_verify(int /*channel*/, std::uint16_t /*address*/) override {}
  void dma_hrq(bool /*asserted*/) override {}
  void dma_tc(bool asserted) override {
    if (asserted) {
      disks_.controller().terminal_count();
      request_transfer();
    }
  }
  void dma_dack(int /*channel*/, bool /*selected*/) override {}

  // ---- memory ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < kBasicSize && (control_ & kBasicOff) == 0) {
      return basic_[address];
    }
    if (address >= 0xA000 && address < 0xE000 && (control_ & kCartridgeIn) != 0) {
      return cartridge_[address - 0xA000u];
    }
    if (address >= 0xF000) {
      if ((banks_ & kPictureIn) != 0) {
        return video_.read(address);
      }
      return monitor_[(address & 0x0FFFu) | ((banks_ & kUpperMonitor) != 0 ? 0x1000u : 0u)];
    }
    return ram_[address];
  }
  void store(std::uint16_t address, std::uint8_t value) {
    if (address >= 0xF000 && (banks_ & kPictureIn) != 0) {
      video_.write(frame_cycle_, address, value);
      return;
    }
    ram_[address] = value; // under a ROM too
  }

  // The 8259 answers an interrupt with a CALL. The Z80 takes its address by reads that look like those of any
  // operands, but the address they show isn't the one to go on from.
  [[nodiscard]] std::uint8_t acknowledge() {
    constexpr std::uint8_t kCall = 0xCD;
    const std::uint8_t value = interrupts_.inta();
    vector_left_ = value == kCall ? 2 : 0;
    interrupt_ = interrupts_.interrupt();
    return value;
  }
  [[nodiscard]] std::uint8_t read_vector() {
    --vector_left_;
    cpu_.RegPC = static_cast<std::uint16_t>(cpu_.RegPC - 1);
    const std::uint8_t value = interrupts_.inta();
    interrupt_ = interrupts_.interrupt();
    return value;
  }

  // ---- ports ----
  std::uint8_t read_port(std::uint16_t address) {
    const int port = address & 0xFF;
    if (port >= 0x20 && port < 0x20 + static_cast<int>(kKeyboardLines)) {
      polled_ = true;
      return static_cast<std::uint8_t>(keyboard_.line(static_cast<std::size_t>(port - 0x20)));
    }
    switch (port) {
    case 0x00:
    case 0x01:
    case 0x02:
    case 0x03:
      return video_.read_graphics(port);
    case 0x10:
      return read_status();
    case 0x30:
      return video_.vertical_sync(frame_cycle_) ? kVerticalSync : std::uint8_t{0}; // and a printer that is ready
    case 0x40:
      return read_serial_data();
    case 0x41:
      return serial_.status();
    case 0x51:
      return video_.read_register();
    case 0x70:
    case 0x71:
      return interrupts_.read(port & 1);
    case 0xF0:
      disks_.catch_up(clock_);
      return static_cast<std::uint8_t>((disks_.controller().int_pending() ? 0 : kDiskWaits) |
                                       (motors_ ? 0 : kMotorsStopped));
    case 0xF8:
      return read_disk_data();
    case 0xF9:
      disks_.catch_up(clock_);
      return disks_.controller().read_status();
    default:
      return port >= 0x60 && port <= 0x68 ? dma_.read(static_cast<std::uint16_t>(port - 0x60)) : kFloating;
    }
  }
  std::uint8_t read_status() const {
    int value = country_ << kCountryShift;
    if (disks_fitted_) {
      value |= kDisksFitted;
    }
    if (standard_ == Video::Standard::kBicom) {
      value |= kGraphicsFitted;
    }
    if (standard_ == Video::Standard::kNtsc) {
      value |= kSixtyHertz;
    }
    if (!video_.displaying(frame_cycle_)) {
      value |= kNotDisplaying;
    }
    return static_cast<std::uint8_t>(value);
  }
  std::uint8_t read_serial_data() {
    const std::uint8_t value = serial_.read_data();
    interrupts_.set_request(kReceiveInterrupt, false);
    interrupt_ = interrupts_.interrupt();
    return value;
  }
  std::uint8_t read_disk_data() {
    disks_.catch_up(clock_);
    const std::uint8_t value = disks_.controller().read_data();
    request_transfer();
    return value;
  }

  void write_port(std::uint16_t address, std::uint8_t value) {
    debug_.port_write(address, value);
    const int port = address & 0xFF;
    switch (port) {
    case 0x00:
    case 0x01:
    case 0x02:
    case 0x03:
      video_.write_graphics(frame_cycle_, port, value);
      break;
    case 0x10:
      write_control(value);
      break;
    case 0x20:
      write_banks(value);
      break;
    case 0x30:
      if (has_printer_) {
        printer_.data(value);
      }
      break;
    case 0x40:
      serial_.write_data(value);
      break;
    case 0x41:
      serial_.write_control(value);
      break;
    case 0x50:
      video_.select_register(value);
      break;
    case 0x51:
      video_.write_register(frame_cycle_, value);
      break;
    case 0x70:
    case 0x71:
      interrupts_.write(port & 1, value);
      interrupt_ = interrupts_.interrupt();
      break;
    case 0xF0:
      write_disk_control(value);
      break;
    case 0xF8:
      disks_.catch_up(clock_);
      disks_.controller().write_data(value);
      request_transfer();
      break;
    default:
      if (port >= 0x60 && port <= 0x68) {
        dma_.write(static_cast<std::uint16_t>(port - 0x60), value);
      }
      break;
    }
  }

  void write_control(std::uint8_t value) {
    control_ = value;
    video_.set_columns(frame_cycle_, (value & kEightyColumns) != 0, (value & kPictureOff) != 0);
    cassette_.motor((value & kTapeMotor) != 0);
  }
  void write_banks(std::uint8_t value) {
    banks_ = value;
    if (has_printer_) {
      printer_.strobe((value & kPrinterStrobe) != 0);
    }
  }
  void write_disk_control(std::uint8_t value) {
    disks_.catch_up(clock_);
    if ((value & kDiskRun) != 0 && (disk_control_ & kDiskRun) == 0) {
      disks_.controller().reset();
    }
    if ((value & kDiskMotor) != 0) {
      turn_motors(true);
    } else if ((disk_control_ & kDiskMotor) != 0) {
      motors_stop_at_ = clock_ + kMotorRunOn;
    }
    disk_control_ = value;
  }
  void turn_motors(bool on) {
    motors_ = on;
    disks_.set_motors(on);
  }

  // ---- emu::OnScreenKeyboard and emu::DriveLight ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"alphatronic"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override {
    std::vector<std::string> lit;
    if ((banks_ & kGraphLamp) != 0) {
      lit.emplace_back("Key Graph");
    }
    if ((banks_ & kLockLamp) != 0) {
      lit.emplace_back("Key Lock");
    }
    return lit;
  }
  [[nodiscard]] bool light_on() const override { return disks_.busy() || cassette_.light_on(); }
  [[nodiscard]] std::string light_label() const override {
    return disks_.busy() ? "Disk" : cassette_.light_label();
  }

  const Video::Standard standard_;
  const bool german_;
  const bool accelerate_;
  const bool has_printer_;
  int country_ = 0; // of the switches that name the keyboard
  DiskUnit disk_unit_ = DiskUnit::kAutomatic;

  std::array<std::uint8_t, kBasicSize> basic_{};
  std::array<std::uint8_t, kMonitorSize> monitor_{};
  std::array<std::uint8_t, kCartridgeSize> cartridge_{};
  std::array<std::uint8_t, 0x10000> ram_{};

  Cpu cpu_;
  Video video_;
  MatrixKeyboard keyboard_;
  Cassette cassette_;
  Upd765Station disks_;
  devices::I8257 dma_;
  ImageSlot cartridge_slot_;
  SerialFileSlot serial_slot_;
  SlotBay bay_;
  devices::I8259 interrupts_;
  devices::I8251 serial_;
  TapeLine tape_;
  ParallelPrinter printer_;
  devices::OneBitBeeper beeper_{"beeper"};

  std::uint8_t control_ = 0;      // port &10
  std::uint8_t banks_ = 0;        // port &20
  std::uint8_t disk_control_ = 0; // port &F0
  bool motors_ = false;
  std::int64_t motors_stop_at_ = 0; // once they are let go
  bool disks_fitted_ = false;     // the floppy unit was on at the last reset
  bool interrupt_ = false;
  int vector_left_ = 0;           // bytes of the interrupt's CALL still to come
  std::int64_t serial_clock_ = 0; // periods

  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain picture_domain_{"Picture", video_.memory()};
  ByteSpanDomain graphics_domain_{"Graphics", video_.graphics()};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>(basic_), false};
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
  machine_->store(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) { machine_->write_port(port, value); }
std::uint8_t Link::FetchDB() { return machine_->acknowledge(); }

class AlphatronicFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"alphatronic",
                                "",
                                "alphaTronic PC",
                                "Triumph-Adler alphaTronic PC",
                                "Vitrine contributors",
                                "A German typewriter maker's home and office computer: Microsoft BASIC in ROM, "
                                "cartridges, and CP/M from its floppy unit.",
                                "Triumph-Adler",
                                1983};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 4 MHz", "Hitachi HD46505 (a 6845), 80x24 characters in 8 colours", "Beeper, 2.4 kHz",
         "64K + 4K picture, 32K ROM", "Cassette, cartridges, 5.25-inch disks"},
        {"bicom", "", "Hitachi HD46505 (a 6845), 80x24 characters and BiCom's 320x264 graphics, in 8 colours", "",
         "64K + 68K picture, 32K ROM", ""},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The European machine, the American one, and one with a graphics board.", "pal",
                      {{"pal", "alphaTronic PC"},
                       {"ntsc", "Royal alphaTronic PC (60 Hz)"},
                       {"bicom", "alphaTronic PC with BiCom graphics"}});
      schema.add_enum("keyboard", "Keyboard", "The keys' legends and the switches that name them to the machine.",
                      "german",
                      {{"german", "German"}, {"american", "American"}, {"international", "International"}});
      schema.add_enum("disks", "Floppy unit",
                      "With the unit switched on the machine starts from a disk only. Automatic: it is on when drive A "
                      "has a disk at power-on or reset.",
                      "auto", {{"auto", "Automatic"}, {"on", "On"}, {"off", "Off"}});
      schema.add_bool("accelerate", "Accelerate cassette loading", "Runs eight times as fast while a tape is read.",
                      true);
      schema.add_bool("printer", "Printer", "A printer on the parallel port and the serial line.", true);
      return schema;
    }();
    return kSync;
  }

  std::vector<std::string> per_model_sync_keys() const override { return {"keyboard"}; }
  std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    if (model == "ntsc") {
      return {{"keyboard", std::string("american")}};
    }
    return {{"keyboard", std::string("german")}};
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Beeper volume", "The beeper.", 50, 0, 100);
      schema.add_enum("monitor", "Monitor", "Which of its makers' monitors.", "colour",
                      {{"colour", "Colour"}, {"amber", "Amber"}});
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"alphatronic.basic",
         "alphaTronic PC BASIC 5.11",
         true,
         {{"b332dea0a2d3bb2978b8422eb0723960388bb467", 0x6000, "alphaTronic PC BASIC 5.11"}}},
        {"alphatronic.monitor",
         "alphaTronic PC monitor",
         true,
         {{"6010bade6a21975636383179903b58a4ca415e49", 0x2000, "alphaTronic PC monitor"}}},
        {"alphatronic.german_characters",
         "alphaTronic PC character ROM, German",
         true,
         {{"8e70f77cfe3eb2ec2051f660518da5c9d409119a", 0x1000, "alphaTronic PC character ROM, German"}}},
        {"alphatronic.characters",
         "alphaTronic PC character ROM, ASCII",
         false,
         {{"35ba31c58a10d5bd1bdb202717792ca021dbe1a8", 0x1000, "alphaTronic PC character ROM, ASCII"}}},
        {"alphatronic.bicom_basic",
         "alphaTronic PC BASIC with BiCom graphics",
         false,
         {{"f4727d1c5f1e5a2ce3a72e38aa37680d23b8e050", 0x8000, "alphaTronic PC BASIC with BiCom graphics"}}},
        {"alphatronic.bicom_monitor",
         "alphaTronic PC monitor for BiCom graphics",
         false,
         {{"ef835ae46b3fdfe6a6f394971396a577528e7b5a", 0x2000, "alphaTronic PC monitor for BiCom graphics"}}},
        {"alphatronic.bicom_characters",
         "alphaTronic PC character ROM for BiCom graphics",
         false,
         {{"3e6c6f8c85d3a5d0735edfec52709c5670ff1646", 0x1000, "alphaTronic PC character ROM for BiCom graphics"}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return alphatronic::keyboard_bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<AlphatronicPc>(params);
  }
};

} // namespace

const emu::CoreFactory& alphatronic_factory() {
  static const AlphatronicFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
