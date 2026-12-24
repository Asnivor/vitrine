// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Sony's SMC-777 of 1983 and the SMC-777C: a Z80 with 64K of RAM under a ROM of 16K, a picture kept behind I/O ports,
// an SN76489AN, a keyboard with a processor of its own and a 3.5-inch drive.
//
//   &0000  ROM for reading while it is selected, else RAM       &4000  RAM
//
//   ports, by their low byte; the high one is the address's low byte where a range is memory
//   &00-&07  text                 &1E-&21  mode and interrupt    &44      nothing (GP-IB)
//   &08-&0F  attributes           &22      printer               &51      joysticks, palettes in use
//   &10-&17  characters           &23      border                &52      palette board
//   &18-&19  CRTC                 &30-&34  disk controller       &53      SN76489AN
//   &1A-&1B  keyboard             &1C-&1D  single bits           &80-&FF  graphics
//
// Written from the SMC-70/777 system I/O map (2021-09-23, Japanese, by its users), the ROM's listing and MAME's driver
// (src/mame/sony/smc777.cpp, BSD-3-Clause, Angelo Salese). See docs/smc777.md.

#include "cores/smc777/smc777.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/disk_station.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/parallel_printer.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "cores/shared/z80_tape_skip.h"
#include "cores/smc777/keyboard.h"
#include "cores/smc777/video.h"
#include "devices/cpu/z80/z80.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/sn76489/sn76489.h"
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
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using smc777::Video;

constexpr int kClockHz = Video::kClockHz; // the dots'
constexpr int kCycle = 4;                 // of the CPU, 4.028 MHz
constexpr int kSoundTick = kCycle * 16;   // the SN76489AN has the CPU's clock and divides it by 16
constexpr int kSoundWait = 32;            // the CPU's cycles that the chip's READY holds it at a write

constexpr std::size_t kRomSize = 0x4000;
constexpr std::uint8_t kFloating = 0xFF;

// The kanji board's ROM: JIS rows from &21, 96 characters to a row, each 16 lines of its left half and 16 of its right.
constexpr const char* kKanjiRom = "smc777-kanji.rom";
constexpr std::size_t kKanjiSize = 0x23400;
constexpr int kFirstKanjiRow = 0x21;
constexpr int kFirstKanjiColumn = 0x20;
constexpr int kKanjiColumns = 0x60;
constexpr int kKanjiBytes = 32;

// The single outputs of port &1C and its twin, by their number; the value is in bit 4.
enum Output : std::uint8_t {
  kRamForRom,
  kBlankPicture,
  k625Lines,
  kComposite,
  kTapeMotor,
  kSpeaker,
  kPrinterStrobe,
  kTapeOut,
};
constexpr std::uint8_t kOutputValue = 0x10;
constexpr std::uint8_t kOutputNumber = 0x07;

// Their inputs.
constexpr std::uint8_t kWarmStart = 0x80;       // &1C
constexpr std::uint8_t kNoPaletteBoard = 0x10;  // &1C
constexpr std::uint8_t kTapeIn = 0x80;          // &1D
constexpr std::uint8_t kPrinterTookByte = 0x08; // &1D

// Port &51.
constexpr std::uint8_t kPictureShown = 0x80;
constexpr std::uint8_t kFirstStickLines = 0x1F;
constexpr int kStickOutputs = 6; // the second socket's lines that the machine can pull low
constexpr int kTextPalette = 6;
constexpr int kGraphicsPalette = 7;

// Port &34.
constexpr std::uint8_t kDiskInterrupt = 0x80;
constexpr std::uint8_t kNoDataRequest = 0x40;

constexpr std::int64_t kLoaderWindow = kClockHz / 50;

constexpr devices::DiskGeometry kDiskGeometry{70, 1, 16, 256, 1, 54};

class Smc777;

struct Link {
  Smc777* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return kFloating; }
  void OnExecFetch(std::uint16_t address);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback();
};
using Cpu = devices::Z80<Link>;

// The system's wait for the tape's next change, which also looks for ESC. It counts down in E.
constexpr std::array<std::uint8_t, 11> kWaitChange = {0x1D, 0xDB, 0x1A, 0xFE, 0x1B, 0x28, 0x0F, 0xDB, 0x1D, 0xAA, 0xF2};
// S-OS SWORD's waits for a rise and for a fall, which look for ESC first.
constexpr std::array<std::uint8_t, 12> kWaitRise = {0xDB, 0x1A, 0xFE, 0x1B, 0x37, 0xC8,
                                                    0xDB, 0x1D, 0x2F, 0x07, 0x30, 0xF4};
constexpr std::array<std::uint8_t, 12> kWaitFall = {0xDB, 0x1A, 0xFE, 0x1B, 0x37, 0xC8,
                                                    0xDB, 0x1D, 0x2F, 0x07, 0x38, 0xF4};
constexpr int kSwordCycles = 11 + 7 + 4 + 5 + 11 + 4 + 4 + 12;
constexpr std::array<Z80TapeSkip::PollLoop, 3> kPollLoops = {
    {{kWaitChange, 4 + 11 + 7 + 7 + 11 + 4 + 10, 7, Cpu::E, true, -1, 7},
     {kWaitRise, kSwordCycles, 8, -1, false, 1, 6},
     {kWaitFall, kSwordCycles, 8, -1, false, 1, 6}}};

class Smc777 final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit Smc777(const CoreCreateParams& params)
      : MachineBase("Sony SMC-777", kClockHz, Video::kFrameDots),
        palette_board_(params.sync_settings.get_string("model") == "smc777c"),
        accelerate_(params.sync_settings.get_bool("accelerate")), cpu_(Link{this}), video_(palette_board_),
        keyboard_(controller_, kClockHz),
        cassette_(
            {},
            [](std::span<const std::uint8_t>, std::string_view) -> std::vector<devices::TapeBlock> {
              throw devices::TapeFormatError("The SMC-777 takes tapes as WAV or CSW.");
            },
            clock_, kClockHz),
        disks_(kDiskGeometry, {"d88", "1dd", "dsk", "imd", "td0"}, kClockHz,
               {devices::FloppyDriveProfile::kFloppy35, "3.5inch", true}),
        light_(cassette_, disks_), debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { ram_[address] = value; }) {
    const auto rom = params.firmware ? params.firmware("smc777.rom") : std::nullopt;
    if (!rom || rom->size() != rom_.size()) {
      throw std::runtime_error("The SMC-777 needs its ROM (smc777.rom): see the firmware manager.");
    }
    std::ranges::copy(*rom, rom_.begin());
    if (auto kanji = params.firmware(kKanjiRom); kanji && kanji->size() == kKanjiSize) {
      kanji_ = std::move(*kanji);
    }

    constexpr std::array<const char*, 6> kContacts = {"Up", "Down", "Left", "Right", "Button 1", "Button 2"};
    for (std::size_t index = 0; index < sticks_.size(); ++index) {
      const std::string stick = "P" + std::to_string(index / kStickContacts + 1) + " ";
      if (index == kStickContacts - 1) {
        continue; // the first socket has one button
      }
      sticks_[index] = controller_.add_button(stick + kContacts[index % kStickContacts], "Joystick");
    }
    cassette_.add_buttons(controller_);
    add_power_buttons();
    disks_.attach(bay_);
    cassette_.set_slot_number(bay_.attach(cassette_));

    add_domain(ram_domain_);
    add_domain(graphics_domain_);
    add_domain(text_domain_);
    add_domain(attributes_domain_);
    add_domain(characters_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(light_);
    offer<DriveActivity>(disks_);
    offer<DiskInfo>(disks_);
    offer<Printer>(printer_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    cassette_.sample(input);
    sample_sticks(input);
    printer_.begin_frame();
    render_ = flags.render_video;
    while (frame_cycle_ < frame_cycles_) {
      if (frame_cycle_ >= next_line_) {
        next_line_ += Video::kLineDots;
        run_line();
      }
      if (stall_ > 0) {
        --stall_;
      } else {
        cpu_.FlagI = field_interrupt_ || keyboard_.interrupt();
        cpu_.ExecuteOne();
      }
      advance_clock(kCycle);
      video_.run_until(frame_cycle_, render_);
      if (video_.take_vsync() && field_interrupts_) {
        field_interrupt_ = true;
        field_detected_ = true;
      }
    }
    next_line_ = 0;
    video_.end_frame();
    run_sound(frame_cycles_);
    sound_ticks_ -= frame_cycles_;
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return video_.view(); }

  void put_settings(const SettingsValues& settings) override {
    sound_.set_volume(static_cast<int>(settings.get_int("volume")));
    speaker_.set_volume(static_cast<int>(settings.get_int("speaker_volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("smc777", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("rom_selected", rom_selected_);
      archive.sync("rom_to_be", rom_to_be_);
      archive.sync("rom_change", rom_change_);
      archive.sync("warm", warm_);
      archive.sync("field_interrupts", field_interrupts_);
      archive.sync("field_interrupt", field_interrupt_);
      archive.sync("field_detected", field_detected_);
      archive.sync("stick_outputs", stick_outputs_);
      archive.sync_array("kanji_code", std::span(kanji_code_));
      archive.sync("printer_took_byte", printer_took_byte_);
      archive.sync("drive", drive_);
      archive.sync("stall", stall_);
      archive.sync("sound_ticks", sound_ticks_);
      cpu_.sync_state(archive);
      video_.sync_state(archive);
      keyboard_.sync_state(archive);
      sound_.sync_state(archive);
      speaker_.sync_state(archive);
      cassette_.sync_state(archive);
      tape_skip_.sync_state(archive);
      disks_.sync_state(archive);
      printer_.sync_state(archive);
    });
  }

private:
  static constexpr std::size_t kStickContacts = 6;

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    video_.power_on();
    run_sound(frame_cycle_);
    sound_.reset(true);
    keyboard_.power_on();
    reset_line();
    warm_ = false;
  }
  void reset_line() override {
    cpu_.ResetLine();
    cpu_.FlagI = false;
    video_.reset();
    rom_selected_ = true;
    rom_change_ = 0;
    warm_ = true;
    field_interrupts_ = false;
    field_interrupt_ = false;
    field_detected_ = false;
    stick_outputs_ = 0xFF;
    drive_ = 0;
    stall_ = 0;
    disks_.reset(clock_);
    video_.set_blank(false);
    video_.select_text_palette(false);
    video_.select_graphics_palette(false);
    cassette_.motor(false);
  }

  // What needn't be looked at more often than once a line of the picture.
  void run_line() {
    keyboard_.catch_up(clock_);
    disks_.catch_up(clock_);
  }

  void instruction_start(std::uint16_t pc) {
    // A change between ROM and RAM takes place after the instruction that follows it, a jump to what it brings in.
    if (rom_change_ > 0 && --rom_change_ == 0) {
      rom_selected_ = rom_to_be_;
    }
    if (accelerate_ && cassette_.playing()) {
      tape_skip_.at_instruction(cpu_, cassette_.deck(), {clock_, kCycle}, pc,
                                [this](std::uint16_t at) { return peek(at); });
    }
  }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    return rom_selected_ && address < kRomSize ? rom_[address] : ram_[address];
  }

  // ---- joysticks ----
  void sample_sticks(const InputFrame& input) {
    sticks_down_ = {};
    for (std::size_t index = 0; index < sticks_.size(); ++index) {
      if (index != kStickContacts - 1 && input.pressed(sticks_[index])) {
        sticks_down_[index / kStickContacts] |= static_cast<std::uint8_t>(1u << (index % kStickContacts));
      }
    }
  }
  [[nodiscard]] std::uint8_t read_sticks(bool first) {
    polled_ = true;
    const std::uint8_t shown = video_.displaying() ? kPictureShown : 0;
    if (first) {
      return static_cast<std::uint8_t>((~sticks_down_[0] & kFirstStickLines) | shown);
    }
    // the outputs' six lines are the second to the seventh: back, left, right, trigger, the second button and select
    const int pulled = (~stick_outputs_ & 0x3F) << 1;
    return static_cast<std::uint8_t>((~sticks_down_[1] & ~pulled & 0x7F) | shown);
  }

  // ---- the disk controller ----
  // Selecting a drive starts its motor: the ROM writes port &34, then waits for the drive to be ready before its first
  // command (3BB3). Nothing it does stops the motor again.
  void select_drive() { disks_.select(drive_, 0, true, true); }
  [[nodiscard]] std::uint8_t read_disk(int port) {
    disks_.catch_up(clock_);
    auto& controller = disks_.controller();
    switch (port) {
    case 0x30:
      return controller.read_status();
    case 0x31:
      return controller.read_track();
    case 0x32:
      return controller.read_sector();
    case 0x33:
      return controller.read_data();
    default:
      return static_cast<std::uint8_t>((controller.int_request() ? kDiskInterrupt : 0) |
                                       (controller.data_request() ? 0 : kNoDataRequest));
    }
  }
  void write_disk(int port, std::uint8_t value) {
    disks_.catch_up(clock_);
    auto& controller = disks_.controller();
    switch (port) {
    case 0x30:
      controller.write_command(value);
      break;
    case 0x31:
      controller.write_track(value);
      break;
    case 0x32:
      controller.write_sector(value);
      break;
    case 0x33:
      controller.write_data(value);
      break;
    default:
      drive_ = value & 1;
      select_drive();
      break;
    }
  }

  // The character chosen by its JIS code, one byte of its picture by the port address's high byte.
  [[nodiscard]] std::uint8_t read_kanji(int line) const {
    const int row = kanji_code_[0] - kFirstKanjiRow;
    const int column = kanji_code_[1] - kFirstKanjiColumn;
    if (row < 0 || column < 0) {
      return kFloating;
    }
    const auto at = static_cast<std::size_t>((row * kKanjiColumns + column) * kKanjiBytes + line % kKanjiBytes);
    return at < kanji_.size() ? kanji_[at] : kFloating;
  }

  // ---- ports ----
  // Where a port of the picture's memory is: the low bits of the port above the address's high byte.
  static std::size_t memory_index(std::uint16_t port, int mask) {
    return static_cast<std::size_t>((port & mask) << 8 | port >> 8);
  }

  [[nodiscard]] std::uint8_t read_port(std::uint16_t address) {
    const int port = address & 0xFF;
    if (port >= 0x80) {
      return video_.graphics()[memory_index(address, 0x7F)];
    }
    if (port < 0x18) {
      const std::size_t index = memory_index(address, 7);
      return port < 0x08 ? video_.text()[index] : port < 0x10 ? video_.attributes()[index] : video_.characters()[index];
    }
    switch (port) {
    case 0x18:
      return video_.read_index();
    case 0x19:
      return video_.read_register();
    case 0x1A:
      polled_ = true;
      return keyboard_.read_data(clock_);
    case 0x1B:
      polled_ = true;
      return keyboard_.read_status(clock_);
    case 0x1C:
      return static_cast<std::uint8_t>((warm_ ? kWarmStart : 0) | (palette_board_ ? 0 : kNoPaletteBoard));
    case 0x1D: {
      const bool ear = cassette_.ear();
      tape_skip_.seen(ear);
      return static_cast<std::uint8_t>((ear ? kTapeIn : 0) | (printer_took_byte_ ? kPrinterTookByte : 0));
    }
    case 0x20:
      return video_.mode();
    case 0x21: {
      const bool detected = field_detected_;
      field_detected_ = field_interrupt_; // it stays until the interrupt has been taken
      return detected ? 1 : 0;
    }
    case 0x30:
    case 0x31:
    case 0x32:
    case 0x33:
    case 0x34:
      return read_disk(port);
    case 0x51:
      return read_sticks((address & 0x100) != 0);
    case 0x7E:
      return read_kanji(address >> 8);
    default:
      return kFloating;
    }
  }

  void write_port(std::uint16_t address, std::uint8_t value) {
    debug_.port_write(address, value);
    const int port = address & 0xFF;
    if (port >= 0x80) {
      video_.graphics()[memory_index(address, 0x7F)] = value;
      return;
    }
    if (port < 0x18) {
      const std::size_t index = memory_index(address, 7);
      (port < 0x08 ? video_.text() : port < 0x10 ? video_.attributes() : video_.characters())[index] = value;
      return;
    }
    switch (port) {
    case 0x18:
      video_.write_index(value);
      break;
    case 0x19:
      video_.write_register(value);
      break;
    case 0x1A:
      keyboard_.write_data(value, clock_);
      break;
    case 0x1B:
      keyboard_.write_control(value, clock_);
      break;
    case 0x1C:
    case 0x1D:
      write_output(static_cast<Output>(value & kOutputNumber), (value & kOutputValue) != 0);
      break;
    case 0x20:
      video_.set_mode(value);
      break;
    case 0x21:
      field_interrupts_ = (value & 1) != 0;
      break;
    case 0x22:
      printer_.data(value);
      break;
    case 0x23:
      video_.set_border(value);
      break;
    case 0x30:
    case 0x31:
    case 0x32:
    case 0x33:
    case 0x34:
      write_disk(port, value);
      break;
    case 0x51:
      write_stick_output(value & kOutputNumber, (value & kOutputValue) != 0);
      break;
    case 0x7E:
    case 0x7F:
      kanji_code_[static_cast<std::size_t>(port & 1)] = value & 0x7F;
      break;
    case 0x52:
      video_.set_level(address >> 8 & 0x0F, address >> 12 & 3, static_cast<std::uint8_t>(value >> 4));
      break;
    case 0x53:
      run_sound(frame_cycle_);
      sound_.write_byte(value);
      stall_ += kSoundWait;
      break;
    default:
      break;
    }
  }

  void write_output(Output output, bool on) {
    switch (output) {
    case kRamForRom:
      rom_to_be_ = !on;
      rom_change_ = 2;
      break;
    case kBlankPicture:
      video_.set_blank(on);
      break;
    case kTapeMotor:
      cassette_.motor(on);
      break;
    case kSpeaker:
      speaker_.set_level(synth_, sound_time(), on);
      break;
    case kPrinterStrobe:
      printer_.strobe(on);
      printer_took_byte_ = printer_took_byte_ || on;
      break;
    case kTapeOut:
      cassette_.output(on);
      break;
    case k625Lines:
    case kComposite:
      break; // for the other kinds of monitor
    }
  }

  void write_stick_output(int number, bool on) {
    if (number < kStickOutputs) {
      const auto bit = static_cast<std::uint8_t>(1u << number);
      stick_outputs_ = static_cast<std::uint8_t>(on ? stick_outputs_ | bit : stick_outputs_ & ~bit);
    } else if (number == kTextPalette) {
      video_.select_text_palette(on);
    } else {
      static_assert(kGraphicsPalette == kStickOutputs + 1);
      video_.select_graphics_palette(on);
    }
  }

  // Runs the sound chip up to this moment of the frame.
  void run_sound(int until) {
    while (sound_ticks_ + kSoundTick <= until) {
      sound_ticks_ += kSoundTick;
      const int at = std::clamp(sound_ticks_, 0, frame_cycles_ - 1);
      sound_.tick(false, 0, synth_, static_cast<std::uint32_t>(at));
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {palette_board_ ? "smc777c" : "smc777"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override { return keyboard_.lit_keys(); }

  const bool palette_board_;
  const bool accelerate_;
  std::array<std::uint8_t, kRomSize> rom_{};
  std::array<std::uint8_t, 0x10000> ram_{};
  std::vector<std::uint8_t> kanji_; // empty without the board

  Cpu cpu_;
  Video video_;
  smc777::Keyboard keyboard_;
  Cassette cassette_;
  DiskStation disks_;
  TapeAndDiskLight light_;
  SlotBay bay_;
  ParallelPrinter printer_;
  devices::Sn76489 sound_;
  devices::OneBitBeeper speaker_{"speaker"};
  std::array<std::size_t, 2 * kStickContacts> sticks_{};
  std::array<std::uint8_t, 2> sticks_down_{};

  std::array<std::uint8_t, 2> kanji_code_{};
  bool rom_selected_ = true;
  bool rom_to_be_ = true;
  std::uint8_t rom_change_ = 0; // the instructions until it takes place
  bool warm_ = false;           // started by the reset button
  bool field_interrupts_ = false;
  bool field_interrupt_ = false;
  bool field_detected_ = false;
  std::uint8_t stick_outputs_ = 0xFF;
  bool printer_took_byte_ = false;
  std::uint8_t drive_ = 0;
  int stall_ = 0;       // cycles the CPU waits for the sound chip
  int sound_ticks_ = 0; // of the frame, to which the sound chip has run
  int next_line_ = 0;   // of the frame, when run_line() is due
  bool render_ = true;

  Z80TapeSkip tape_skip_{kPollLoops, kLoaderWindow};
  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain graphics_domain_{"Graphics", video_.graphics()};
  ByteSpanDomain text_domain_{"Text", video_.text()};
  ByteSpanDomain attributes_domain_{"Attributes", video_.attributes()};
  ByteSpanDomain characters_domain_{"Characters", video_.characters()};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>(rom_), false};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->peek(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->peek(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->ram_[address] = value;
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) { machine_->write_port(port, value); }
void Link::OnExecFetch(std::uint16_t address) { machine_->instruction_start(address); }
void Link::IRQACKCallback() { machine_->field_interrupt_ = false; }

class Smc777Factory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"smc777",
                                "",
                                "SMC-777",
                                "Sony SMC-777 and SMC-777C",
                                "Vitrine contributors",
                                "Sony's home computers of 1983 with a 3.5-inch drive built in: a Z80, text over "
                                "graphics in 16 colours, of 4096 on the SMC-777C, and an SN76489AN.",
                                "Sony",
                                1983};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"smc777", "Zilog Z80A, 4.03 MHz", "Hitachi HD46505S, text over 640x200 or 320x200, 16 colours, 38K",
         "Texas Instruments SN76489AN, one-bit speaker", "64K", "3.5-inch disk, cassette"},
        {"smc777c", "Zilog Z80A, 4.03 MHz", "Hitachi HD46505S, text over 640x200 or 320x200, 16 colours of 4096, 38K",
         "Texas Instruments SN76489AN, one-bit speaker", "64K", "3.5-inch disk, cassette"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The SMC-777C has the palette board built in.", "smc777c",
                      {{"smc777", "SMC-777"}, {"smc777c", "SMC-777C"}});
      schema.add_bool("accelerate", "Accelerate cassette loading",
                      "The loader's waiting loops are cut short while a tape plays; the memory loaded is identical. "
                      "Off, a tape loads in real time.",
                      true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The SN76489AN.", 75, 0, 100);
      schema.add_int("speaker_volume", "Speaker volume", "The one-bit output: the key clicks and the bell.", 50, 0,
                     100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"smc777.rom",
         "SMC-777 ROM",
         true,
         {{"3c24b742c38bbaac85c0409652ba36e20f4687a1", kRomSize, "SMC-777 ROM"},
          {"a7396f5c292f11639ffbf0b909e8473c5aa63518", kRomSize, "SMC-777 ROM, second version"}}},
        {kKanjiRom,
         "SMC-777 kanji ROM (MAME marks it a bad dump)",
         false,
         {{"65175c8357bcfc043d312d19cf84ec4cae7369dc", kKanjiSize, "kanjirom.dat", KnownDump::Status::Bad}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = smc777::Keyboard::bindings();
    bindings.insert({{"P1 Up", "Keypad 8, Pad1 Up"},
                     {"P1 Down", "Keypad 2, Pad1 Down"},
                     {"P1 Left", "Keypad 4, Pad1 Left"},
                     {"P1 Right", "Keypad 6, Pad1 Right"},
                     {"P1 Button 1", "Keypad 0, Pad1 A"},
                     {"P2 Up", "Pad2 Up"},
                     {"P2 Down", "Pad2 Down"},
                     {"P2 Left", "Pad2 Left"},
                     {"P2 Right", "Pad2 Right"},
                     {"P2 Button 1", "Pad2 A"},
                     {"P2 Button 2", "Pad2 B"}});
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Smc777>(params);
  }
};

} // namespace

const emu::CoreFactory& smc777_factory() {
  static const Smc777Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
