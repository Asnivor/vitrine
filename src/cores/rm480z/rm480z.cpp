// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Research Machines' LINK 480Z of 1981: the 380Z's successor in one case, made to sit at the end of a school's network.
// A Z80 with 64K of RAM or 256K, a monitor (ROS) and BASIC in ROM, a cassette port and, on the option board, colour
// graphics.
//
//   page 0, after a reset   the ROMs at &0000-&1FFF, and a part of them higher up
//   page 1, for CP/M        RAM, with ROS at &E800-&F7FF
//   page 2, for BASIC       RAM, with BASIC from &9800 and ROS at &E800-&F7FF
//   page 3                  RAM
//
//   ports, by their low byte
//   &00-&17  the text's rows (the column in the high byte)   &20-&23  Z80 CTC   &38-&3B  graphics
//   &18-&1D  control and status                              &24-&27  Z80 SIO
//
// Written from the service manual (Research Machines), the machine's ROMs and MAME's driver (src/mame/rm/rm480z.cpp,
// BSD-3-Clause, Robin Sergeant). See docs/rm480z.md.

#include "cores/rm480z/rm480z.h"

#include "cores/rm480z/keyboard.h"
#include "cores/rm480z/video.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/z80ctc/z80ctc.h"
#include "devices/io/z80dart/z80dart.h"
#include "devices/sound/beeper/one_bit_beeper.h"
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
using rm480z::KeyScanner;
using rm480z::Video;

constexpr int kClockHz = 4'000'000;
constexpr int kSerialClock = kClockHz / 2'000'000; // the CTC's channel 0 counts 2 MHz
constexpr int kTimingClock = kClockHz / 125'000;   // and channel 1 125 kHz, or the edges of a tape
constexpr int kTapeCycles = 8;                     // how often a tape is looked at
constexpr int kTapeSpeed = 8;                      // frames run for one while a tape is read, with loader acceleration
constexpr std::size_t kBankSize = 0x4000;
constexpr std::size_t kLargestRam = 0x40000;
constexpr std::size_t kRomSpace = 0x8000; // the ROMs one after the other
constexpr std::uint8_t kFloating = 0xFF;

// Port &19.
constexpr std::uint8_t kPageMask = 0x03;
constexpr std::uint8_t kSingleStep = 0x04;
constexpr std::uint8_t kKeyboardOn = 0x40;
constexpr int kAllRam = 3;
// Port &1A.
constexpr std::uint8_t kTapeWriteOff = 0x01;
constexpr std::uint8_t kReadMotorOff = 0x02;
constexpr std::uint8_t kWriteMotorOff = 0x04;
constexpr std::uint8_t kSpeaker = 0x20;
constexpr std::uint8_t kSecondCharacters = 0x40;
constexpr std::uint8_t kEightyColumns = 0x80;
constexpr std::uint8_t kTapeOutput = 0x20; // port &19, read: the signal to the recorder, so that a program knows its phase
// Port &1A, read: the tape, and lines that nothing is on.
constexpr std::uint8_t kTapeSignal = 0x01;
constexpr std::uint8_t kTapeQuiet = 0x02;
constexpr std::uint8_t kIdleLines = 0xCC;

constexpr int kStepInstructions = 8; // to a non-maskable interrupt, for the front panel's single step

// The CTC's channels.
constexpr int kSerialChannel = 0;
constexpr int kTapeChannel = 1;
constexpr int kKeyChannel = 2;
constexpr int kRepeatChannel = 3;

constexpr std::string_view kMark1 = "mark1";

// A part of the ROMs in one of the memory's pages.
struct RomPart {
  int page;
  std::uint16_t from;
  std::uint16_t to; // the last address
  std::uint16_t at; // in the ROMs' space
};
// ROS and BASIC in two chips of 16K.
constexpr RomPart kMark2Parts[] = {
    {0, 0x0000, 0x07FF, 0x0000}, {0, 0x0800, 0x1FFF, 0x4800}, {0, 0x7800, 0x7FFF, 0x3800}, {0, 0xE800, 0xF7FF, 0x2800},
    {1, 0xE800, 0xF7FF, 0x2800}, {2, 0x9800, 0xBFFF, 0x5800}, {2, 0xC000, 0xC7FF, 0x4000}, {2, 0xC800, 0xE7FF, 0x0800},
    {2, 0xE800, 0xF7FF, 0x2800},
};
// ROS in one of 8K, at &0000 here, and BASIC in three, from &2000.
constexpr RomPart kMark1Parts[] = {
    {0, 0x0000, 0x07FF, 0x0000}, {0, 0x0800, 0x17FF, 0x2800}, {0, 0x1800, 0x1FFF, 0x5800}, {0, 0x3800, 0x3FFF, 0x1800},
    {0, 0xE800, 0xF7FF, 0x0800}, {1, 0xE800, 0xF7FF, 0x0800}, {2, 0x9800, 0x9FFF, 0x5800}, {2, 0xA000, 0xBFFF, 0x6000},
    {2, 0xC000, 0xD7FF, 0x4000}, {2, 0xD800, 0xDFFF, 0x3800}, {2, 0xE000, 0xE7FF, 0x2000}, {2, 0xE800, 0xF7FF, 0x0800},
};

class Rm480z;

struct Link {
  Rm480z* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t /*address*/) {}
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback();
};
using Cpu = devices::Z80<Link>;

std::vector<devices::TapeBlock> read_no_tape(std::span<const std::uint8_t> /*image*/, std::string_view /*name*/) {
  throw devices::TapeFormatError("The 480Z's tapes are WAV or CSW recordings.");
}

class Rm480z final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit Rm480z(const CoreCreateParams& params)
      : MachineBase("480Z", kClockHz, Video::kFrameCycles),
        mark1_(params.sync_settings.get_string("model") == kMark1),
        ram_size_(params.sync_settings.get_string("ram") == "256" ? kLargestRam : 0x10000),
        accelerate_(params.sync_settings.get_bool("accelerate")), cpu_(Link{this}),
        keyboard_(controller_, rm480z::keyboard_rows()), caps_key_(keyboard_.key_index(rm480z::kCapsLock)),
        cassette_({}, read_no_tape, clock_, kClockHz),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { store(address, value); }) {
    load_firmware(params);
    timers_.set_trigger_clock(kSerialChannel, kSerialClock, 0);
    timers_.set_zero_count_listener(
        [](void* context, int channel, std::int64_t /*cycle*/) {
          static_cast<Rm480z*>(context)->timer_output(channel);
        },
        this);

    add_power_buttons();
    cassette_.add_buttons(controller_);
    cassette_.set_slot_number(bay_.attach(cassette_));

    add_domain(ram_domain_);
    add_domain(text_domain_);
    add_domain(graphics_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(cassette_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    const bool caps = keyboard_.pressed(caps_key_);
    if (caps && !caps_held_) {
      caps_lock_ = !caps_lock_;
    }
    caps_held_ = caps;
    scanner_.sample(keyboard_, caps_lock_);
    cassette_.sample(input);
    video_.set_render(flags.render_video);
    run_whole_frame();
    for (int extra = 1; extra < kTapeSpeed && accelerate_ && cassette_.playing(); ++extra) {
      frame_cycle_ -= frame_cycles_;
      run_whole_frame();
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return video_.view(); }

  void put_settings(const SettingsValues& settings) override {
    const int volume = static_cast<int>(settings.get_int("volume"));
    beeper_.set_volume(volume);
    const std::string& monitor = settings.get_string("monitor");
    video_.set_monitor(monitor == "green"   ? Video::Monitor::kGreen
                       : monitor == "white" ? Video::Monitor::kWhite
                                            : Video::Monitor::kColour);
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("rm480z", 1, [&] {
      archive.sync_array("ram", std::span(ram_).first(ram_size_));
      archive.sync_array("banks", std::span(banks_));
      archive.sync("page_control", page_control_);
      archive.sync("output_control", output_control_);
      archive.sync("converter", converter_);
      archive.sync("caps_lock", caps_lock_);
      archive.sync("caps_held", caps_held_);
      archive.sync("tape_level", tape_level_);
      archive.sync("step_count", step_count_);
      archive.sync("stall", stall_);
      archive.sync("last_fetch", last_fetch_);
      archive.sync("vector", vector_);
      cpu_.sync_state(archive);
      video_.sync_state(archive);
      scanner_.sync_state(archive);
      timers_.sync_state(archive);
      serial_.sync_state(archive);
      cassette_.sync_state(archive);
      beeper_.sync_state(archive);
    });
    if (archive.is_reading()) {
      map_page();
      timers_.set_trigger_clock(kTapeChannel, tape_channel_period(), 0);
      chips_touched();
    }
  }

private:
  // ---- firmware ----
  void load_part(const CoreCreateParams& params, const std::string& id, std::size_t at, std::size_t size) {
    const auto rom = params.firmware ? params.firmware(id) : std::nullopt;
    if (!rom || rom->size() != size) {
      throw std::runtime_error("The 480Z needs its firmware (" + id + "): see the firmware manager.");
    }
    std::ranges::copy(*rom, rom_.begin() + static_cast<std::ptrdiff_t>(at));
  }
  void load_firmware(const CoreCreateParams& params) {
    if (mark1_) {
      load_part(params, "rm480z.ros12", 0x0000, 0x2000);
      // the dumps of its chips have 16K, the same 8K twice
      load_half(params, "rm480z.basic54_0", 0x2000);
      load_half(params, "rm480z.basic54_1", 0x4000);
      load_half(params, "rm480z.basic54_2", 0x6000);
    } else {
      load_part(params, "rm480z.fv20_0", 0x0000, 0x4000);
      load_part(params, "rm480z.fv20_1", 0x4000, 0x4000);
    }
    const auto characters = params.firmware("rm480z.characters");
    if (!characters || characters->size() != Video::kCharacterRomSize) {
      throw std::runtime_error("The 480Z needs its character ROM (rm480z.characters): see the firmware manager.");
    }
    video_.set_characters(std::span(*characters).first<Video::kCharacterRomSize>());
  }
  void load_half(const CoreCreateParams& params, const std::string& id, std::size_t at) {
    constexpr std::size_t kHalf = 0x2000;
    const auto rom = params.firmware(id);
    if (!rom || rom->size() != kHalf * 2) {
      throw std::runtime_error("The 480Z needs its firmware (" + id + "): see the firmware manager.");
    }
    std::copy_n(rom->begin(), kHalf, rom_.begin() + static_cast<std::ptrdiff_t>(at));
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    scanner_.reset();
    video_.power_on();
    reset_line();
  }
  void reset_line() override {
    cpu_.ResetLine();
    timers_.reset();
    serial_.reset();
    // nothing is on the serial socket
    serial_.set_cts(1, false);
    serial_.set_dcd(1, false);
    video_.reset();
    banks_ = {0, 1, 2, 3};
    step_count_ = 0;
    stall_ = 0;
    last_fetch_ = 0;
    write_page_control(0);
    write_output_control(kTapeWriteOff | kReadMotorOff | kWriteMotorOff);
    chips_touched();
  }

  void run_whole_frame() {
    while (frame_cycle_ < frame_cycles_) {
      if (clock_ % kTapeCycles == 0) {
        look_at_tape();
      }
      if (clock_ >= next_event_) {
        timers_.run_to(clock_);
        chips_touched();
      }
      if (frame_cycle_ % Video::kLineCycles == 0) {
        start_line();
      }
      if (stall_ > 0) {
        --stall_;
      } else {
        cpu_.FlagI = interrupt_;
        cpu_.ExecuteOne();
      }
      advance_clock(1);
    }
    video_.end_frame();
  }
  // The keyboard looks at a key every 64 us, which is a line.
  void start_line() {
    polled_ = polled_ || scanner_.scanning();
    if (scanner_.step()) {
      timers_.pulse_trigger(kKeyChannel, clock_);
      chips_touched();
    }
    const int line = frame_cycle_ / Video::kLineCycles;
    if (line == 0 || line == Video::kHeight) {
      timers_.set_trigger(kRepeatChannel, line != 0, clock_);
      chips_touched();
    }
  }

  // ---- the timers and the interrupts' chain: SIO, CTC ----
  void timer_output(int channel) {
    if (channel == kSerialChannel) {
      serial_.clock(1);
    } else if (channel == kTapeChannel) {
      tape_level_ = !tape_level_;
      if ((output_control_ & kTapeWriteOff) == 0) {
        cassette_.output(tape_level_);
      }
    }
  }
  // Something about the chips may have changed: when the next event is, and the interrupt line.
  void chips_touched() {
    next_event_ = timers_.next_event();
    interrupt_ = serial_.interrupt_request() || (serial_.ieo(true) && timers_.interrupt_request());
  }
  void acknowledge_interrupt() {
    vector_ = kFloating;
    if (serial_.interrupt_request()) {
      vector_ = serial_.acknowledge();
    } else if (serial_.ieo(true) && timers_.interrupt_request()) {
      vector_ = timers_.acknowledge();
    }
    chips_touched();
  }
  void return_from_interrupt() {
    if (!serial_.ieo(true)) {
      serial_.reti();
    } else {
      timers_.reti();
    }
    chips_touched();
  }

  // ---- the cassette ----
  [[nodiscard]] bool tape_reads() const { return (output_control_ & kReadMotorOff) == 0; }
  // The recorder's signal and a clock share the channel: the signal has it while its motor is on.
  [[nodiscard]] int tape_channel_period() const { return tape_reads() ? 0 : kTimingClock; }
  void look_at_tape() {
    if (tape_reads() && cassette_.playing()) {
      timers_.set_trigger(kTapeChannel, cassette_.ear(), clock_);
      chips_touched();
    }
  }

  // ---- memory ----
  // The ROM at each 2K of the page, or no ROM.
  void map_page() {
    rom_at_.fill(kNoRom);
    const int page = page_control_ & kPageMask;
    if (page == kAllRam) {
      return;
    }
    const std::span<const RomPart> parts = mark1_ ? std::span<const RomPart>(kMark1Parts) : kMark2Parts;
    for (const RomPart& part : parts) {
      if (part.page != page) {
        continue;
      }
      const int last = part.to >> kBlockShift;
      for (int block = part.from >> kBlockShift; block <= last; ++block) {
        rom_at_[static_cast<std::size_t>(block)] = part.at + (block << kBlockShift) - part.from;
      }
    }
  }
  [[nodiscard]] std::size_t ram_place(std::uint16_t address) const {
    return banks_[address >> 14] * kBankSize + (address & (kBankSize - 1));
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (const int rom = rom_at_[address >> kBlockShift]; rom != kNoRom) {
      return rom_[static_cast<std::size_t>(rom) + (address & kBlockMask)];
    }
    const std::size_t place = ram_place(address);
    return place < ram_size_ ? ram_[place] : kFloating;
  }
  void store(std::uint16_t address, std::uint8_t value) {
    if (rom_at_[address >> kBlockShift] != kNoRom) {
      return;
    }
    if (const std::size_t place = ram_place(address); place < ram_size_) {
      ram_[place] = value;
    }
  }
  std::uint8_t fetch(std::uint16_t address) {
    ++stall_; // the board lengthens every access to memory by a cycle
    if ((page_control_ & kSingleStep) != 0) {
      ++step_count_;
    }
    cpu_.SetNonMaskableInterrupt(step_count_ == kStepInstructions);
    const std::uint8_t opcode = peek(address);
    if (last_fetch_ == 0xED && opcode == 0x4D) {
      return_from_interrupt();
    }
    last_fetch_ = opcode;
    return opcode;
  }

  // ---- ports ----
  std::uint8_t read_port(std::uint16_t address) {
    const int port = address & 0xFF;
    const int high = address >> 8;
    if (port < 0x18) {
      ++stall_;
      return video_.read_text(port, high);
    }
    if (port >= 0x20 && port < 0x28) {
      const std::uint8_t value =
          port < 0x24 ? timers_.read(port & 3, clock_) : serial_.read(port & 1, (port & 2) != 0);
      chips_touched();
      return value;
    }
    if (port >= 0x38 && port < 0x3C) {
      return video_.read_graphics(frame_cycle_, port & 3);
    }
    switch (port) {
    case 0x18:
      return 0; // the switches with the machine's number on the network
    case 0x19:
      return static_cast<std::uint8_t>((Video::line_blanking(frame_cycle_) ? 0 : 0x01) |
                                       (Video::frame_blanking(frame_cycle_) ? 0x02 : 0) |
                                       (scanner_.waiting() ? 0 : 0x04) | (tape_level_ ? kTapeOutput : 0));
    case 0x1A:
      return read_inputs();
    case 0x1B:
      polled_ = true;
      return scanner_.take();
    default:
      return kFloating; // the user port has nothing on it
    }
  }
  std::uint8_t read_inputs() {
    if (!cassette_.playing()) {
      return kIdleLines | kTapeQuiet;
    }
    return static_cast<std::uint8_t>(kIdleLines | (cassette_.ear() ? kTapeSignal : 0));
  }

  void write_port(std::uint16_t address, std::uint8_t value) {
    debug_.port_write(address, value);
    const int port = address & 0xFF;
    const int high = address >> 8;
    if (port < 0x18) {
      ++stall_;
      video_.write_text(frame_cycle_, port, high, value);
      return;
    }
    if (port >= 0x20 && port < 0x28) {
      if (port < 0x24) {
        timers_.write(port & 3, value, clock_);
      } else {
        serial_.write(port & 1, (port & 2) != 0, value);
      }
      chips_touched();
      return;
    }
    if (port >= 0x38 && port < 0x3C) {
      video_.write_graphics(frame_cycle_, port & 3, value);
      return;
    }
    switch (port) {
    case 0x18:
      banks_[static_cast<std::size_t>(high & 3)] = value & 0x0F;
      break;
    case 0x19:
      write_page_control(value);
      break;
    case 0x1A:
      write_output_control(value);
      break;
    case 0x1B:
      write_converter(value);
      break;
    default:
      break;
    }
  }
  void write_page_control(std::uint8_t value) {
    page_control_ = value;
    if ((value & kSingleStep) == 0) {
      step_count_ = 0;
    }
    scanner_.hold((value & kKeyboardOn) == 0);
    map_page();
  }
  void write_output_control(std::uint8_t value) {
    timers_.run_to(clock_);
    output_control_ = value;
    timers_.switch_trigger_clock(kTapeChannel, tape_channel_period(), 0, clock_);
    cassette_.motor((value & (kReadMotorOff | kWriteMotorOff)) != (kReadMotorOff | kWriteMotorOff));
    beeper_.set_level(synth_, sound_time(), (value & kSpeaker) != 0);
    video_.set_text_mode(frame_cycle_, (value & kEightyColumns) != 0, (value & kSecondCharacters) != 0);
    chips_touched();
  }
  // The converter goes to the loudspeaker too.
  void write_converter(std::uint8_t value) {
    const int change = (value - converter_) * beeper_.volume() * kConverterStep / 100;
    converter_ = value;
    synth_.add_delta(sound_time(), change, change);
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"rm480z"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override {
    return caps_lock_ ? std::vector<std::string>{rm480z::kCapsLock} : std::vector<std::string>{};
  }

  static constexpr int kBlockShift = 11;
  static constexpr std::uint16_t kBlockMask = (1u << kBlockShift) - 1;
  static constexpr int kNoRom = -1;
  static constexpr int kConverterStep = 42; // of a level, a third of full scale over 255 of them

  const bool mark1_;
  const std::size_t ram_size_;
  const bool accelerate_;
  std::array<std::uint8_t, kRomSpace> rom_{};
  std::array<std::uint8_t, kLargestRam> ram_{};
  std::array<int, (0x10000 >> kBlockShift)> rom_at_{};
  std::array<std::uint8_t, 4> banks_{0, 1, 2, 3}; // the 16K of RAM in each quarter

  Cpu cpu_;
  Video video_;
  MatrixKeyboard keyboard_;
  const std::size_t caps_key_;
  KeyScanner scanner_;
  Cassette cassette_;
  SlotBay bay_;
  devices::Z80Ctc timers_;
  devices::Z80Dart serial_; // of the Z80 SIO, what isn't for the network
  devices::OneBitBeeper beeper_{"speaker"};

  std::uint8_t page_control_ = 0;
  std::uint8_t output_control_ = 0;
  std::uint8_t converter_ = 0;
  bool caps_lock_ = true;
  bool caps_held_ = false;
  bool tape_level_ = false;
  int step_count_ = 0; // instructions since the single step was asked for
  int stall_ = 0;      // cycles the CPU still waits
  std::uint8_t last_fetch_ = 0;
  std::uint8_t vector_ = kFloating;
  std::int64_t next_event_ = 0;
  bool interrupt_ = false;

  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_).first(ram_size_)};
  ByteSpanDomain text_domain_{"Picture", video_.text()};
  ByteSpanDomain graphics_domain_{"Graphics", video_.graphics()};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>(rom_), false};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->fetch(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  ++machine_->stall_;
  return machine_->peek(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  ++machine_->stall_;
  machine_->store(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) { machine_->write_port(port, value); }
std::uint8_t Link::FetchDB() { return machine_->vector_; }
void Link::IRQACKCallback() { machine_->acknowledge_interrupt(); }

class Rm480zFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"rm480z",
                                "",
                                "480Z",
                                "Research Machines LINK 480Z",
                                "Vitrine contributors",
                                "Research Machines' smaller school computer, usually used as a network station. It has "
                                "BASIC in ROM with colour graphics, and loads from tape.",
                                "Research Machines",
                                1981};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 4 MHz",
         "TTL, 80x24 characters; option board, 640x192 in white, 320x192 in 4 colours or 160x96 in 16",
         "Speaker, 1 bit and 8-bit converter", "64K or 256K + 2K text, 16K graphics, 32K ROM", "Cassette"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The metal case with ROS 1.2, or the later plastic one with ROS 2.2.", "mark2",
                      {{std::string(kMark1), "LINK 480Z Mk 1"}, {"mark2", "LINK 480Z Mk 2"}});
      schema.add_enum("ram", "RAM", "The board's 64K, or what the option board made of it.", "64",
                      {{"64", "64K"}, {"256", "256K"}});
      schema.add_bool("accelerate", "Accelerate cassette loading", "Runs eight times as fast while a tape plays.",
                      true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Speaker volume", "The speaker.", 50, 0, 100);
      schema.add_enum("monitor", "Monitor",
                      "A colour monitor has eight colours; the others have a socket of their own and show 256 greys.",
                      "colour", {{"colour", "Colour"}, {"white", "Black and white"}, {"green", "Green"}});
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"rm480z.fv20_0",
         "480Z firmware 2.0 (ROS 2.2B, BASIC 5.4B), chip 0",
         true,
         {{"1c063b842699dc0ad85a5a5f337f2864497f9c0f", 0x4000, "FV2.0, chip 0"}}},
        {"rm480z.fv20_1",
         "480Z firmware 2.0 (ROS 2.2B, BASIC 5.4B), chip 1",
         true,
         {{"7fdd772d4251dbf951a687d184ed787cfe21212b", 0x4000, "FV2.0, chip 1"}}},
        {"rm480z.characters",
         "480Z character ROM",
         true,
         {{"a7266357eb9be849f77a97ff3013b236c0af8289", Video::kCharacterRomSize, "CG06"}}},
        {"rm480z.ros12",
         "480Z ROS 1.2B",
         false,
         {{"c96d4b7eedadb0fb8e3732b6ba3e898e123c393f", 0x2000, "ROS 1.2B"}}},
        {"rm480z.basic54_0",
         "480Z BASIC 5.4B, chip 0",
         false,
         {{"ffce5e59788cd492937e85b368b71e8a5a2aaa9c", 0x4000, "BASIC 5.4B, chip 0"}}},
        {"rm480z.basic54_1",
         "480Z BASIC 5.4B, chip 1",
         false,
         {{"dc20df0fcfefc5e2682b47e7ce454043dc593cd8", 0x4000, "BASIC 5.4B, chip 1"}}},
        {"rm480z.basic54_2",
         "480Z BASIC 5.4B, chip 2",
         false,
         {{"04c5f17120ee085c013e600b77ca63cbb138aa4d", 0x4000, "BASIC 5.4B, chip 2"}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(rm480z::keyboard_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Rm480z>(params);
  }
};

} // namespace

const emu::CoreFactory& rm480z_factory() {
  static const Rm480zFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
