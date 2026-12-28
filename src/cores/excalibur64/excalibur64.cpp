// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/ausnz/excali64.cpp (BSD-3-Clause, copyright-holder Robbbert)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later.

// The Excalibur 64, an Australian kit computer of 1984 by BGR Computers: a Z80, a 6845 with 40 or 80 columns and
// graphics made of 1536 characters a program can define, an 8253 for the sound, and a WD2793 behind a Z80 DMA. It has
// BASIC in ROM and starts CP/M from a disk.
//
//            as it starts        picture memory in        all RAM
//   &0000    ROM                 ROM                      RAM
//   &2000    ROM                 the screen               RAM
//   &3000    ROM                 which set a cell is of   RAM
//   &4000    RAM                 the defined characters   RAM
//   &C000    RAM                 RAM                      RAM
//
// From MAME's driver (the memory, ports, keyboard and colours); checked with the ROM and CP/M. See docs/excalibur64.md.

#include "cores/excalibur64/excalibur64.h"

#include "cores/excalibur64/keyboard.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/disk_station.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/parallel_printer.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "cores/shared/z80_tape_skip.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/i8251/i8251.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/io/z80dma/z80dma.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/crtc6845/crtc6845.h"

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

constexpr int kClockHz = 4'000'000;
constexpr int kFrameCycles = 312 * 256; // as the ROM sets the 6845
constexpr int kTimerCycles = 4;         // 1 MHz

// The picture in dots of 16 MHz, eight for every two T-states, from the start of the horizontal pulse.
constexpr int kDotsPerStep = 8;
constexpr int kStepCycles = 2;
constexpr int kFirstStep = 22;
constexpr int kSteps = 96;
constexpr int kWidth = kSteps * kDotsPerStep;
constexpr int kFirstLine = 16; // after the vertical pulse's start
constexpr int kHeight = 304;

constexpr std::size_t kRomPart1 = 0x4000;
constexpr std::size_t kRomPart2 = 0x2000;
constexpr std::size_t kCharacterSize = 0x1000;
constexpr std::size_t kColourSize = 32;
constexpr std::size_t kScreenSize = 0x2000;
constexpr std::size_t kDefinedSize = 0x6000;
constexpr std::size_t kRamSize = 0x10000;
constexpr std::uint16_t kScreenBase = 0x2000;
constexpr std::uint16_t kUpperBase = 0x4000;
constexpr std::uint16_t kCommonBase = 0xC000;

// Port &70.
constexpr std::uint8_t kPictureIn = 0x01;
constexpr std::uint8_t kAllRam = 0x02;
constexpr std::uint8_t kEightyColumns = 0x04;
constexpr std::uint8_t kSecondColours = 0x08;
constexpr std::uint8_t kSync = 0x10; // read only
constexpr std::uint8_t kSecondRom = 0x20;

// The drives' motors run on for this long after a pulse, by a 74123.
constexpr std::int64_t kMotorCycles = std::int64_t{kClockHz} * 36 / 10;

// The ROM's wait for an edge of the tape (&0840), which counts in B.
constexpr std::array<std::uint8_t, 8> kWaitEdge = {0x04, 0xDB, 0x62, 0xA9, 0xCB, 0x5F, 0x28, 0xF8};
constexpr std::int64_t kLoaderWindow = kClockHz / 50;

struct Rom {
  const char* id;
  const char* label;
  const char* sha1;
  std::size_t size;
};
constexpr std::array<Rom, 4> kRoms = {
    {{"rom_1.ic17", "Excalibur 64 BASIC 1.1, first ROM", "e43ec7d040c2b2e548d22fd6bbc7df8b45a26e5a", kRomPart1},
     {"rom_2.ic24", "Excalibur 64 BASIC 1.1, second ROM", "91c527cce963481b7bebf077e955ca89578bb553", kRomPart2},
     {"genex_3.ic43", "Excalibur 64 characters", "2ced636cb7b94ba9d329868d7ecf79963cefe9d9", kCharacterSize},
     {"hm7603.ic55", "Excalibur 64 colours", "331ff3c913846191ddd97cacb80bd19438c1ff71", kColourSize}}};

std::vector<devices::TapeBlock> read_tape(std::span<const std::uint8_t> /*image*/, std::string_view /*name*/) {
  throw devices::TapeFormatError("The Excalibur 64 takes tapes as WAV or CSW");
}

class Excalibur64;

struct Link {
  Excalibur64* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t address);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

constexpr std::array<Z80TapeSkip::PollLoop, 1> kPollLoops = {{{kWaitEdge, 4 + 11 + 4 + 8 + 12, 6, Cpu::B, false, 1, 1}}};

// Red and blue have three bits of the colour PROM each, green two (MAME's reading of a circuit that contradicts
// itself).
std::uint32_t prom_colour(std::uint8_t code) {
  const auto level = [&](int first) {
    constexpr std::array<int, 3> kWeights = {38, 73, 144};
    int sum = 0;
    for (std::size_t bit = 0; bit < kWeights.size(); ++bit) {
      sum += ((code >> (first + static_cast<int>(bit))) & 1) != 0 ? kWeights[bit] : 0;
    }
    return static_cast<std::uint32_t>(sum);
  };
  const std::uint32_t green = (code >> 6) * 85u;
  return 0xFF000000 | (level(0) << 16) | (green << 8) | level(3);
}

constexpr std::array<std::uint32_t, 8> kBackgrounds = {0xFF000000, 0xFFFF0000, 0xFF0000FF, 0xFFFF00FF,
                                                       0xFF00FF00, 0xFFFFFF00, 0xFF00FFFF, 0xFFFFFFFF};

class Excalibur64 final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;
  friend class devices::Ppi8255<Excalibur64>;
  friend class devices::Crtc6845<Excalibur64>;
  using Crtc = devices::Crtc6845<Excalibur64>;

public:
  explicit Excalibur64(const CoreCreateParams& params)
      : MachineBase("Excalibur 64", kClockHz, kFrameCycles), cpu_(Link{this}), crtc_(Crtc::Type::Type0, *this),
        ppi_(*this), keyboard_(controller_, excalibur64::keyboard_rows()), cassette_({}, read_tape, clock_, kClockHz),
        disks_({80, 2, 5, 1024, 1, 44}, {"img", "dsk"}, kClockHz), light_(cassette_, disks_),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    accelerate_ = params.sync_settings.get_bool("accelerate");
    ram_.resize(kRamSize);
    screen_.resize(kScreenSize);
    defined_.resize(kDefinedSize);
    picture_.resize(static_cast<std::size_t>(kWidth) * kHeight);
    shown_.resize(picture_.size());
    load_roms(params);
    caps_key_ = keyboard_.key_index("Key Caps Lock");
    cassette_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));
    disks_.attach(bay_);

    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    screen_domain_.rebind(std::span<std::uint8_t>(screen_));
    defined_domain_.rebind(std::span<std::uint8_t>(defined_));
    rom_domain_.rebind(std::span<std::uint8_t>(rom_));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(screen_domain_);
    add_domain(defined_domain_);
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
    printer_.begin_frame();
    keyboard_.sample(input);
    cassette_.sample(input);
    const bool caps = keyboard_.pressed(caps_key_);
    if (caps && !caps_held_) {
      caps_lock_ = !caps_lock_;
    }
    caps_held_ = caps;
    while (frame_cycle_ < kFrameCycles) {
      if (!dma_cycle()) {
        cpu_.ExecuteOne();
      }
      advance_clock(1);
      if (clock_ % kStepCycles == 0) {
        run_picture();
      }
      if (clock_ % kTimerCycles == 0) {
        timer_.clock(0);
        speaker_.set_level(synth_, sound_time(), timer_.output(0));
      }
    }
    disks_.catch_up(clock_);
    set_motors();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {shown_.data(), kWidth, kHeight, kWidth, kWidth, 2 * kHeight, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    speaker_.set_volume(static_cast<int>(settings.get_int("volume")));
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("excalibur64", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("screen", std::span(screen_));
      archive.sync_array("defined", std::span(defined_));
      archive.sync("mode", mode_);
      archive.sync("drive_latch", drive_latch_);
      archive.sync("motor_until", motor_until_);
      archive.sync("dma_wait", dma_wait_);
      archive.sync("caps_lock", caps_lock_);
      archive.sync("caps_held", caps_held_);
      archive.sync("beam_step", beam_step_);
      archive.sync("beam_line", beam_line_);
      archive.sync("half_character", half_character_);
      archive.sync_array("picture", std::span(picture_));
      archive.sync_array("shown", std::span(shown_));
      cpu_.sync_state(archive);
      crtc_.sync_state(archive);
      ppi_.sync_state(archive);
      timer_.sync_state(archive);
      serial_.sync_state(archive);
      dma_.sync_state(archive);
      disks_.sync_state(archive);
      speaker_.sync_state(archive);
      tape_sound_.sync_state(archive);
      cassette_.sync_state(archive);
      tape_skip_.sync_state(archive);
      printer_.sync_state(archive);
    });
  }

private:
  void load_roms(const CoreCreateParams& params) {
    std::array<std::vector<std::uint8_t>, kRoms.size()> images;
    for (std::size_t index = 0; index < kRoms.size(); ++index) {
      const Rom& rom = kRoms[index];
      const auto data = params.firmware ? params.firmware(rom.id) : std::nullopt;
      if (!data || data->size() != rom.size) {
        throw std::runtime_error(std::string("The Excalibur 64 needs its firmware (") + rom.id +
                                 "): see the firmware manager.");
      }
      images[index].assign(data->begin(), data->end());
    }
    rom_ = std::move(images[0]);
    rom_.insert(rom_.end(), images[1].begin(), images[1].end());
    characters_ = std::move(images[2]);
    for (std::size_t index = 0; index < colours_.size(); ++index) {
      colours_[index] = prom_colour(images[3][index]);
    }
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.assign(ram_.size(), 0);
    screen_.assign(screen_.size(), 0);
    defined_.assign(defined_.size(), 0);
    crtc_.hard_reset();
    timer_.reset();
    for (int channel = 0; channel < 3; ++channel) {
      timer_.gate(channel, true);
    }
    caps_lock_ = false;
    motor_until_ = clock_;
    reset_line();
  }
  void reset_line() override {
    cpu_.ResetLine();
    ppi_.reset();
    printer_.strobe(false); // its port is an input until the ROM sets the chip
    serial_.reset();
    dma_.reset();
    dma_wait_ = 0;
    disks_.reset(clock_);
    drive_latch_ = 0;
    write_mode(0);
    set_motors();
  }

  // ---- the CPU and the DMA ----
  void instruction_start(std::uint16_t pc) {
    if (accelerate_ && cassette_.playing()) {
      tape_skip_.at_instruction(cpu_, cassette_.deck(), {clock_}, pc, [this](std::uint16_t at) { return peek(at); });
    }
  }
  // The Z80 DMA takes the bus for a byte whenever the disk controller has one. True while it holds the CPU.
  bool dma_cycle() {
    if (dma_wait_ > 0) {
      --dma_wait_;
      return true;
    }
    if (!dma_.enabled()) {
      return false;
    }
    disks_.catch_up(clock_);
    if (!dma_.ready(disks_.controller().data_request())) {
      return false;
    }
    const std::uint8_t value =
        dma_.source_io() ? read_port(static_cast<std::uint8_t>(dma_.source())) : peek(dma_.source());
    if (dma_.transfers()) {
      if (dma_.destination_io()) {
        write_port(static_cast<std::uint8_t>(dma_.destination()), value);
      } else {
        poke(dma_.destination(), value);
      }
    }
    dma_wait_ = dma_.complete(value) - 1;
    return true;
  }

  // ---- memory ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address >= kCommonBase || (mode_ & kAllRam) != 0) {
      return ram_[address];
    }
    const bool picture = (mode_ & kPictureIn) != 0;
    if (address < kScreenBase) {
      return rom_[address + ((mode_ & kSecondRom) != 0 ? std::size_t{kScreenBase} : 0)];
    }
    if (address < kUpperBase) {
      return picture ? screen_[address - kScreenBase] : rom_[address + std::size_t{kScreenBase}];
    }
    return picture ? read_defined(address) : ram_[address];
  }
  [[nodiscard]] std::uint8_t read_defined(std::uint16_t address) const {
    // The ROM goes back to its start if this byte is another (&1CE3 of its second half): what the real circuit does
    // there isn't known.
    constexpr std::uint16_t kGuard = 0x9FFF;
    constexpr std::uint8_t kGuardValue = 0xFE;
    if (address == kGuard) {
      return kGuardValue;
    }
    const std::size_t offset = static_cast<std::size_t>(address) - kUpperBase;
    return offset < kDefinedSize ? defined_[offset] : 0xFF;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address >= kCommonBase || (mode_ & kAllRam) != 0 || address < kScreenBase) {
      ram_[address] = value; // under the ROM too
    } else if (address < kUpperBase) {
      screen_[address - kScreenBase] = value;
    } else if ((mode_ & kPictureIn) == 0) {
      ram_[address] = value;
    } else if (const std::size_t offset = static_cast<std::size_t>(address) - kUpperBase; offset < kDefinedSize) {
      defined_[offset] = value;
    }
  }

  // ---- ports ----
  [[nodiscard]] std::uint8_t read_port(std::uint8_t port) {
    switch (port >> 4) {
    case 0x0:
      return read_keys();
    case 0x1:
      serial_.run_to(clock_);
      return (port & 1) != 0 ? serial_.status() : serial_.read_data();
    case 0x2:
      return timer_.read(port & 3);
    case 0x3:
      return (port & 1) != 0 ? static_cast<std::uint8_t>(crtc_.read_data()) : crtc_.status_read();
    case 0x5:
      return static_cast<std::uint8_t>((mode_ & (kPictureIn | kAllRam | kEightyColumns | kSecondColours | kSecondRom)) |
                                       (crtc_.hsync() || crtc_.vsync() ? kSync : 0));
    case 0x6:
      return static_cast<std::uint8_t>(ppi_.read(port & 3));
    case 0xE:
      return read_disk_board(port);
    case 0xF:
      return read_controller(port);
    default:
      return 0xFF;
    }
  }
  void write_port(std::uint8_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    switch (port >> 4) {
    case 0x1:
      serial_.run_to(clock_);
      if ((port & 1) != 0) {
        serial_.write_control(value);
      } else {
        serial_.write_data(value);
      }
      break;
    case 0x2:
      timer_.write(port & 3, value);
      break;
    case 0x3:
      if ((port & 1) != 0) {
        crtc_.write_data(value);
      } else {
        crtc_.write_index(value);
      }
      break;
    case 0x6:
      ppi_.write(port & 3, value);
      break;
    case 0x7:
      write_mode(value);
      break;
    case 0xE:
      write_disk_board(port, value);
      break;
    case 0xF:
      write_controller(port, value);
      break;
    default:
      break;
    }
  }

  void write_mode(std::uint8_t value) { mode_ = value; }

  [[nodiscard]] std::uint8_t read_keys() {
    polled_ = true;
    const std::uint8_t lines = ppi_.port_b_latch();
    std::uint32_t down = 0;
    for (std::size_t line = 0; line < 8; ++line) {
      if (((lines >> line) & 1) == 0) {
        down |= keyboard_.line(line);
        if (line == static_cast<std::size_t>(excalibur64::kCapsLine) && caps_lock_) {
          down |= static_cast<std::uint32_t>(excalibur64::kCapsContact);
        }
      }
    }
    return static_cast<std::uint8_t>(~down & 0xFF);
  }

  // ---- the disk board ----
  [[nodiscard]] bool motors_on() const { return clock_ < motor_until_; }
  void set_motors() {
    constexpr std::uint8_t kFirstDrive = 0x01;
    constexpr std::uint8_t kSecondDrive = 0x02;
    constexpr std::uint8_t kSecondSide = 0x10;
    constexpr int kNone = 3;
    const int drive = (drive_latch_ & kSecondDrive) != 0 ? 1 : (drive_latch_ & kFirstDrive) != 0 ? 0 : kNone;
    disks_.select(drive, (drive_latch_ & kSecondSide) != 0 ? 1 : 0, true, motors_on());
  }
  [[nodiscard]] std::uint8_t read_disk_board(std::uint8_t port) {
    constexpr std::uint8_t kPlainSize = 0xFC; // 5.25-inch drives, by the board's switch
    if ((port & 0x0C) == 0) {
      return dma_.read();
    }
    if ((port & 0x0C) == 0x08) {
      return static_cast<std::uint8_t>(kPlainSize | (motors_on() ? 1 : 0));
    }
    return 0xFF;
  }
  void write_disk_board(std::uint8_t port, std::uint8_t value) {
    constexpr std::uint8_t kMotorPulse = 0x20;
    if ((port & 0x0C) == 0) {
      dma_.write(value);
    } else if ((port & 0x0C) == 0x04) {
      disks_.catch_up(clock_);
      if ((value & kMotorPulse) != 0 && (drive_latch_ & kMotorPulse) == 0) {
        motor_until_ = clock_ + kMotorCycles;
      }
      drive_latch_ = value;
      set_motors();
    }
  }
  [[nodiscard]] std::uint8_t read_controller(std::uint8_t port) {
    disks_.catch_up(clock_);
    set_motors();
    auto& chip = disks_.controller();
    switch (port & 3) {
    case 0:
      return chip.read_status();
    case 1:
      return chip.read_track();
    case 2:
      return chip.read_sector();
    default:
      return chip.read_data();
    }
  }
  void write_controller(std::uint8_t port, std::uint8_t value) {
    disks_.catch_up(clock_);
    set_motors();
    auto& chip = disks_.controller();
    switch (port & 3) {
    case 0:
      chip.write_command(value);
      break;
    case 1:
      chip.write_track(value);
      break;
    case 2:
      chip.write_sector(value);
      break;
    default:
      chip.write_data(value);
      break;
    }
  }

  // ---- the 8255's host: the printer, the keyboard's lines and the tape ----
  void ppi_port_a_output(int value) { printer_.data(static_cast<std::uint8_t>(value)); }
  [[nodiscard]] int ppi_port_a_input() { return 0xFF; }
  [[nodiscard]] int ppi_port_b_input() { return 0xFF; }
  void ppi_port_c_output(int latch, bool /*lower_out*/, bool /*upper_out*/) {
    constexpr int kStrobe = 0x10; // low
    constexpr int kTapeOut = 0x80;
    printer_.strobe((latch & kStrobe) == 0);
    const bool level = (latch & kTapeOut) == 0;
    tape_sound_.set_level(synth_, sound_time(), level);
    cassette_.output(level);
  }
  [[nodiscard]] int ppi_port_c_pins() {
    constexpr int kPrinterReady = 0xF4;
    constexpr int kTapeIn = 0x08;
    const bool tape = cassette_.playing() && cassette_.ear();
    tape_skip_.seen(tape);
    return kPrinterReady | (tape ? kTapeIn : 0);
  }

  // ---- the picture ----
  void crtc_hsync_on() {
    beam_step_ = -1;
    ++beam_line_;
  }
  void crtc_hsync_off() {}
  void crtc_vsync_on() {
    constexpr int kLeastLines = 100; // before the ROM has set the chip it makes a field out of a few characters
    if (beam_line_ > kLeastLines) {
      shown_ = picture_;
      std::fill(picture_.begin(), picture_.end(), 0xFF000000u);
    }
    beam_line_ = 0;
  }
  void crtc_vsync_off() {}
  void crtc_hsync_final_character() {}
  [[nodiscard]] int crtc_split_address(int, int) { return -1; }
  [[nodiscard]] bool crtc_has_split() const { return false; }

  // Half a microsecond: a character of 80 columns, half of one of 40.
  void run_picture() {
    const bool wide = (mode_ & kEightyColumns) == 0;
    half_character_ = wide && !half_character_;
    if (!half_character_ || !wide) {
      crtc_.clock();
    }
    ++beam_step_;
    const int x = beam_step_ - kFirstStep;
    const int y = beam_line_ - kFirstLine;
    if (x < 0 || x >= kSteps || y < 0 || y >= kHeight || !crtc_.disptmg()) {
      return;
    }
    draw(picture_.data() + static_cast<std::ptrdiff_t>(y) * kWidth + static_cast<std::ptrdiff_t>(x) * kDotsPerStep,
         wide);
  }
  void draw(std::uint32_t* at, bool wide) const {
    constexpr std::size_t kCells = 0x7FF;
    constexpr std::size_t kAttributes = 0x800;
    constexpr std::size_t kSets = 0x1000;
    const std::size_t cell = static_cast<std::size_t>(crtc_.vma()) & kCells;
    const auto line = static_cast<std::size_t>(crtc_.ra() & 0x0F);
    const std::uint8_t character = screen_[cell];
    const std::uint8_t attribute = screen_[cell + kAttributes];
    const bool defined = (attribute & 1) != 0;
    std::uint8_t pattern = 0;
    if (defined) {
      constexpr std::size_t kFirstSet = 4;
      const std::size_t set = screen_[cell + kSets] - kFirstSet;
      const std::size_t place = (set << 12) | (static_cast<std::size_t>(character) << 4) | line;
      pattern = defined_[place < kDefinedSize ? place : place & 0xFFF];
    } else {
      pattern = characters_[(static_cast<std::size_t>(character) << 4) | line];
    }
    if (crtc_.cudisp()) {
      pattern = static_cast<std::uint8_t>(~pattern);
    }
    const std::uint32_t ink = colours_[(attribute >> 4) + ((mode_ & kSecondColours) != 0 ? std::size_t{16} : 0)];
    const std::uint32_t paper = kBackgrounds[(attribute >> 1) & 7u];
    const int first = wide && half_character_ ? 4 : 0;
    for (int dot = 0; dot < kDotsPerStep; ++dot) {
      const int place = wide ? first + dot / 2 : dot;
      const int bit = defined ? 7 - place : place; // the two have their dots in opposite orders
      at[dot] = ((pattern >> bit) & 1) != 0 ? ink : paper;
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"excalibur64"}; }

  Cpu cpu_;
  Crtc crtc_;
  devices::Ppi8255<Excalibur64> ppi_;
  devices::I8253 timer_;
  devices::I8251 serial_;
  devices::Z80Dma dma_;
  MatrixKeyboard keyboard_;
  Cassette cassette_;
  DiskStation disks_;
  TapeAndDiskLight light_;
  SlotBay bay_;
  ParallelPrinter printer_;
  devices::OneBitBeeper speaker_{"speaker"};
  devices::OneBitBeeper tape_sound_{"tape_out"};

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> characters_;
  std::array<std::uint32_t, kColourSize> colours_{};
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> screen_;  // characters, attributes, and the set each defined one is of
  std::vector<std::uint8_t> defined_; // six sets of 256 characters
  std::vector<std::uint32_t> picture_;
  std::vector<std::uint32_t> shown_; // the last whole one
  std::size_t caps_key_ = 0;
  bool caps_lock_ = false;
  bool caps_held_ = false;
  std::uint8_t mode_ = 0;
  std::uint8_t drive_latch_ = 0;
  std::int64_t motor_until_ = 0;
  int dma_wait_ = 0;
  int beam_step_ = 0;
  int beam_line_ = 0;
  bool half_character_ = false;
  bool accelerate_ = true;

  Z80TapeSkip tape_skip_{kPollLoops, kLoaderWindow};
  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain screen_domain_{"Video RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain defined_domain_{"Defined characters", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->peek(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->peek(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->poke(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(static_cast<std::uint8_t>(port)); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  machine_->write_port(static_cast<std::uint8_t>(port), value);
}
void Link::OnExecFetch(std::uint16_t address) { machine_->instruction_start(address); }

class Excalibur64Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"excalibur64",
                                "",
                                "Excalibur 64",
                                "BGR Excalibur 64",
                                "Vitrine contributors",
                                "An Australian kit computer: a Z80 with BASIC in ROM, 80 columns in colour, and CP/M "
                                "from its disks.",
                                "BGR Computers",
                                1984};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 4 MHz", "Motorola MC6845, 40 or 80 columns", "Intel 8253", "64K", "cassette, 5.25\" disks"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "There was one.", "excalibur-64", {{"excalibur-64", "Excalibur 64"}});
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
      schema.add_int("volume", "Speaker volume", "The machine's own speaker.", 60, 0, 100);
      schema.add_int("tape_volume", "Tape output volume", "The signal sent to the cassette recorder.", 0, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const Rom& rom : kRoms) {
        list.push_back({rom.id, rom.label, true, {{rom.sha1, rom.size, rom.label}}});
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(excalibur64::keyboard_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Excalibur64>(params);
  }
};

} // namespace

const emu::CoreFactory& excalibur64_factory() {
  static const Excalibur64Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
