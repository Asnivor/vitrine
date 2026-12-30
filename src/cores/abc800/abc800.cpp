// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) Curt Coder
// Derived from: MAME @ db241df3f0
//               src/mame/luxor/abc80x.cpp, abc80x.h, abc80x_v.cpp (the memory and port maps, the serial chips'
//               and timers' wiring, the cassette's circuit and the program file's layout)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
//
// The Luxor ABC 800 family (docs/abc800.md): a Z80 at 3 MHz with BASIC II in 32K of ROM, a CTC, a DART for the
// keyboard, an SIO for the cassette, and one of four pictures (video.h).
//
//                ABC 800                        ABC 802                 ABC 806
//   &0000-&7FFF  ROM; &0000-&3FFF is the dots'  ROM, or the lower       ROM; the dots' memory (128K or 512K)
//                memory while DTR B says so     half of the RAM         in pages of 4K or of 32K
//   &7800-&7FFF  characters; ROM to code there  the same                the same
//   &8000-&FFFF  RAM                            RAM                     RAM

#include "cores/abc800/abc800.h"

#include "cores/abc800/keyboard.h"
#include "cores/abc800/video.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/luxor_drives.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/e0516/e0516.h"
#include "devices/io/z80ctc/z80ctc.h"
#include "devices/io/z80dart/z80dart.h"
#include "devices/io/z80sio/z80sio.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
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
using abc800::Model;

constexpr int kClockHz = 3'000'000; // the 12 MHz crystal's, divided by four
constexpr int kLineCycles = abc800::Video::kCyclesPerLine;
constexpr int kTimerClock = 2;  // the CTC's inputs run at 1.5 MHz
constexpr int kPollCycles = 32; // how often the keyboard is brought up to the processor

constexpr std::size_t kRamSize = 0x10000;
constexpr std::size_t kPart4K = 0x1000;
constexpr std::size_t kPart8K = 0x2000;
constexpr std::uint16_t kDotWindowEnd = 0x4000;
constexpr std::uint16_t kCharacters = 0x7800;
constexpr std::uint16_t kUpper = 0x8000;

// Ports
constexpr std::uint8_t kGroupMask = 0xE0;
constexpr std::uint8_t kBusPorts = 0x00;
constexpr std::uint8_t kDartPorts = 0x20;
constexpr std::uint8_t kSioPorts = 0x40;
constexpr std::uint8_t kCtcPorts = 0x60;
constexpr std::uint8_t kCrtcFlag = 0x10; // among the DART's ports
constexpr std::uint8_t kCrtcMask = 0xF9;
constexpr std::uint8_t kCrtcRead = 0x31;
constexpr std::uint8_t kCrtcSelect = 0x38;
constexpr std::uint8_t kCrtcWrite = 0x39;
constexpr std::uint8_t kPageMap = 0x34; // the ABC 806's
constexpr std::uint8_t kAttributes = 0x35;
constexpr std::uint8_t kLatch = 0x36;
constexpr std::uint8_t kSyncDelay = 0x37; // read: the clock's data, and HRU II

constexpr int kDartKeyboard = 1; // the DART's channel B
constexpr int kSioTape = 1;
constexpr std::uint8_t kDtr = 0x80; // WR5
constexpr std::uint8_t kRts = 0x02;
constexpr std::uint8_t kReceiveInterrupts = 0x18; // WR1
constexpr std::uint8_t kStatusInterrupts = 0x01;

// The cassette's data separator: a clock counts 16 to a bit's length, and an edge late in it is a 0.
constexpr int kTapeCounterEnd = 15;
constexpr int kTapeCounterStart = 4;
constexpr int kMaxTapeSkip = 200; // clocks at a time

// The ABC 806's page map: a page is there with bit 7 set, and its number is in the others, inverted.
constexpr std::uint8_t kPageOn = 0x80;
constexpr std::uint8_t kPageNumber = 0x7F;

// A program put straight into memory waits until BASIC is up.
constexpr int kProgramWaitFrames = 150;
constexpr std::size_t kProgramHeader = 16;
constexpr std::size_t kLargestProgram = 0x7000;
constexpr std::uint16_t kProgramTop = 0xF169;

constexpr std::uint32_t kWhite = 0xFFFFFFFFU;
constexpr std::uint32_t kGreen = 0xFF33FF66U;
constexpr std::uint32_t kAmber = 0xFFFFB000U;
constexpr std::uint32_t kYellow = 0xFFFFE66DU;

Model model_named(const std::string& name) {
  if (name == "abc800c") {
    return Model::Abc800C;
  }
  if (name == "abc800m" || name == "dtc") { // (Facit's DTC is an ABC 800 M with its own name in the ROM)
    return Model::Abc800M;
  }
  return name == "abc802" ? Model::Abc802 : Model::Abc806;
}

const char* model_label(Model model, const std::string& name) {
  if (name == "dtc") {
    return "Facit DTC";
  }
  switch (model) {
  case Model::Abc800C:
    return "Luxor ABC 800 C";
  case Model::Abc800M:
    return "Luxor ABC 800 M";
  case Model::Abc802:
    return "Luxor ABC 802";
  default:
    return "Luxor ABC 806";
  }
}

std::vector<devices::TapeBlock> no_other_tapes(std::span<const std::uint8_t> /*image*/, std::string_view /*name*/) {
  throw devices::TapeFormatError("Not an ABC 800 tape: a recording as WAV or CSW");
}

std::vector<std::uint8_t> need_firmware(const CoreCreateParams& params, const std::string& name, std::size_t size) {
  const std::string id = "abc800." + name;
  auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (!data || data->size() != size) {
    throw std::runtime_error("The ABC 800 needs its firmware " + id + ": see the firmware manager.");
  }
  return std::move(*data);
}

abc800::Video::Roms video_roms(Model model, const CoreCreateParams& params) {
  constexpr std::size_t kDotColours = 0x200;
  switch (model) {
  case Model::Abc800C:
    return {need_firmware(params, "saa5052", devices::Saa5050::kCharacterBytes),
            need_firmware(params, "hru2", kDotColours),
            {},
            {}};
  case Model::Abc800M:
    return {need_firmware(params, "chars_m", 0x800), need_firmware(params, "hru2", kDotColours), {}, {}};
  case Model::Abc802:
    return {need_firmware(params, "chars_802", kPart4K), {}, {}, {}};
  default:
    return {need_firmware(params, "chars_806", kPart4K), need_firmware(params, "hru2", kDotColours),
            need_firmware(params, "rad", 0x200), need_firmware(params, "v50", 0x200)};
  }
}

abc800::Keyboard make_keyboard(Model model, ControllerDefinition& controller, const CoreCreateParams& params) {
  using abc800::Keyboard;
  if (model == Model::Abc800C || model == Model::Abc800M) {
    return {controller, Keyboard::Kind::Abc800, need_firmware(params, "kb800", Keyboard::kRomBytes800), kClockHz};
  }
  return {controller, Keyboard::Kind::Abc77, need_firmware(params, "kb77", Keyboard::kRomBytes77), kClockHz};
}

std::unique_ptr<LuxorDrives> make_drives(const CoreCreateParams& params) {
  const auto unit = LuxorDrives::unit_named(params.sync_settings.get_string("disk"));
  auto rom = unit ? LuxorDrives::find_rom("abc800", params) : std::vector<std::uint8_t>{};
  return std::make_unique<LuxorDrives>(unit, std::move(rom), kClockHz, params.sync_settings.get_string("model") + "-");
}

std::size_t dot_memory(Model model, const CoreCreateParams& params) {
  if (model != Model::Abc806) {
    return abc800::Video::kDotMemory;
  }
  return params.sync_settings.get_string("memory") == "544" ? 0x80000 : 0x20000;
}

class Abc800;

struct Link {
  Abc800* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t address);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback();
};
using Cpu = devices::Z80<Link>;

class Abc800 final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit Abc800(const CoreCreateParams& params)
      : Abc800(params, model_named(params.sync_settings.get_string("model"))) {}

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    if (model_ != Model::Abc806) {
      cassette_.sample(input);
    }
    keyboard_.sample(input);
    if (program_wait_ > 0 && --program_wait_ == 0) {
      load_program();
    }
    while (frame_cycle_ < frame_cycles_) {
      if (clock_ >= next_event_) {
        run_devices();
      }
      cpu_.ExecuteOne();
      advance_clock(1);
    }
    draw_to_beam();
    video_.show();
    rtc_.run_to(clock_);
    catch_up_card();
    // The keyboard interrupts: with that allowed, the machine is looking at it whether a key goes down or not.
    polled_ = polled_ || ((dart_.wr(kDartKeyboard, 1) & kReceiveInterrupts) != 0 && cpu_.IFF1());
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    using abc800::Video;
    // The 624 dots of 12 MHz last as long as 384 square ones of a PAL picture's half of the lines.
    constexpr int kVirtualWidth = 384;
    const int rows = video_.height() / Video::kLines;
    return {video_.pixels(), Video::kWidth, video_.height(), Video::kWidth, kVirtualWidth * rows, video_.height(), 1};
  }

  void put_settings(const SettingsValues& settings) override {
    const int volume = static_cast<int>(settings.get_int("volume"));
    speaker_sound_.set_volume(volume);
    keyboard_sound_.set_volume(volume);
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
    const std::string& colour = settings.get_string("colour");
    std::uint32_t phosphor = model_ == Model::Abc802 ? kAmber : kYellow; // the ABC 815's was yellow
    if (colour == "White") {
      phosphor = kWhite;
    } else if (colour == "Green") {
      phosphor = kGreen;
    } else if (colour == "Amber") {
      phosphor = kAmber;
    } else if (colour == "Yellow") {
      phosphor = kYellow;
    }
    video_.set_colour(phosphor);
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("abc800", 1, [&] {
      archive.sync_vector("ram", ram_);
      archive.sync_vector("dots", dots_);
      archive.sync("fetch_characters", fetch_characters_);
      archive.sync("dot_window", dot_window_);
      archive.sync("lower_ram", lower_ram_);
      archive.sync_array("pages", std::span(pages_));
      archive.sync("paging", paging_);
      archive.sync("dot_register", dot_register_);
      archive.sync("attribute", attribute_);
      archive.sync("dot_colours_high", dot_colours_high_);
      archive.sync("last_fetch", last_fetch_);
      archive.sync("vector", vector_);
      archive.sync("next_event", next_event_);
      archive.sync("motor", motor_);
      archive.sync("tape_level", tape_level_);
      archive.sync("tape_input", tape_input_);
      archive.sync("tape_counter", tape_counter_);
      archive.sync("tape_bit", tape_bit_);
      archive.sync("tape_clock", tape_clock_);
      archive.sync("tape_output", tape_output_);
      archive.sync("last_tape_clock", last_tape_clock_);
      archive.sync("speaker", speaker_);
      archive.sync("program_wait", program_wait_);
      cpu_.sync_state(archive);
      ctc_.sync_state(archive);
      dart_.sync_state(archive);
      sio_.sync_state(archive);
      rtc_.sync_state(archive);
      keyboard_.sync_state(archive);
      video_.sync_state(archive);
      speaker_sound_.sync_state(archive);
      keyboard_sound_.sync_state(archive);
      tape_sound_.sync_state(archive);
      cassette_.sync_state(archive);
      drives_->sync_state(archive);
      program_slot_.sync_state(archive);
    });
  }

private:
  Abc800(const CoreCreateParams& params, Model model)
      : MachineBase(model_label(model, params.sync_settings.get_string("model")), kClockHz,
                    kLineCycles * abc800::Video::frame_lines(model)),
        model_(model), cpu_(Link{this}), keyboard_(make_keyboard(model, controller_, params)),
        cassette_({}, no_other_tapes, clock_, kClockHz), drives_(make_drives(params)), light_(cassette_, *drives_),
        program_slot_(
            {"program", "Program (straight into memory)", {"bac"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) { check_program(image); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              set_program(image, restored);
            }),
        ram_(kRamSize, 0), dots_(dot_memory(model, params), 0), video_(model, video_roms(model, params), dots_),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    accelerate_ = sync.get_bool("accelerate_loaders");
    forty_columns_ = model == Model::Abc802 && sync.get_string("columns") == "40";
    if (!rtc_.start(sync.get_string("rtc_start"))) {
      throw std::runtime_error("The ABC 806's clock setting must be a date and time: YYYY-MM-DD HH:MM:SS.");
    }
    load_roms(params);
    find_tape_wait();
    wire_devices();

    if (model_ != Model::Abc806) { // whose BASIC has no commands for one
      cassette_.add_buttons(controller_);
      cassette_.set_slot_number(bay_.attach(cassette_));
    }
    add_power_buttons();
    drives_->attach(bay_);
    bay_.attach(program_slot_);

    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    dot_domain_.rebind(std::span<std::uint8_t>(dots_));
    character_domain_.rebind(video_.characters());
    rom_domain_.rebind(std::span<std::uint8_t>(rom_));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(character_domain_);
    if (model_ != Model::Abc802) {
      add_domain(dot_domain_);
    }
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    if (model_ != Model::Abc806) {
      offer<TapeDeckStatus>(cassette_);
    }
    offer<DriveLight>(light_);
    if (drives_->card() != nullptr) {
      offer<DriveActivity>(*drives_);
      offer<DiskInfo>(*drives_);
    }
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- what is fitted ----
  void load_roms(const CoreCreateParams& params) {
    const auto add = [&](const std::string& name, std::size_t size) {
      const auto part = need_firmware(params, name, size);
      rom_.insert(rom_.end(), part.begin(), part.end());
    };
    switch (model_) {
    case Model::Abc800C:
    case Model::Abc800M:
      for (int part = 0; part < 6; ++part) {
        const bool facit = part == 3 && params.sync_settings.get_string("model") == "dtc";
        add(facit ? "facit3" : (model_ == Model::Abc800C ? "c" : "m") + std::to_string(part), kPart4K);
      }
      add("dos", kPart4K);
      add("options", kPart4K);
      break;
    case Model::Abc802:
      for (int part = 0; part < 4; ++part) {
        add("802_" + std::to_string(part), kPart8K);
      }
      break;
    case Model::Abc806:
      for (int part = 0; part < 8; ++part) {
        add("806_" + std::to_string(part), kPart4K);
      }
      break;
    }
    if (model_ == Model::Abc806) {
      dot_colours_ = need_firmware(params, "hru2", 0x200);
    }
  }

  // BIT 0,(IY+35) / JR NZ / LD A,(&FFE8) / INC A / JR Z,-12: where BASIC waits for the cassette's next character.
  void find_tape_wait() {
    constexpr int kAny = -1;
    constexpr std::array<int, 12> kLoop = {0xFD, 0xCB, 0x23, 0x46, 0x20, kAny, 0x3A, 0xE8, 0xFF, 0x3C, 0x28, 0xF4};
    const auto found = std::search(rom_.begin(), rom_.end(), kLoop.begin(), kLoop.end(),
                                   [](std::uint8_t byte, int wanted) { return wanted == kAny || byte == wanted; });
    if (found != rom_.end()) {
      tape_wait_ = static_cast<int>(found - rom_.begin());
    }
  }

  void wire_devices() {
    for (int channel = 0; channel < 3; ++channel) {
      ctc_.set_trigger_clock(channel, kTimerClock, 0);
    }
    ctc_.set_zero_count_listener([](void* machine, int channel,
                                    std::int64_t cycle) { static_cast<Abc800*>(machine)->timer_ended(channel, cycle); },
                                 this);
    dart_.set_transmit_listener(
        [](void* machine, int channel, std::uint8_t byte) {
          if (channel == kDartKeyboard) {
            static_cast<Abc800*>(machine)->keyboard_.send(byte);
          }
        },
        this);
  }

  // ---- power and reset ----
  void power_on() override {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    std::fill(dots_.begin(), dots_.end(), std::uint8_t{0});
    draw_to_beam();
    video_.power_on();
    pages_.fill(0);
    attribute_ = 0;
    dot_register_ = 0;
    keyboard_.run_to(clock_);
    keyboard_.power_on();
    program_wait_ = program_.empty() ? 0 : kProgramWaitFrames;
    reset_line();
  }
  void reset_line() override {
    draw_to_beam();
    cpu_.ResetLine();
    cpu_.FlagI = false;
    ctc_.run_to(clock_);
    ctc_.reset();
    dart_.reset();
    sio_.reset();
    dart_.set_cts(kDartKeyboard, false); // a 50 Hz picture
    dart_.set_ri(0, model_ != Model::Abc800C && !forty_columns_);
    fetch_characters_ = false;
    paging_ = false;
    dot_colours_high_ = false;
    video_.set_text_off(false);
    video_.set_columns_80(true);
    last_fetch_ = 0;
    vector_ = 0;
    motor_ = false;
    cassette_.motor(false);
    tape_counter_ = 0;
    follow_dart();
    next_event_ = clock_;
    reset_card();
  }

  // ---- the processor ----
  void instruction_start(std::uint16_t pc) {
    if (!motor_ || !cassette_.playing()) {
      return;
    }
    look_at_tape();
    if (accelerate_ && pc == tape_wait_) {
      skip_tape_wait();
    }
  }

  std::uint8_t fetch(std::uint16_t address) {
    if (model_ == Model::Abc806) {
      fetch_characters_ = in_characters(address) && (!paging_ || !page_on(address));
    } else {
      fetch_characters_ = in_characters(address);
    }
    const std::uint8_t opcode = read(address, true);
    if (last_fetch_ == 0xED && opcode == 0x4D) {
      return_from_interrupt();
    }
    last_fetch_ = opcode;
    return opcode;
  }

  // ---- interrupts: the CTC, the SIO, then the DART ----
  void update_interrupt() {
    const bool after_ctc = ctc_.ieo(true);
    cpu_.FlagI = ctc_.interrupt_request() || (after_ctc && sio_.interrupt_request()) ||
                 (sio_.ieo(after_ctc) && dart_.interrupt_request());
  }
  void acknowledge() {
    if (ctc_.interrupt_request()) {
      vector_ = ctc_.acknowledge();
    } else if (sio_.interrupt_request()) {
      vector_ = sio_.acknowledge();
    } else if (dart_.interrupt_request()) {
      vector_ = dart_.acknowledge();
    }
    update_interrupt();
  }
  void return_from_interrupt() {
    if (!ctc_.ieo(true)) {
      ctc_.reti();
    } else if (!sio_.ieo(true)) {
      sio_.reti();
    } else {
      dart_.reti();
    }
    update_interrupt();
  }

  // ---- the devices ----
  void run_devices() {
    ctc_.run_to(clock_);
    run_keyboard();
    if ((dart_.wr(kDartKeyboard, 1) & kStatusInterrupts) != 0) {
      show_vertical_sync();
    }
    update_interrupt();
    next_event_ = std::min(ctc_.next_event(), clock_ + kPollCycles);
  }

  void run_keyboard() {
    keyboard_.run_to(clock_);
    for (int clocks = keyboard_.take_clocks(); clocks > 0; --clocks) {
      dart_.clock(kDartKeyboard);
    }
    if (const auto character = keyboard_.take_character()) {
      dart_.receive(kDartKeyboard, *character);
    }
    dart_.set_dcd(kDartKeyboard, keyboard_.key_down());
    keyboard_sound_.set_level(synth_, sound_time(), keyboard_.speaker(clock_));
  }

  void timer_ended(int channel, std::int64_t cycle) {
    switch (channel) {
    case 0:
      ctc_.pulse_trigger(3, cycle);
      (void)sio_.transmit_bit(0);
      last_tape_clock_ = cycle;
      if (motor_) {
        look_at_tape();
      }
      clock_tape();
      break;
    case 2:
      dart_.clock(0);
      break;
    default:
      break;
    }
  }

  void draw_to_beam() { video_.run_to(clock_); }
  void show_vertical_sync() {
    draw_to_beam();
    dart_.set_ri(kDartKeyboard, video_.vertical_sync());
  }

  // What the DART's outputs switch.
  void follow_dart() {
    const std::uint8_t outputs = dart_.wr(kDartKeyboard, 5);
    const bool dtr = (outputs & kDtr) != 0;
    if (model_ == Model::Abc802) {
      lower_ram_ = dtr;
      draw_to_beam();
      video_.set_columns_80((outputs & kRts) == 0);
    } else {
      dot_window_ = dtr;
    }
  }

  // ---- memory ----
  [[nodiscard]] static bool in_characters(std::uint16_t address) { return address >= kCharacters && address < kUpper; }
  [[nodiscard]] bool page_on(std::uint16_t address) const {
    return (pages_[static_cast<std::size_t>(address >> 12)] & kPageOn) != 0;
  }

  enum class Place : std::uint8_t { Nothing, Rom, Ram, Dots, Characters };
  struct Target {
    Place place = Place::Nothing;
    std::size_t offset = 0;
  };

  [[nodiscard]] Target target(std::uint16_t address, bool fetching) const {
    const bool upper = address >= kUpper;
    switch (model_) {
    case Model::Abc802:
      if (upper || lower_ram_) {
        return {Place::Ram, address};
      }
      break;
    case Model::Abc806:
      return target_806(address, fetching);
    default:
      if (upper) {
        return {Place::Ram, address};
      }
      if (address < kDotWindowEnd && (dot_window_ || fetch_characters_)) {
        return {Place::Dots, address};
      }
      break;
    }
    if (in_characters(address) && !fetch_characters_) {
      return {Place::Characters, address % abc800::Video::kCharacterMemory};
    }
    return {Place::Rom, address};
  }

  // The PAL's work. A page turned on takes the place of whatever is there; code in the ROM at &7800 sees the dots'
  // memory below it, 32K at a time.
  [[nodiscard]] Target target_806(std::uint16_t address, bool fetching) const {
    const bool upper = address >= kUpper;
    const std::size_t wide_page = static_cast<std::size_t>(dot_register_ & 0xF0) << 11;
    const std::size_t in_wide_page = (wide_page | (address & 0x7FFFU)) % dots_.size();
    if (!fetching && fetch_characters_ && !upper) {
      return address < kCharacters ? Target{Place::Dots, in_wide_page} : target_806_whole(address, in_wide_page);
    }
    if (paging_ && page_on(address)) {
      const std::size_t page = ~static_cast<unsigned>(pages_[static_cast<std::size_t>(address >> 12)]) & kPageNumber;
      return {Place::Dots, ((page << 12) | (address & 0x0FFFU)) % dots_.size()};
    }
    if (dot_window_ && !upper) {
      return {Place::Dots, in_wide_page};
    }
    if (upper) {
      return {Place::Ram, address};
    }
    if (!fetching && in_characters(address)) {
      return {Place::Characters, address % abc800::Video::kCharacterMemory};
    }
    return {Place::Rom, address};
  }
  [[nodiscard]] Target target_806_whole(std::uint16_t address, std::size_t in_wide_page) const {
    return dot_window_ ? Target{Place::Dots, in_wide_page} : Target{Place::Rom, address};
  }

  [[nodiscard]] std::uint8_t look(const Target& from) const {
    switch (from.place) {
    case Place::Rom:
      return rom_[from.offset];
    case Place::Ram:
      return ram_[from.offset];
    case Place::Dots:
      return dots_[from.offset];
    case Place::Characters:
      return video_.characters()[character_offset(from.offset)];
    default:
      return 0xFF;
    }
  }
  [[nodiscard]] std::size_t character_offset(std::size_t offset) const {
    constexpr std::size_t kOneScreen = 0x400; // all there is on the ABC 800 C
    return model_ == Model::Abc800C ? offset % kOneScreen : offset;
  }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const { return look(target(address, false)); }

  std::uint8_t read(std::uint16_t address, bool fetching) {
    const Target from = target(address, fetching);
    if (from.place == Place::Characters && model_ == Model::Abc806) {
      attribute_ = video_.attributes()[from.offset];
    }
    return look(from);
  }

  void poke(std::uint16_t address, std::uint8_t value) {
    const Target to = target(address, false);
    switch (to.place) {
    case Place::Ram:
      ram_[to.offset] = value;
      break;
    case Place::Dots:
      dots_[to.offset] = value;
      break;
    case Place::Characters:
      video_.characters()[character_offset(to.offset)] = value;
      break;
    default:
      break;
    }
  }

  void write_memory(std::uint16_t address, std::uint8_t value) {
    const Target to = target(address, false);
    if (to.place == Place::Dots || to.place == Place::Characters) {
      draw_to_beam();
    }
    if (to.place == Place::Characters && model_ == Model::Abc806) {
      video_.attributes()[to.offset] = attribute_;
    }
    poke(address, value);
  }

  // ---- ports ----
  [[nodiscard]] static int serial_channel(std::uint8_t port) { return (port >> 1) & 1; }
  [[nodiscard]] static bool serial_control(std::uint8_t port) { return (port & 1) != 0; }

  std::uint8_t read_port(std::uint16_t address) {
    const auto port = static_cast<std::uint8_t>(address & 0xFF);
    std::uint8_t value = 0xFF;
    switch (port & kGroupMask) {
    case kBusPorts:
      return read_bus(port & 7);
    case kDartPorts:
      if ((port & kCrtcFlag) != 0) {
        return read_video_port(address);
      }
      value = read_dart(port);
      break;
    case kSioPorts:
      value = sio_.read(serial_channel(port), serial_control(port));
      break;
    case kCtcPorts:
      ctc_.run_to(clock_);
      value = ctc_.read(port & 3, clock_);
      break;
    default:
      return value;
    }
    update_interrupt();
    return value;
  }

  std::uint8_t read_dart(std::uint8_t port) {
    run_keyboard();
    if (serial_channel(port) == kDartKeyboard) {
      if (serial_control(port)) {
        show_vertical_sync();
      } else {
        polled_ = true;
      }
    }
    return dart_.read(serial_channel(port), serial_control(port));
  }

  std::uint8_t read_bus(int port) {
    constexpr int kSpeaker = 5;
    if (port == kSpeaker) {
      speaker_ = !speaker_;
      speaker_sound_.set_level(synth_, sound_time(), speaker_);
      return 0xFF;
    }
    devices::Luxor5521046* card = drives_->card();
    if (card == nullptr) {
      return 0xFF;
    }
    catch_up_card();
    switch (port) {
    case 0:
      return card->bus_input();
    case 1:
      return card->bus_status();
    case 7:
      card->reset();
      return 0xFF;
    default:
      return 0xFF;
    }
  }

  std::uint8_t read_video_port(std::uint16_t address) {
    const auto port = static_cast<std::uint8_t>(address & 0xFF);
    const auto high = static_cast<std::uint8_t>(address >> 8);
    if (model_ == Model::Abc806) {
      switch (port) {
      case kPageMap:
        return pages_[static_cast<std::size_t>(high >> 4)];
      case kAttributes:
        return attribute_;
      case kLatch:
        return 0x7F;
      case kSyncDelay: {
        rtc_.run_to(clock_);
        const std::size_t place = (dot_colours_high_ ? 0x100U : 0U) | high;
        return static_cast<std::uint8_t>((dot_colours_[place] & 0x0F) | (rtc_.data() ? 0x80 : 0));
      }
      default:
        break;
      }
    }
    if (model_ != Model::Abc800C && (port & kCrtcMask) == kCrtcRead) {
      draw_to_beam();
      return video_.read_register();
    }
    return 0xFF;
  }

  void write_port(std::uint16_t address, std::uint8_t value) {
    const auto port = static_cast<std::uint8_t>(address & 0xFF);
    debug_.port_write(port, value);
    switch (port & kGroupMask) {
    case kBusPorts:
      write_bus(address, value);
      return;
    case kDartPorts:
      if ((port & kCrtcFlag) != 0) {
        write_video_port(address, value);
        return;
      }
      run_keyboard();
      dart_.write(serial_channel(port), serial_control(port), value);
      follow_dart();
      break;
    case kSioPorts:
      sio_.write(serial_channel(port), serial_control(port), value);
      follow_sio();
      break;
    case kCtcPorts:
      ctc_.run_to(clock_);
      ctc_.write(port & 3, value, clock_);
      next_event_ = clock_;
      break;
    default:
      return;
    }
    update_interrupt();
  }

  void write_bus(std::uint16_t address, std::uint8_t value) {
    const int port = address & 7;
    if (port >= 6) {
      if (model_ != Model::Abc802) {
        write_dot_port(address, value);
      }
      return;
    }
    devices::Luxor5521046* card = drives_->card();
    if (card == nullptr) {
      return;
    }
    catch_up_card();
    switch (port) {
    case 0:
      card->bus_output(value);
      break;
    case 1:
      card->bus_select(value);
      break;
    case 2:
      card->bus_command1();
      break;
    case 4:
      card->bus_command3();
      break;
    default:
      break;
    }
  }

  void write_dot_port(std::uint16_t address, std::uint8_t value) {
    draw_to_beam();
    if ((address & 7) == 6) {
      dot_register_ = value;
      video_.set_dot_offset(value);
    } else if (model_ == Model::Abc806) {
      video_.set_dot_colour((address >> 8) & 0x0F, value);
    } else {
      video_.set_dot_selection(value);
    }
  }

  void write_video_port(std::uint16_t address, std::uint8_t value) {
    const auto port = static_cast<std::uint8_t>(address & 0xFF);
    draw_to_beam();
    if (model_ == Model::Abc806) {
      switch (port) {
      case kPageMap:
        pages_[static_cast<std::size_t>(address >> 12)] = value;
        return;
      case kAttributes:
        attribute_ = value;
        return;
      case kLatch:
        write_latch(value & 7, (value & 0x80) != 0);
        return;
      case kSyncDelay:
        video_.set_sync_delay(value & 0x3F);
        return;
      default:
        break;
      }
    }
    if (model_ == Model::Abc800C) {
      return;
    }
    if ((port & kCrtcMask) == kCrtcSelect) {
      video_.select_register(value);
    } else if ((port & kCrtcMask) == kCrtcWrite) {
      video_.write_register(value);
    }
  }

  void write_latch(int output, bool level) {
    switch (output) {
    case 0:
      paging_ = level;
      break;
    case 1:
      video_.set_columns_80(!level);
      break;
    case 2:
      dot_colours_high_ = level;
      break;
    case 4:
      video_.set_text_off(level);
      break;
    case 5:
      rtc_.run_to(clock_);
      rtc_.set_select(level);
      break;
    case 6:
      rtc_.set_clock(level);
      break;
    case 7:
      rtc_.set_data(level);
      break;
    default:
      break;
    }
  }

  void catch_up_card() {
    if (drives_->card() != nullptr) {
      drives_->card()->run_to(clock_);
    }
  }
  void reset_card() {
    if (drives_->card() != nullptr) {
      catch_up_card();
      drives_->card()->reset();
    }
  }

  // ---- the cassette ----
  void follow_sio() {
    const bool motor = sio_.dtr(kSioTape) && model_ != Model::Abc806;
    if (motor != motor_) {
      motor_ = motor;
      cassette_.motor(motor);
    }
  }

  // The timer's clock is twice the bits'. Out, every bit begins with a change and a 1 has another in its middle.
  void clock_tape() {
    tape_clock_ = !tape_clock_;
    if (tape_clock_) {
      tape_bit_ = sio_.transmit_bit(kSioTape);
    }
    if (tape_bit_ || tape_clock_) {
      tape_output_ = !tape_output_;
      cassette_.output(tape_output_ && !sio_.rts(kSioTape)); // BASIC lets RTS go to write
    }
    if (tape_counter_ < kTapeCounterEnd && ++tape_counter_ == kTapeCounterEnd) {
      sio_.receive_bit(kSioTape, tape_input_);
    }
  }

  void look_at_tape() {
    const bool level = cassette_.ear();
    if (level == tape_level_) {
      return;
    }
    tape_level_ = level;
    if (!accelerate_) {
      tape_sound_.set_level(synth_, sound_time(), level);
    }
    tape_input_ = tape_counter_ != kTapeCounterEnd;
    if (!tape_input_) {
      tape_counter_ = kTapeCounterStart;
    }
  }

  // BASIC is waiting for the SIO, and nothing but the tape and its clock can end that: they run on alone, a period of
  // the clock at a time, so that the processor finds the clock as it left it.
  void skip_tape_wait() {
    if ((ctc_.control(0) & devices::Z80Ctc::kCounter) == 0 || !ctc_.running(0)) {
      return;
    }
    const std::int64_t period = std::int64_t{kTimerClock} * ctc_.time_constant(0);
    const std::int64_t since = std::clamp<std::int64_t>(clock_ - last_tape_clock_, 0, period);
    for (int periods = 0; periods < kMaxTapeSkip && cassette_.playing() && !sio_.interrupt_request(); ++periods) {
      wind_tape(period - since);
      clock_tape();
      wind_tape(since);
    }
    update_interrupt();
  }
  void wind_tape(std::int64_t cycles) {
    while (cycles > 0 && cassette_.playing()) {
      const std::int64_t edge = std::max<std::int64_t>(1, cassette_.deck().cycles_to_next_edge(clock_));
      const std::int64_t step = std::min(cycles, edge);
      cassette_.deck().advance(clock_, step);
      look_at_tape();
      cycles -= step;
    }
  }

  // ---- a program put straight into memory ----
  static std::uint16_t word(std::span<const std::uint8_t> image, std::size_t place) {
    return static_cast<std::uint16_t>(image[place] | (image[place + 1] << 8));
  }
  static void check_program(std::span<const std::uint8_t> image) {
    if (image.size() < kProgramHeader || word(image, 4) > image.size() || image.size() > kLargestProgram) {
      throw std::runtime_error("Not an ABC 800 program");
    }
  }

  void set_program(std::span<const std::uint8_t> image, bool restored) {
    program_.assign(image.begin(), image.end());
    if (!restored) {
      const std::int64_t frames = clock_ / frame_cycles_;
      program_wait_ = program_.empty() ? 0 : static_cast<int>(std::max<std::int64_t>(1, kProgramWaitFrames - frames));
    }
  }

  // The header gives the sizes of the program, its variables and its COMMON area. The program goes below BASIC's
  // workspace, its variables above the COMMON area at the start of the memory.
  void load_program() {
    const std::uint16_t size = word(program_, 4);
    const std::uint16_t variables = word(program_, 6);
    const std::uint16_t first_variable = word(program_, 8);
    const std::uint16_t common = word(program_, 12);
    const auto start = static_cast<std::uint16_t>(kProgramTop - size - 8);
    const auto common_end = static_cast<std::uint16_t>(kUpper + common);
    for (std::size_t index = 0; index < program_.size(); ++index) {
      const std::size_t place =
          index < size ? start + index : std::size_t{common_end} + first_variable + (index - size);
      ram_[place % kRamSize] = program_[index];
    }
    const auto put = [this](std::uint16_t address, std::uint16_t value) {
      ram_[address] = static_cast<std::uint8_t>(value & 0xFF);
      ram_[address + 1U] = static_cast<std::uint8_t>(value >> 8);
    };
    put(0xFF06, start);
    put(0xFF08, static_cast<std::uint16_t>(start + size - 1));
    put(0xFF0A, static_cast<std::uint16_t>(common_end + variables));
    ram_[0xFF26] = program_[2];
    put(0xFF2C, common_end);
    put(0xFF30, common_end);
    put(0xFF32, static_cast<std::uint16_t>((program_[14] << 8) | program_[15]));
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"abc800"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override { return {}; }

  Model model_;
  Cpu cpu_;
  devices::Z80Ctc ctc_;
  devices::Z80Dart dart_;
  devices::Z80Sio sio_;
  devices::E0516 rtc_{kClockHz};
  devices::OneBitBeeper speaker_sound_{"speaker"};
  devices::OneBitBeeper keyboard_sound_{"keyboard"};
  devices::OneBitBeeper tape_sound_{"tape"};
  abc800::Keyboard keyboard_;
  Cassette cassette_;
  std::unique_ptr<LuxorDrives> drives_;
  TapeAndLuxorLight light_;
  ImageSlot program_slot_;
  SlotBay bay_;

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> dot_colours_; // HRU II, which the ABC 806's processor can read
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> dots_;
  abc800::Video video_;

  std::vector<std::uint8_t> program_;
  int program_wait_ = 0; // frames until it goes into memory

  bool accelerate_ = true;
  bool forty_columns_ = false;
  bool fetch_characters_ = false; // the last opcode came from &7800-&7FFF
  bool dot_window_ = false;
  bool lower_ram_ = false; // ABC 802
  // ABC 806
  std::array<std::uint8_t, 16> pages_{};
  bool paging_ = false;
  bool dot_colours_high_ = false;
  std::uint8_t attribute_ = 0;
  std::uint8_t dot_register_ = 0;

  std::uint8_t last_fetch_ = 0;
  std::uint8_t vector_ = 0;
  std::int64_t next_event_ = 0;
  bool speaker_ = false;

  int tape_wait_ = -1; // where BASIC waits for it
  bool motor_ = false;
  bool tape_level_ = false;
  bool tape_input_ = false;
  int tape_counter_ = 0;
  bool tape_bit_ = false;
  bool tape_clock_ = false;
  bool tape_output_ = false;
  std::int64_t last_tape_clock_ = 0;

  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain character_domain_{"Character RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain dot_domain_{"Video RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->fetch(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  if (address >= kUpper) {
    machine_->debug_.ram_access(address, false);
  }
  return machine_->read(address, false);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  if (address >= kUpper) {
    machine_->debug_.ram_access(address, true);
  }
  machine_->write_memory(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) { machine_->write_port(port, value); }
std::uint8_t Link::FetchDB() { return machine_->vector_; }
void Link::OnExecFetch(std::uint16_t address) { machine_->instruction_start(address); }
void Link::IRQACKCallback() { machine_->acknowledge(); }

struct FirmwareFile {
  const char* id;
  const char* label;
  std::uint64_t size;
  const char* sha1;
};

constexpr FirmwareFile kFirmwareFiles[] = {
    {"abc800.c0", "ABC 800 C BASIC, &0000", kPart4K, "a1acd817ff8c2ed93935a163c5cf3d83d8bd6fb5"},
    {"abc800.c1", "ABC 800 C BASIC, &1000", kPart4K, "bb4523ab1d190bc787f1923567b86795f66c26e2"},
    {"abc800.c2", "ABC 800 C BASIC, &2000", kPart4K, "32d1639769c4a20b7a45c44f4c6993f77397f7a1"},
    {"abc800.c3", "ABC 800 C BASIC, &3000", kPart4K, "964eb28e3d9779d1b13e0e938495133bbdb3aed3"},
    {"abc800.c4", "ABC 800 C BASIC, &4000", kPart4K, "0c4543766fe9b10bee333f3f832f6f2209e449f8"},
    {"abc800.c5", "ABC 800 C BASIC, &5000", kPart4K, "44ebe417e3fa8d7878c23b56782aac8b443f1bfc"},
    {"abc800.m0", "ABC 800 M BASIC, &0000", kPart4K, "7d0f5639a528d8d8130a22fe688d3218c77839dc"},
    {"abc800.m1", "ABC 800 M BASIC, &1000", kPart4K, "ec6210686dd9d03a5ed8c4a4e30e25834aeef71d"},
    {"abc800.m2", "ABC 800 M BASIC, &2000", kPart4K, "64fcc0f03fbc78e4c8056e1fa22aee12b3084ef5"},
    {"abc800.m3", "ABC 800 M BASIC, &3000", kPart4K, "5a51ac4a34443e14112a6bae16c92b5eb636603f"},
    {"abc800.facit3", "Facit DTC BASIC, &3000", kPart4K, "f7c33906cd3a9b6ebfb4faa6c49e9813d610b0a1"},
    {"abc800.m4", "ABC 800 M BASIC, &4000", kPart4K, "9603ce2a7b2d7b1cbeb525f5493de7e5c1e5a803"},
    {"abc800.m5", "ABC 800 M BASIC, &5000", kPart4K, "95338efa3b64b2a602a03bffc79f9df297e9534a"},
    {"abc800.dos", "ABC 800 UFD-DOS 20, &6000", kPart4K, "4bd2a541314e53955a0d53ef2f9822a202daa485"},
    {"abc800.options", "ABC 800 options, &7000", kPart4K, "5171e43213a402c2d96dee33453c8306ac1aafc8"},
    {"abc800.802_0", "ABC 802 BASIC, &0000", kPart8K, "4b7731ef801f9a03de0b5acd955f1e4a1828355d"},
    {"abc800.802_1", "ABC 802 BASIC, &2000", kPart8K, "f12a7c0fe5670ffed53c794d96eb8959c4d9f828"},
    {"abc800.802_2", "ABC 802 BASIC, &4000", kPart8K, "535cfd66c84c0370fd022d6edf702d3d1ad1b113"},
    {"abc800.802_3", "ABC 802 DOS and options, &6000", kPart8K, "a1d4cb45cf5ae21e636dddfa70c99bfd2050ad60"},
    {"abc800.806_0", "ABC 806 BASIC, &0000", kPart4K, "9b45592273a5673e4952c6fe7965fc9398c49827"},
    {"abc800.806_1", "ABC 806 BASIC, &1000", kPart4K, "f0b82089c5c8191fbc6a3ee2c78ce730c7dd5145"},
    {"abc800.806_2", "ABC 806 BASIC, &2000", kPart4K, "013bc0a2661f4630c39b340965872bf607c7bd45"},
    {"abc800.806_3", "ABC 806 BASIC, &3000", kPart4K, "991a59ed7796bdcfed310012b2bec50f0b8df01c"},
    {"abc800.806_4", "ABC 806 BASIC, &4000", kPart4K, "49a7c33623642b49dea3d7397af5a8b9dde8185b"},
    {"abc800.806_5", "ABC 806 BASIC, &5000", kPart4K, "95338efa3b64b2a602a03bffc79f9df297e9534a"},
    {"abc800.806_6", "ABC 806 DOS, &6000", kPart4K, "0dad83088222cb076648e23f50fec2fddc968883"},
    {"abc800.806_7", "ABC 806 options, &7000", kPart4K, "02d4e38009c71b84952eb3b8432ad32a98a7fe16"},
    {"abc800.saa5052", "ABC 800 C character generator (SAA5052)", 960, "ec4bc515e28e851a6433f7ca0a11ede0f1d21a68"},
    {"abc800.chars_m", "ABC 800 M character generator", 0x800, "997313781ddcbbb7121dbf9eb5f2c6b4551fc799"},
    {"abc800.chars_802", "ABC 802 character generator", kPart4K, "04cb5fc5f3d7ba9b9a5ae0ec94241d1fe83647f7"},
    {"abc800.chars_806", "ABC 806 character generator", kPart4K, "e466e80ec989fbd522c89a67d274b8f0bed1ff72"},
    {"abc800.hru2", "ABC 800 high resolution colour PROM (HRU II)", 0x200, "4ad16dc0992e31cdb2e644c7be81d334a56f7ad6"},
    {"abc800.rad", "ABC 806 character row PROM (60 90241-01)", 0x200, "4fe228ce3b84ed6f0ffd5431f2f33b94c3e5268b"},
    {"abc800.v50", "ABC 806 line PROM (60 90242-01)", 0x200, "d81e55cdddc36f5d41bf0a33104c75fac590b764"},
    {"abc800.kb800", "ABC 800 keyboard (8048)", abc800::Keyboard::kRomBytes800,
     "1824c5d304bbd09f97056cfa408e1b18b5219ba2"},
    {"abc800.kb77", "ABC 77 keyboard, for the ABC 802 and 806", abc800::Keyboard::kRomBytes77,
     "04a30141ac611d0544bbb786061515040c23480c"},
};

class Abc800Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    auto presets = model_presets(sync_schema(), "model", "Luxor ");
    for (auto& preset : presets) {
      if (preset.id == "dtc") {
        preset.label = "Facit DTC";
      }
    }
    const std::array<std::pair<const char*, const char*>, 5> kModels = {{{"abc800c", "Luxor ABC 800 C"},
                                                                         {"abc800m", "Luxor ABC 800 M"},
                                                                         {"abc802", "Luxor ABC 802"},
                                                                         {"abc806", "Luxor ABC 806"},
                                                                         {"dtc", "Facit DTC"}}};
    const auto with_drives = [&](const char* model, const std::string& label, LuxorDrives::Unit unit,
                                 const char* drives, const char* description) {
      const std::string name = LuxorDrives::unit_name(unit);
      presets.push_back({std::string(model) + "-" + name,
                         label + " with " + drives + " drives",
                         description,
                         {{"model", std::string(model)}, {"disk", name}}});
    };
    for (const auto& [model, label] : kModels) {
      with_drives(model, label, LuxorDrives::Unit::Abc830, "ABC 830", "Two 5.25-inch drives of 160K");
      with_drives(model, label, LuxorDrives::Unit::Abc832, "ABC 832", "Two 5.25-inch drives of 640K");
      with_drives(model, label, LuxorDrives::Unit::Abc838, "ABC 838", "Two 8-inch drives of 1 MB");
    }
    return presets;
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"abc800",
                                "",
                                "ABC 800",
                                "Luxor ABC 800, 802 and 806, Facit DTC",
                                "Vitrine contributors",
                                "The successors of the ABC 80 in Swedish schools and offices: a Z80 with BASIC II, 80 "
                                "columns or teletext colours, high resolution graphics, tape and disk.",
                                "Luxor",
                                1981};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 3 MHz; Intel 8048 in the keyboard", "Mullard SAA5052 teletext, 256x240 graphics",
         "1-bit speaker", "32K, 16K video, 1K characters", "cassette, floppy disk (Luxor ABC 830, 832, 838)"},
        {"abc800m", "", "Motorola MC6845, 80x24; 256x240 graphics", "", "32K, 16K video, 2K characters", ""},
        {"dtc", "", "Motorola MC6845, 80x24; 256x240 graphics", "", "32K, 16K video, 2K characters", ""},
        {"abc802", "Zilog Z80A, 3 MHz; Intel 8035 in the keyboard", "Motorola MC6845, 80x24", "", "64K, 2K characters",
         ""},
        {"abc806", "Zilog Z80A, 3 MHz; Intel 8035 in the keyboard",
         "Motorola MC6845, 80x24 in 8 colours; 512x240 graphics", "", "32K, 128K or 512K video",
         "floppy disk (Luxor ABC 830, 832, 838)"},
    };
    return kParts;
  }

  [[nodiscard]] const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The machine.", "abc800c",
                      {{"abc800c", "ABC 800 C"},
                       {"abc800m", "ABC 800 M"},
                       {"abc802", "ABC 802"},
                       {"abc806", "ABC 806"},
                       {"dtc", "Facit DTC"}});
      schema.add_enum("disk", "Disk drives", "Luxor's unit of two drives on the ABC bus.", "none",
                      {{"none", "None"},
                       {"abc830", "ABC 830 (160K)"},
                       {"abc832", "ABC 832 (640K)"},
                       {"abc838", "ABC 838 (8-inch, 1 MB)"}});
      schema.add_enum("columns", "Columns at the start (ABC 802)", "The switch S3 inside the machine.", "80",
                      {{"80", "80"}, {"40", "40"}});
      schema.add_enum("memory", "Memory (ABC 806)", "32K for programs and the rest for the picture or a RAM disk.",
                      "160", {{"160", "160K"}, {"544", "544K"}});
      schema.add_string("rtc_start", "Clock start (ABC 806)",
                        "The date and time the clock chip starts at, as YYYY-MM-DD HH:MM:SS.", "1984-01-01 00:00:00");
      schema.add_bool("accelerate_loaders", "Accelerate loaders",
                      "While BASIC waits for a character from the tape, the tape and its clock run on alone; every bit "
                      "still goes through the serial chip. Off, tapes load in real time.",
                      true);
      return schema;
    }();
    return kSync;
  }

  [[nodiscard]] const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The speaker in the machine and the one in the ABC 77 keyboard.", 50, 0,
                     100);
      schema.add_int("tape_volume", "Tape volume", "The cassette's signal, heard while a tape loads in real time.", 10,
                     0, 100);
      schema.add_enum("colour", "Picture (ABC 800 M and 802)",
                      "The monitor's phosphor. Luxor's own were yellow for the ABC 800 M and amber for the ABC 802.",
                      "Own",
                      {{"Own", "The model's own"},
                       {"White", "White"},
                       {"Green", "Green"},
                       {"Amber", "Amber"},
                       {"Yellow", "Yellow"}});
      return schema;
    }();
    return kSettings;
  }

  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const FirmwareFile& file : kFirmwareFiles) {
        list.push_back({file.id, file.label, false, {{file.sha1, file.size, file.label}}});
      }
      list.push_back(LuxorDrives::firmware("abc800", false));
      return list;
    }();
    return kFirmware;
  }

  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    return abc800::Keyboard::bindings();
  }

  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Abc800>(params);
  }
};

} // namespace

const emu::CoreFactory& abc800_factory() {
  static const Abc800Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
