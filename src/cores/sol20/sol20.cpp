// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Processor Technology's Sol-20 of 1976, the first complete personal computer with a keyboard and a picture: an 8080 on one
// board with a VDM-1 display, a CUTS cassette interface for two recorders, a serial and a parallel port, and an S-100 bus for
// its memory.
//
//   &0000  RAM on S-100 cards, up to 48K; after a restart the personality module until the CPU has gone to it
//   &C000  the personality module: 2K of ROM, SOLOS
//   &C800  the system's own RAM, 1K
//   &CC00  the display's memory, 1K
//   &D000  more RAM, if there is a card for it
//
// The ports, the display's timing and the switches are described by MAME's driver (src/mame/skeleton/ptcsol.cpp,
// BSD-3-Clause, Robbbert). See docs/sol20.md.

#include "cores/sol20/sol20.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/i8080_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/sol20/keyboard.h"
#include "devices/cpu/i8080/i8080.h"
#include "devices/io/cuts/cuts_interface.h"
#include "devices/io/im6402/im6402.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/program/solos_ent/solos_ent.h"
#include "devices/storage/tape/formats/cuts_tape/cuts_tape.h"
#include "devices/video/vdm1/vdm1.h"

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

// Everything is divided from the display's dot clock.
constexpr int kDotClockHz = 14'318'181;
constexpr int kLineDots = 102 * devices::Vdm1::kCellWidth;
constexpr int kLines60 = 260;
constexpr int kLines50 = 312;
// The cassette's and the serial port's clock: 19,200 Hz to one part in three thousand.
constexpr int kTickDots = 746;

// What a monitor shows: 52.7 us of a line, and 240 lines, or 288 at 50 Hz.
constexpr int kVisibleDots = 754;
constexpr int kLeftBorder = (kVisibleDots - devices::Vdm1::kWidth) / 2;
constexpr int kVisibleLines60 = 240;
constexpr int kVisibleLines50 = 288;
constexpr int kVirtualWidth = 640;
constexpr int kVirtualHeight = 480;

constexpr std::uint16_t kRomBase = 0xC000;
constexpr std::uint16_t kSystemRam = 0xC800;
constexpr std::uint16_t kDisplay = 0xCC00;
constexpr std::uint16_t kHighRam = 0xD000;
constexpr std::size_t kRomSize = kSystemRam - kRomBase;
constexpr std::size_t kAddressSpace = 0x10000;
constexpr std::size_t kKilobyte = 1024;

constexpr std::uint32_t kInk = 0xFFE8F0F4u; // a white P4 tube
constexpr std::uint32_t kPaper = 0xFF000000u;

// A program put straight into memory waits until SOLOS has its prompt up.
constexpr int kProgramWaitFrames = 60;

struct RomSet {
  const char* id;
  const char* label;
  const char* firmware;
  std::size_t size;
  const char* sha1;
};
constexpr std::array<RomSet, 3> kRomSets = {{
    {"solos", "SOLOS", "sol20.solos", 2048, "ac4510c3380ed4a31ccf4f538af3cb66b76701ef"},
    {"consol", "CONSOL", "sol20.consol", 1024, "84b81c60bb08a3a5435ec1be56a67aa695bce099"},
    {"dpmon", "DPMON", "sol20.dpmon", 2048, "60ff6e38082c50afcf0f40707ef65668a411008b"},
}};
struct FontRom {
  const char* id;
  const char* label;
  const char* firmware;
  const char* sha1;
};
constexpr std::array<FontRom, 2> kFonts = {{
    {"6574", "6574: control characters as symbols", "sol20.6574", "4d09aae2f933478532b7d3d1a2dee7123d9828ca"},
    {"6575", "6575: control characters as their names", "sol20.6575", "ab00798161d13f07bee3cf0e0070a2f0a805591f"},
}};

template <class Entry, std::size_t Count>
const Entry& find_entry(const std::array<Entry, Count>& entries, const std::string& id) {
  for (const Entry& entry : entries) {
    if (id == entry.id) {
      return entry;
    }
  }
  throw std::runtime_error("The Sol-20 has no " + id);
}

std::vector<std::uint8_t> firmware_image(const CoreCreateParams& params, const char* id, std::size_t size) {
  auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (!data || data->size() != size) {
    throw std::runtime_error(std::string("The Sol-20 needs its firmware (") + id + "): see the firmware manager.");
  }
  return std::move(*data);
}

std::vector<devices::TapeBlock> read_tape(std::span<const std::uint8_t> image, std::string_view /*name*/) {
  return devices::read_svt(image);
}

class Sol20;

struct Link {
  Sol20* machine_;
  std::uint8_t fetch(std::uint16_t address);
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t input(std::uint8_t port);
  void output(std::uint8_t port, std::uint8_t value);
  void instruction_start(std::uint16_t pc, bool interrupt);
};
using Cpu = devices::I8080<Link>;

class Sol20 final : public MachineBase, private OnScreenKeyboard, private Printer {
  friend struct Link;

public:
  explicit Sol20(const CoreCreateParams& params)
      : MachineBase("Sol-20", kDotClockHz, frame_dots(params.sync_settings)), link_{this}, cpu_(link_),
        keyboard_(controller_), cassettes_{{Cassette({"svt"}, read_tape, clock_, kDotClockHz),
                                            Cassette({"svt"}, read_tape, clock_, kDotClockHz, 2)}},
        light_(cassettes_),
        program_slot_(
            {"program", "Program (straight into memory)", {"ent"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) { static_cast<void>(read_program(image)); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              set_program(image, restored);
            }),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    fifty_hertz_ = sync.get_string("field_rate") == "50";
    cycle_dots_ = std::stoi(sync.get_string("cpu_clock"));
    accelerate_ = sync.get_bool("accelerate");
    upper_case_ = sync.get_bool("upper_case");
    sense_ = static_cast<std::uint8_t>(sync.get_int("sense"));
    const std::string memory = sync.get_string("ram");
    high_ram_ = memory == "60";
    ram_size_ = high_ram_ ? kRomBase : static_cast<std::size_t>(std::stoi(memory)) * kKilobyte;

    const RomSet& set = find_entry(kRomSets, sync.get_string("monitor"));
    solos_ = std::string_view(set.id) == "solos";
    rom_ = firmware_image(params, set.firmware, set.size);
    rom_.resize(kRomSize, 0xFF);
    const FontRom& font = find_entry(kFonts, sync.get_string("font"));
    display_.set_font(firmware_image(params, font.firmware, devices::Vdm1::kFontSize));

    for (Cassette& cassette : cassettes_) {
      cassette.add_buttons(controller_);
      cassette.set_slot_number(bay_.attach(cassette));
    }
    add_power_buttons();
    bay_.attach(program_slot_);

    ram_domain_.rebind(std::span(ram_).first(ram_size_));
    rom_domain_.rebind(std::span<std::uint8_t>(rom_));
    display_domain_.rebind(display_.memory());
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
    add_domain(display_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<Printer>(*this);
    offer<TapeDeckStatus>(cassettes_[0]);
    offer<DriveLight>(light_);
    offer_debugger(debug_);
    framebuffer_.assign(static_cast<std::size_t>(kVisibleDots) * kVisibleLines50, kPaper);
    printed_.reserve(kLongestPrint);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    printed_.clear();
    keyboard_.sample(input);
    if (keyboard_.restart() && !restart_held_) {
      reset_line();
    }
    restart_held_ = keyboard_.restart();
    for (Cassette& cassette : cassettes_) {
      cassette.sample(input);
    }
    if (program_wait_ > 0 && --program_wait_ == 0) {
      load_program();
    }
    display_.frame();
    next_line_ = 0;
    while (frame_cycle_ < frame_cycles_) {
      const int states = reset_held_ ? 4 : static_cast<int>(cpu_.step());
      advance_clock(states * cycle_dots_);
      speaker_.set_level(synth_, sound_time(), cpu_.inte());
      if (clock_ >= next_tick_) {
        run_ticks();
      }
    }
    draw_until(frame_cycles_);
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {framebuffer_.data(), kVisibleDots, visible_lines(), kVisibleDots, kVirtualWidth, kVirtualHeight, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    speaker_.set_volume(static_cast<int>(settings.get_int("volume")));
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
    using Cursor = devices::Vdm1::Cursor;
    const std::string cursor = settings.get_string("cursor");
    display_.set_switches({cursor == "none"    ? Cursor::None
                           : cursor == "solid" ? Cursor::Solid
                                               : Cursor::Blinking,
                           settings.get_bool("blank_controls"), settings.get_bool("reversed")});
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("sol20", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("starting", starting_);
      archive.sync("next_tick", next_tick_);
      archive.sync("ticks", ticks_);
      archive.sync("restart_held", restart_held_);
      archive.sync("program_wait", program_wait_);
      cpu_.sync_state(archive);
      display_.sync_state(archive);
      cuts_.sync_state(archive);
      serial_.sync_state(archive);
      keyboard_.sync_state(archive);
      speaker_.sync_state(archive);
      tape_sound_.sync_state(archive);
      for (Cassette& cassette : cassettes_) {
        cassette.sync_state(archive);
      }
      program_slot_.sync_state(archive);
    });
  }

private:
  static constexpr std::size_t kLongestPrint = 1024; // in a frame

  // The light of whichever recorder runs.
  class Light final : public DriveLight {
  public:
    explicit Light(const std::array<Cassette, 2>& cassettes) : cassettes_(cassettes) {}
    [[nodiscard]] bool light_on() const override { return cassettes_[0].light_on() || cassettes_[1].light_on(); }
    [[nodiscard]] std::string light_label() const override { return "Tape"; }

  private:
    const std::array<Cassette, 2>& cassettes_;
  };

  static int frame_dots(const SettingsValues& sync) {
    return kLineDots * (sync.get_string("field_rate") == "50" ? kLines50 : kLines60);
  }
  [[nodiscard]] int visible_lines() const { return fifty_hertz_ ? kVisibleLines50 : kVisibleLines60; }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    std::ranges::fill(display_.memory(), std::uint8_t{0});
    display_.write_scroll(0);
    keyboard_.power_on(upper_case_);
    program_wait_ = program_ ? kProgramWaitFrames : 0;
    reset_line();
  }

  void reset_line() override {
    starting_ = true;
    cpu_.reset();
    cuts_.reset();
    serial_.reset();
    write_control(0);
  }

  // ---- memory ----
  [[nodiscard]] bool ram_at(std::uint16_t address) const {
    if (address < kRomBase) {
      return address < ram_size_;
    }
    return (address >= kSystemRam && address < kDisplay) || (address >= kHighRam && high_ram_);
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (ram_at(address)) {
      return ram_[address];
    }
    if (address >= kRomBase && address < kSystemRam) {
      return rom_[address - kRomBase];
    }
    return address >= kDisplay && address < kHighRam ? display_.read(address) : 0xFF;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (ram_at(address)) {
      ram_[address] = value;
    } else if (address >= kDisplay && address < kHighRam) {
      display_.write(address, value);
    }
  }
  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) {
    if (starting_) [[unlikely]] {
      // the restart logic puts the module at address 0 until the CPU fetches from where it belongs
      if (address >= kRomBase) {
        starting_ = false;
      } else {
        return rom_[address % kRomSize];
      }
    }
    return peek(address);
  }
  void write_memory(std::uint16_t address, std::uint8_t value) {
    if (address >= kDisplay && address < kHighRam) {
      draw_until(frame_cycle_);
    }
    poke(address, value);
  }

  // ---- the ports ----
  enum Port : std::uint8_t {
    kSerialStatus = 0xF8,
    kSerialData = 0xF9,
    kStatus = 0xFA,
    kTapeData = 0xFB,
    kKeyboardData = 0xFC,
    kParallelData = 0xFD,
    kScroll = 0xFE,
    kSenseSwitches = 0xFF
  };

  [[nodiscard]] std::uint8_t read_port(std::uint8_t port) {
    switch (port) {
    case kSerialStatus: {
      run_ticks();
      constexpr int kClearToSend = 0x20;
      constexpr int kDataSetReady = 0x02;
      constexpr int kCarrier = 0x01;
      return static_cast<std::uint8_t>((serial_.buffer_empty() ? 0x80 : 0) | (serial_.data_ready() ? 0x40 : 0) |
                                       kClearToSend | (serial_.overrun() ? 0x10 : 0) | kDataSetReady | kCarrier);
    }
    case kSerialData:
      run_ticks();
      return serial_.read_data();
    case kStatus:
      return read_status();
    case kTapeData:
      run_ticks();
      return cuts_.read_data();
    case kKeyboardData:
      polled_ = true;
      return keyboard_.read();
    case kSenseSwitches:
      polled_ = true;
      return static_cast<std::uint8_t>(~sense_);
    default:
      return 0xFF;
    }
  }

  // Bit 0 is low when a key waits, bit 1 when the parallel port has something, bit 2 when the printer is ready.
  [[nodiscard]] std::uint8_t read_status() {
    constexpr int kUnused = 0x20;
    constexpr int kNothingParallel = 0x02;
    polled_ = true;
    run_ticks();
    skip_to_character();
    return static_cast<std::uint8_t>((cuts_.buffer_empty() ? 0x80 : 0) | (cuts_.data_ready() ? 0x40 : 0) | kUnused |
                                     (cuts_.overrun() ? 0x10 : 0) | (cuts_.framing_error() ? 0x08 : 0) |
                                     kNothingParallel | (keyboard_.ready() ? 0 : 0x01));
  }

  void write_port(std::uint8_t port, std::uint8_t value) {
    switch (port) {
    case kSerialData:
      run_ticks();
      serial_.write_data(value);
      break;
    case kStatus:
      run_ticks();
      write_control(value);
      break;
    case kTapeData:
      run_ticks();
      cuts_.write_data(value);
      break;
    case kParallelData:
      if (printed_.size() < kLongestPrint) {
        printed_.push_back(value);
      }
      break;
    case kScroll:
      draw_until(frame_cycle_);
      display_.write_scroll(value);
      break;
    default:
      break;
    }
  }

  // The recorders' motors, and the interface's speed.
  void write_control(std::uint8_t value) {
    constexpr int kMotor1 = 0x80;
    constexpr int kMotor2 = 0x40;
    constexpr int kSlow = 0x20;
    cassettes_[0].motor((value & kMotor1) != 0);
    cassettes_[1].motor((value & kMotor2) != 0);
    cuts_.set_slow((value & kSlow) != 0);
  }

  // ---- the cassettes and the serial port ----
  [[nodiscard]] bool tape_playing() const { return cassettes_[0].playing() || cassettes_[1].playing(); }

  void run_ticks() {
    while (next_tick_ <= clock_) {
      cassette_tick(next_tick_);
      ++ticks_;
      serial_.run_to(ticks_); // sixteen to a bit at 1200 baud
      const int sent = serial_.take_sent();
      if (sent >= 0 && keyboard_.local()) {
        serial_.receive(static_cast<std::uint8_t>(sent));
      }
      next_tick_ += kTickDots;
    }
  }

  void cassette_tick(std::int64_t now) {
    bool level = false;
    for (Cassette& cassette : cassettes_) {
      if (cassette.playing()) {
        level = level != cassette.deck().ear_bit(now); // both are wired to the one input
      }
    }
    cuts_.tick(level);
    for (Cassette& cassette : cassettes_) {
      if (cassette.tape_recording()) {
        cassette.deck().record_level(cuts_.output(), now);
      }
    }
    if (tape_sound_.volume() > 0) {
      tape_sound_.set_level(synth_, sound_time(), level);
    }
  }

  // The loaders ask for the next character over and over: the tape is moved on to it at once. Everything is still read
  // from the signal.
  void skip_to_character() {
    constexpr int kLongest = 2 * devices::CutsInterface::kTicksPerSecond;
    if (!accelerate_ || cuts_.data_ready() || keyboard_.ready()) {
      return;
    }
    for (int count = 0; count < kLongest && tape_playing() && !cuts_.data_ready(); ++count) {
      for (Cassette& cassette : cassettes_) {
        cassette.deck().advance(clock_, kTickDots);
      }
      cassette_tick(clock_);
    }
  }

  // ---- the picture ----
  // Draws every line that has ended by `dots` into the frame.
  void draw_until(int dots) {
    const int end = std::min(dots / kLineDots, visible_lines());
    const int top = (visible_lines() - devices::Vdm1::kHeight) / 2;
    const std::uint32_t border = display_.reversed() ? kInk : kPaper;
    while (next_line_ < end) {
      std::uint32_t* out = framebuffer_.data() + static_cast<std::ptrdiff_t>(next_line_) * kVisibleDots;
      std::fill_n(out, kVisibleDots, border);
      const int line = next_line_ - top;
      if (line >= 0 && line < devices::Vdm1::kHeight) {
        display_.draw_line(line, kInk, kPaper, out + kLeftBorder);
      }
      ++next_line_;
    }
  }

  // ---- a program put straight into memory ----
  static std::vector<devices::EntPart> read_program(std::span<const std::uint8_t> image) {
    auto parts = devices::read_solos_ent(image);
    if (!parts) {
      throw std::runtime_error("Not an ENT program: it doesn't begin with ENTER and an address");
    }
    return std::move(*parts);
  }
  void set_program(std::span<const std::uint8_t> image, bool restored) {
    if (image.empty()) {
      program_.reset();
      program_wait_ = 0;
      return;
    }
    program_ = read_program(image);
    if (!restored) {
      program_wait_ = static_cast<int>(std::max<std::int64_t>(1, kProgramWaitFrames - clock_ / frame_cycles_));
    }
  }
  // As SOLOS's ENTER and EXEC would: the program runs from its first byte with the module's address in HL, and returns to
  // the command loop.
  void load_program() {
    if (!program_) {
      return;
    }
    for (const devices::EntPart& part : *program_) {
      for (std::size_t index = 0; index < part.bytes.size(); ++index) {
        poke(static_cast<std::uint16_t>(part.address + index), part.bytes[index]);
      }
    }
    if (!solos_) {
      return;
    }
    constexpr std::uint16_t kCommandLoop = 0xC1C0;
    constexpr std::uint16_t kStack = kDisplay - 2;
    poke(kStack, kCommandLoop & 0xFF);
    poke(kStack + 1, kCommandLoop >> 8);
    starting_ = false;
    cpu_.SP = kStack;
    cpu_.set_hl(kRomBase);
    cpu_.PC = program_->front().address;
  }

  // ---- emu::OnScreenKeyboard and emu::Printer ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"sol20"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override { return keyboard_.lit(); }
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }

  Link link_;
  Cpu cpu_;
  devices::Vdm1 display_;
  devices::CutsInterface cuts_;
  devices::Im6402 serial_;
  sol20::Keyboard keyboard_;
  std::array<Cassette, 2> cassettes_;
  Light light_;
  ImageSlot program_slot_;
  SlotBay bay_;
  devices::OneBitBeeper speaker_{"speaker"};
  devices::OneBitBeeper tape_sound_{"tape"};

  std::array<std::uint8_t, kAddressSpace> ram_{}; // each card's bytes at their addresses
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint32_t> framebuffer_;
  std::vector<std::uint8_t> printed_;

  std::size_t ram_size_ = 0; // from address 0
  bool high_ram_ = false;    // and from &D000
  bool solos_ = true;
  bool fifty_hertz_ = false;
  bool accelerate_ = true;
  bool upper_case_ = true;
  int cycle_dots_ = 7; // the dot clocks of a CPU state
  std::uint8_t sense_ = 0;

  bool starting_ = true;
  bool restart_held_ = false;
  std::int64_t next_tick_ = kTickDots;
  std::int64_t ticks_ = 0;
  int next_line_ = 0;

  std::optional<std::vector<devices::EntPart>> program_;
  int program_wait_ = 0; // frames until it goes into memory

  I8080Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
  ByteSpanDomain display_domain_{"Display RAM", std::span<std::uint8_t>{}};
};

std::uint8_t Link::fetch(std::uint16_t address) { return machine_->read_memory(address); }
std::uint8_t Link::read(std::uint16_t address) {
  if (machine_->ram_at(address)) {
    machine_->debug_.ram_access(address, false);
  }
  return machine_->read_memory(address);
}
void Link::write(std::uint16_t address, std::uint8_t value) {
  if (machine_->ram_at(address)) {
    machine_->debug_.ram_access(address, true);
  }
  machine_->write_memory(address, value);
}
std::uint8_t Link::input(std::uint8_t port) { return machine_->read_port(port); }
void Link::output(std::uint8_t port, std::uint8_t value) {
  machine_->debug_.port_write(port, value);
  machine_->write_port(port, value);
}
void Link::instruction_start(std::uint16_t pc, bool interrupt) { machine_->debug_.instruction(pc, interrupt); }

class Sol20Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"sol20",
                                "",
                                "Sol-20",
                                "Sol-20",
                                "Vitrine contributors",
                                "Processor Technology's Sol Terminal Computer: an 8080 with its own keyboard and "
                                "picture in 1976, S-100 memory and two cassette recorders.",
                                "Processor Technology",
                                1976};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "Intel 8080A, 2.045 MHz", "discrete logic (a VDM-1), Motorola MCM6574 characters, 64x16",
         "the processor's INTE line", "8K to 60K on S-100 cards", "two cassette recorders (CUTS, 1200 baud)"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The Sol Terminal Computer.", "sol-20", {{"sol-20", "Sol-20"}});
      std::vector<SettingOption> monitors;
      for (const RomSet& set : kRomSets) {
        monitors.push_back({set.id, set.label});
      }
      schema.add_enum("monitor", "Personality module",
                      "The ROM on its plug-in card. SOLOS has the cassette commands; CONSOL is the plain terminal's; DPMON "
                      "is an owner's own monitor.",
                      "solos", std::move(monitors));
      schema.add_enum("ram", "Memory", "The RAM on S-100 cards. 60K has 12K above the display as well.", "48",
                      {{"8", "8K"}, {"16", "16K"}, {"32", "32K"}, {"48", "48K"}, {"60", "60K"}});
      std::vector<SettingOption> fonts;
      for (const FontRom& font : kFonts) {
        fonts.push_back({font.id, font.label});
      }
      schema.add_enum("font", "Character generator", "The Motorola part in the display's socket.", "6574",
                      std::move(fonts));
      schema.add_enum("cpu_clock", "Processor clock", "A jumper on the board, for the faster 8080s.", "7",
                      {{"7", "2.045 MHz"}, {"6", "2.386 MHz"}, {"5", "2.864 MHz"}});
      schema.add_enum("field_rate", "Field rate", "50 Hz is the manual's own change for Europe.", "60",
                      {{"60", "60 Hz"}, {"50", "50 Hz"}});
      schema.add_int("sense", "Sense switches", "The eight switches a program reads at port FF: 0 is all off.", 0, 0,
                     255);
      schema.add_bool("upper_case", "Upper Case key down at power-on",
                      "SOLOS's commands are capitals. The key itself lets go of it at any time.", true);
      schema.add_bool("accelerate", "Accelerate cassette loading",
                      "While a program waits for the tape's next character, the tape is moved on to it. Off, a tape loads "
                      "in real time.",
                      true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume",
                     "The Music System's little amplifier, on the processor's interrupt line.", 50, 0, 100);
      schema.add_int("tape_volume", "Tape volume", "The recording as it plays.", 0, 0, 100);
      schema.add_enum("cursor", "Cursor", "Switches on the display's board.", "blinking",
                      {{"blinking", "Blinking"}, {"solid", "Solid"}, {"none", "None"}});
      schema.add_bool("blank_controls", "Hide control characters", "A switch on the display's board.", false);
      schema.add_bool("reversed", "Black on white", "A switch on the display's board.", false);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const RomSet& set : kRomSets) {
        const std::string label = std::string("Sol-20: ") + set.label;
        list.push_back({set.firmware, label, std::string_view(set.id) == "solos", {{set.sha1, set.size, label}}});
      }
      for (const FontRom& font : kFonts) {
        const std::string label = std::string("Sol-20: character generator MCM") + font.id;
        list.push_back({font.firmware, label, std::string_view(font.id) == "6574",
                        {{font.sha1, devices::Vdm1::kFontSize, label}}});
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return sol20::Keyboard::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Sol20>(params);
  }
};

} // namespace

const emu::CoreFactory& sol20_factory() {
  static const Sol20Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
