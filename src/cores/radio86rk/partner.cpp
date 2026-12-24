// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Partner 01.01 (Партнер 01.01, 1987), the Radio-86RK's relative with 64K of RAM, BASIC and an assembler in ROM,
// and slots for modules: here the floppy controller and the МЦПГ, the colour board. A PROM sends each 2K of the CPU's
// addresses to a memory or to a module's window, by the map a port has chosen.
//
//   &D800  8275       &D900  8255      &DA00  the map (bits 4 to 7)     &DB00  8257
//   &DC00  the chosen module's own ports: a WD1793 and its latch at &DD00, or the colour board's switch and its 8253
//   &DE00  which module is in the windows, one bit low
//
// The PROM's contents, the modules' ports and the colour board's characters are as Emu80 has them (GPL-3.0-or-later,
// Viktor Pykhonin); the ROMs and the keyboard's ports also as MAME's partner.cpp (BSD-3-Clause, Miodrag Milanovic). See
// docs/radio86rk.md.

#include "cores/radio86rk/partner.h"

#include "cores/radio86rk/keyboard.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/disk_station.h"
#include "cores/shared/i8080_debug.h"
#include "cores/shared/i8080_tape_skip.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/i8080/i8080.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/i8257/i8257.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/i8275/i8275.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::radio86rk {
namespace {

using namespace vitrine::emu;
namespace attributes = devices::i8275_attributes;

// One clock that both of the machine's are a whole part of: the CPU's 2 MHz and the 1.5 MHz of the characters.
constexpr int kClockHz = 18'000'000;
constexpr int kCpuDivider = 9;
constexpr int kCharacterDivider = 12; // the 8275's and the 8257's
constexpr int kRefreshClocks = 18 * kCpuDivider;

// A frame ends as the 8275's vertical retrace begins, if a television could follow it.
constexpr int kLongestFrame = kClockHz / 45;
constexpr int kShortestFrame = kClockHz / 65;
constexpr int kMonitorsFrame = 98 * 310 * kCharacterDivider; // as the monitor programs it: 49.4 Hz

// A character is six dots, or four of the colour board's: twelve pixels here.
constexpr int kColumns = 78;
constexpr int kCellPixels = 12;
constexpr int kMonoDots = 6;
constexpr int kColourDots = 4;
constexpr int kWidth = kColumns * kCellPixels;
constexpr int kHeight = 300;
constexpr int kVirtualWidth = 468;
// The 78 characters last 52 us, a television's whole line, which has 288 lines to its 4:3 picture.
constexpr int kVirtualHeight = kVirtualWidth * 3 / 4 * kHeight / 288;

constexpr std::uint32_t kBlack = 0xFF000000u;
constexpr std::uint32_t kGrey = 0xFFC0C0C0u;

constexpr std::size_t kRamSize = 0x8000;
constexpr std::size_t kRomSize = 0x2000;
constexpr std::size_t kModuleRomSize = 0x800;
constexpr std::size_t kModuleRamSize = 0x1000;
constexpr std::size_t kPageSize = 0x800;

// What a 2K page of the CPU's addresses goes to.
enum class Area : std::uint8_t { None, Ram1, Ram2, Rom1, Rom2, ModuleRom, ModuleRam, Ports };

struct Range {
  std::uint16_t first; // to the next range
  Area area;
};

// The address decoder's PROM (D14), map by map.
constexpr std::size_t kMaps = 16;
constexpr std::size_t kPages = 32;
using Map = std::array<Area, kPages>;

template <std::size_t Count>
constexpr Map make_map(const Range (&ranges)[Count]) {
  Map map{};
  for (std::size_t index = 0; index < Count; ++index) {
    const std::size_t end = index + 1 < Count ? ranges[index + 1].first / kPageSize : kPages;
    for (std::size_t page = ranges[index].first / kPageSize; page < end; ++page) {
      map[page] = ranges[index].area;
    }
  }
  return map;
}

constexpr std::array<Map, kMaps> kMemoryMaps = {
    make_map({{0x0000, Area::Rom2},
              {0x0800, Area::Ram1},
              {0x8000, Area::Ram2},
              {0xD800, Area::Ports},
              {0xE000, Area::ModuleRom},
              {0xE800, Area::Rom2}}),
    make_map({{0x0000, Area::Ram1}, {0x8000, Area::Ram2}, {0xD800, Area::Ports}, {0xE000, Area::Rom2}}),
    make_map({{0x0000, Area::Ram1},
              {0x8000, Area::Ram2},
              {0xD800, Area::Ports},
              {0xE000, Area::ModuleRom},
              {0xE800, Area::Rom2}}),
    make_map({{0x0000, Area::Ram1}, {0x8000, Area::Ram2}, {0xD800, Area::Ports}, {0xE000, Area::ModuleRom}}),
    make_map({{0x0000, Area::Ram1},
              {0x8000, Area::Ram2},
              {0xB800, Area::ModuleRam},
              {0xC000, Area::Ram2},
              {0xD800, Area::Ports},
              {0xE000, Area::ModuleRom}}),
    make_map({{0x0000, Area::Ram1},
              {0x8000, Area::ModuleRam},
              {0xC000, Area::Ram2},
              {0xD800, Area::Ports},
              {0xE000, Area::ModuleRom}}),
    make_map({{0x0000, Area::Ram1},
              {0x8000, Area::Ram2},
              {0xA000, Area::Rom1},
              {0xC000, Area::Ram2},
              {0xD800, Area::Ports},
              {0xE000, Area::ModuleRom},
              {0xE800, Area::Rom2}}),
    make_map({{0x0000, Area::Ram2},
              {0x8000, Area::Ram1},
              {0xD800, Area::Ports},
              {0xE000, Area::ModuleRom},
              {0xE800, Area::Rom2}}),
    make_map({{0x0000, Area::Ram1},
              {0x8000, Area::ModuleRom},
              {0xA000, Area::Rom1},
              {0xC000, Area::Rom2},
              {0xC800, Area::ModuleRam},
              {0xD800, Area::Ports},
              {0xE000, Area::ModuleRom},
              {0xE800, Area::Rom2}}),
    make_map({{0x0000, Area::Ram1},
              {0x8000, Area::ModuleRom},
              {0xA000, Area::Ram2},
              {0xC800, Area::ModuleRam},
              {0xD800, Area::Ports},
              {0xE000, Area::ModuleRom},
              {0xE800, Area::Ram2}}),
    make_map({{0x0000, Area::Ram1},
              {0x4000, Area::ModuleRom},
              {0x6000, Area::Ram1},
              {0x8000, Area::ModuleRam},
              {0xC000, Area::Rom2},
              {0xC800, Area::Ram2},
              {0xD800, Area::Ports},
              {0xE000, Area::ModuleRom},
              {0xE800, Area::Rom2}}),
    make_map({{0x0000, Area::None}}),
    make_map({{0x0000, Area::None}}),
    make_map({{0x0000, Area::None}}),
    make_map({{0x0000, Area::Ram2},
              {0x7800, Area::ModuleRam},
              {0xB800, Area::ModuleRom},
              {0xD800, Area::Ports},
              {0xE000, Area::Rom2}}),
    make_map({{0x0000, Area::Ram2}, {0x8000, Area::Ram1}, {0xF800, Area::Rom2}}),
};

// The module the windows show, by the lowest low bit of the port.
enum class Module : std::uint8_t { None, Disks, Colour };

constexpr std::uint8_t kTapeOut = 0x01;  // port C
constexpr std::uint8_t kBeeperOff = 0x02;
constexpr std::uint8_t kShifts = 0x70;
constexpr std::uint8_t kTapeIn = 0x80;

constexpr int kDiskChannel = 0; // of the 8257
constexpr int kPictureChannel = 2;
constexpr int kRefreshChannel = 3;

constexpr std::uint8_t kRestart6 = 0xF7;

// The loader's delays between a bit's edges are under a millisecond.
constexpr std::int64_t kLoaderWindow = kClockHz / 25;
// One pass of its delay loop: 15 states, made longer by a refresh (four of the 8257's clocks) every 18 CPU clocks.
constexpr int kHeldClocks = 4 * kCharacterDivider;
constexpr int kDelayClocks = 15 * kCpuDivider * kRefreshClocks / (kRefreshClocks - kHeldClocks);

constexpr const char* kSystemRom = "partner.rom";
constexpr const char* kBasicRom = "partner.basic";
constexpr const char* kCharacterRom = "partner.chargen";
constexpr const char* kDiskRom = "partner.fdd";
constexpr const char* kColourRom = "partner.mcpg";

std::vector<devices::TapeBlock> read_tape(std::span<const std::uint8_t> image, std::string_view name) {
  const auto dot = name.rfind('.');
  std::string extension(dot == std::string_view::npos ? std::string_view{} : name.substr(dot + 1));
  std::transform(extension.begin(), extension.end(), extension.begin(),
                 [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
  const auto format = extension == "gam" ? devices::RkFormat::Gam : devices::RkFormat::Rk20;
  auto blocks = devices::read_rk_cas(image, format);
  for (auto& block : blocks) {
    block.add_info(devices::TapeInfo::Title, std::string(name));
  }
  return blocks;
}

class Partner;

struct Link {
  Partner* machine_;
  std::uint8_t fetch(std::uint16_t address);
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t input(std::uint8_t port);
  void output(std::uint8_t port, std::uint8_t value);
  void instruction_start(std::uint16_t pc, bool interrupt);
};
using Cpu = devices::I8080<Link>;

class Partner final : public MachineBase,
                      private OnScreenKeyboard,
                      private devices::I8275Host,
                      private devices::I8257Host {
  friend struct Link;

public:
  explicit Partner(const CoreCreateParams& params)
      : MachineBase(kPartnerModel, kClockHz, kLongestFrame), link_{this}, cpu_(link_), ppi_(ppi_lines_),
        dma_(static_cast<devices::I8257Host&>(*this)), crtc_(static_cast<devices::I8275Host&>(*this), 1),
        keyboard_(controller_, Keyboard::Layout::Radio86),
        cassette_({"rkp", "rk", "gam"}, read_tape, clock_, kClockHz),
        disks_(devices::DiskGeometry{80, 2, 5, 1024, 1, 44}, {"cpm"}, kClockHz), light_(cassette_, disks_),
        tape_skip_(kLoaderWindow, 1, kDelayClocks),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    load(params, kSystemRom, rom2_);
    load(params, kBasicRom, rom1_);
    load(params, kCharacterRom, characters_);
    has_disks_ = sync.get_bool("disks");
    has_colour_ = sync.get_bool("colour_board");
    if (has_disks_) {
      load(params, kDiskRom, disk_rom_);
    }
    if (has_colour_) {
      load(params, kColourRom, colour_rom_);
    }
    accelerate_ = sync.get_bool("accelerate");
    dma_.set_reverse_rw_mode(true);
    // the boot program reads the first 128 bytes of a sector and expects the controller to complain of the rest
    disks_.controller().paced_reads = true;

    cassette_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));
    offer<TapeDeckStatus>(cassette_);
    if (has_disks_) {
      disks_.attach(bay_);
      offer<DriveLight>(light_);
      offer<DriveActivity>(disks_);
      offer<DiskInfo>(disks_);
    } else {
      offer<DriveLight>(cassette_);
    }
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(module_domain_);
    add_domain(rom_domain_);
    add_domain(basic_domain_);
    add_domain(character_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer_debugger(debug_);
    framebuffer_.fill(kBlack);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  [[nodiscard]] Rational refresh_rate() const override {
    const int cycles = crtc_.columns_total() * crtc_.lines_total() * kCharacterDivider;
    const bool usable = cycles >= kShortestFrame && cycles <= kLongestFrame;
    return {static_cast<std::uint64_t>(kClockHz), static_cast<std::uint64_t>(usable ? cycles : kMonitorsFrame)};
  }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    cassette_.sample(input);
    bool retrace = false;
    while (frame_cycle_ < kLongestFrame && !(retrace && frame_cycle_ >= kShortestFrame)) {
      step();
      retrace = run_picture();
    }
    run_timer();
    timer_started_ += std::int64_t{timer_clocks_} * kCpuDivider; // what is left of a clock goes to the next frame
    timer_clocks_ = 0;
    return end_frame(flags, frame_cycle_);
  }

  [[nodiscard]] VideoView video() const override {
    return {framebuffer_.data(), kWidth, kHeight, kWidth, kVirtualWidth, kVirtualHeight, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    constexpr int kVoices = 3;
    const int volume = static_cast<int>(settings.get_int("volume"));
    beeper_.set_volume(volume);
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
    for (auto& voice : voices_) {
      voice.set_volume(volume / kVoices);
    }
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("partner", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("module_ram", std::span(module_ram_));
      archive.sync_array("picture", std::span(framebuffer_));
      archive.sync("map", map_);
      archive.sync("module", module_);
      archive.sync("colour_on", colour_on_);
      archive.sync("in_retrace", in_retrace_);
      archive.sync("next_refresh", next_refresh_);
      archive.sync("dma_time", dma_time_);
      archive.sync("timer_started", timer_started_);
      archive.sync("timer_clocks", timer_clocks_);
      cpu_.sync_state(archive);
      ppi_.sync_state(archive);
      dma_.sync_state(archive);
      crtc_.sync_state(archive);
      timer_.sync_state(archive);
      beeper_.sync_state(archive);
      tape_sound_.sync_state(archive);
      for (auto& voice : voices_) {
        voice.sync_state(archive);
      }
      cassette_.sync_state(archive);
      tape_skip_.sync_state(archive);
      disks_.sync_state(archive);
    });
  }

private:
  struct PpiLines {
    Partner& machine;
    void ppi_port_a_output(int /*value*/) {}
    void ppi_port_c_output(int /*latch*/, bool /*lower_out*/, bool /*upper_out*/) {}
    [[nodiscard]] int ppi_port_a_input() { return 0xFF; }
    [[nodiscard]] int ppi_port_b_input() {
      machine.polled_ = true;
      return machine.keyboard_.read(static_cast<std::uint8_t>(~machine.ppi_.port_a_bus()));
    }
    [[nodiscard]] int ppi_port_c_pins() { return machine.port_c(); }
  };

  template <std::size_t Size>
  static void load(const CoreCreateParams& params, const char* id, std::array<std::uint8_t, Size>& rom) {
    const auto data = params.firmware ? params.firmware(id) : std::nullopt;
    if (!data || data->size() != Size) {
      throw std::runtime_error(std::string("The Partner 01.01 needs its firmware (") + id +
                               "): see the firmware manager.");
    }
    std::copy(data->begin(), data->end(), rom.begin());
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    module_ram_.fill(0);
    reset_line();
  }
  void reset_line() override {
    map_ = 0;
    module_ = Module::None;
    colour_on_ = false;
    in_retrace_ = false;
    dma_time_ = clock_;
    next_refresh_ = clock_ + kRefreshClocks;
    ppi_.reset();
    timer_.reset();
    for (int channel = 0; channel < kVoiceCount; ++channel) {
      timer_.gate(channel, true);
    }
    cpu_.reset();
    dma_.reset();
    crtc_.reset();
    disks_.reset(clock_);
    disks_.select(0, 0, true, false);
  }

  // ---- time ----
  // An instruction, or one clock of the 8257 while it has the bus.
  void step() {
    if (dma_.hrq()) {
      dma_.clock();
      advance_clock(kCharacterDivider);
      dma_time_ = clock_;
    } else {
      constexpr int kIdleStates = 4;
      const int states = reset_held_ ? kIdleStates : static_cast<int>(cpu_.step());
      advance_clock(states * kCpuDivider);
    }
    if (clock_ >= next_refresh_) {
      next_refresh_ += kRefreshClocks;
      dma_.set_dreq(kRefreshChannel, true);
    }
    if (disks_.busy()) {
      disks_.catch_up(clock_);
    }
    dma_.set_dreq(kDiskChannel, disks_.controller().data_request());
    // the 8257 answers a request while the CPU goes on, and takes the bus as its instruction ends
    while (!dma_.hrq() && dma_time_ + kCharacterDivider <= clock_) {
      dma_time_ += kCharacterDivider;
      dma_.clock();
    }
  }

  // Brings the 8275 up to now; true if the vertical retrace has just begun.
  bool run_picture() {
    crtc_.run_to(clock_ / kCharacterDivider);
    set_beeper();
    const bool retrace = crtc_.vrtc();
    const bool begins = retrace && !in_retrace_;
    in_retrace_ = retrace;
    if (begins) {
      cpu_.set_interrupt(true, kRestart6);
    }
    return begins;
  }

  // The beeper is a line of the 8275's line counter, through a gate.
  void set_beeper() {
    constexpr int kCounterBit = 4;
    const bool level = (line_counter() & kCounterBit) == 0 && (ppi_.port_c_latch() & kBeeperOff) == 0;
    if (level != beeper_.level()) {
      // it changed as the line began, if it was the counter that changed it
      const int since = crtc_.line_position() * kCharacterDivider;
      beeper_.set_level(synth_, static_cast<std::uint32_t>(std::max(0, frame_cycle_ - since)), level);
    }
  }
  [[nodiscard]] int line_counter() const {
    const int line = crtc_.line_counter();
    return line < 0 ? crtc_.scanlines_per_row() - 1 : line;
  }

  // The colour board's three channels count the CPU's clock and are heard together.
  void run_timer() {
    const int target = static_cast<int>((clock_ - timer_started_) / kCpuDivider);
    for (int channel = 0; channel < kVoiceCount; ++channel) {
      int at = timer_clocks_;
      while (at < target) {
        const int pulses = std::min(target - at, timer_.clocks_to_change(channel));
        timer_.clock(channel, pulses);
        at += pulses;
        set_voice(channel, at);
      }
    }
    timer_clocks_ = std::max(timer_clocks_, target);
  }
  void set_voice(int channel, int at) {
    const auto time = static_cast<std::uint32_t>(std::min(at * kCpuDivider, kLongestFrame - 1));
    voices_[static_cast<std::size_t>(channel)].set_level(synth_, time, !timer_.output(channel));
  }

  // ---- memory ----
  [[nodiscard]] Area area_of(std::uint16_t address) const { return kMemoryMaps[map_][address / kPageSize]; }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    switch (area_of(address)) {
    case Area::Ram1:
      return ram_[address % kRamSize];
    case Area::Ram2:
      return ram_[kRamSize + address % kRamSize];
    case Area::Rom1:
      return rom1_[address % kRomSize];
    case Area::Rom2:
      return rom2_[address % kRomSize];
    case Area::ModuleRom:
      if (module_ == Module::Disks) {
        return disk_rom_[address % kModuleRomSize];
      }
      return module_ == Module::Colour ? colour_rom_[address % kModuleRomSize] : 0xFF;
    case Area::ModuleRam:
      return module_ == Module::Colour ? module_ram_[address % kModuleRamSize] : 0xFF;
    case Area::Ports:
    case Area::None:
      break;
    }
    return 0xFF;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    switch (area_of(address)) {
    case Area::Ram1:
      ram_[address % kRamSize] = value;
      break;
    case Area::Ram2:
      ram_[kRamSize + address % kRamSize] = value;
      break;
    case Area::ModuleRam:
      if (module_ == Module::Colour) {
        module_ram_[address % kModuleRamSize] = value;
      }
      break;
    default:
      break;
    }
  }

  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) {
    return area_of(address) == Area::Ports ? read_ports(address) : peek(address);
  }
  void write_memory(std::uint16_t address, std::uint8_t value) {
    if (area_of(address) == Area::Ports) {
      write_ports(address, value);
    } else {
      poke(address, value);
    }
  }

  // ---- ports ----
  [[nodiscard]] std::uint8_t read_ports(std::uint16_t address) {
    switch (address >> 8) {
    case 0xD8:
      return crtc_.read(address & 1);
    case 0xD9:
      return static_cast<std::uint8_t>(ppi_.read(address & 3));
    case 0xDB:
      return dma_.read(address & 0x0F);
    case 0xDC:
      return module_ == Module::Disks ? read_disk(address & 3) : 0xFF;
    case 0xDD:
      if (module_ == Module::Colour) {
        run_timer();
        return timer_.read((address >> 2) & 3);
      }
      return 0xFF;
    default:
      return 0xFF;
    }
  }

  void write_ports(std::uint16_t address, std::uint8_t value) {
    switch (address >> 8) {
    case 0xD8:
      crtc_.write(address & 1, value);
      break;
    case 0xD9:
      ppi_.write(address & 3, value);
      tape_output((ppi_.port_c_latch() & kTapeOut) != 0);
      break;
    case 0xDA:
      map_ = value >> 4;
      break;
    case 0xDB:
      dma_.write(address & 0x0F, value);
      break;
    case 0xDC:
      if (module_ == Module::Disks) {
        write_disk(address & 3, value);
      } else if (module_ == Module::Colour) {
        constexpr std::uint8_t kColourOff = 0x80;
        colour_on_ = (value & kColourOff) == 0;
      }
      break;
    case 0xDD:
      if (module_ == Module::Disks) {
        write_disk_latch(value);
      } else if (module_ == Module::Colour) {
        run_timer();
        timer_.write((address >> 2) & 3, value);
        for (int channel = 0; channel < kVoiceCount; ++channel) {
          set_voice(channel, timer_clocks_);
        }
      }
      break;
    default:
      module_ = chosen_module(value);
      break;
    }
  }

  // Bit 0 is a later memory card's. The lowest low bit wins.
  [[nodiscard]] Module chosen_module(std::uint8_t value) const {
    if ((value & 1) == 0) {
      return Module::None;
    }
    if ((value & 2) == 0) {
      return has_disks_ ? Module::Disks : Module::None;
    }
    return (value & 4) == 0 && has_colour_ ? Module::Colour : Module::None;
  }

  [[nodiscard]] std::uint8_t port_c() {
    polled_ = true;
    // the keyboard gives the shifts as the Radio-86RK has them, a bit higher
    const int shifts = (keyboard_.port_c_pins(true) >> 1) & kShifts;
    return static_cast<std::uint8_t>(shifts | (tape_level() ? kTapeIn : 0) | 0x0F);
  }
  [[nodiscard]] bool tape_level() {
    if (!cassette_.playing()) {
      return true;
    }
    if (accelerate_) {
      tape_skip_.at_read(cpu_, cassette_.deck(), clock_);
    }
    return !cassette_.playing() || cassette_.ear();
  }
  void tape_output(bool level) {
    cassette_.output(level);
    tape_sound_.set_level(synth_, sound_time(), level);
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
  void write_disk_latch(std::uint8_t value) {
    constexpr std::uint8_t kSecondDrive = 0x08;
    constexpr std::uint8_t kSide = 0x80;
    disks_.catch_up(clock_);
    disks_.select((value & kSecondDrive) != 0 ? 1 : 0, (value & kSide) != 0 ? 1 : 0, true, (value & ~kSide) != 0);
  }

  // ---- the 8257's host ----
  std::uint8_t dma_memory_read(std::uint16_t address) override { return peek(address); }
  void dma_memory_write(std::uint16_t address, std::uint8_t value) override { poke(address, value); }
  std::uint8_t dma_io_read(int channel, std::uint16_t /*address*/) override {
    if (channel != kDiskChannel) {
      return 0xFF;
    }
    const std::uint8_t value = disks_.controller().read_data();
    dma_.set_dreq(kDiskChannel, disks_.controller().data_request());
    return value;
  }
  void dma_io_write(int channel, std::uint16_t /*address*/, std::uint8_t value) override {
    if (channel == kPictureChannel) {
      crtc_.dack_write(value);
    } else if (channel == kDiskChannel) {
      disks_.controller().write_data(value);
      dma_.set_dreq(kDiskChannel, disks_.controller().data_request());
    }
  }
  void dma_verify(int /*channel*/, std::uint16_t /*address*/) override {}
  void dma_hrq(bool asserted) override {
    cpu_.set_hold(asserted);
    dma_.set_hlda(asserted);
  }
  void dma_tc(bool /*asserted*/) override {}
  void dma_dack(int channel, bool selected) override {
    if (channel == kRefreshChannel && selected) {
      dma_.set_dreq(kRefreshChannel, false);
    }
  }

  // ---- the 8275's host: the picture ----
  void crtc_drq(bool asserted) override { dma_.set_dreq(kPictureChannel, asserted); }
  void crtc_irq(bool /*asserted*/) override {}

  // The characters and colours pass through a latch that the 8275's underline and reverse don't, so those two reach the
  // character before. A character waits here for the next one's.
  void crtc_draw_character(int x, int y, int /*line_count*/, int character, int attribute) override {
    if (y >= kHeight || x >= kColumns) {
      return;
    }
    if (x > 0) {
      constexpr int kCodeCell = 1 << attributes::kVsp; // the cell of an attribute's code, which is blank
      constexpr int kColours = (1 << attributes::kGpa0) | (1 << attributes::kGpa1) | (1 << attributes::kHlgt);
      constexpr int kDelayed = (1 << attributes::kLten) | (1 << attributes::kRvv);
      int before = waiting_attribute_;
      if (before == kCodeCell && crtc_.visible_field_attribute()) {
        before |= attribute & kColours; // it has the colours it sets already
      }
      draw_cell(x - 1, y, waiting_character_, (before & ~kDelayed) | (attribute & kDelayed));
    }
    waiting_character_ = character;
    waiting_attribute_ = attribute;
    if (x == std::min(crtc_.characters_per_row(), kColumns) - 1) {
      draw_cell(x, y, character, attribute);
    }
  }

  void draw_cell(int column, int y, int character, int attribute) {
    const auto pin = [&](int bit) { return ((attribute >> bit) & 1) != 0; };
    const int line = line_counter() & 7;
    std::uint32_t* out = framebuffer_.data() + static_cast<std::ptrdiff_t>(y) * kWidth + column * kCellPixels;

    // the character ROM's banks, by its address lines
    const int bank = (pin(attributes::kHlgt) ? 1 : 0) | (pin(attributes::kGpa0) ? 2 : 0) |
                       (pin(attributes::kGpa1) ? 4 : 0);
    constexpr int kBankSize = 0x400;
    int dots = ~characters_[static_cast<std::size_t>(bank * kBankSize + character * 8 + line)];
    dots = pin(attributes::kVsp) ? 0 : dots;
    dots = pin(attributes::kLten) ? 0xFF : dots;
    dots = pin(attributes::kRvv) ? ~dots : dots;
    constexpr int kDotPixels = kCellPixels / kMonoDots;
    for (int dot = 0; dot < kMonoDots; ++dot) {
      std::fill_n(out + dot * kDotPixels, kDotPixels, ((dots >> (kMonoDots - 1 - dot)) & 1) != 0 ? kGrey : kBlack);
    }
    if (colour_on_) {
      draw_colour_cell(out, character, line, attribute);
    }
  }

  // The colour board's own characters, from its RAM: four wide dots, each of one of eight colours, of which 7 is the
  // background's. One background lets the machine's own picture through.
  void draw_colour_cell(std::uint32_t* out, int character, int line, int attribute) {
    const auto pin = [&](int bit) { return ((attribute >> bit) & 1) != 0; };
    const bool red = pin(attributes::kGpa0);
    const bool green = pin(attributes::kGpa1);
    const bool blue = pin(attributes::kHlgt);
    if (red && green && !blue) {
      return;
    }
    const std::uint32_t background = colour(red, green, blue);
    const bool blank = pin(attributes::kVsp) && !pin(attributes::kLten);
    constexpr std::size_t kSecondSet = 0x400;
    constexpr std::size_t kRightHalf = 0x800;
    const std::size_t at = (pin(attributes::kRvv) ? kSecondSet : 0) + static_cast<std::size_t>(character * 8 + line);
    const std::uint8_t left = module_ram_[at];
    const std::uint8_t right = module_ram_[at + kRightHalf];
    const std::array<int, kColourDots> dots = {(left >> 3) & 7, left & 7, (right >> 3) & 7, right & 7};
    constexpr int kDotPixels = kCellPixels / kColourDots;
    for (int dot = 0; dot < kColourDots; ++dot) {
      const int value = dots[static_cast<std::size_t>(dot)];
      const bool shows = value != 7 && !blank;
      std::fill_n(out + dot * kDotPixels, kDotPixels,
                  shows ? colour((value & 1) == 0, (value & 2) == 0, (value & 4) == 0) : background);
    }
  }
  [[nodiscard]] static std::uint32_t colour(bool red, bool green, bool blue) {
    return kBlack | (red ? 0xFF0000u : 0u) | (green ? 0x00FF00u : 0u) | (blue ? 0x0000FFu : 0u);
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"radio86rk"}; }

  static constexpr int kVoiceCount = 3;

  Link link_;
  Cpu cpu_;
  PpiLines ppi_lines_{*this};
  devices::Ppi8255<PpiLines> ppi_;
  devices::I8257 dma_;
  devices::I8275 crtc_;
  devices::I8253 timer_;
  Keyboard keyboard_;
  Cassette cassette_;
  DiskStation disks_;
  TapeAndDiskLight light_;
  SlotBay bay_;
  devices::OneBitBeeper beeper_{"beeper"};
  devices::OneBitBeeper tape_sound_{"tape_out"};
  std::array<devices::OneBitBeeper, kVoiceCount> voices_ = {
      devices::OneBitBeeper{"voice1"}, devices::OneBitBeeper{"voice2"}, devices::OneBitBeeper{"voice3"}};

  std::array<std::uint8_t, 2 * kRamSize> ram_{};
  std::array<std::uint8_t, kModuleRamSize> module_ram_{};
  std::array<std::uint8_t, kRomSize> rom1_{}; // BASIC
  std::array<std::uint8_t, kRomSize> rom2_{}; // the monitor and the assembler
  std::array<std::uint8_t, kRomSize> characters_{};
  std::array<std::uint8_t, kModuleRomSize> disk_rom_{};
  std::array<std::uint8_t, kModuleRomSize> colour_rom_{};
  std::array<std::uint32_t, static_cast<std::size_t>(kWidth) * kHeight> framebuffer_{};
  int waiting_character_ = 0; // within one line of a picture
  int waiting_attribute_ = 0;

  bool accelerate_ = true;
  bool has_disks_ = true;
  bool has_colour_ = true;
  std::uint8_t map_ = 0;
  Module module_ = Module::None;
  bool colour_on_ = false;
  bool in_retrace_ = false;
  std::int64_t next_refresh_ = 0;
  std::int64_t dma_time_ = 0;      // how far the 8257 has run
  std::int64_t timer_started_ = 0; // the frame's start, and the 8253's clocks since
  int timer_clocks_ = 0;

  I8080TapeSkip tape_skip_;
  I8080Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain module_domain_{"Colour board RAM", std::span(module_ram_)};
  ByteSpanDomain rom_domain_{"ROM", std::span(rom2_), false};
  ByteSpanDomain basic_domain_{"BASIC ROM", std::span(rom1_), false};
  ByteSpanDomain character_domain_{"Character ROM", std::span(characters_), false};
};

std::uint8_t Link::fetch(std::uint16_t address) { return machine_->read_memory(address); }
std::uint8_t Link::read(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->read_memory(address);
}
void Link::write(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->tape_skip_.wrote(address, value);
  machine_->write_memory(address, value);
}
// The ports are memory: IN and OUT reach them with the port's number in both halves of the address, as on the
// Radio-86RK.
std::uint8_t Link::input(std::uint8_t port) {
  return machine_->read_memory(static_cast<std::uint16_t>((port << 8) | port));
}
void Link::output(std::uint8_t port, std::uint8_t value) {
  machine_->debug_.port_write(port, value);
  machine_->write_memory(static_cast<std::uint16_t>((port << 8) | port), value);
}
void Link::instruction_start(std::uint16_t pc, bool interrupt) {
  if (machine_->accelerate_ && machine_->cassette_.playing()) {
    machine_->tape_skip_.at_instruction(machine_->cpu_, machine_->cassette_.deck(), machine_->clock_, pc,
                                        [this](std::uint16_t at) { return machine_->peek(at); });
  }
  machine_->debug_.instruction(pc, interrupt);
}

} // namespace

std::unique_ptr<emu::Core> make_partner(const emu::CoreCreateParams& params) {
  return std::make_unique<Partner>(params);
}

std::span<const emu::FirmwareRequirement> partner_firmware() {
  using Status = KnownDump::Status;
  static const std::vector<FirmwareRequirement> kFirmware{
      {kSystemRom,
       "Partner 01.01 monitor and assembler ROM (partner.rom, 8K)",
       false,
       {{"f9658d8055bf434240ec020d7892ea98cb5cbb76", kRomSize, "Partner 01.01 monitor ROM (partner.rom)",
         Status::Ideal}}},
      {kBasicRom,
       "Partner 01.01 BASIC ROM (basic.rom, 8K)",
       false,
       {{"2c431f487cffddaac8413efddfc0527ad595f03b", kRomSize, "Partner 01.01 BASIC ROM (basic.rom)", Status::Ideal}}},
      {kCharacterRom,
       "Partner 01.01 character generator ROM (partner.d25, 8K)",
       false,
       {{"3d7b33901ef098a405d7ddad924ba9677f6a9b15", kRomSize, "Partner 01.01 character ROM (partner.d25)",
         Status::Ideal}}},
      {kDiskRom,
       "Partner 01.01 floppy controller ROM (fdd.rom, 2K)",
       false,
       {{"76fc92298726fb2840f4c19d7edc860d1ed86356", kModuleRomSize, "Partner 01.01 floppy ROM (fdd.rom)",
         Status::Ideal}}},
      {kColourRom,
       "Partner 01.01 colour board ROM (mcpg.rom, 2K)",
       false,
       {{"6c252393ee73ed1a53d3e583547d86ab6718a533", kModuleRomSize, "Partner 01.01 colour board ROM (mcpg.rom)",
         Status::Ideal}}},
  };
  return kFirmware;
}

} // namespace vitrine::cores::radio86rk
