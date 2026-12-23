// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Vector-06C (Вектор-06Ц), designed in Kishinev by Donat Temirazov and Alexander Sokolov and made there and in
// other Soviet works from 1987: an 8080 (KR580VM80A) at 3 MHz with 64K of RAM, half of which is the picture's four
// planes, sixteen colours out of 256, and an 8253 for the sound. Nothing but a loader is in its ROM.
//
//   &0000  RAM, or the boot ROM while it is switched in
//   &8000, &A000, &C000, &E000  the four planes of the picture
//
// The RAM works in turns, one for the picture and one for the CPU every four clocks, so each of the CPU's machine
// cycles starts at a multiple of four. Everything the program does is locked to the raster by that, and its programs
// change the palette, the border and the planes in the middle of a line.
//
// ВВОД with БЛК resets the machine into the boot ROM; СБР with БЛК resets it with the ROM out, which starts what the
// ROM has loaded.
//
// The wiring is documented by MAME's driver (src/mame/ussr/vector06.cpp, BSD-3-Clause, Miodrag Milanovic) and the
// MiSTer core (Vector-06C.sv, modified BSD, Dmitry Tselikov and Sorgelig); the raster's timing by Emu80
// (GPL-3.0-or-later, Viktor Pykhonin). See docs/vector06.md.

#include "cores/vector06/vector06.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/disk_station.h"
#include "cores/shared/i8080_debug.h"
#include "cores/shared/i8080_tape_skip.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/vector06/keyboard.h"
#include "cores/vector06/video.h"
#include "devices/cpu/i8080/i8080.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/dac/dac8.h"
#include "devices/storage/tape/formats/vector_tape/vector_tape.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using vector06::Video;

constexpr int kClockHz = 3'000'000;
constexpr int kDotsPerClock = 4;
constexpr int kFrameClocks = Video::kFrameDots / kDotsPerClock;
constexpr int kVirtualWidth = 384; // 52 us in the square pixels of a 7.375 MHz PAL line
constexpr int kCycle = 4;          // every machine cycle takes one of the CPU's turns at the RAM, or two
constexpr int kTimerDivider = 2;   // the 8253's clock is half the CPU's
constexpr int kAyClockHz = 1'750'000;

// The beam's place at the interrupt, and how many dots after the start of the cycle that writes it a change shows
// (Emu80's measures).
constexpr int kInterruptDot = 189;
constexpr int kBorderDelay = 16;
constexpr int kWideDelay = 2;
constexpr int kScrollDelay = 16;
constexpr int kPaletteDelay = -5;
constexpr int kMemoryDelay = 8;

constexpr std::size_t kRamSize = 0x10000;
constexpr std::uint16_t kPlanes = 0x8000;
constexpr std::size_t kRamDiskSize = 0x40000;
constexpr std::size_t kRamDisks = 2;
constexpr std::size_t kLongestRomModule = 0x8000;

// The first PPI's lines.
constexpr std::uint8_t kBorderBits = 0x0F; // port B
constexpr std::uint8_t kWideBit = 0x10;
constexpr std::uint8_t kTapeOut = 0x01; // port C, and the speaker
constexpr std::uint8_t kTapeIn = 0x10;

// The RAM disk's register.
constexpr std::uint8_t kStackInDisk = 0x10;
constexpr std::uint8_t kWindowMiddle = 0x20; // &A000 to &DFFF
constexpr std::uint8_t kWindowLow = 0x40;    // &8000
constexpr std::uint8_t kWindowHigh = 0x80;   // &E000

// The loaders' delays between a bit's edges are under a millisecond.
constexpr std::int64_t kLoaderWindow = kClockHz / 50;
constexpr int kDelayLoopStates = 20; // DCR r; JNZ with their cycles stretched

// A program put straight into memory waits until the boot ROM has cleared it and set the palette.
constexpr int kProgramWaitFrames = 100;
constexpr std::uint16_t kProgramStart = 0x0100;

constexpr const char* kModel = "vector-06c";

struct RomVersion {
  const char* id; // the setting's value
  const char* label;
  const char* firmware;
  std::size_t size;
  const char* sha1;
};
constexpr std::array<RomVersion, 6> kRomVersions = {{
    {"unboot32k", "Universal boot, 32K, with BASIC and the Monitor", "vector06.unboot32k", 0x8000,
     "8cd7fb658896a7066ae93b10eaafa0f12139ad81"},
    {"unboot2k", "Universal boot, 2K", "vector06.unboot2k", 0x800, "7e5e3acfdbea2e52b0d64c5868821deaec383815"},
    {"coman", "Coman's boot, 2K", "vector06.coman", 0x800, "47fa8b02f09a1d06aa63a2b90b2597b1d93d976f"},
    {"bootbyte", "Byte's boot, 2K", "vector06.bootbyte", 0x800, "a112f4fe519bc3dbee85b09040d4804a17c9eda2"},
    {"bootos", "OS boot, 512 bytes", "vector06.bootos", 0x200, "6732f4a360cd38112c53c458842d31f5b035cf59"},
    {"boot512", "The first machines' tape loader, 512 bytes", "vector06.boot512", 0x200,
     "f6fe15cb0974aed30f9b7aa72133324a66d1ed3f"},
}};

const RomVersion& rom_version(std::string_view id) {
  const auto found = std::ranges::find_if(kRomVersions, [&](const RomVersion& version) { return version.id == id; });
  return found != kRomVersions.end() ? *found : kRomVersions.front();
}

// The opcodes whose fetch takes five states, not four, and so two turns.
constexpr std::array<bool, 256> kLongFetch = [] {
  std::array<bool, 256> table{};
  for (int opcode = 0; opcode < 256; ++opcode) {
    const bool move = opcode >= 0x40 && opcode < 0x80 && (opcode & 7) != 6 && ((opcode >> 3) & 7) != 6;
    const bool step = opcode < 0x40 && ((opcode & 6) == 4) && ((opcode >> 3) & 7) != 6;             // INR, DCR
    const bool step_pair = opcode < 0x40 && (opcode & 7) == 3;                                      // INX, DCX
    const bool stack = opcode >= 0xC0 && ((opcode & 7) == 0 || (opcode & 7) == 4 || (opcode & 7) == 5 ||
                                          (opcode & 7) == 7 || opcode == 0xE9 || opcode == 0xF9);
    table[static_cast<std::size_t>(opcode)] = move || step || step_pair || stack;
  }
  return table;
}();
constexpr std::uint8_t kExchangeStack = 0xE3; // XTHL ends with two states of its own, and so another turn

struct Program {
  std::vector<std::uint8_t> data;
  std::uint16_t load = 0;
};

std::string extension_of(std::string_view name) {
  const std::size_t dot = name.find_last_of('.');
  std::string extension(dot == std::string_view::npos ? std::string_view{} : name.substr(dot + 1));
  std::ranges::transform(extension, extension.begin(), [](char character) {
    return character >= 'A' && character <= 'Z' ? static_cast<char>(character - 'A' + 'a') : character;
  });
  return extension;
}

// Program files have no header: a .r0m loads at 0 and the others at &0100.
std::uint16_t load_address(std::string_view name) { return extension_of(name) == "r0m" ? 0 : kProgramStart; }

void check_program(std::span<const std::uint8_t> image, std::string_view name) {
  if (image.empty() || image.size() + load_address(name) > kRamSize) {
    throw std::runtime_error("Not a Vector-06C program: it doesn't fit the memory");
  }
}

std::vector<devices::TapeBlock> read_tape(std::span<const std::uint8_t> image, std::string_view name) {
  const std::string extension = extension_of(name);
  if (extension == "cas" || extension == "bas") {
    return devices::vector_basic_tape(image, name);
  }
  return devices::vector_boot_tape(image, static_cast<std::uint8_t>(load_address(name) >> 8), name);
}

class Vector06;

struct Link {
  Vector06* machine_;
  std::uint8_t fetch(std::uint16_t address);
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t read_stack(std::uint16_t address);
  void write_stack(std::uint16_t address, std::uint8_t value);
  std::uint8_t input(std::uint8_t port);
  void output(std::uint8_t port, std::uint8_t value);
  void instruction_start(std::uint16_t pc, bool interrupt);
};
using Cpu = devices::I8080<Link>;

struct Stick {
  std::array<std::size_t, 6> buttons{}; // right, left, down, up and the two fires
  int down = 0;                         // a bit for each
};

class Vector06 final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit Vector06(const CoreCreateParams& params)
      : MachineBase("Vector-06C", kClockHz, kFrameClocks), video_(std::span(ram_).subspan<kPlanes>()), link_{this},
        cpu_(link_), system_ppi_(system_lines_), extension_ppi_(extension_lines_), keyboard_(controller_),
        program_slot_(
            {"program", "Program (straight into memory)", {"rom", "r0m", "vec"}, false},
            [](std::span<const std::uint8_t> image, const std::string& name) { check_program(image, name); },
            [this](std::span<const std::uint8_t> image, const std::string& name, bool restored) {
              set_program(image, name, restored);
            }),
        disks_({82, 2, 5, 1024, 1, 44}, {"fdd"}, kClockHz),
        cassette_({"cas", "bas", "rom", "r0m", "vec"}, read_tape, clock_, kClockHz), light_(cassette_, disks_),
        ram_disk_slot_({"ramdisk", "RAM disk contents", {"edd"}, false}, check_ram_disk,
                       [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
                         set_ram_disk(image, restored);
                       }),
        rom_module_slot_({"rommodule", "ROM module (on the printer socket)", {"bin"}, false}, check_rom_module,
                         [this](std::span<const std::uint8_t> image, const std::string&, bool) {
                           rom_module_.assign(image.begin(), image.end());
                         }),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    load_rom(params, rom_version(sync.get_string("rom")));
    accelerate_ = sync.get_bool("accelerate");
    ay_fitted_ = sync.get_bool("ay");
    covox_fitted_ = sync.get_bool("covox");
    ram_disks_ = static_cast<std::size_t>(sync.get_int("ram_disks"));
    ram_disk_.resize(ram_disks_ * kRamDiskSize);
    add_sticks(sync.get_string("joystick"));
    ay_.init(kAyClockHz, kClockHz, kFrameClocks);
    ay_.set_pan(sync.get_string("ay_wiring") == "mono" ? devices::Ay3891x::Pan::Mono : devices::Ay3891x::Pan::ABC);

    cassette_.add_buttons(controller_);
    add_power_buttons();
    bay_.attach(program_slot_);
    disks_.attach(bay_);
    cassette_.set_slot_number(bay_.attach(cassette_));
    if (ram_disks_ > 0) {
      bay_.attach(ram_disk_slot_);
    }
    bay_.attach(rom_module_slot_);

    rom_domain_.rebind(std::span<std::uint8_t>(rom_));
    ram_disk_domain_.rebind(std::span<std::uint8_t>(ram_disk_));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
    if (ram_disks_ > 0) {
      add_domain(ram_disk_domain_);
    }
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(light_);
    offer<DriveActivity>(disks_);
    offer<DiskInfo>(disks_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    cassette_.sample(input);
    for (Stick& stick : sticks_) {
      stick.down = 0;
      for (std::size_t index = 0; stick_type_ != StickType::kNone && index < stick.buttons.size(); ++index) {
        stick.down |= input.pressed(stick.buttons[index]) ? 1 << index : 0;
      }
    }
    sample_reset_keys();
    if (program_wait_ > 0 && --program_wait_ == 0) {
      load_program();
    }

    video_.begin_frame(kInterruptDot);
    cpu_.set_interrupt(cpu_.IFF); // a request that finds interrupts disabled is lost
    while (frame_cycle_ < kFrameClocks) {
      advance_clock(reset_held_ || reset_keys_ ? kCycle : step_cpu());
    }
    video_.draw_until(Video::kFrameDots);
    run_timer(kFrameClocks);
    timer_clocks_ -= kFrameClocks / kTimerDivider;
    disks_.catch_up(clock_);
    if (ay_fitted_) {
      ay_.end_frame(synth_);
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {video_.pixels(), Video::kWidth, Video::kHeight, Video::kWidth, kVirtualWidth, Video::kHeight, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    const int volume = static_cast<int>(settings.get_int("volume"));
    beeper_.set_volume(volume / 2); // the speaker's bit and the timer's three join at one socket
    for (auto& voice : timer_voices_) {
      voice.set_volume(volume / 2);
    }
    covox_.set_volume(volume);
    ay_.set_volume(static_cast<int>(settings.get_int("ay_volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("vector06", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("rom_in", rom_in_);
      archive.sync("reset_keys", reset_keys_);
      archive.sync("program_wait", program_wait_);
      archive.sync("ram_disk_control", ram_disk_control_[0]);
      archive.sync("ram_disk_control2", ram_disk_control_[1]);
      archive.sync("timer_clocks", timer_clocks_);
      cpu_.sync_state(archive);
      video_.sync_state(archive);
      system_ppi_.sync_state(archive);
      extension_ppi_.sync_state(archive);
      timer_.sync_state(archive);
      beeper_.sync_state(archive);
      for (auto& voice : timer_voices_) {
        voice.sync_state(archive);
      }
      covox_.sync_state(archive);
      ay_.sync_state(archive);
      program_slot_.sync_state(archive);
      rom_module_slot_.sync_state(archive);
      cassette_.sync_state(archive);
      tape_skip_.sync_state(archive);
      disks_.sync_state(archive);
      if (ram_disks_ > 0) {
        ram_disk_slot_.sync_state(archive);
        archive.sync_array("ram_disk", std::span(ram_disk_));
      }
    });
  }

private:
  enum class StickType : std::uint8_t { kNone, kAll, kP, kS, kUspid };

  // The two PPIs' wiring.
  struct SystemLines {
    Vector06& machine;
    void ppi_port_a_output(int /*value*/) {}
    void ppi_port_c_output(int /*latch*/, bool /*lower_out*/, bool /*upper_out*/) {}
    [[nodiscard]] int ppi_port_a_input() { return 0xFF; }
    [[nodiscard]] int ppi_port_b_input() { return machine.keys(); }
    [[nodiscard]] int ppi_port_c_pins() { return machine.system_pins(); }
  };
  struct ExtensionLines {
    Vector06& machine;
    void ppi_port_a_output(int /*value*/) {}
    void ppi_port_c_output(int /*latch*/, bool /*lower_out*/, bool /*upper_out*/) {}
    [[nodiscard]] int ppi_port_a_input() { return machine.uspid_stick(); }
    [[nodiscard]] int ppi_port_b_input() { return machine.extension_port_b(); }
    [[nodiscard]] int ppi_port_c_pins() { return 0xFF; }
  };

  static void check_ram_disk(std::span<const std::uint8_t> image, const std::string& /*name*/) {
    if (image.empty() || image.size() > kRamDiskSize * kRamDisks) {
      throw std::runtime_error("Not a RAM disk's contents: they have 256K, or 512K for two");
    }
  }
  static void check_rom_module(std::span<const std::uint8_t> image, const std::string& /*name*/) {
    if (image.empty() || image.size() > kLongestRomModule) {
      throw std::runtime_error("Not a Vector-06C ROM module: it has up to 32K");
    }
  }

  void load_rom(const CoreCreateParams& params, const RomVersion& version) {
    auto data = params.firmware ? params.firmware(version.firmware) : std::nullopt;
    if (!data || data->size() != version.size) {
      throw std::runtime_error(std::string("The Vector-06C needs its firmware (") + version.firmware +
                               "): see the firmware manager.");
    }
    rom_.assign(data->begin(), data->end());
  }

  void add_sticks(std::string_view type) {
    stick_type_ = type == "all"     ? StickType::kAll
                  : type == "p"     ? StickType::kP
                  : type == "s"     ? StickType::kS
                  : type == "uspid" ? StickType::kUspid
                                    : StickType::kNone;
    if (stick_type_ == StickType::kNone) {
      return;
    }
    constexpr std::array<const char*, 6> kNames = {"Right", "Left", "Down", "Up", "Fire", "Fire 2"};
    for (std::size_t player = 0; player < sticks_.size(); ++player) {
      const std::string prefix = player == 0 ? "P1 " : "P2 ";
      const std::string group = player == 0 ? "Joystick 1" : "Joystick 2";
      for (std::size_t index = 0; index < kNames.size(); ++index) {
        sticks_[player].buttons[index] = controller_.add_button(prefix + kNames[index], group);
      }
    }
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    std::ranges::fill(ram_disk_, std::uint8_t{0});
    fill_ram_disk();
    system_ppi_.reset();
    timer_.reset();
    for (int channel = 0; channel < kTimerVoices; ++channel) {
      timer_.gate(channel, true);
    }
    video_.power_on();
    reset_line();
  }
  // The Reset button is ВВОД with БЛК.
  void reset_line() override {
    rom_in_ = true;
    program_wait_ = program_.data.empty() ? 0 : kProgramWaitFrames;
    reset_chips();
  }
  void reset_chips() {
    // The first PPI and the timer have no part in it: a game's palette, border and tune live through a reset.
    cpu_.reset();
    ram_disk_control_ = {};
    extension_ppi_.reset();
    ay_.reset();
    disks_.reset(clock_);
    disks_.select(0, 0, true, true);
  }
  void sample_reset_keys() {
    const bool start_rom = keyboard_.start_rom();
    const bool start_program = keyboard_.start_program();
    if (!reset_keys_ && start_rom) {
      program_wait_ = 0;
      rom_in_ = true;
      reset_chips();
    } else if (!reset_keys_ && start_program) {
      rom_in_ = false;
      reset_chips();
    }
    reset_keys_ = start_rom || start_program;
  }

  // ---- the CPU ----
  // One instruction. Each machine cycle begins at a multiple of four states and takes four, or eight when it has five.
  int step_cpu() {
    const bool halted = cpu_.Halted;
    state_ = 2 * kCycle; // an interrupt's acknowledge has five states; a fetch sets its own length
    last_states_ = 0;
    const int states = static_cast<int>(cpu_.step());
    if (!cpu_.IFF) {
      cpu_.set_interrupt(false);
    }
    if (halted && cpu_.Halted) {
      return kCycle;
    }
    // the cycles that touch no bus (DAD's, HLT's) are in the instruction's own count
    return std::max(state_, (states + kCycle - 1) / kCycle * kCycle) + last_states_;
  }

  // Clocks into the frame of the machine cycle that the CPU is in, and the beam then.
  [[nodiscard]] int now() const { return frame_cycle_ + state_; }
  [[nodiscard]] int dot_now() const { return now() * kDotsPerClock + kInterruptDot; }
  [[nodiscard]] std::uint32_t sound_now() const {
    return static_cast<std::uint32_t>(std::clamp(now(), 0, kFrameClocks - 1));
  }

  // ---- memory ----
  // Where an address is in the RAM disks, or -1.
  [[nodiscard]] std::ptrdiff_t in_ram_disk(std::uint16_t address, bool stack) const {
    if (stack) {
      for (std::size_t disk = 0; disk < ram_disks_; ++disk) {
        if ((ram_disk_control_[disk] & kStackInDisk) != 0) {
          return static_cast<std::ptrdiff_t>(disk * kRamDiskSize + ((ram_disk_control_[disk] >> 2) & 3u) * kRamSize +
                                             address);
        }
      }
    }
    if (address < kPlanes) {
      return -1;
    }
    constexpr std::array<std::uint8_t, 4> kWindows = {kWindowLow, kWindowMiddle, kWindowMiddle, kWindowHigh};
    const std::uint8_t window = kWindows[(address >> 13) & 3u];
    for (std::size_t disk = 0; disk < ram_disks_; ++disk) {
      if ((ram_disk_control_[disk] & window) != 0) {
        return static_cast<std::ptrdiff_t>(disk * kRamDiskSize + (ram_disk_control_[disk] & 3u) * kRamSize + address);
      }
    }
    return -1;
  }

  [[nodiscard]] std::uint8_t look(std::uint16_t address, bool stack) const {
    const std::ptrdiff_t place = in_ram_disk(address, stack);
    if (place >= 0) {
      return ram_disk_[static_cast<std::size_t>(place)];
    }
    return rom_in_ && address < rom_.size() ? rom_[address] : ram_[address];
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const { return look(address, false); }
  void poke(std::uint16_t address, std::uint8_t value) {
    const std::ptrdiff_t place = in_ram_disk(address, false);
    if (place >= 0) {
      ram_disk_[static_cast<std::size_t>(place)] = value;
    } else {
      ram_[address] = value;
    }
  }

  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address, bool stack) {
    state_ += kCycle;
    return look(address, stack);
  }
  void write_memory(std::uint16_t address, std::uint8_t value, bool stack) {
    const std::ptrdiff_t place = in_ram_disk(address, stack);
    if (place >= 0) {
      ram_disk_[static_cast<std::size_t>(place)] = value;
    } else {
      if (address >= kPlanes) {
        video_.draw_until(dot_now() + kMemoryDelay);
      }
      ram_[address] = value;
    }
    state_ += kCycle;
  }

  // ---- ports: the two lowest address lines reach most chips inverted ----
  [[nodiscard]] std::uint8_t read_port(std::uint8_t port) {
    const int reg = ~port & 3;
    switch (port >> 2) {
    case 0:
      return static_cast<std::uint8_t>(system_ppi_.read(reg));
    case 1:
      return static_cast<std::uint8_t>(extension_ppi_.read(reg));
    case 2:
      run_timer(now());
      return timer_.read(reg);
    case 3:
      return read_s_stick(port);
    case 5:
      return ay_fitted_ && port < 0x16 ? static_cast<std::uint8_t>(ay_.read()) : std::uint8_t{0xFF};
    case 6:
      return read_disk(reg);
    default:
      return 0xFF;
    }
  }

  void write_port(std::uint8_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    const int reg = ~port & 3;
    switch (port >> 2) {
    case 0:
      system_ppi_.write(reg, value);
      system_ports_changed();
      break;
    case 1:
      extension_ppi_.write(reg, value);
      // the boot ROM looks for a ROM module on the same lines, which nobody heard as sound
      if (covox_fitted_ && !rom_in_ && rom_module_.empty() && !extension_ppi_.dir_a_input()) {
        covox_.set_both(synth_, sound_now(), static_cast<std::uint8_t>(extension_ppi_.port_a_bus()));
      }
      break;
    case 2:
      run_timer(now());
      timer_.write(reg, value);
      timer_changed(now());
      break;
    case 3:
      video_.write_palette(dot_now() + kPaletteDelay, value);
      break;
    case 4:
      if (static_cast<std::size_t>(port & 3) < ram_disks_) {
        ram_disk_control_[port & 3] = value;
      }
      break;
    case 5:
      write_ay(port, value);
      break;
    case 6:
      write_disk(reg, value);
      break;
    case 7:
      disks_.catch_up(clock_);
      disks_.select(value & 1, (value & 4) != 0 ? 0 : 1, true, true);
      break;
    default:
      break;
    }
  }

  void write_ay(std::uint8_t port, std::uint8_t value) {
    if (!ay_fitted_ || port >= 0x16) {
      return;
    }
    ay_.update(synth_, static_cast<int>(sound_now()));
    if ((port & 1) != 0) {
      ay_.select_register(value & 0x0F);
    } else {
      ay_.write(value);
    }
  }

  [[nodiscard]] std::uint8_t read_disk(int reg) {
    disks_.catch_up(clock_);
    auto& controller = disks_.controller();
    switch (reg) {
    case 0:
      return controller.read_status();
    case 1:
      return controller.read_track();
    case 2:
      return controller.read_sector();
    default:
      return controller.read_data();
    }
  }
  void write_disk(int reg, std::uint8_t value) {
    disks_.catch_up(clock_);
    auto& controller = disks_.controller();
    switch (reg) {
    case 0:
      controller.write_command(value);
      break;
    case 1:
      controller.write_track(value);
      break;
    case 2:
      controller.write_sector(value);
      break;
    default:
      controller.write_data(value);
      break;
    }
  }

  // The first PPI's outputs, after any write to it. A port that is an input keeps what it last put out: the latches
  // behind the PPI hold it while the program looks at the keyboard.
  void system_ports_changed() {
    const int dot = dot_now();
    if (!system_ppi_.dir_b_input()) {
      const std::uint8_t port_b = system_ppi_.port_b_latch();
      video_.set_wide(dot + kWideDelay, (port_b & kWideBit) != 0);
      video_.set_border(dot + kBorderDelay, port_b & kBorderBits);
    }
    if (!system_ppi_.dir_a_input()) {
      video_.set_scroll(dot + kScrollDelay, static_cast<std::uint8_t>(system_ppi_.port_a_bus()));
    }
    const bool output = !system_ppi_.dir_cl_input() && (system_ppi_.port_c_latch() & kTapeOut) != 0;
    cassette_.output(output);
    beeper_.set_level(synth_, sound_now(), output);
  }

  [[nodiscard]] int keys() {
    polled_ = true;
    return keyboard_.inputs(static_cast<std::uint8_t>(system_ppi_.port_a_bus()));
  }
  [[nodiscard]] int system_pins() {
    polled_ = true;
    if (accelerate_ && cassette_.playing()) {
      tape_skip_.at_read(cpu_, cassette_.deck(), clock_);
    }
    const bool tape = cassette_.playing() && cassette_.ear();
    return 0x0F | (tape ? kTapeIn : 0) | keyboard_.modifiers();
  }

  // ---- the second PPI: joysticks, a printer or DAC, or a ROM module ----
  [[nodiscard]] bool stick_wired(StickType type) const { return stick_type_ == type || stick_type_ == StickType::kAll; }

  // The USPID's stick on port A: a closed contact reads high. Both players' have the same wires.
  [[nodiscard]] int uspid_stick() {
    if (!rom_module_.empty() || !stick_wired(StickType::kUspid)) {
      return 0xFF;
    }
    polled_ = true;
    const int down = sticks_[0].down | sticks_[1].down;
    constexpr std::array<int, 6> kBits = {0x40, 0x10, 0x20, 0x80, 0x08, 0x04}; // in the order of Stick::buttons
    int value = 0;
    for (std::size_t index = 0; index < kBits.size(); ++index) {
      value |= ((down >> index) & 1) != 0 ? kBits[index] : 0;
    }
    return value;
  }
  // The P sticks' contacts, low when closed: port C's bit 5 or 6 leaves one of the two out.
  [[nodiscard]] int extension_port_b() {
    const int port_c = extension_ppi_.port_c_latch();
    if (!rom_module_.empty()) {
      const std::size_t address = (static_cast<std::size_t>(port_c & 0x7F) << 8) |
                                  static_cast<std::size_t>(extension_ppi_.port_a_bus() & 0xFF);
      return (port_c & 0x80) != 0 && address < rom_module_.size() ? rom_module_[address] : 0xFF;
    }
    if (!stick_wired(StickType::kP)) {
      return 0xFF;
    }
    polled_ = true;
    int value = 0xFF;
    if ((port_c & 0x40) == 0) {
      value &= active_low(sticks_[0]);
    }
    if ((port_c & 0x20) == 0) {
      value &= active_low(sticks_[1]);
    }
    return value;
  }
  // The S sticks, on ports of their own.
  [[nodiscard]] std::uint8_t read_s_stick(std::uint8_t port) {
    if (port < 0x0E || !stick_wired(StickType::kS)) {
      return 0xFF;
    }
    polled_ = true;
    return static_cast<std::uint8_t>(active_low(sticks_[port & 1]));
  }
  // Both kinds have right, left, up and down on the lowest bits and the two fires on the highest.
  static int active_low(const Stick& stick) {
    constexpr std::array<int, 6> kBits = {0x01, 0x02, 0x08, 0x04, 0x40, 0x80};
    int closed = 0;
    for (std::size_t index = 0; index < kBits.size(); ++index) {
      closed |= ((stick.down >> index) & 1) != 0 ? kBits[index] : 0;
    }
    return ~closed & 0xFF;
  }

  // ---- the timer's three voices ----
  // Runs the counters to `clock` (in the frame), giving the synth each change of an output when it happens.
  void run_timer(int clock) {
    const int target = clock / kTimerDivider;
    for (int channel = 0; channel < kTimerVoices; ++channel) {
      int at = timer_clocks_;
      while (at < target) {
        const int pulses = std::min(target - at, timer_.clocks_to_change(channel));
        timer_.clock(channel, pulses);
        at += pulses;
        set_voice(channel, at * kTimerDivider);
      }
    }
    timer_clocks_ = std::max(timer_clocks_, target);
  }
  void timer_changed(int clock) {
    for (int channel = 0; channel < kTimerVoices; ++channel) {
      set_voice(channel, clock);
    }
  }
  void set_voice(int channel, int clock) {
    timer_voices_[static_cast<std::size_t>(channel)].set_level(
        synth_, static_cast<std::uint32_t>(std::clamp(clock, 0, kFrameClocks - 1)), timer_.output(channel));
  }

  // ---- media put straight into memory ----
  void set_program(std::span<const std::uint8_t> image, const std::string& name, bool restored) {
    program_.data.assign(image.begin(), image.end());
    program_.load = load_address(name);
    if (restored) {
      return; // the state has the memory, and the wait if there is one
    }
    const std::int64_t left = kProgramWaitFrames - clock_ / kFrameClocks;
    program_wait_ = program_.data.empty() ? 0 : static_cast<int>(std::max<std::int64_t>(1, left));
  }
  // As the boot ROM leaves a program it has loaded, with СБР and БЛК pressed.
  void load_program() {
    ram_disk_control_ = {};
    std::fill_n(ram_.begin(), kProgramStart, std::uint8_t{0});
    std::ranges::copy(program_.data, ram_.begin() + program_.load);
    rom_in_ = false;
    reset_chips();
  }
  void set_ram_disk(std::span<const std::uint8_t> image, bool restored) {
    ram_disk_image_.assign(image.begin(), image.end());
    if (!restored) {
      fill_ram_disk();
    }
  }
  void fill_ram_disk() {
    std::copy_n(ram_disk_image_.begin(), std::min(ram_disk_image_.size(), ram_disk_.size()), ram_disk_.begin());
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"vector06"}; }

  static constexpr int kTimerVoices = 3;

  std::array<std::uint8_t, kRamSize> ram_{};
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> ram_disk_;
  std::vector<std::uint8_t> ram_disk_image_; // what the slot's image fills it with at power on
  std::vector<std::uint8_t> rom_module_;
  Video video_;

  Link link_;
  Cpu cpu_;
  SystemLines system_lines_{*this};
  ExtensionLines extension_lines_{*this};
  devices::Ppi8255<SystemLines> system_ppi_;
  devices::Ppi8255<ExtensionLines> extension_ppi_;
  devices::I8253 timer_;
  devices::OneBitBeeper beeper_{"beeper"};
  std::array<devices::OneBitBeeper, kTimerVoices> timer_voices_ = {
      devices::OneBitBeeper("timer0"), devices::OneBitBeeper("timer1"), devices::OneBitBeeper("timer2")};
  devices::Dac8 covox_{"covox"};
  devices::Ay3891x ay_;

  vector06::Keyboard keyboard_;
  ImageSlot program_slot_;
  DiskStation disks_;
  Cassette cassette_;
  TapeAndDiskLight light_;
  ImageSlot ram_disk_slot_;
  ImageSlot rom_module_slot_;
  SlotBay bay_;

  bool accelerate_ = true;
  bool ay_fitted_ = false;
  bool covox_fitted_ = false;
  std::size_t ram_disks_ = 0;
  StickType stick_type_ = StickType::kNone;
  std::array<Stick, 2> sticks_{};

  bool rom_in_ = true;
  bool reset_keys_ = false; // БЛК is held with СБР or ВВОД: the CPU stays in reset
  std::array<std::uint8_t, kRamDisks> ram_disk_control_{};
  int timer_clocks_ = 0; // the timer's clocks since the frame began that it has counted
  int state_ = 0;        // clocks into the instruction, to the machine cycle that the CPU is in
  int last_states_ = 0;  // and those after its last access
  Program program_;
  int program_wait_ = 0; // frames until it goes into memory

  I8080TapeSkip tape_skip_{kLoaderWindow, 1, kDelayLoopStates};
  I8080Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain rom_domain_{"ROM", std::span(rom_), false};
  ByteSpanDomain ram_disk_domain_{"RAM disk", std::span(ram_disk_)};
};

std::uint8_t Link::fetch(std::uint16_t address) {
  const std::uint8_t opcode = machine_->look(address, false);
  machine_->state_ = kLongFetch[opcode] ? 2 * kCycle : kCycle;
  machine_->last_states_ = opcode == kExchangeStack ? kCycle : 0;
  return opcode;
}
std::uint8_t Link::read(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->read_memory(address, false);
}
std::uint8_t Link::read_stack(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->read_memory(address, true);
}
void Link::write(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->tape_skip_.wrote(address, value);
  machine_->write_memory(address, value, false);
}
void Link::write_stack(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->tape_skip_.wrote(address, value);
  machine_->write_memory(address, value, true);
}
std::uint8_t Link::input(std::uint8_t port) {
  const std::uint8_t value = machine_->read_port(port);
  machine_->state_ += kCycle;
  return value;
}
void Link::output(std::uint8_t port, std::uint8_t value) {
  machine_->tape_skip_.wrote(port, value);
  machine_->write_port(port, value);
  machine_->state_ += kCycle;
}
void Link::instruction_start(std::uint16_t pc, bool interrupt) {
  if (machine_->accelerate_ && machine_->cassette_.playing()) {
    machine_->tape_skip_.at_instruction(machine_->cpu_, machine_->cassette_.deck(), machine_->clock_, pc,
                                        [this](std::uint16_t at) { return machine_->peek(at); });
  }
  machine_->debug_.instruction(pc, interrupt);
}

class Vector06Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"vector06",
                                "",
                                "Vector-06C",
                                "Vector-06C",
                                "Vitrine contributors",
                                "The Vector-06C, the most colourful of the Soviet home computers: an 8080 with sixteen "
                                "colours out of 256 and three voices of a timer.",
                                "USSR",
                                1987};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Soviet KR580VM80A (an Intel 8080), 3 MHz",
         "discrete logic, 256x256 in 16 of 256 colours, 512x256 in 4 and 4",
         "KR580VI53 (Intel 8253) three voices and beeper, optional AY-3-8910 and Covox",
         "64K, 256K or 512K RAM disk", "cassette, 5.25\" disk (KR1818VG93, a WD1793)"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The machine.", kModel, {{kModel, "Vector-06C"}});
      std::vector<SettingOption> options;
      for (const RomVersion& version : kRomVersions) {
        options.push_back({version.id, version.label});
      }
      schema.add_enum("rom", "Boot ROM", "The loader it starts with. The universal one reads every medium.",
                      kRomVersions.front().id, std::move(options));
      schema.add_int("ram_disks", "RAM disks", "Barkar's quasi-disks of 256K each. Many disks need one.", 1, 0,
                     static_cast<int>(kRamDisks));
      schema.add_bool("ay", "AY sound board", "An AY-3-8910 on the extension slot.", true);
      schema.add_enum("ay_wiring", "AY channels", "How its three channels reach the two ears.", "abc",
                      {{"abc", "Stereo: A left, B middle, C right"}, {"mono", "Mono"}});
      schema.add_bool("covox", "Covox", "A sound DAC on the printer socket.", true);
      schema.add_enum("joystick", "Joysticks",
                      "Which of the three ways to wire them. A game reads one of them, so all together suit any.",
                      "all",
                      {{"all", "All three kinds"},
                       {"p", "P: on the printer socket, two sticks"},
                       {"s", "S: on the extension slot, two sticks"},
                       {"uspid", "USPID: on the printer socket, one stick"},
                       {"none", "None"}});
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
      schema.add_int("volume", "Sound volume", "The timer's three voices, the beeper and the Covox.", 50, 0, 100);
      schema.add_int("ay_volume", "AY volume", "The AY sound board.", 75, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const RomVersion& version : kRomVersions) {
        const std::string label = std::string("Vector-06C: ") + version.label;
        const bool required = list.empty();
        list.push_back({version.firmware, label, required, {{version.sha1, version.size, label}}});
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = vector06::Keyboard::bindings();
    bindings.insert({{"P1 Up", "Pad1 DPad Up"},
                     {"P1 Down", "Pad1 DPad Down"},
                     {"P1 Left", "Pad1 DPad Left"},
                     {"P1 Right", "Pad1 DPad Right"},
                     {"P1 Fire", "Pad1 A"},
                     {"P1 Fire 2", "Pad1 B"},
                     {"P2 Up", "Pad2 DPad Up"},
                     {"P2 Down", "Pad2 DPad Down"},
                     {"P2 Left", "Pad2 DPad Left"},
                     {"P2 Right", "Pad2 DPad Right"},
                     {"P2 Fire", "Pad2 A"},
                     {"P2 Fire 2", "Pad2 B"}});
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Vector06>(params);
  }
};

} // namespace

const emu::CoreFactory& vector06_factory() {
  static const Vector06Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
