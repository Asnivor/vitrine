// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Orion-128 (Орион-128), a home-built computer published in the magazine Radio in 1990: an 8080 (KR580VM80A) with
// 128K of RAM or more, a 384x256 bitmap in up to sixteen colours, a ROM disk of 64K and a disk system in RAM. Its
// monitor keeps the calls, keyboard and tape format of the Radio-86RK. The Z80 Card II put a Z80 in the 8080's place,
// with a pager for its first 16K, a frame interrupt and an AY; the Orion-Pro of 1994 is a new machine that contains
// the old one.
//
//   &0000  RAM, one page of 60K out of two to eight
//   &F000  RAM, 1K, common to all pages
//   &F400  the keyboard's PPI, &F500 the ROM disk's, &F600 the user's, &F700 the disk controller
//   &F800  ROM, 2K; written: the picture's mode, &F900 the RAM page, &FA00 the picture's place
//
// The hardware is described by MAME's Orion driver (src/mame/ussr/orion.cpp, BSD-3-Clause, Miodrag Milanovic) and by
// Emu80 (GPL-3.0-or-later, Viktor Pykhonin). See docs/orion128.md.

#include "cores/orion128/orion128.h"

#include "cores/orion128/keyboard.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/disk_station.h"
#include "cores/shared/i8080_debug.h"
#include "cores/shared/i8080_tape_skip.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "devices/cpu/i8080/i8080.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/sound/ay3891x/ay3891x.h"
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
#include <type_traits>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using orion128::KeyboardKind;

// The picture has a 10 MHz crystal, whose quarter is the 8080's clock. A Z80 Card has a clock of its own, so
// everything counts in seventieths of a microsecond.
constexpr int kClockHz = 70'000'000;
constexpr int kDotClocks = 7;
constexpr int kCellClocks = 8 * kDotClocks;
constexpr int kLineDots = 640;
constexpr int kLineClocks = kLineDots * kDotClocks;
constexpr int kLines = 312;
constexpr int kFrameClocks = kLines * kLineClocks;
constexpr int kCellsPerLine = kLineDots / 8;
constexpr int kPictureLines = 256;
constexpr int k8080Cycle = kClockHz / 2'500'000;

// What a television shows: 52 us of the line and 288 lines.
constexpr int kVisibleDots = 521;
constexpr int kVisibleLines = 288;
constexpr int kTopBorder = 5;
constexpr int kVirtualWidth = 384; // 521 dots at 10 MHz are this many square pixels of a 7.375 MHz PAL line

constexpr std::size_t kPageSize = 0x10000;
constexpr std::size_t kSegmentSize = 0x4000;
constexpr std::size_t kBlockSize = 0x2000; // the unit the memory maps are made of
constexpr std::size_t kBlocks = kPageSize / kBlockSize;
constexpr std::uint16_t kCommonBase = 0xF000;
constexpr std::uint16_t kDeviceBase = 0xF400;
constexpr std::uint16_t kRomBase = 0xF800;
constexpr std::size_t kMonitorSize = 0x800;
constexpr std::size_t kProRomPage = 0x2000;

// The Z80 Card's pager at &FB00.
constexpr std::uint8_t kPagerSegment = 0x0F;
constexpr std::uint8_t kPagerAllRam = 0x20;
constexpr std::uint8_t kPagerInterrupt = 0x40;
constexpr std::uint8_t kPagerOff = 0x80;
// The Orion-Pro's, at port &0A.
constexpr std::uint8_t kProSegment0 = 0x01;
constexpr std::uint8_t kProSegment1 = 0x02;
constexpr std::uint8_t kProSegment2 = 0x04;
constexpr std::uint8_t kProRom2 = 0x08;
constexpr std::uint8_t kProRom1 = 0x10;
constexpr std::uint8_t kProSlow = 0x20; // the Z80 at 2.5 MHz, as the AY's programs have it
constexpr std::uint8_t kProCommonTop = 0x40;
constexpr std::uint8_t kProOrion128 = 0x80;
constexpr std::uint8_t kProAtReset = kProCommonTop | kProRom1;
constexpr std::uint8_t kProConfiguration = 0x56; // what its switches at port 0 say

// The keyboard's PPI, port C.
constexpr std::uint8_t kTapeOut = 0x01;
constexpr std::uint8_t kTapeIn = 0x10;

constexpr std::uint8_t kWidePicture = 0x80;
constexpr std::uint8_t kModeBits = 0x07;
constexpr std::uint8_t kProModeBits = 0x1F;

constexpr std::uint32_t rgb(std::uint32_t value) { return 0xFF000000u | value; }
constexpr std::uint32_t kBlack = rgb(0x000000);
constexpr std::array<std::uint32_t, 16> kColours = {rgb(0x000000), rgb(0x0000C0), rgb(0x00C000), rgb(0x00C0C0),
                                                    rgb(0xC00000), rgb(0xC000C0), rgb(0xC0C000), rgb(0xC0C0C0),
                                                    rgb(0x000000), rgb(0x0000FF), rgb(0x00FF00), rgb(0x00FFFF),
                                                    rgb(0xFF0000), rgb(0xFF00FF), rgb(0xFFFF00), rgb(0xFFFFFF)};
constexpr std::uint8_t kGreen = 2;
constexpr std::uint8_t kCyan = 3;
constexpr std::uint8_t kYellow = 6;
constexpr std::array<std::array<std::uint8_t, 4>, 2> kFourColours = {{{0, 4, 2, 1}, {3, 7, 6, 5}}};

constexpr std::int64_t kLoaderWindow = kClockHz / 50;
constexpr int kZ80DelayStates = 14; // DEC r; JP NZ

// A program put straight into memory waits until the ROM disk's ORDOS is up.
constexpr int kProgramWaitFrames = 100;

// The AY's place is that of V. Pushkov's test of it (AYTST, version 1.10 of 2000, whose source is on its disk): in
// memory on the Orion-128, and ports of the same low byte on the Orion-Pro. Emu80 has it at the ZX Spectrum's ports.
constexpr int kAyClockHz = 1'750'000;
constexpr int kAyData = 0x3E;
constexpr int kAyRegister = 0x3F;

constexpr const char* kPlainModel = "orion-128";
constexpr const char* kCardModel = "z80-card-2";
constexpr const char* kProModel = "orion-pro";

struct RomPart {
  const char* firmware;
  std::size_t size;
  const char* sha1;
};
struct RomSet {
  const char* id;    // the setting's value
  const char* model; // the model it is for
  const char* label;
  KeyboardKind keyboard;
  std::vector<RomPart> parts;
};
const std::vector<RomSet>& rom_sets() {
  static const std::vector<RomSet> kSets = {
      {"2",
       kPlainModel,
       "Monitor 2",
       KeyboardKind::Rk,
       {{"orion128.m2", kMonitorSize, "caf86918629be951fe698cddcdf4589f07e2fb96"}}},
      {"2.2",
       kPlainModel,
       "Monitor 2.2",
       KeyboardKind::Rk,
       {{"orion128.m2_2", kMonitorSize, "7c6de67127fae5869281449de1c503597c0c058e"}}},
      {"2-ms7007",
       kPlainModel,
       "Monitor 2 for the MS 7007 keyboard",
       KeyboardKind::Ms7007,
       {{"orion128.ms7007", kMonitorSize, "8f9a42c3e09684718fe4121a8408e7860129d26f"}}},
      {"z3.4",
       kCardModel,
       "Z80 monitor 3.4",
       KeyboardKind::Rk,
       {{"orion128.m34z", kMonitorSize, "476c1c0b88e5efb582292eebec15e24d054c8851"}}},
      {"z3.5",
       kCardModel,
       "Z80 monitor 3.5",
       KeyboardKind::Rk,
       {{"orion128.m35z", kMonitorSize, "64a77f22119d40c9b18b64d78ad12acc6fff9efb"}}},
      {"z3.3",
       kCardModel,
       "Z80 monitor 3.3",
       KeyboardKind::Rk,
       {{"orion128.m33z", kMonitorSize, "088cd9ed05f0dda4fa0a005c609208d9f57ad3d9"}}},
      {"z3.2",
       kCardModel,
       "Z80 monitor 3.2",
       KeyboardKind::Rk,
       {{"orion128.m32z", kMonitorSize, "6b0b2bfc515a80e7caf72c3c33cf2dcf192d4711"}}},
      {"z3.1",
       kCardModel,
       "Z80 monitor 3.1",
       KeyboardKind::Rk,
       {{"orion128.m31z", kMonitorSize, "338ff95497c820338f7f79c75f65bc540a5541c4"}}},
      {"z-peter",
       kCardModel,
       "Z80 monitor, Peterburg 1991",
       KeyboardKind::Rk,
       {{"orion128.peter", kMonitorSize, "c7f1e074e58ad1c1799cf522161b4f4cffa5aefa"}}},
      {"z3.5-ms7007",
       kCardModel,
       "Z80 monitor 3.5 for the MS 7007 keyboard",
       KeyboardKind::Ms7007,
       {{"orion128.m35zms", kMonitorSize, "fbe9514adb3384aff146cbedd4fede37ce9591e1"}}},
      {"z3.4-ms7007",
       kCardModel,
       "Z80 monitor 3.4 for the MS 7007 keyboard",
       KeyboardKind::Ms7007,
       {{"orion128.m34zms", kMonitorSize, "ab1121092e61268d8162ed8a7d4fd081016a409a"}}},
      {"z3.2-ms7007",
       kCardModel,
       "Z80 monitor 3.2 for the MS 7007 keyboard",
       KeyboardKind::Ms7007,
       {{"orion128.m32zms", kMonitorSize, "84d53fbc249938c56be76ee4e6ab297f0461835b"}}},
      {"pro2.1",
       kProModel,
       "Orion-Pro BIOS 2.10",
       KeyboardKind::Rk,
       {{"orion128.pro1_210", kProRomPage, "61c8a5ed596ce7e3fd32da920dcc80dc5375b421"},
        {"orion128.pro2_210", 0x10000, "601f3dd61db323407c4874fd7f23c10dccac0209"}}},
      {"pro2.0",
       kProModel,
       "Orion-Pro BIOS 2.00",
       KeyboardKind::Rk,
       {{"orion128.pro1_200", kProRomPage, "9884d43770b4c0fbeb519b96618b01957c0b8511"},
        {"orion128.pro2_200", 0x10000, "3e7e5d3ff9d2c683708928558e69aa62db877811"}}},
      {"pro1.0",
       kProModel,
       "Orion-Pro BIOS 1.00",
       KeyboardKind::Rk,
       {{"orion128.pro1_100", kProRomPage, "b0c2e4fb5be5a74a7efa9bba14b746865122af1d"},
        {"orion128.pro2_100", 0x8000, "169e2acac2d0b382e2d0a144da0af18bfa38db5c"}}},
  };
  return kSets;
}

const RomSet& rom_set(const std::string& model, const std::string& id) {
  const RomSet* first = nullptr;
  for (const RomSet& set : rom_sets()) {
    if (set.model == model) {
      if (set.id == id) {
        return set;
      }
      first = first == nullptr ? &set : first;
    }
  }
  if (first == nullptr) {
    throw std::runtime_error("Orion-128: no such model: " + model);
  }
  return *first;
}

// An ORDOS file: eight letters of name, the address it runs at, its length, four bytes of attributes and the bytes.
struct Program {
  std::uint16_t load = 0;
  std::vector<std::uint8_t> data;
};

Program read_program(std::span<const std::uint8_t> image) {
  constexpr std::size_t kHeader = 16;
  constexpr std::size_t kLoad = 8;
  constexpr std::size_t kLength = 10;
  constexpr std::size_t kTapeHeader = 0x4D; // a tape's name, gap, sync byte and addresses
  constexpr std::string_view kOriSignature = "Orion-128 file\r\n";
  const auto word = [&](std::size_t at) { return static_cast<std::uint16_t>(image[at] | (image[at + 1] << 8)); };
  const char* const kNotOne = "Not an Orion-128 program: its header doesn't fit its length";
  if (image.size() < kHeader) {
    throw std::runtime_error(kNotOne);
  }
  if (std::equal(kOriSignature.begin(), kOriSignature.end(), image.begin())) {
    image = image.subspan(kOriSignature.size());
  } else if (word(kLength) == 0 && image.size() > kTapeHeader) {
    image = image.subspan(kTapeHeader);
  }
  if (image.size() < kHeader || word(kLength) == 0 || image.size() - kHeader < word(kLength)) {
    throw std::runtime_error(kNotOne);
  }
  const auto bytes = image.subspan(kHeader, word(kLength));
  return {word(kLoad), {bytes.begin(), bytes.end()}};
}

std::vector<devices::TapeBlock> read_tape(std::span<const std::uint8_t> image, std::string_view name) {
  auto blocks = devices::read_rk_cas(image, devices::RkFormat::Rk20);
  for (auto& block : blocks) {
    block.add_info(devices::TapeInfo::Title, std::string(name));
  }
  return blocks;
}

// ---- the two processors ----

template <class Machine>
struct Link8080 {
  Machine* machine_;
  std::uint8_t fetch(std::uint16_t address) { return machine_->read_memory(address); }
  std::uint8_t read(std::uint16_t address) { return machine_->read_data(address); }
  void write(std::uint16_t address, std::uint8_t value) { machine_->write_data(address, value); }
  // The ports see the address bus, on whose two halves the 8080 puts the port's number.
  std::uint8_t input(std::uint8_t port) { return machine_->read_memory(static_cast<std::uint16_t>(port * 0x0101)); }
  void output(std::uint8_t port, std::uint8_t value) {
    machine_->write_data(static_cast<std::uint16_t>(port * 0x0101), value);
  }
  void instruction_start(std::uint16_t pc, bool interrupt) { machine_->instruction_start(pc, interrupt); }
};

template <class Machine>
struct LinkZ80 {
  Machine* machine_;
  std::uint8_t FetchMemory(std::uint16_t address) { return machine_->read_memory(address); }
  std::uint8_t ReadMemory(std::uint16_t address) { return machine_->read_data(address); }
  void WriteMemory(std::uint16_t address, std::uint8_t value) { machine_->write_data(address, value); }
  std::uint8_t ReadHardware(std::uint16_t port) { return machine_->read_port(port); }
  void WriteHardware(std::uint16_t port, std::uint8_t value) { machine_->write_port(port, value); }
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t address) { machine_->instruction_start(address, false); }
  void IRQCallback() { machine_->interrupt_taken(); }
  void NMICallback() {}
  void IRQACKCallback() {}
};

struct Kit8080 {
  static constexpr bool kZ80 = false;
  template <class Machine>
  using Link = Link8080<Machine>;
  template <class Machine>
  using Cpu = devices::I8080<Link<Machine>>;
  template <class Cpu>
  using Debug = I8080Debug<Cpu>;
};
struct KitZ80 {
  static constexpr bool kZ80 = true;
  template <class Machine>
  using Link = LinkZ80<Machine>;
  template <class Machine>
  using Cpu = devices::Z80<Link<Machine>>;
  template <class Cpu>
  using Debug = Z80Debug<Cpu>;
};

// The Z80's registers as an 8080 has them, for the loader acceleration: the Z80 monitors keep the 8080's loops. Of
// the flags it shows only the carry; the loops set the others anew before they test them.
template <class Cpu>
struct RegistersOfZ80 {
  explicit RegistersOfZ80(Cpu& cpu)
      : A(byte(cpu, Cpu::A)), B(byte(cpu, Cpu::B)), C(byte(cpu, Cpu::C)), D(byte(cpu, Cpu::D)), E(byte(cpu, Cpu::E)),
        H(byte(cpu, Cpu::H)), L(byte(cpu, Cpu::L)), SP(cpu.reg16(Cpu::SPl, Cpu::SPh)),
        PC(cpu.reg16(Cpu::PCl, Cpu::PCh)), carry_(byte(cpu, Cpu::F) & 1) {}

  void put_back(Cpu& cpu) const {
    cpu.Regs[Cpu::A] = A;
    cpu.Regs[Cpu::B] = B;
    cpu.Regs[Cpu::C] = C;
    cpu.Regs[Cpu::D] = D;
    cpu.Regs[Cpu::E] = E;
    cpu.Regs[Cpu::H] = H;
    cpu.Regs[Cpu::L] = L;
  }
  [[nodiscard]] std::uint8_t psw() const { return carry_; }

  std::uint8_t A, B, C, D, E, H, L;
  std::uint16_t SP, PC;
  bool SF = false;
  bool ZF = false;
  bool HF = false;
  bool PF = false;

private:
  static std::uint8_t byte(Cpu& cpu, int index) {
    return static_cast<std::uint8_t>(cpu.Regs[static_cast<std::size_t>(index)]);
  }
  std::uint8_t carry_;
};

// ---- the machine ----

template <class Kit>
class Orion final : public MachineBase, private OnScreenKeyboard {
  using Cpu = typename Kit::template Cpu<Orion>;
  friend typename Kit::template Link<Orion>;

public:
  explicit Orion(const CoreCreateParams& params)
      : MachineBase("Orion-128", kClockHz, kFrameClocks), model_(params.sync_settings.get_string("model")),
        pro_(model_ == kProModel), roms_(rom_set(model_, params.sync_settings.get_string("monitor"))),
        cycle_(Kit::kZ80 ? kClockHz / static_cast<int>(std::stod(params.sync_settings.get_string("speed")) * 1e6)
                         : k8080Cycle),
        link_{this}, cpu_(link_), keyboard_port_(keyboard_wiring_), rom_disk_port_(rom_disk_wiring_),
        keyboard_(controller_, roms_.keyboard), cassette_({"rko", "rk"}, read_tape, clock_, kClockHz),
        rom_disk_slot_(
            {"romdisk", "ROM disk", {"bin", "rom"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) { check_rom_disk(image); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool) {
              rom_disk_.assign(image.begin(), image.end());
            }),
        disks_({80, 2, 5, 1024, 1, 44}, {"odi"}, kClockHz), light_(cassette_, disks_),
        program_slot_(
            {"program", "Program (straight into memory)", {"rko", "bru", "ord", "ori"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) { static_cast<void>(read_program(image)); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              set_program(image, restored);
            }),
        tape_skip_(kLoaderWindow, cycle_, Kit::kZ80 ? kZ80DelayStates : I8080TapeSkip::kDelayStates),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    load_rom(params);
    ram_.resize(static_cast<std::size_t>(std::stoi(sync.get_string("memory"))) * 1024);
    accelerate_ = sync.get_bool("accelerate");
    ay_fitted_ = sync.get_bool("ay");
    ay_.init(kAyClockHz, kClockHz, kFrameClocks);
    ay_.set_pan(devices::Ay3891x::Pan::Mono);

    cassette_.add_buttons(controller_);
    add_power_buttons();
    bay_.attach(rom_disk_slot_);
    cassette_.set_slot_number(bay_.attach(cassette_));
    disks_.attach(bay_);
    if (!pro_) {
      bay_.attach(program_slot_);
    }

    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    rom_domain_.rebind(std::span<std::uint8_t>(rom_));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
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
    if (program_wait_ > 0 && --program_wait_ == 0) {
      load_program();
    }
    next_cell_ = 0;
    interrupt_due_ = true;
    while (frame_cycle_ < kFrameClocks) {
      run_cpu();
    }
    draw_until(kFrameClocks);
    disks_.catch_up(clock_);
    if (ay_fitted_) {
      ay_.end_frame(synth_);
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {framebuffer_.data(), kVisibleDots, kVisibleLines, kVisibleDots, kVirtualWidth, kVisibleLines, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    beeper_.set_volume(static_cast<int>(settings.get_int("volume")));
    ay_.set_volume(static_cast<int>(settings.get_int("ay_volume")));
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("orion128", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("starting", starting_);
      archive.sync("mode", mode_);
      archive.sync("place", place_);
      archive.sync("wide", wide_);
      archive.sync("page", page_);
      archive.sync("pager", pager_);
      archive.sync("rom_disk_page", rom_disk_page_);
      archive.sync("pro_pager", pro_pager_);
      archive.sync("pro_page", pro_page_);
      archive.sync("pro_rom2", pro_rom2_);
      archive.sync("pseudo_colour", pseudo_colour_);
      archive.sync_array("pro_segments", std::span(pro_segments_));
      archive.sync("disk_drive", disk_drive_);
      archive.sync("disk_side", disk_side_);
      archive.sync("interrupt_due", interrupt_due_);
      archive.sync("program_wait", program_wait_);
      archive.sync_array("user_port", std::span(user_port_));
      cpu_.sync_state(archive);
      keyboard_port_.sync_state(archive);
      rom_disk_port_.sync_state(archive);
      beeper_.sync_state(archive);
      tape_sound_.sync_state(archive);
      ay_.sync_state(archive);
      cassette_.sync_state(archive);
      tape_skip_.sync_state(archive);
      rom_disk_slot_.sync_state(archive);
      program_slot_.sync_state(archive);
      disks_.sync_state(archive);
      if (archive.is_reading()) {
        map_memory();
      }
    });
  }

private:
  static constexpr std::size_t kNowhere = SIZE_MAX;
  static constexpr std::size_t kInRom = std::size_t{1} << 31; // a block's place is in the ROMs, not in the RAM

  // ---- what is fitted ----
  void load_rom(const CoreCreateParams& params) {
    for (const RomPart& part : roms_.parts) {
      const auto data = params.firmware ? params.firmware(part.firmware) : std::nullopt;
      if (!data || data->size() != part.size) {
        throw std::runtime_error(std::string("The Orion-128 needs its firmware (") + part.firmware +
                                 "): see the firmware manager.");
      }
      rom_.insert(rom_.end(), data->begin(), data->end());
    }
  }

  static void check_rom_disk(std::span<const std::uint8_t> image) {
    constexpr std::size_t kLargest = std::size_t{16} * kPageSize; // sixteen pages, on the later boards
    if (image.empty() || image.size() > kLargest) {
      throw std::runtime_error("Not an Orion-128 ROM disk: it is larger than 1M, or empty");
    }
  }

  // ---- power and reset ----
  void power_on() override {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    program_wait_ = program_ ? kProgramWaitFrames : 0;
    reset_line();
  }

  void reset_line() override {
    draw_until(frame_cycle_);
    starting_ = !pro_;
    mode_ = 0;
    place_ = 0;
    wide_ = false;
    page_ = 0;
    pager_ = 0;
    rom_disk_page_ = 0;
    pro_pager_ = kProAtReset;
    pro_page_ = 0;
    pro_rom2_ = 0;
    pro_segments_.fill(0);
    pseudo_colour_ = 0;
    user_port_.fill(0xFF);
    keyboard_port_.reset();
    rom_disk_port_.reset();
    ay_.reset();
    disk_drive_ = 0;
    disk_side_ = 0;
    disks_.reset(clock_);
    disks_.select(0, 0, true, true);
    if constexpr (Kit::kZ80) {
      cpu_.ResetLine();
      cpu_.FlagI = false;
    } else {
      cpu_.reset();
    }
    map_memory();
    tape_output_changed();
  }

  // ---- the CPU's clock ----
  void run_cpu() {
    if constexpr (Kit::kZ80) {
      if (interrupt_due_ && frame_cycle_ >= kPictureLines * kLineClocks) {
        interrupt_due_ = false;
        cpu_.FlagI = !pro_ && (pager_ & kPagerInterrupt) != 0;
      }
      if (!reset_held_) {
        cpu_.ExecuteOne();
      }
      advance_clock(pro_ && (pro_pager_ & kProSlow) != 0 ? k8080Cycle : cycle_);
    } else {
      const int cycles = reset_held_ ? 4 : static_cast<int>(cpu_.step());
      advance_clock(cycles * cycle_);
      beeper_.set_level(synth_, sound_time(), cpu_.inte());
    }
  }
  void interrupt_taken() {
    if constexpr (Kit::kZ80) {
      cpu_.FlagI = false;
    }
  }

  void instruction_start(std::uint16_t pc, [[maybe_unused]] bool interrupt) {
    if (accelerate_ && cassette_.playing()) {
      const auto look = [this](std::uint16_t at) { return peek(at); };
      if constexpr (Kit::kZ80) {
        RegistersOfZ80<Cpu> registers(cpu_);
        tape_skip_.at_instruction(registers, cassette_.deck(), clock_, pc, look);
        registers.put_back(cpu_);
      } else {
        tape_skip_.at_instruction(cpu_, cassette_.deck(), clock_, pc, look);
      }
    }
    if constexpr (!Kit::kZ80) {
      debug_.instruction(pc, interrupt);
    }
  }

  // ---- memory ----
  [[nodiscard]] bool devices_at_top() const {
    return pro_ ? (pro_pager_ & kProOrion128) != 0 : !Kit::kZ80 || (pager_ & kPagerAllRam) == 0;
  }

  // Works out where each 8K of the address space is.
  void map_memory() {
    if (pro_) {
      map_pro_memory();
      return;
    }
    const std::size_t page = static_cast<std::size_t>(page_) * kPageSize;
    for (std::size_t block = 0; block < kBlocks; ++block) {
      blocks_[block] = page + block * kBlockSize;
    }
    if (Kit::kZ80 && (pager_ & kPagerOff) == 0) {
      map_segment(0, pager_ & kPagerSegment);
    }
    top_ = devices_at_top() ? 0 : page;
  }
  void map_segment(std::size_t block, int segment) {
    blocks_[block] = static_cast<std::size_t>(segment) * kSegmentSize;
    blocks_[block + 1] = blocks_[block] + kBlockSize;
  }
  void map_pro_memory() {
    constexpr std::uint8_t kSegmentMask = 0x1F;
    const bool as_orion = (pro_pager_ & kProOrion128) != 0;
    const std::size_t page = static_cast<std::size_t>((as_orion ? page_ : pro_page_) & 7) * kPageSize;
    for (std::size_t block = 0; block < kBlocks; ++block) {
      blocks_[block] = page + block * kBlockSize;
    }
    constexpr std::array<std::uint8_t, 3> kSwitches = {kProSegment0, kProSegment1, kProSegment2};
    for (std::size_t index = 0; index < kSwitches.size(); ++index) {
      if ((pro_pager_ & kSwitches[index]) != 0) {
        map_segment(index * 2, pro_segments_[index] & kSegmentMask);
      }
    }
    if ((pro_pager_ & kProRom1) != 0) {
      blocks_[0] = kInRom;
    }
    if ((pro_pager_ & kProRom2) != 0) {
      const std::size_t offset = kProRomPage + static_cast<std::size_t>(pro_rom2_ & 7) * kProRomPage;
      blocks_[1] = kInRom | (offset % rom_.size());
    }
    top_ = as_orion || (pro_pager_ & kProCommonTop) != 0 ? 0 : page;
  }

  // Where an address is in the RAM; or in the ROMs, with kInRom; or nowhere.
  [[nodiscard]] std::size_t place_of(std::uint16_t address) const {
    if (address >= kCommonBase) {
      return address < kDeviceBase || !devices_at_top() ? in_ram(top_ + address) : place_of_monitor(address);
    }
    const std::size_t place = blocks_[address / kBlockSize] + address % kBlockSize;
    return (place & kInRom) != 0 ? place : in_ram(place);
  }
  [[nodiscard]] std::size_t in_ram(std::size_t offset) const { return offset < ram_.size() ? offset : kNowhere; }
  // The Orion-Pro has no monitor ROM: its BIOS leaves one in the RAM there.
  [[nodiscard]] std::size_t place_of_monitor(std::uint16_t address) const {
    if (address < kRomBase) {
      return kNowhere;
    }
    return pro_ ? in_ram(address) : kInRom | static_cast<std::size_t>(address - kRomBase);
  }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    const std::size_t place = place_of(address);
    if (place == kNowhere) {
      return 0xFF;
    }
    return (place & kInRom) != 0 ? rom_[place & ~kInRom] : ram_[place];
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    const std::size_t place = place_of(address);
    if (place != kNowhere && (place & kInRom) == 0) {
      ram_[place] = value;
    }
  }

  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) {
    if (starting_) [[unlikely]] {
      // after a reset the ROM answers at every address, until the CPU has jumped to where it belongs
      if (address < kCommonBase) {
        return rom_[address % kMonitorSize];
      }
      starting_ = false;
    }
    if (address >= kDeviceBase && address < kRomBase && devices_at_top()) {
      return read_device(address);
    }
    return peek(address);
  }
  [[nodiscard]] std::uint8_t read_data(std::uint16_t address) {
    if (is_ram(address)) {
      debug_.ram_access(address, false);
    }
    return read_memory(address);
  }
  [[nodiscard]] bool is_ram(std::uint16_t address) const {
    const std::size_t place = place_of(address);
    return place != kNowhere && (place & kInRom) == 0;
  }

  void write_data(std::uint16_t address, std::uint8_t value) {
    tape_skip_.wrote(address, value);
    if (address >= kDeviceBase && devices_at_top()) {
      debug_.port_write(address, value);
      write_device(address, value);
      return;
    }
    const std::size_t place = place_of(address);
    if (place == kNowhere || (place & kInRom) != 0) {
      return;
    }
    debug_.ram_access(address, true);
    if (place < 2 * kPageSize) {
      draw_until(frame_cycle_); // the picture's two halves are in the first two pages
    }
    ram_[place] = value;
  }

  // ---- the devices at &F400 ----
  [[nodiscard]] std::uint8_t read_device(std::uint16_t address) {
    switch ((address >> 8) & 3) {
    case 0:
      return static_cast<std::uint8_t>(keyboard_port_.read(address & 3));
    case 1:
      return static_cast<std::uint8_t>(rom_disk_port_.read(address & 3));
    case 2:
      return user_port_[address & 3];
    default:
      return read_disk(address & 0xFF);
    }
  }

  void write_device(std::uint16_t address, std::uint8_t value) {
    switch (address >> 8) {
    case 0xF4:
      write_keyboard_port(address & 3, value);
      break;
    case 0xF5:
      rom_disk_port_.write(address & 3, value);
      break;
    case 0xF6:
      write_user_port(address & 3, value);
      break;
    case 0xF7:
      write_disk(address & 0xFF, value);
      break;
    default:
      write_latch(address >> 8, value);
      break;
    }
  }

  // The latches behind the ROM, which a Z80 also reaches as ports of the same number.
  void write_latch(int number, std::uint8_t value) {
    switch (number) {
    case 0xF8:
      draw_until(frame_cycle_);
      mode_ = value;
      if (pro_) {
        wide_ = (value & kWidePicture) != 0;
      }
      break;
    case 0xF9:
      page_ = value & (ram_.size() > 4 * kPageSize ? 7 : 3);
      map_memory();
      break;
    case 0xFA:
      draw_until(frame_cycle_);
      place_ = value;
      wide_ = Kit::kZ80 && (value & kWidePicture) != 0;
      break;
    case 0xFB:
      if (!pro_) {
        pager_ = value;
        map_memory();
        if ((value & kPagerInterrupt) == 0) {
          interrupt_taken();
        }
      }
      break;
    case 0xFC:
      draw_until(frame_cycle_);
      pseudo_colour_ = value;
      break;
    case 0xFE:
      if constexpr (Kit::kZ80) {
        beeper_.set_level(synth_, sound_time(), (value & 0x10) != 0);
      } else {
        rom_disk_page_ = value & 0x0F;
      }
      break;
    case 0xFF:
      if constexpr (Kit::kZ80) {
        beeper_.set_level(synth_, sound_time(), !beeper_.level());
      }
      break;
    default:
      break;
    }
  }

  // Nothing is plugged into the user's port: its outputs read back, and its inputs read high.
  void write_user_port(int reg, std::uint8_t value) {
    constexpr int kControl = 3;
    if (reg == kControl && (value & 0x80) != 0) {
      user_port_.fill((value & 0x1B) == 0 ? 0x00 : 0xFF);
    } else if (reg != kControl) {
      user_port_[static_cast<std::size_t>(reg)] = value;
    }
  }

  // ---- the disk controller, at &F700 ----
  [[nodiscard]] std::uint8_t read_disk(int reg) {
    if (reg == kAyRegister && ay_fitted_) {
      return static_cast<std::uint8_t>(ay_.read());
    }
    constexpr int kRequests = 0x04;
    disks_.catch_up(clock_);
    auto& controller = disks_.controller();
    switch (reg & ~0x10) {
    case 0:
      return controller.read_status();
    case 1:
      return controller.read_track();
    case 2:
      return controller.read_sector();
    case 3:
      return controller.read_data();
    default:
      break;
    }
    return reg == kRequests ? static_cast<std::uint8_t>((controller.data_request() ? 0 : 0x01) |
                                                        (controller.int_request() ? 0 : 0x80))
                            : 0xFF;
  }

  void write_disk(int reg, std::uint8_t value) {
    if (reg == kAyRegister || reg == kAyData) {
      write_ay(reg == kAyRegister, value);
      return;
    }
    disks_.catch_up(clock_);
    auto& controller = disks_.controller();
    switch (reg) {
    case 0x00:
    case 0x10:
      controller.write_command(value);
      break;
    case 0x01:
    case 0x11:
      controller.write_track(value);
      break;
    case 0x02:
    case 0x12:
      controller.write_sector(value);
      break;
    case 0x03:
    case 0x13:
      controller.write_data(value);
      break;
    case 0x08: // the latch of another controller board, which its software writes too
      disk_drive_ = (value >> 1) & 1;
      disk_side_ = value & 1;
      break;
    case 0x04:
    case 0x14:
    case 0x20:
      disk_drive_ = value & 1;
      disk_side_ = (value & 0x10) != 0 ? 0 : 1;
      break;
    default:
      break;
    }
    disks_.select(disk_drive_, disk_side_, true, true);
  }

  void write_ay(bool selects, std::uint8_t value) {
    if (!ay_fitted_) {
      return;
    }
    ay_.update(synth_, static_cast<int>(sound_time()));
    if (selects) {
      ay_.select_register(value & 0x0F);
    } else {
      ay_.write(value);
    }
  }

  // ---- the Z80's ports ----
  [[nodiscard]] std::uint8_t read_port(std::uint16_t port) {
    if (ay_fitted_ && (port & 0xC0FF) == 0xC0FD) {
      return static_cast<std::uint8_t>(ay_.read());
    }
    return pro_ ? read_pro_port(port & 0xFF) : 0xFF;
  }

  void write_port(std::uint16_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    tape_skip_.wrote(port, value);
    const int number = port & 0xFF;
    if ((port & 0x80FF) == 0x80FD) {
      write_ay((port & 0x4000) != 0, value);
    } else if (number >= 0xF8) {
      write_latch(number, value);
    } else if (pro_) {
      write_pro_port(number, value);
    }
  }

  [[nodiscard]] std::uint8_t read_pro_port(int port) {
    switch (port) {
    case 0x00:
      return kProConfiguration;
    case 0x04:
    case 0x05:
    case 0x06:
      return pro_segments_[static_cast<std::size_t>(port - 0x04)];
    case 0x08:
      return pro_page_;
    case 0x09:
      return pro_rom2_;
    case 0x0A:
      return pro_pager_;
    default:
      break;
    }
    if ((port >= 0x10 && port <= 0x13) || port == kAyRegister) {
      return read_disk(port);
    }
    if ((port & ~3) == 0x18) {
      return static_cast<std::uint8_t>(keyboard_port_.read(port & 3));
    }
    return (port & ~3) == 0x28 ? static_cast<std::uint8_t>(rom_disk_port_.read(port & 3)) : 0xFF;
  }

  void write_pro_port(int port, std::uint8_t value) {
    switch (port) {
    case 0x04:
    case 0x05:
    case 0x06:
      pro_segments_[static_cast<std::size_t>(port - 0x04)] = value;
      break;
    case 0x08:
      pro_page_ = value;
      break;
    case 0x09:
      pro_rom2_ = value;
      break;
    case 0x0A:
      pro_pager_ = value;
      break;
    default:
      if ((port >= 0x10 && port <= 0x14) || port == kAyRegister || port == kAyData) {
        write_disk(port, value);
      } else if ((port & ~3) == 0x18) {
        write_keyboard_port(port & 3, value);
      } else if ((port & ~3) == 0x28) {
        rom_disk_port_.write(port & 3, value);
      }
      return;
    }
    map_memory();
  }

  // ---- the keyboard's PPI ----
  struct KeyboardPort {
    Orion* machine_;
    void ppi_port_a_output(int /*value*/) {}
    void ppi_port_c_output(int /*latch*/, bool /*lower_out*/, bool /*upper_out*/) {}
    [[nodiscard]] int ppi_port_a_input() { return 0xFF; }
    [[nodiscard]] int ppi_port_b_input() { return machine_->read_keyboard(); }
    [[nodiscard]] int ppi_port_c_pins() { return machine_->read_shifts_and_tape(); }
  };
  [[nodiscard]] std::uint8_t columns_driven() const { return static_cast<std::uint8_t>(keyboard_port_.port_a_bus()); }
  [[nodiscard]] int read_keyboard() {
    polled_ = true;
    return keyboard_.port_b(columns_driven());
  }
  [[nodiscard]] int read_shifts_and_tape() {
    if (accelerate_ && cassette_.playing()) {
      if constexpr (Kit::kZ80) {
        RegistersOfZ80<Cpu> registers(cpu_);
        tape_skip_.at_read(registers, cassette_.deck(), clock_);
        registers.put_back(cpu_);
      } else {
        tape_skip_.at_read(cpu_, cassette_.deck(), clock_);
      }
    }
    const bool tape = cassette_.playing() && cassette_.ear();
    return keyboard_.port_c(columns_driven()) | (tape ? kTapeIn : 0) | 0x0F;
  }
  void write_keyboard_port(int reg, std::uint8_t value) {
    keyboard_port_.write(reg, value);
    tape_output_changed();
  }
  void tape_output_changed() {
    const bool high = keyboard_port_.dir_cl_input() || (keyboard_port_.port_c_latch() & kTapeOut) != 0;
    cassette_.output(high);
    tape_sound_.set_level(synth_, sound_time(), high);
  }

  // ---- the ROM disk's PPI: ports B and C give the address, port A has the byte ----
  struct RomDiskPort {
    Orion* machine_;
    void ppi_port_a_output(int /*value*/) {}
    void ppi_port_c_output(int /*latch*/, bool /*lower_out*/, bool /*upper_out*/) {}
    [[nodiscard]] int ppi_port_a_input() { return machine_->read_rom_disk(); }
    [[nodiscard]] int ppi_port_b_input() { return 0xFF; }
    [[nodiscard]] int ppi_port_c_pins() { return 0xFF; }
  };
  [[nodiscard]] int read_rom_disk() const {
    const auto address = static_cast<std::size_t>(rom_disk_port_.port_b_latch() | (rom_disk_port_.port_c_latch() << 8));
    const std::size_t offset = static_cast<std::size_t>(rom_disk_page_) * kPageSize + address;
    return offset < rom_disk_.size() ? rom_disk_[offset] : 0xFF;
  }

  // ---- the picture ----
  // Draws every cell of eight dots that begins before `clock`.
  void draw_until(int clock) {
    const int columns = columns_shown();
    const int end = std::min(clock, kPictureLines * kLineClocks);
    while (next_cell_ * kCellClocks < end) {
      const int line = next_cell_ / kCellsPerLine;
      const int column = next_cell_ % kCellsPerLine;
      if (column >= columns) {
        next_cell_ += kCellsPerLine - column;
        continue;
      }
      if (column == 0) {
        std::fill_n(visible_line(line), kVisibleDots, kBlack);
      }
      draw_cell(line, column);
      ++next_cell_;
    }
  }
  [[nodiscard]] int columns_shown() const { return !wide_ ? 48 : pro_ ? 64 : 60; }
  [[nodiscard]] std::uint32_t* visible_line(int line) {
    return framebuffer_.data() + static_cast<std::ptrdiff_t>(line + kTopBorder) * kVisibleDots;
  }

  void draw_cell(int line, int column) {
    // The border left of 384 dots; a wider picture begins earlier.
    constexpr int kLeftBorder = 76;
    constexpr int kWideLeftBorder = 20;
    constexpr int kProLeftBorder = 4;
    const int left = !wide_ ? kLeftBorder : pro_ ? kProLeftBorder : kWideLeftBorder;
    const int screen = 3 - ((place_ & 3) | (pro_ && (mode_ & 0x10) != 0 ? 1 : 0));
    const std::size_t address =
        static_cast<std::size_t>(screen) * kSegmentSize + static_cast<std::size_t>(column * kPictureLines + line);
    const std::uint8_t dots = ram_[address];
    std::uint32_t* out = visible_line(line) + left + static_cast<std::ptrdiff_t>(column) * 8;
    const int mode = mode_ & (pro_ ? kProModeBits : kModeBits);
    if (pro_ && (mode & 0x10) != 0) {
      draw_planes(address, (mode & 0x04) != 0, out);
      return;
    }
    std::uint8_t second = ram_[kPageSize + address];
    if (mode == 14 || mode == 15) {
      second = pseudo_colour_;
    }
    if ((mode & 6) == 4) {
      const auto& colours = kFourColours[static_cast<std::size_t>(mode & 1)];
      for (int dot = 0; dot < 8; ++dot) {
        const int bit = 7 - dot;
        out[dot] = kColours[colours[static_cast<std::size_t>((((dots >> bit) & 1) << 1) | ((second >> bit) & 1))]];
      }
      return;
    }
    std::uint8_t ink = 0;
    std::uint8_t paper = 0;
    if ((mode & 6) == 6) {
      ink = second & 0x0F;
      paper = second >> 4;
    } else if ((mode & 6) == 0) {
      ink = (mode & 1) != 0 ? kYellow : kGreen;
      paper = (mode & 1) != 0 ? kCyan : 0;
    } // else the picture is off
    for (int dot = 0; dot < 8; ++dot) {
      out[dot] = kColours[((dots << dot) & 0x80) != 0 ? ink : paper];
    }
  }
  // The Orion-Pro's bit planes: red, green and blue, and brightness as a fourth.
  void draw_planes(std::size_t address, bool bright, std::uint32_t* out) const {
    const std::uint8_t red = ram_[address];
    const std::uint8_t green = ram_[address + kSegmentSize];
    const std::uint8_t blue = ram_[kPageSize + address];
    const std::uint8_t light = bright ? ram_[kPageSize + address + kSegmentSize] : 0;
    for (int dot = 0; dot < 8; ++dot) {
      const int bit = 7 - dot;
      out[dot] = kColours[static_cast<std::size_t>((((light >> bit) & 1) << 3) | (((red >> bit) & 1) << 2) |
                                                   (((green >> bit) & 1) << 1) | ((blue >> bit) & 1))];
    }
  }

  // ---- a program put straight into memory ----
  void set_program(std::span<const std::uint8_t> image, bool restored) {
    if (image.empty()) {
      program_.reset();
      program_wait_ = 0;
      return;
    }
    program_ = read_program(image);
    if (!restored) {
      program_wait_ = static_cast<int>(std::max<std::int64_t>(1, kProgramWaitFrames - clock_ / kFrameClocks));
    }
  }

  // As ORDOS starts a program: in the first page, at its own address.
  void load_program() {
    if (!program_) {
      return;
    }
    page_ = 0;
    map_memory();
    for (std::size_t index = 0; index < program_->data.size(); ++index) {
      poke(static_cast<std::uint16_t>(program_->load + index), program_->data[index]);
    }
    starting_ = false;
    if constexpr (Kit::kZ80) {
      const std::uint16_t stack = cpu_.reg16(Cpu::SPl, Cpu::SPh);
      cpu_.ResetLine();
      cpu_.DiscardResetSequence();
      cpu_.set_reg16(Cpu::SPl, Cpu::SPh, stack);
      cpu_.set_reg16(Cpu::PCl, Cpu::PCh, program_->load);
    } else {
      cpu_.PC = program_->load;
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override {
    return {roms_.keyboard == KeyboardKind::Rk ? "orion" : "ms7007"};
  }

  const std::string model_;
  const bool pro_;
  const RomSet& roms_;
  const int cycle_; // clocks in one of the CPU's
  typename Kit::template Link<Orion> link_;
  Cpu cpu_;
  KeyboardPort keyboard_wiring_{this};
  RomDiskPort rom_disk_wiring_{this};
  devices::Ppi8255<KeyboardPort> keyboard_port_;
  devices::Ppi8255<RomDiskPort> rom_disk_port_;
  orion128::Keyboard keyboard_;
  Cassette cassette_;
  ImageSlot rom_disk_slot_;
  DiskStation disks_;
  TapeAndDiskLight light_;
  ImageSlot program_slot_;
  SlotBay bay_;
  devices::OneBitBeeper beeper_{"beeper"};
  devices::OneBitBeeper tape_sound_{"tape_out"};
  devices::Ay3891x ay_;

  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> rom_disk_;
  std::vector<std::uint32_t> framebuffer_ =
      std::vector<std::uint32_t>(static_cast<std::size_t>(kVisibleDots) * kVisibleLines, kBlack);
  int next_cell_ = 0; // the next cell to draw, counting every cell of the frame

  bool accelerate_ = true;
  bool ay_fitted_ = false;
  bool starting_ = true;       // since the reset, the ROM has answered at every address
  bool interrupt_due_ = false; // the frame's interrupt is still to come
  std::uint8_t mode_ = 0;
  std::uint8_t place_ = 0; // which 16K the picture is in, and the wide picture's switch
  bool wide_ = false;
  std::uint8_t page_ = 0;
  std::uint8_t pager_ = 0; // the Z80 Card's
  std::uint8_t rom_disk_page_ = 0;
  std::array<std::size_t, kBlocks> blocks_{};
  std::size_t top_ = 0; // the page that &F000 and up are in
  std::array<std::uint8_t, 4> user_port_{};
  int disk_drive_ = 0;
  int disk_side_ = 0;

  // the Orion-Pro
  std::uint8_t pro_pager_ = 0;
  std::uint8_t pro_page_ = 0;
  std::uint8_t pro_rom2_ = 0;
  std::array<std::uint8_t, 3> pro_segments_{};
  std::uint8_t pseudo_colour_ = 0;

  std::optional<Program> program_;
  int program_wait_ = 0; // frames until it goes into memory

  I8080TapeSkip tape_skip_;
  typename Kit::template Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
};

class Orion128Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"orion128",
                                "",
                                "Orion-128",
                                "Orion-128",
                                "Vitrine contributors",
                                "The Orion-128, a Soviet home-built computer from the magazine Radio: an 8080 with a "
                                "384x256 bitmap in sixteen colours and a ROM disk; its Z80 card and the Orion-Pro.",
                                "USSR",
                                1990};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Soviet KR580VM80A (an Intel 8080), 2.5 MHz", "discrete logic, 384x256 bitmap",
         "beeper and General Instrument AY-3-8910", "256K", "ROM disk, cassette, floppy disk (WD1793)"},
        {"z80-card-2", "Zilog Z80, 3.5 MHz", "", "", "512K", ""},
        {"orion-pro", "Zilog Z80, 5 MHz", "discrete logic, bitmaps up to 512x256", "", "512K", ""},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model",
                      "The magazine's machine, the same with a Z80 on a card in the 8080's place, or its successor.",
                      kPlainModel,
                      {{kPlainModel, "Orion-128"}, {kCardModel, "Orion-128 Z80 Card II"}, {kProModel, "Orion-Pro"}});
      std::vector<SettingOption> options;
      for (const RomSet& set : rom_sets()) {
        options.push_back({set.id, set.label});
      }
      schema.add_enum("monitor", "ROM",
                      "The ROM, and with it the keyboard. A ROM for another model gives the model's first one.", "2",
                      std::move(options));
      schema.add_enum("memory", "RAM", "More RAM is more RAM disks for ORDOS.", "256",
                      {{"128", "128K"}, {"256", "256K"}, {"512", "512K"}});
      schema.add_enum("speed", "Z80 speed", "The Z80's clock. The 8080 always runs at 2.5 MHz.", "3.5",
                      {{"2.5", "2.5 MHz"}, {"3.5", "3.5 MHz"}, {"5", "5 MHz"}});
      schema.add_bool("ay", "AY sound chip", "The AY-3-8910 that many builders added.", true);
      schema.add_bool(
          "accelerate", "Accelerate cassette loading",
          "The loaders' waiting loops are cut short while a tape plays; the memory loaded is identical. Off, "
          "a tape loads in real time.",
          true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The speaker.", 50, 0, 100);
      schema.add_int("ay_volume", "AY volume", "The AY sound chip.", 75, 0, 100);
      schema.add_int("tape_volume", "Tape output volume", "The signal sent to the cassette recorder.", 0, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const RomSet& set : rom_sets()) {
        int number = 1;
        for (const RomPart& part : set.parts) {
          std::string label = std::string("Orion-128: ") + set.label;
          if (set.parts.size() > 1) {
            label += ", ROM " + std::to_string(number);
          }
          list.push_back({part.firmware, label, list.empty(), {{part.sha1, part.size, label}}});
          ++number;
        }
      }
      return list;
    }();
    return kFirmware;
  }

  std::vector<std::string> per_model_sync_keys() const override { return {"monitor", "memory", "speed"}; }
  std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    return {{"monitor", std::string(rom_set(std::string(model), {}).id)},
            {"memory", std::string(model == kPlainModel ? "256" : "512")},
            {"speed", std::string(model == kProModel ? "5" : "3.5")}};
  }

  std::map<std::string, std::string> default_bindings() const override { return orion128::Keyboard::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    if (params.sync_settings.get_string("model") == kPlainModel) {
      return std::make_unique<Orion<Kit8080>>(params);
    }
    return std::make_unique<Orion<KitZ80>>(params);
  }
};

} // namespace

const emu::CoreFactory& orion128_factory() {
  static const Orion128Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
