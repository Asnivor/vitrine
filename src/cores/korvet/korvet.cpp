// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Korvet (Корвет, ПК8010 and ПК8020), the Soviet Union's school computer of 1987: an 8080 (KR580VM80A) at 2.5 MHz,
// 64K of RAM and 24K of ROM laid over each other in thirty-two ways, a 512x256 picture of three bit planes in four
// pages, and a text screen of 64x16 characters over it. A register of the video memory writes a dot of any colour, or
// reads where a colour is, in one access.
//
// The hardware is described by MAME's PK8020 driver (src/mame/ussr/pk8020.cpp, BSD-3-Clause, Miodrag Milanovic), by
// Sergey Erokhin's Korvet emulator (GPL-2.0-or-later) and by UncleJey's copy of the sync PLM
// (github.com/UncleJey/pk8020, Apache-2.0). See docs/korvet.md.

#include "cores/korvet/korvet.h"

#include "cores/korvet/keyboard.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/disk_station.h"
#include "cores/shared/i8080_debug.h"
#include "cores/shared/i8080_tape_skip.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/i8080/i8080.h"
#include "devices/io/i8251/i8251.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/i8259/i8259.h"
#include "devices/io/ppi8255/ppi8255.h"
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
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;

// A 20 MHz crystal gives dots of 10 MHz, a CPU clock of a quarter of that and a timer clock of a fifth.
constexpr int kClockHz = 10'000'000;
constexpr int kCpuClocks = 4;
constexpr int kTimerClocks = 5;
constexpr int kLineClocks = 656;
constexpr int kLines = 312;
constexpr int kFrameClocks = kLines * kLineClocks;
constexpr int kCellClocks = 8;
constexpr int kCellsPerLine = kLineClocks / kCellClocks;
constexpr int kColumns = 64;
constexpr int kPictureDots = kColumns * kCellClocks;
constexpr int kPictureLines = 256;

// What a television shows of it. The border is always black.
constexpr int kLeftBorder = 12;
constexpr int kTopBorder = 16;
constexpr int kVisibleDots = kPictureDots + 2 * kLeftBorder;
constexpr int kVisibleLines = kPictureLines + 2 * kTopBorder;
constexpr int kVirtualWidth = 396; // 536 dots at 10 MHz are this many square pixels of a 7.375 MHz PAL line

constexpr std::size_t kMemorySize = 0x10000;
constexpr std::size_t kRomSize = 0x6000;
constexpr std::size_t kFontSize = 0x2000;
constexpr std::size_t kSecondFont = 0x1000;
constexpr std::size_t kCharacterLines = 16;
constexpr std::size_t kTextSize = 0x400;
constexpr std::size_t kPlaneSize = 0x4000;
constexpr std::size_t kPlanes = 3;
constexpr std::size_t kPictureSize = kPlaneSize * kPlanes;
constexpr std::size_t kPicturePages = 4;

// The colour register.
constexpr std::uint8_t kByColour = 0x80;
constexpr int kWriteBits = 1; // the planes' bits, first of three
constexpr int kReadBits = 4;
constexpr std::uint8_t kPlaneInk = 0x01;

// PPI 1: what the machine reads and the disk drives' and picture's registers.
constexpr int kTapeIn = 0x01;
constexpr int kInVerticalBlank = 0x02;
constexpr int kAttributeRead = 0x08;
constexpr int kNumberSwitches = 4; // the machine's number in the classroom, inverted, in the upper four bits
constexpr int kDriveSelect = 0x0F;
constexpr int kDriveSide = 0x10;
constexpr int kDriveMotor = 0x20;
constexpr int kDriveSingleDensity = 0x40;
constexpr int kWideText = 0x08;
constexpr int kSecondFontBit = 0x04;
// PPI 2, port C.
constexpr int kTapeOut = 0x02;
constexpr int kTapeMotorOff = 0x04;
constexpr int kSoundOn = 0x08;

constexpr int kNoDrive = 2; // the controller's third input has none
constexpr std::int64_t kMotorRun = std::int64_t{3} * kClockHz;

// The interrupt controller's inputs.
constexpr int kReceiveInterrupt = 1;
constexpr int kTransmitInterrupt = 2;
constexpr int kNetworkInterrupt = 3;
constexpr int kFrameInterrupt = 4;
constexpr int kTimerInterrupt = 5;
constexpr int kMotorInterrupt = 7; // the disk motor has stopped

constexpr int kSpeakerCounter = 0;
constexpr int kSerialCounter = 1;
constexpr int kLineCounter = 2;

constexpr std::int64_t kLoaderWindow = kClockHz / 50;

constexpr const char* kTeacherModel = "pk8020";
constexpr const char* kPupilModel = "pk8010";

// ---- the memory maps ----

enum class Area : std::uint8_t { Ram, Rom, Keys, Registers, Devices, Text, Picture };

constexpr std::size_t kMaps = 32;
constexpr std::size_t kBlocks = 256; // of 256 bytes
using MemoryMap = std::array<Area, kBlocks>;

// Which of 24K of ROM, the registers and the picture stand before the RAM, by bits 2 to 6 of the system register. It is
// the decoder PLM's table (kr556rt2.d31), as MAME's reconstruction and Erokhin's mapper.mem both have it.
constexpr MemoryMap make_map(std::size_t number) {
  MemoryMap map{};
  const auto fill = [&map](std::size_t first, std::size_t last, Area area) {
    for (std::size_t block = first; block <= last; ++block) {
      map[block] = area;
    }
  };
  const std::size_t group = number >> 2;
  const std::size_t roms = number & 3;
  if (group == 2 || group == 6 || group == 7) {
    fill(0xC0, 0xFF, Area::Picture);
  } else if (group == 3) {
    fill(0x40, 0x7F, Area::Picture);
  }
  if (roms == 0) {
    const bool first_only = group == 1 || group == 3;
    fill(0x00, first_only ? 0x1F : group >= 4 ? 0x5F : 0x3F, Area::Rom);
  } else if (roms == 1) {
    fill(0x00, 0x1F, Area::Rom);
  } else if (roms == 2) {
    fill(0x00, 0x3F, Area::Rom);
  }
  switch (group) {
  case 0:
  case 2:
    if (roms == 0) {
      fill(0x38, 0x39, Area::Keys);
      fill(0x3A, 0x3A, Area::Registers);
      fill(0x3B, 0x3B, Area::Devices);
      fill(0x3C, 0x3F, Area::Text);
    }
    break;
  case 1:
  case 4:
    fill(0xF8, 0xF9, Area::Keys);
    fill(0xFA, 0xFA, Area::Registers);
    fill(0xFB, 0xFB, Area::Devices);
    fill(0xFC, 0xFF, Area::Text);
    break;
  case 3:
  case 5:
    fill(0xFE, 0xFE, Area::Devices);
    fill(0xFF, 0xFF, Area::Registers);
    break;
  case 6:
    fill(0xBF, 0xBF, Area::Registers);
    break;
  default:
    break;
  }
  return map;
}

constexpr std::array<MemoryMap, kMaps> make_maps() {
  std::array<MemoryMap, kMaps> maps{};
  for (std::size_t number = 0; number < kMaps; ++number) {
    maps[number] = make_map(number);
  }
  return maps;
}
constexpr std::array<MemoryMap, kMaps> kMemoryMaps = make_maps();

// ---- the ROMs ----

struct RomPart {
  const char* firmware;
  std::size_t size;
  const char* sha1;
};
struct RomSet {
  const char* id; // the setting's value
  const char* label;
  std::vector<RomPart> parts;
  RomPart font;
};
const std::vector<RomSet>& rom_sets() {
  static const RomPart kFont = {"korvet.font", kFontSize, "58f1d6e393253b1e8b497ce0880b6eff6d85b42a"};
  static const std::vector<RomSet> kSets = {
      {"2.0", "ROM 2.0", {{"korvet.v20", kRomSize, "dba67e63457251814ad5c0fe6bb6d584eea5c7d2"}}, kFont},
      {"1.1", "ROM 1.1", {{"korvet.v11", kRomSize, "c3484c3f1f3d252475979283c073286b8661d2b9"}}, kFont},
      {"cpm", "CP/M in ROM", {{"korvet.cpm", 0x4000, "fec6623291a38990b003e818683cd5edfb494c36"}}, kFont},
      {"neiva",
       "Neiva",
       {{"korvet.neiva1", 0x2000, "68f390e846e1290df68419d522088d5325682945"},
        {"korvet.neiva2", 0x2000, "607f2a2d8b1de469125c6c02b9ffc65649b753a2"},
        {"korvet.neiva3", 0x2000, "1ec2fa9983be5579abff7247fc9b98fe50661bd9"}},
       kFont},
      {"bk8t",
       "BK-8T",
       {{"korvet.bk8t1", 0x2000, "e3a10c9ce3f333928eb0d5f9b84e159e41fae6ca"},
        {"korvet.bk8t2", 0x2000, "08f79785846369d410a4183f0d60b856d6d70199"},
        {"korvet.bk8t3", 0x2000, "caaa638afe80eb83fc30b07dd6d1e40b66ddc6d1"}},
       {"korvet.bk8t_font", kFontSize, "c334e50fd31b1f42c7668b89772487971a6875cb"}},
      {"kontur1",
       "Kontur, version 1",
       {{"korvet.kontur1", 0x2000, "9a0f9079256cefc6169ae4ba2114841d1f380480"}},
       {"korvet.kontur_font", kFontSize, "6d5fcb214805c5fc44ef98a97219158ff7826ac0"}},
      {"kontur2",
       "Kontur, version 2",
       {{"korvet.kontur2", 0x2000, "22022a3c6882dbc5ea28d7815f00c182bbaef9e1"}},
       {"korvet.kontur_font", kFontSize, "6d5fcb214805c5fc44ef98a97219158ff7826ac0"}},
  };
  return kSets;
}

const RomSet& rom_set(const std::string& id) {
  for (const RomSet& set : rom_sets()) {
    if (set.id == id) {
      return set;
    }
  }
  return rom_sets().front();
}

std::vector<devices::TapeBlock> read_cassette(std::span<const std::uint8_t> image, std::string_view name) {
  auto blocks = devices::read_msx_cas(image); // the BASIC's tapes are an MSX's
  for (auto& block : blocks) {
    block.add_info(devices::TapeInfo::Title, std::string(name));
  }
  return blocks;
}

// A dot's colour from the look-up table's four bits: brightness, red, green and blue.
constexpr std::uint32_t colour_of(int bits) {
  constexpr std::uint32_t kColour = 0xAA;
  constexpr std::uint32_t kBright = 0x55;
  const std::uint32_t light = (bits & 8) != 0 ? kBright : 0;
  const std::uint32_t red = ((bits & 4) != 0 ? kColour : 0) + light;
  const std::uint32_t green = ((bits & 2) != 0 ? kColour : 0) + light;
  const std::uint32_t blue = ((bits & 1) != 0 ? kColour : 0) + light;
  return 0xFF000000u | (red << 16) | (green << 8) | blue;
}
constexpr std::uint32_t kBlack = colour_of(0);

// ---- the machine ----

class Korvet;

struct Link {
  Korvet* machine_;
  std::uint8_t fetch(std::uint16_t address);
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t input(std::uint8_t port);
  void output(std::uint8_t port, std::uint8_t value);
  void instruction_start(std::uint16_t pc, bool interrupt);
  std::uint8_t interrupt_acknowledge();
};

class Korvet final : public MachineBase, private OnScreenKeyboard {
  using Cpu = devices::I8080<Link>;
  friend Link;

public:
  explicit Korvet(const CoreCreateParams& params)
      : MachineBase("Korvet", kClockHz, kFrameClocks),
        has_disks_(params.sync_settings.get_string("model") == kTeacherModel), link_{this}, cpu_(link_),
        machine_port_(machine_wiring_), printer_port_(printer_wiring_), joystick_port_(joystick_wiring_),
        keyboard_(controller_), cassette_({"cas"}, read_cassette, clock_, kClockHz),
        disks_({80, 2, 5, 1024, 1, 44}, {"kdi"}, kClockHz), light_(cassette_, disks_),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    load_roms(params);
    accelerate_ = params.sync_settings.get_bool("accelerate");
    constexpr std::array<const char*, 6> kStick = {"P1 Up",    "P1 Down",     "P1 Left",
                                                   "P1 Right", "P1 Button 1", "P1 Button 2"};
    for (std::size_t index = 0; index < kStick.size(); ++index) {
      stick_buttons_[index] = controller_.add_button(kStick[index], "Joystick");
    }
    cassette_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));
    if (has_disks_) {
      disks_.attach(bay_);
      disks_.controller().unread_address_ends = true;
    }

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(picture_domain_);
    add_domain(text_domain_);
    add_domain(rom_domain_);
    add_domain(font_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    if (has_disks_) {
      offer<DriveLight>(light_);
      offer<DriveActivity>(disks_);
      offer<DiskInfo>(disks_);
    } else {
      offer<DriveLight>(cassette_);
    }
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    cassette_.sample(input);
    stick_ = 0;
    for (std::size_t index = 0; index < stick_buttons_.size(); ++index) {
      stick_ |= input.pressed(stick_buttons_[index]) ? 1 << index : 0;
    }
    next_cell_ = 0;
    next_line_ = 0;
    while (frame_cycle_ < kFrameClocks) {
      while (next_line_ < kLines && frame_cycle_ >= next_line_ * kLineClocks) {
        start_line(next_line_);
        ++next_line_;
      }
      constexpr int kHeldCycles = 4;
      const int cycles = reset_held_ ? kHeldCycles : static_cast<int>(cpu_.step());
      advance_clock(cycles * kCpuClocks);
    }
    draw_until(kFrameClocks);
    run_timer();
    disks_.catch_up(clock_);
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {framebuffer_.data(), kVisibleDots, kVisibleLines, kVisibleDots, kVirtualWidth, kVisibleLines, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    speaker_.set_volume(static_cast<int>(settings.get_int("volume")));
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("korvet", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("text", std::span(text_));
      archive.sync_array("inverse", std::span(inverse_));
      archive.sync_array("picture", std::span(picture_));
      archive.sync_array("palette", std::span(palette_));
      archive.sync("map", map_);
      archive.sync("colour", colour_);
      archive.sync("view", view_);
      archive.sync("attribute_read", attribute_read_);
      archive.sync("sound_on", sound_on_);
      archive.sync("motor_until", motor_until_);
      archive.sync("timer_edges", timer_edges_);
      archive.sync("serial_clock", serial_clock_);
      cpu_.sync_state(archive);
      interrupts_.sync_state(archive);
      timer_.sync_state(archive);
      serial_.sync_state(archive);
      network_.sync_state(archive);
      archive.section("machine_port", 1, [&] { machine_port_.sync_state(archive); });
      archive.section("printer_port", 1, [&] { printer_port_.sync_state(archive); });
      archive.section("joystick_port", 1, [&] { joystick_port_.sync_state(archive); });
      speaker_.sync_state(archive);
      tape_sound_.sync_state(archive);
      cassette_.sync_state(archive);
      tape_skip_.sync_state(archive);
      disks_.sync_state(archive);
    });
  }

private:
  // ---- what is fitted ----
  static std::vector<std::uint8_t> need(const CoreCreateParams& params, const RomPart& part) {
    const auto data = params.firmware ? params.firmware(part.firmware) : std::nullopt;
    if (!data || data->size() != part.size) {
      throw std::runtime_error(std::string("The Korvet needs its firmware (") + part.firmware +
                               "): see the firmware manager.");
    }
    return {data->begin(), data->end()};
  }
  void load_roms(const CoreCreateParams& params) {
    const RomSet& roms = rom_set(params.sync_settings.get_string("rom"));
    rom_.fill(0xFF);
    std::size_t at = 0;
    for (const RomPart& part : roms.parts) {
      const auto data = need(params, part);
      std::copy(data.begin(), data.end(), rom_.begin() + static_cast<std::ptrdiff_t>(at));
      at += data.size();
    }
    const auto font = need(params, roms.font);
    std::copy(font.begin(), font.end(), font_.begin());
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    text_.fill(0);
    inverse_.fill(0);
    picture_.fill(0);
    palette_.fill(0);
    interrupts_.reset();
    timer_.reset();
    for (const int counter : {kSpeakerCounter, kSerialCounter, kLineCounter}) {
      timer_.gate(counter, true);
    }
    reset_line();
  }

  void reset_line() override {
    draw_until(frame_cycle_);
    cpu_.reset();
    map_ = 0;
    colour_ = 0;
    attribute_read_ = false;
    motor_until_ = 0;
    machine_port_.reset();
    printer_port_.reset();
    joystick_port_.reset();
    serial_.reset();
    network_.reset();
    disks_.reset(clock_);
    machine_port_changed();
    printer_port_changed();
  }

  // ---- time ----
  void start_line(int line) {
    run_timer();
    timer_.clock(kLineCounter);
    interrupts_.set_request(kTimerInterrupt, timer_.output(kLineCounter));
    if (line == 0) {
      interrupts_.set_request(kFrameInterrupt, false);
    } else if (line == kPictureLines) {
      interrupts_.set_request(kFrameInterrupt, true);
    }
    if (motor_on() && clock_ >= motor_until_) {
      motor_until_ = 0;
      machine_port_changed();
    }
    update_interrupts();
  }

  // Brings the timer's two fast counters up to the CPU.
  void run_timer() {
    int edges = static_cast<int>(clock_ / kTimerClocks - timer_edges_);
    if (edges <= 0) {
      return;
    }
    serial_clock_ += timer_.clock(kSerialCounter, edges);
    serial_.run_to(serial_clock_);
    static_cast<void>(serial_.take_sent()); // nothing is plugged in
    const std::int64_t frame_start = clock_ - frame_cycle_;
    while (edges > 0) {
      const int quiet = std::min(edges, timer_.quiet_clocks(kSpeakerCounter));
      timer_.skip(kSpeakerCounter, quiet);
      timer_edges_ += quiet;
      edges -= quiet;
      if (edges > 0) {
        timer_.clock(kSpeakerCounter);
        ++timer_edges_;
        --edges;
        update_speaker(timer_edges_ * kTimerClocks - frame_start);
      }
    }
  }
  void update_speaker(std::int64_t time) {
    const auto when = std::clamp<std::int64_t>(time, 0, kFrameClocks - 1);
    speaker_.set_level(synth_, static_cast<std::uint32_t>(when), sound_on_ && timer_.output(kSpeakerCounter));
  }

  void update_interrupts() {
    interrupts_.set_request(kReceiveInterrupt, serial_.receive_ready());
    interrupts_.set_request(kTransmitInterrupt, serial_.transmit_ready());
    interrupts_.set_request(kNetworkInterrupt, network_.receive_ready());
    interrupts_.set_request(kMotorInterrupt, !motor_on());
    cpu_.set_interrupt(interrupts_.interrupt());
  }

  // The motors run for three seconds after they were last asked for.
  [[nodiscard]] bool motor_on() const { return motor_until_ != 0; }

  // ---- memory ----
  [[nodiscard]] Area area(std::uint16_t address) const {
    return kMemoryMaps[map_][static_cast<std::size_t>(address >> 8)];
  }
  [[nodiscard]] std::size_t accessed_page() const { return static_cast<std::size_t>(view_ >> 6) * kPictureSize; }
  [[nodiscard]] std::size_t shown_page() const { return static_cast<std::size_t>(view_ & 3) * kPictureSize; }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    switch (area(address)) {
    case Area::Rom:
      return rom_[address];
    case Area::Keys:
      return keyboard_.read(address);
    case Area::Devices:
      return 0xFF;
    case Area::Text:
      return text_[address % kTextSize];
    case Area::Picture:
      return read_picture(address % kPlaneSize);
    default:
      return ram_[address];
    }
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    switch (area(address)) {
    case Area::Text:
      text_[address % kTextSize] = value;
      break;
    case Area::Picture:
      write_picture(address % kPlaneSize, value);
      break;
    case Area::Registers:
    case Area::Devices:
      break;
    default:
      ram_[address] = value;
      break;
    }
  }

  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) {
    switch (area(address)) {
    case Area::Keys:
      polled_ = true;
      return keyboard_.read(address);
    case Area::Devices:
      return read_device(address);
    case Area::Text:
      if (attribute_mode() == kKeepAttribute) {
        attribute_read_ = inverse_[address % kTextSize] != 0;
      }
      return text_[address % kTextSize];
    case Area::Rom:
      return rom_[address];
    case Area::Picture:
      return read_picture(address % kPlaneSize);
    default:
      return ram_[address];
    }
  }

  void write_memory(std::uint16_t address, std::uint8_t value) {
    tape_skip_.wrote(address, value);
    switch (area(address)) {
    case Area::Registers:
      debug_.port_write(address, value);
      write_registers(address, value);
      break;
    case Area::Devices:
      debug_.port_write(address, value);
      write_device(address, value);
      break;
    case Area::Text:
      debug_.ram_access(address, true);
      draw_until(frame_cycle_);
      write_text(address % kTextSize, value);
      break;
    case Area::Picture:
      debug_.ram_access(address, true);
      if (accessed_page() == shown_page()) {
        draw_until(frame_cycle_);
      }
      write_picture(address % kPlaneSize, value);
      break;
    default: // under the ROM and the keyboard too
      debug_.ram_access(address, true);
      ram_[address] = value;
      break;
    }
  }

  // Each register has an address line of its own, low for a write to it.
  void write_registers(std::uint16_t address, std::uint8_t value) {
    constexpr std::uint16_t kNotMap = 0x80;
    constexpr std::uint16_t kNotColour = 0x40;
    constexpr std::uint16_t kNotPalette = 0x04;
    if ((address & kNotMap) == 0) {
      map_ = static_cast<std::uint8_t>((value >> 2) % kMaps);
    }
    if ((address & kNotColour) == 0) {
      colour_ = value;
    }
    if ((address & kNotPalette) == 0) {
      draw_until(frame_cycle_);
      palette_[value & 0x0F] = static_cast<std::uint8_t>(value >> 4);
    }
  }

  // ---- the text ----
  enum AttributeMode { kLeaveAttribute, kSetInverse, kClearInverse, kKeepAttribute };
  [[nodiscard]] int attribute_mode() const { return (view_ >> 4) & 3; }
  void write_text(std::size_t cell, std::uint8_t value) {
    text_[cell] = value;
    switch (attribute_mode()) {
    case kSetInverse:
      inverse_[cell] = 1;
      break;
    case kClearInverse:
      inverse_[cell] = 0;
      break;
    case kKeepAttribute:
      inverse_[cell] = attribute_read_ ? 1 : 0;
      break;
    default:
      break;
    }
  }

  // ---- the picture's memory ----
  [[nodiscard]] std::uint8_t read_picture(std::size_t offset) const {
    const std::uint8_t* bytes = picture_.data() + accessed_page() + offset;
    std::uint8_t found = 0;
    if ((colour_ & kByColour) != 0) {
      // a dot reads 0 where it has the colour asked for
      for (std::size_t plane = 0; plane < kPlanes; ++plane) {
        const bool wanted = ((colour_ >> (kReadBits + static_cast<int>(plane))) & 1) != 0;
        const std::uint8_t dots = bytes[plane * kPlaneSize];
        found = static_cast<std::uint8_t>(found | (wanted ? ~dots : dots));
      }
      return found;
    }
    for (std::size_t plane = 0; plane < kPlanes; ++plane) {
      if (((colour_ >> (kReadBits + static_cast<int>(plane))) & 1) != 0) {
        found = static_cast<std::uint8_t>(found | bytes[plane * kPlaneSize]);
      }
    }
    return found;
  }
  // Only the dots whose bit is set in `value` change.
  void write_picture(std::size_t offset, std::uint8_t value) {
    std::uint8_t* bytes = picture_.data() + accessed_page() + offset;
    const bool by_colour = (colour_ & kByColour) != 0;
    for (std::size_t plane = 0; plane < kPlanes; ++plane) {
      const bool bit = ((colour_ >> (kWriteBits + static_cast<int>(plane))) & 1) != 0;
      if (!by_colour && bit) {
        continue; // the plane is protected
      }
      const bool ink = by_colour ? bit : (colour_ & kPlaneInk) != 0;
      std::uint8_t& dots = bytes[plane * kPlaneSize];
      dots = static_cast<std::uint8_t>(ink ? dots | value : dots & ~value);
    }
  }

  // ---- the devices: address bits 3 to 5 choose one ----
  enum Device { kTimer, kJoystickPort, kSerial, kDisk, kNetwork, kInterrupts, kPrinterPort, kMachinePort };
  static int device_of(std::uint16_t address) { return (address >> 3) & 7; }

  [[nodiscard]] std::uint8_t read_device(std::uint16_t address) {
    const int reg = address & 3;
    switch (device_of(address)) {
    case kTimer:
      run_timer();
      return timer_.read(reg);
    case kJoystickPort:
      polled_ = true;
      return static_cast<std::uint8_t>(joystick_port_.read(reg));
    case kSerial:
      run_timer();
      return read_serial(serial_, reg);
    case kDisk:
      return read_disk(reg);
    case kNetwork:
      return read_serial(network_, reg);
    case kInterrupts: {
      const std::uint8_t value = interrupts_.read(reg & 1);
      update_interrupts();
      return value;
    }
    case kPrinterPort:
      return static_cast<std::uint8_t>(printer_port_.read(reg));
    default:
      return static_cast<std::uint8_t>(machine_port_.read(reg));
    }
  }

  void write_device(std::uint16_t address, std::uint8_t value) {
    const int reg = address & 3;
    switch (device_of(address)) {
    case kTimer:
      run_timer();
      timer_.write(reg, value);
      update_speaker(frame_cycle_);
      break;
    case kJoystickPort:
      joystick_port_.write(reg, value);
      break;
    case kSerial:
      run_timer();
      write_serial(serial_, reg, value);
      break;
    case kDisk:
      write_disk(reg, value);
      break;
    case kNetwork:
      write_serial(network_, reg, value);
      break;
    case kInterrupts:
      interrupts_.write(reg & 1, value);
      update_interrupts();
      break;
    case kPrinterPort:
      run_timer();
      printer_port_.write(reg, value);
      printer_port_changed();
      break;
    default:
      draw_until(frame_cycle_);
      machine_port_.write(reg, value);
      if (reg == kPortB && (value & kDriveMotor) != 0 && !machine_port_.dir_b_input()) {
        motor_until_ = clock_ + kMotorRun;
      }
      machine_port_changed();
      break;
    }
  }

  [[nodiscard]] std::uint8_t read_serial(devices::I8251& chip, int reg) {
    const std::uint8_t value = (reg & 1) != 0 ? chip.status() : chip.read_data();
    update_interrupts();
    return value;
  }
  void write_serial(devices::I8251& chip, int reg, std::uint8_t value) {
    if ((reg & 1) != 0) {
      chip.write_control(value);
    } else {
      chip.write_data(value);
    }
    update_interrupts();
  }

  [[nodiscard]] std::uint8_t read_disk(int reg) {
    if (!has_disks_) {
      return 0xFF;
    }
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

  // ---- the ports ----
  static constexpr int kPortB = 1;

  // Reads the machine's state; its port B drives the disk drives, its port C the picture.
  struct MachineWiring {
    Korvet* machine_;
    void ppi_port_a_output(int /*value*/) {}
    void ppi_port_c_output(int /*latch*/, bool /*lower_out*/, bool /*upper_out*/) {}
    [[nodiscard]] int ppi_port_a_input() { return machine_->read_machine_state(); }
    [[nodiscard]] int ppi_port_b_input() { return 0xFF; }
    [[nodiscard]] int ppi_port_c_pins() { return 0xFF; }
  };
  // The printer, the tape and the sound's switch.
  struct PrinterWiring {
    void ppi_port_a_output(int /*value*/) {}
    void ppi_port_c_output(int /*latch*/, bool /*lower_out*/, bool /*upper_out*/) {}
    [[nodiscard]] int ppi_port_a_input() { return 0xFF; }
    [[nodiscard]] int ppi_port_b_input() { return 0xFF; }
    [[nodiscard]] int ppi_port_c_pins() { return 0xFF; }
  };
  // The user's port, where a joystick goes.
  struct JoystickWiring {
    Korvet* machine_;
    void ppi_port_a_output(int /*value*/) {}
    void ppi_port_c_output(int /*latch*/, bool /*lower_out*/, bool /*upper_out*/) {}
    [[nodiscard]] int ppi_port_a_input() { return 0xFF; }
    [[nodiscard]] int ppi_port_b_input() { return machine_->stick_; }
    [[nodiscard]] int ppi_port_c_pins() { return 0xFF; }
  };

  [[nodiscard]] int read_machine_state() {
    if (accelerate_ && cassette_.playing()) {
      tape_skip_.at_read(cpu_, cassette_.deck(), clock_);
    }
    const bool tape = cassette_.playing() && cassette_.ear();
    const bool blank = frame_cycle_ >= kPictureLines * kLineClocks;
    // The teacher's machine is number 0, the one whose ROM looks for a disk.
    const int number = has_disks_ ? 0 : 1;
    return (tape ? kTapeIn : 0) | (blank ? kInVerticalBlank : 0) | (attribute_read_ ? kAttributeRead : 0) |
           ((~number & 0x0F) << kNumberSwitches);
  }

  void machine_port_changed() {
    const bool driven = !machine_port_.dir_b_input();
    const int drives = driven ? machine_port_.port_b_latch() : 0;
    disks_.catch_up(clock_);
    const int selected = drives & kDriveSelect;
    const int drive = selected == 1 ? 0 : selected == 2 ? 1 : kNoDrive;
    disks_.select(drive, (drives & kDriveSide) != 0 ? 1 : 0, (drives & kDriveSingleDensity) == 0, motor_on());
    view_ = machine_port_.port_c_latch();
    if (machine_port_.dir_cl_input()) {
      view_ = static_cast<std::uint8_t>(view_ & 0xF0);
    }
    if (machine_port_.dir_cu_input()) {
      view_ = static_cast<std::uint8_t>(view_ & 0x0F);
    }
    interrupts_.set_request(kMotorInterrupt, !motor_on());
    cpu_.set_interrupt(interrupts_.interrupt());
  }

  void printer_port_changed() {
    const int low = printer_port_.dir_cl_input() ? kTapeMotorOff : printer_port_.port_c_latch() & 0x0F;
    sound_on_ = (low & kSoundOn) != 0;
    update_speaker(frame_cycle_);
    const bool high = (low & kTapeOut) != 0;
    cassette_.output(high);
    tape_sound_.set_level(synth_, sound_time(), high);
    cassette_.motor((low & kTapeMotorOff) == 0);
  }

  void instruction_start(std::uint16_t pc, bool interrupt) {
    if (accelerate_ && cassette_.playing()) {
      tape_skip_.at_instruction(cpu_, cassette_.deck(), clock_, pc, [this](std::uint16_t at) { return peek(at); });
    }
    debug_.instruction(pc, interrupt);
  }

  // ---- the picture ----
  // Draws every cell of eight dots that begins before `clock`.
  void draw_until(int clock) {
    const int end = std::min(clock, kPictureLines * kLineClocks);
    while (next_cell_ * kCellClocks < end) {
      const int line = next_cell_ / kCellsPerLine;
      const int column = next_cell_ % kCellsPerLine;
      if (column >= kColumns) {
        next_cell_ += kCellsPerLine - column;
        continue;
      }
      draw_cell(static_cast<std::size_t>(line), static_cast<std::size_t>(column));
      ++next_cell_;
    }
  }

  void draw_cell(std::size_t line, std::size_t column) {
    constexpr std::size_t kColumnCount = kColumns;
    const bool wide = (view_ & kWideText) != 0;
    const std::size_t row = line / kCharacterLines * kColumnCount;
    const std::size_t cell = row + (wide ? column & ~std::size_t{1} : column);
    const std::size_t font = (view_ & kSecondFontBit) != 0 ? kSecondFont : 0;
    int character = font_[font + text_[cell] * kCharacterLines + line % kCharacterLines];
    if (inverse_[cell] != 0) {
      character ^= 0xFF;
    }
    const std::uint8_t* planes = picture_.data() + shown_page() + line * kColumnCount + column;
    const int first = planes[0];
    const int second = planes[kPlaneSize];
    const int third = planes[2 * kPlaneSize];
    std::uint32_t* out = framebuffer_.data() + (line + kTopBorder) * kVisibleDots + kLeftBorder + column * kCellClocks;
    for (int dot = 0; dot < kCellClocks; ++dot) {
      const int bit = 7 - dot;
      // a wide character's dots are two of the screen's, its right half in the odd column
      const int text_bit = wide ? 7 - ((dot >> 1) + ((column & 1) != 0 ? 4 : 0)) : bit;
      const int index = (((character >> text_bit) & 1) << 3) | (((third >> bit) & 1) << 2) |
                        (((second >> bit) & 1) << 1) | ((first >> bit) & 1);
      out[dot] = colour_of(palette_[static_cast<std::size_t>(index)]);
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"korvet"}; }

  const bool has_disks_;
  Link link_;
  Cpu cpu_;
  MachineWiring machine_wiring_{this};
  PrinterWiring printer_wiring_;
  JoystickWiring joystick_wiring_{this};
  devices::Ppi8255<MachineWiring> machine_port_;
  devices::Ppi8255<PrinterWiring> printer_port_;
  devices::Ppi8255<JoystickWiring> joystick_port_;
  devices::I8259 interrupts_;
  devices::I8253 timer_;
  devices::I8251 serial_;
  devices::I8251 network_; // the classroom's network, with nothing on it
  korvet::Keyboard keyboard_;
  Cassette cassette_;
  DiskStation disks_;
  TapeAndDiskLight light_;
  SlotBay bay_;
  devices::OneBitBeeper speaker_{"speaker"};
  devices::OneBitBeeper tape_sound_{"tape_out"};

  std::array<std::uint8_t, kMemorySize> ram_{};
  std::array<std::uint8_t, kRomSize> rom_{};
  std::array<std::uint8_t, kFontSize> font_{};
  std::array<std::uint8_t, kTextSize> text_{};
  std::array<std::uint8_t, kTextSize> inverse_{}; // 1 for a character shown the other way round
  std::array<std::uint8_t, kPictureSize * kPicturePages> picture_{};
  std::vector<std::uint32_t> framebuffer_ =
      std::vector<std::uint32_t>(static_cast<std::size_t>(kVisibleDots) * kVisibleLines, kBlack);
  int next_cell_ = 0; // the next cell to draw, counting every cell of the frame
  int next_line_ = 0;

  bool accelerate_ = true;
  std::uint8_t map_ = 0;
  std::uint8_t colour_ = 0;
  std::uint8_t view_ = 0;                  // the picture's pages, the text's width, font and attribute mode
  std::array<std::uint8_t, 16> palette_{}; // by the text's dot and the three planes'
  bool attribute_read_ = false;            // the attribute of the character read last
  bool sound_on_ = false;
  std::int64_t motor_until_ = 0; // or 0 when the motors stand still
  std::int64_t timer_edges_ = 0; // the timer's clocks so far
  std::int64_t serial_clock_ = 0;
  std::array<std::size_t, 6> stick_buttons_{};
  int stick_ = 0;

  I8080TapeSkip tape_skip_{kLoaderWindow, kCpuClocks};
  I8080Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain picture_domain_{"Video RAM", std::span(picture_)};
  ByteSpanDomain text_domain_{"Text RAM", std::span(text_)};
  ByteSpanDomain rom_domain_{"ROM", std::span(rom_), false};
  ByteSpanDomain font_domain_{"Font ROM", std::span(font_), false};
};

std::uint8_t Link::fetch(std::uint16_t address) { return machine_->read_memory(address); }
std::uint8_t Link::read(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->read_memory(address);
}
void Link::write(std::uint16_t address, std::uint8_t value) { machine_->write_memory(address, value); }
std::uint8_t Link::input(std::uint8_t /*port*/) { return 0xFF; } // the machine has no ports
void Link::output(std::uint8_t /*port*/, std::uint8_t /*value*/) {}
void Link::instruction_start(std::uint16_t pc, bool interrupt) { machine_->instruction_start(pc, interrupt); }
std::uint8_t Link::interrupt_acknowledge() { return machine_->interrupts_.inta(); }

class KorvetFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"korvet",
                                "",
                                "Korvet",
                                "Korvet",
                                "Vitrine contributors",
                                "The Korvet, the Soviet school computer: an 8080 with a 512x256 picture of three bit "
                                "planes under a text screen, BASIC in ROM, and CP/M on the teacher's machine.",
                                "USSR",
                                1987};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Soviet KR580VM80A (an Intel 8080), 2.5 MHz",
         "discrete logic, 512x256 in 8 colours with 64x16 text over it, 192K", "beeper (Intel 8253 timer)", "64K",
         "cassette, floppy disk (KR1818VG93, a WD1793)"},
        {kPupilModel, "", "", "", "", "cassette"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The teacher's machine, with disk drives, or the pupil's, without.",
                      kTeacherModel, {{kTeacherModel, "Korvet PK8020"}, {kPupilModel, "Korvet PK8010"}});
      std::vector<SettingOption> options;
      for (const RomSet& set : rom_sets()) {
        options.push_back({set.id, set.label});
      }
      schema.add_enum("rom", "ROM",
                      "The Korvet's own ROMs, and those of machines that other factories built to its design.", "2.0",
                      std::move(options));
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
      schema.add_int("volume", "Sound volume", "The speaker.", 50, 0, 100);
      schema.add_int("tape_volume", "Tape output volume", "The signal sent to the cassette recorder.", 0, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      const auto add = [&list](const RomPart& part, const std::string& label, bool required) {
        const bool known = std::ranges::any_of(list, [&](const auto& entry) { return entry.id == part.firmware; });
        if (!known) {
          list.push_back({part.firmware, label, required, {{part.sha1, part.size, label}}});
        }
      };
      for (const RomSet& set : rom_sets()) {
        const bool required = &set == &rom_sets().front();
        int number = 1;
        for (const RomPart& part : set.parts) {
          std::string label = std::string("Korvet: ") + set.label;
          if (set.parts.size() > 1) {
            label += ", ROM " + std::to_string(number);
          }
          add(part, label, required);
          ++number;
        }
        add(set.font, required ? "Korvet: character ROM" : std::string("Korvet: ") + set.label + ", character ROM",
            required);
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = korvet::Keyboard::bindings();
    bindings.insert({{"P1 Up", "Pad1 DPad Up"},
                     {"P1 Down", "Pad1 DPad Down"},
                     {"P1 Left", "Pad1 DPad Left"},
                     {"P1 Right", "Pad1 DPad Right"},
                     {"P1 Button 1", "Pad1 A"},
                     {"P1 Button 2", "Pad1 B"}});
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Korvet>(params);
  }
};

} // namespace

const emu::CoreFactory& korvet_factory() {
  static const KorvetFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
