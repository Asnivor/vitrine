// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Specialist (Специалист), designed by A. F. Volkov in 1985 and published in the magazine Modelist-Konstruktor in
// 1987: an 8080 (KR580VM80A) at 2 MHz with 48K of RAM and a 384x256 bitmap that a program draws itself, down to the
// letters. Its keyboard and cassette are on one PPI; a second PPI is the user's port. Many builders added colour, and
// the Specialist MX of 1991 rebuilt it with paged memory, a timer and disks.
//
//   the Specialist                          the Specialist MX, page 0 (RAM)
//   &0000  RAM, 36K                         &0000  RAM, 36K
//   &9000  the picture, 12K                 &9000  the picture, 12K, and its colours behind it
//   &C000  ROM, up to 12K                   &C000  RAM
//   &F000  the user's PPI                   &FFE0  the PPIs, the disk controller, the timer and the page registers
//   &F800  the keyboard's PPI
//
// The memory maps, colours and disk wiring are described by MAME's Specialist driver (BSD-3-Clause, Miodrag
// Milanovic) and by Emu80 (GPL-3.0-or-later, Viktor Pykhonin). See docs/specialist.md.

#include "cores/specialist/specialist.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/disk_station.h"
#include "cores/shared/i8080_debug.h"
#include "cores/shared/i8080_tape_skip.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/specialist/keyboard.h"
#include "devices/cpu/i8080/i8080.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>
#include <cctype>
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
using specialist::KeyboardKind;

// The picture: an 8 MHz dot clock, 512 dots a line (64 us) and 312 lines.
constexpr int kClockHz = 2'000'000;
constexpr int kDotsPerCycle = 4;
constexpr int kLineCycles = 128;
constexpr int kLines = 312;
constexpr int kFrameCycles = kLineCycles * kLines;
constexpr int kColumns = 48;
constexpr int kPictureLines = 256;
constexpr int kCellCycles = 8 / kDotsPerCycle;
// What a television shows of it: 52 us of the line and 288 lines.
constexpr int kVisibleDots = 417;
constexpr int kVisibleLines = 288;
constexpr int kLeftBorder = 21;
constexpr int kTopBorder = 10;
constexpr int kVirtualWidth = 384; // 417 dots at 8 MHz are this many square pixels of a 7.375 MHz PAL line

constexpr std::uint16_t kPictureBase = 0x9000;
constexpr std::uint16_t kRomBase = 0xC000;
constexpr std::uint16_t kUserPpiBase = 0xF000;
constexpr std::uint16_t kKeyboardPpiBase = 0xF800;
constexpr std::size_t kPictureSize = kRomBase - kPictureBase;
constexpr std::size_t kRomSize = kUserPpiBase - kRomBase;

// The Specialist MX: its ROM and RAM pages end where the system RAM and the devices, common to all pages, begin.
constexpr std::uint16_t kMxSystemRam = 0xFFC0;
constexpr std::uint16_t kMxDevices = 0xFFE0;
constexpr std::size_t kMxRomSize = 0xC000;
constexpr std::size_t kMxPageSize = 0x10000;
constexpr std::int64_t kKilobyte = 1024;

// The keyboard PPI's lines.
constexpr std::uint8_t kTapeIn = 0x01;
constexpr std::uint8_t kShiftUp = 0x02;
constexpr int kKeyboardRowShift = 2;
constexpr std::uint8_t kBeeper = 0x20;
constexpr std::uint8_t kTapeOut = 0x80;

constexpr std::uint32_t rgb(std::uint32_t value) { return 0xFF000000u | value; }
constexpr std::uint32_t kBlack = rgb(0x000000);
constexpr std::uint32_t kWhite = rgb(0xFFFFFF);
// The colour boards: the inks of the port's bits, which switch a gun off when high.
constexpr std::array<std::uint32_t, 4> kFourColours = {kWhite, rgb(0xFF0000), rgb(0x00FF00), rgb(0x0000FF)};
constexpr std::array<std::uint32_t, 8> kEightColours = {kWhite,        rgb(0xFFFF00), rgb(0xFF00FF), rgb(0xFF0000),
                                                        rgb(0x00FFFF), rgb(0x00FF00), rgb(0x0000FF), kBlack};
constexpr std::array<std::uint32_t, 16> kSixteenColours = {rgb(0x000000), rgb(0x0000AA), rgb(0x00AA00), rgb(0x00AAAA),
                                                           rgb(0xAA0000), rgb(0xAA00AA), rgb(0xAA5500), rgb(0xAAAAAA),
                                                           rgb(0x555555), rgb(0x5555FF), rgb(0x55FF55), rgb(0x55FFFF),
                                                           rgb(0xFF5555), rgb(0xFF55FF), rgb(0xFFFF55), rgb(0xFFFFFF)};

// The monitors' delays between a bit's edges are under a millisecond.
constexpr std::int64_t kLoaderWindow = kClockHz / 50;

// A program put straight into memory waits until the monitor has drawn its first screen.
constexpr int kProgramWaitFrames = 50;

enum class Colours { None, Four, Eight };

struct RomPart {
  const char* firmware;
  std::size_t size;
  const char* sha1;
};
struct RomSet {
  const char* id;    // the setting's value
  const char* model; // the model it is for
  const char* label;
  std::vector<RomPart> parts; // from the ROM's start
};
const std::vector<RomSet>& rom_sets() {
  static const std::vector<RomSet> kSets = {
      {"2",
       "specialist",
       "Monitor 2 (1987)",
       {{"specialist.monitor2_1", 2048, "66ba2ef9eac14a5c0df510224ea25fd5745399cd"},
        {"specialist.monitor2_2", 2048, "1c322591b4e5c8b01b81362c6801aa6fd9fc1492"},
        {"specialist.monitor2_3", 2048, "1585f354719c25e1f59c7cb8b3a3f5d309a7e8fb"}}},
      {"2-colour",
       "specialist",
       "Monitor 2 for the colour board",
       {{"specialist.monitor2_1c", 2048, "0c912a25220de8c5135e16c443e4796e6bb6f805"},
        {"specialist.monitor2_2", 2048, "1c322591b4e5c8b01b81362c6801aa6fd9fc1492"},
        {"specialist.monitor2_3", 2048, "1585f354719c25e1f59c7cb8b3a3f5d309a7e8fb"}}},
      {"2-romdisk",
       "specialist",
       "Monitor 2 with the ROM disk's loader",
       {{"specialist.monitor2_1", 2048, "66ba2ef9eac14a5c0df510224ea25fd5745399cd"},
        {"specialist.monitor2_2r", 2048, "232341755ae794f8aab4f6181c8d499a66016af2"},
        {"specialist.monitor2_3", 2048, "1585f354719c25e1f59c7cb8b3a3f5d309a7e8fb"}}},
      {"1",
       "specialist",
       "Monitor 1 (1985)",
       {{"specialist.monitor1", 4096, "345cd1410fbca8f75421d12d1419f27f81cd35d6"}}},
      {"1-basic",
       "specialist",
       "Monitor 1 and BASIC",
       {{"specialist.pzu1", 2048, "6c6a29d4340b0b1230c708f9c04ff2ed1c012a76"},
        {"specialist.pzu2", 2048, "872ae5a7c3496d4404cdd577caa2236424016c66"},
        {"specialist.pzu3", 2048, "8101fe924386f38c10ef929e6dea5a83fcf34600"},
        {"specialist.pzu4", 2048, "3a27b5dbc6561ea7af5fb30513dc83ec64f1d94c"},
        {"specialist.pzu5", 2048, "3a0818cb8f36c2c5a9b9916669538ad1702a7710"}}},
      {"m",
       "specialist-m",
       "Specialist M",
       {{"specialist.m1", 2048, "dbe212dcd377cb8cd16000516cd4b3b760ce779e"},
        {"specialist.m2", 2048, "9d139eaa6ca6b241fa9fac94ede72abb56d83674"},
        {"specialist.m3", 2048, "b43811d058d818f8c1cee59b405b515f96958656"},
        {"specialist.m4", 2048, "bd1174c384b04a40dfcaa35aa373c5070304f37b"}}},
      {"lik", "lik", "Lik, first version", {{"specialist.lik", 12288, "f90b009ec9d3303bbda228714dd24de057e744b6"}}},
      {"lik2", "lik", "Lik, second version", {{"specialist.lik2", 12288, "a85b4fc33b1ea96a1b8fe0c791f1aab8e967bb44"}}},
      {"ramfos",
       "specialist-mx",
       "Specialist MX: RAMFOS",
       {{"specialist.ramfos", 0xB800, "c79888449f8a605267ec3e10dcc8e6e6f43b3a95"}}},
      {"bios440",
       "specialist-mx",
       "Specialist MX: BIOS 4.40 and NC",
       {{"specialist.bios440", 0x3000, "20e5e53eb45729a24c1c7c63e114dbd14e3c4184"}}},
      {"nc",
       "specialist-mx",
       "Specialist MX: BIOS 4.40 and NC, 64K image",
       {{"specialist.nc", 0x10000, "d7daa7fe14cd8e0c6f87fd6453ec3e94ea2c259f"}}},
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
    throw std::runtime_error("Specialist: no such model: " + model);
  }
  return *first;
}

// A tape file (.rks): the bytes a program's recording has after its sync byte: the first address, the last, the
// bytes between and a checksum.
struct Program {
  std::uint16_t load = 0;
  std::vector<std::uint8_t> data;
};

Program read_rks(std::span<const std::uint8_t> image) {
  constexpr std::size_t kHeader = 4;
  constexpr std::uint8_t kSync = 0xE6;
  if (!image.empty() && image[0] == kSync) {
    image = image.subspan(1);
  }
  if (image.size() <= kHeader) {
    throw std::runtime_error("Not a Specialist tape file: it is too short");
  }
  Program program;
  program.load = static_cast<std::uint16_t>(image[0] | (image[1] << 8));
  const int end = image[2] | (image[3] << 8);
  const int length = end - program.load + 1;
  if (length <= 0 || static_cast<std::size_t>(length) > image.size() - kHeader) {
    throw std::runtime_error("Not a Specialist tape file: its addresses don't fit its length");
  }
  program.data.assign(image.begin() + kHeader, image.begin() + kHeader + length);
  return program;
}

std::vector<devices::TapeBlock> read_tape(std::span<const std::uint8_t> image, std::string_view name) {
  try {
    static_cast<void>(read_rks(image));
  } catch (const std::runtime_error& error) {
    throw devices::TapeFormatError(error.what());
  }
  auto blocks = devices::read_rk_cas(image, devices::RkFormat::Rk20);
  for (auto& block : blocks) {
    block.add_info(devices::TapeInfo::Title, std::string(name));
  }
  return blocks;
}

class Specialist;

struct Link {
  Specialist* machine_;
  std::uint8_t fetch(std::uint16_t address);
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t input(std::uint8_t port);
  void output(std::uint8_t port, std::uint8_t value);
  void instruction_start(std::uint16_t pc, bool interrupt);
};
using Cpu = devices::I8080<Link>;

class Specialist final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;
  friend class devices::Ppi8255<Specialist>;

public:
  explicit Specialist(const CoreCreateParams& params)
      : MachineBase("Specialist", kClockHz, kFrameCycles), model_(params.sync_settings.get_string("model")),
        mx_(model_ == "specialist-mx"), link_{this}, cpu_(link_), ppi_(*this),
        keyboard_(controller_, mx_ && params.sync_settings.get_string("keyboard") != "original"
                                   ? KeyboardKind::Mx
                                   : KeyboardKind::Original),
        cassette_({"rks", "rk"}, read_tape, clock_, kClockHz),
        program_slot_(
            {"program", "Program (straight into memory)", {"rks", "rk"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) { static_cast<void>(read_rks(image)); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              set_program(image, restored);
            }),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    load_rom(params, rom_set(model_, sync.get_string("monitor")));
    const std::string colours = sync.get_string("colour");
    colours_ = colours == "4" ? Colours::Four : colours == "8" ? Colours::Eight : Colours::None;
    accelerate_ = sync.get_bool("accelerate");
    ram_.resize(mx_ ? kMxPageSize : kRomBase);
    if (mx_) {
      ram_disk_.resize(static_cast<std::size_t>(std::stoi(sync.get_string("ram_disk")) * kKilobyte));
      disks_ = std::make_unique<DiskStation>(devices::DiskGeometry{80, 2, 5, 1024, 1, 44},
                                             std::vector<std::string>{"odi"}, kClockHz);
      light_ = std::make_unique<TapeAndDiskLight>(cassette_, *disks_);
    }

    cassette_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));
    if (disks_) {
      disks_->attach(bay_);
    } else {
      bay_.attach(program_slot_);
    }

    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    rom_domain_.rebind(std::span<std::uint8_t>(rom_));
    ram_disk_domain_.rebind(std::span<std::uint8_t>(ram_disk_));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
    add_domain(colour_domain_);
    if (mx_) {
      add_domain(ram_disk_domain_);
    }
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    if (disks_) {
      offer<DriveLight>(*light_);
      offer<DriveActivity>(*disks_);
      offer<DiskInfo>(*disks_);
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
    if (program_wait_ > 0 && --program_wait_ == 0) {
      load_program();
    }
    next_cell_ = 0;
    while (frame_cycle_ < kFrameCycles) {
      const int cycles = reset_held_ ? kCellCycles : static_cast<int>(cpu_.step());
      advance_clock(cycles + waited_);
      waited_ = 0;
      if (mx_) {
        run_timer();
      }
    }
    draw_until(kFrameCycles);
    if (disks_) {
      disks_->catch_up(clock_);
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {framebuffer_.data(), kVisibleDots, kVisibleLines, kVisibleDots, kVirtualWidth, kVisibleLines, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    beeper_.set_volume(static_cast<int>(settings.get_int("volume")));
    for (auto& voice : voices_) {
      voice.set_volume(static_cast<int>(settings.get_int("volume")) / 2);
    }
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("specialist", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("ram_disk", std::span(ram_disk_));
      archive.sync_array("colours", std::span(colour_ram_));
      archive.sync("starting", starting_);
      archive.sync("colour", colour_);
      archive.sync("page", page_);
      archive.sync("ram_disk_bank", ram_disk_bank_);
      archive.sync("disk_side", disk_side_);
      archive.sync("disk_drive", disk_drive_);
      archive.sync("timer_at", timer_at_);
      archive.sync_array("user_port", std::span(user_port_));
      archive.sync("program_wait", program_wait_);
      cpu_.sync_state(archive);
      ppi_.sync_state(archive);
      timer_.sync_state(archive);
      beeper_.sync_state(archive);
      tape_sound_.sync_state(archive);
      for (auto& voice : voices_) {
        voice.sync_state(archive);
      }
      cassette_.sync_state(archive);
      tape_skip_.sync_state(archive);
      program_slot_.sync_state(archive);
      if (disks_) {
        disks_->sync_state(archive);
      }
    });
  }

private:
  enum MxPage { kRamPage, kRamDiskPage, kRomPage };

  void load_rom(const CoreCreateParams& params, const RomSet& set) {
    rom_.assign(mx_ ? kMxRomSize : kRomSize, 0xFF);
    std::size_t at = 0;
    for (const RomPart& part : set.parts) {
      const auto data = params.firmware ? params.firmware(part.firmware) : std::nullopt;
      if (!data || data->size() != part.size) {
        throw std::runtime_error(std::string("The Specialist needs its firmware (") + part.firmware +
                                 "): see the firmware manager.");
      }
      const std::size_t size = std::min(data->size(), rom_.size() - at);
      std::copy_n(data->begin(), size, rom_.begin() + static_cast<std::ptrdiff_t>(at));
      at += size;
    }
  }

  // ---- power and reset ----
  void power_on() override {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    std::fill(ram_disk_.begin(), ram_disk_.end(), std::uint8_t{0});
    std::fill(colour_ram_.begin(), colour_ram_.end(), std::uint8_t{0});
    program_wait_ = program_ ? kProgramWaitFrames : 0;
    reset_line();
  }

  void reset_line() override {
    starting_ = !mx_;
    ppi_.reset();
    user_port_.fill(0xFF);
    timer_.reset();
    for (int channel = 0; channel < 3; ++channel) {
      timer_.gate(channel, true);
    }
    page_ = kRomPage;
    ram_disk_bank_ = 0;
    colour_ = mx_ ? 0xF0 : 0;
    disk_side_ = 0;
    disk_drive_ = 0;
    if (disks_) {
      disks_->reset(clock_);
      disks_->select(0, 0, true, true);
    }
    cpu_.reset();
    port_changed();
  }

  // ---- memory ----
  [[nodiscard]] static bool picture_at(std::uint16_t address) { return address >= kPictureBase && address < kRomBase; }
  // The CPU's address is one of the plain machine's RAM cells, or of the MX's page 0.
  [[nodiscard]] bool main_ram_at(std::uint16_t address) const {
    return mx_ ? address >= kMxSystemRam ? address < kMxDevices
                                         : page_ == kRamPage || (page_ == kRomPage && address >= kRomBase)
               : address < kRomBase;
  }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (mx_) {
      return peek_mx(address);
    }
    if (address < kRomBase) {
      return ram_[address];
    }
    return address < kUserPpiBase ? rom_[address - kRomBase] : 0xFF;
  }
  [[nodiscard]] std::uint8_t peek_mx(std::uint16_t address) const {
    if (address >= kMxDevices) {
      return 0xFF;
    }
    if (main_ram_at(address)) {
      return ram_[address];
    }
    return page_ == kRamDiskPage ? ram_disk_[ram_disk_address(address)] : rom_[address];
  }
  [[nodiscard]] std::size_t ram_disk_address(std::uint16_t address) const {
    return static_cast<std::size_t>(ram_disk_bank_) * kMxPageSize + address;
  }

  void poke(std::uint16_t address, std::uint8_t value) {
    if (main_ram_at(address)) {
      if (picture_at(address)) {
        colour_ram_[address - kPictureBase] = colour_;
      }
      ram_[address] = value;
    } else if (mx_ && address < kMxSystemRam && page_ == kRamDiskPage) {
      ram_disk_[ram_disk_address(address)] = value;
    }
  }

  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) {
    if (starting_) [[unlikely]] {
      // after a reset the ROM answers at every address, until the CPU has jumped to where it belongs
      if (address < kRomBase) {
        return rom_[address % kRomSize];
      }
      starting_ = false;
    }
    if (mx_) {
      return address >= kMxDevices ? read_device(address) : peek_mx(address);
    }
    if (address >= kKeyboardPpiBase) {
      return static_cast<std::uint8_t>(ppi_.read(address & 3));
    }
    return address >= kUserPpiBase ? user_port_[address & 3] : peek(address);
  }

  void write_memory(std::uint16_t address, std::uint8_t value) {
    if (picture_at(address)) {
      draw_until(frame_cycle_);
    }
    if (mx_ && address >= kMxDevices) {
      write_device(address, value);
    } else if (!mx_ && address >= kKeyboardPpiBase) {
      debug_.port_write(address, value);
      ppi_.write(address & 3, value);
      port_changed();
    } else if (!mx_ && address >= kUserPpiBase) {
      debug_.port_write(address, value);
      write_user_port(address & 3, value);
    } else {
      poke(address, value);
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

  // ---- the Specialist MX's devices, at &FFE0 ----
  [[nodiscard]] std::uint8_t read_device(std::uint16_t address) {
    const int reg = address & 3;
    switch ((address >> 2) & 7) {
    case 0:
      return static_cast<std::uint8_t>(ppi_.read(reg));
    case 1:
      return user_port_[static_cast<std::size_t>(reg)];
    case 2:
      return read_disk(reg);
    case 3:
      run_timer();
      return timer_.read(reg);
    case 4:
      wait_for_disk(reg);
      return 0xFF;
    default:
      return 0xFF;
    }
  }

  void write_device(std::uint16_t address, std::uint8_t value) {
    debug_.port_write(address, value);
    const int reg = address & 3;
    switch ((address >> 2) & 7) {
    case 0:
      ppi_.write(reg, value);
      port_changed();
      break;
    case 1:
      write_user_port(reg, value);
      break;
    case 2:
      write_disk(reg, value);
      break;
    case 3:
      run_timer();
      timer_.write(reg, value);
      break;
    case 4:
      write_disk_latch(reg, value);
      break;
    case 6:
      colour_ = value;
      break;
    case 7:
      // The page is in the address. A larger RAM disk takes its 64K from the byte; the first machines had only the
      // one, and their BIOS leaves whatever it was copying there.
      page_ = std::min(reg, static_cast<int>(kRomPage));
      ram_disk_bank_ = value & (static_cast<int>(ram_disk_.size() / kMxPageSize) - 1);
      break;
    default:
      break;
    }
  }

  [[nodiscard]] std::uint8_t read_disk(int reg) {
    disks_->catch_up(clock_);
    auto& controller = disks_->controller();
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
    disks_->catch_up(clock_);
    auto& controller = disks_->controller();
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
  void write_disk_latch(int reg, std::uint8_t value) {
    disks_->catch_up(clock_);
    if (reg == 2) {
      disk_side_ = value & 1;
    } else if (reg == 3) {
      disk_drive_ = value & 1;
    }
    disks_->select(disk_drive_, disk_side_, true, true);
    wait_for_disk(reg);
  }
  // Register 0 holds the CPU's READY low until the controller wants a byte moved, or is done.
  void wait_for_disk(int reg) {
    constexpr int kStep = 8;
    constexpr int kLongest = kClockHz / 2;
    if (reg != 0) {
      return;
    }
    const auto& controller = disks_->controller();
    while (!controller.data_request() && !controller.int_request() && waited_ < kLongest) {
      waited_ += kStep;
      disks_->catch_up(clock_ + waited_);
    }
  }

  // The timer's three channels count the CPU's clock and are heard together.
  void run_timer() {
    const std::int64_t now = clock_;
    const int cycles = static_cast<int>(now - timer_at_);
    timer_at_ = now;
    if (cycles <= 0) {
      return;
    }
    for (int channel = 0; channel < 3; ++channel) {
      timer_.clock(channel, cycles);
      voices_[static_cast<std::size_t>(channel)].set_level(synth_, sound_time(),
                                                           timer_.output(channel) && beeper_.level());
    }
  }

  // ---- the keyboard's PPI ----
  [[nodiscard]] std::uint8_t port_c_output() const {
    // an input floats high
    return static_cast<std::uint8_t>((ppi_.dir_cu_input() ? 0xF0 : ppi_.port_c_latch() & 0xF0) |
                                     (ppi_.dir_cl_input() ? 0x0F : ppi_.port_c_latch() & 0x0F));
  }
  void port_changed() {
    const std::uint8_t lines = port_c_output();
    if (!mx_) {
      colour_ = lines;
    }
    cassette_.output((lines & kTapeOut) != 0);
    beeper_.set_level(synth_, sound_time(), (lines & kBeeper) != 0);
    tape_sound_.set_level(synth_, sound_time(), (lines & kTapeOut) != 0);
  }

  void ppi_port_a_output(int /*value*/) {}
  void ppi_port_c_output(int /*latch*/, bool /*lower_out*/, bool /*upper_out*/) {}
  [[nodiscard]] std::uint8_t rows_driven() const {
    return ppi_.dir_b_input() ? 0xFF : static_cast<std::uint8_t>(ppi_.port_b_latch() >> kKeyboardRowShift);
  }
  [[nodiscard]] int ppi_port_a_input() {
    polled_ = true;
    return keyboard_.columns(rows_driven()) & 0xFF;
  }
  [[nodiscard]] int ppi_port_c_pins() {
    polled_ = true;
    return 0xF0 | (keyboard_.columns(rows_driven()) >> 8);
  }
  [[nodiscard]] int ppi_port_b_input() {
    polled_ = true;
    if (accelerate_ && cassette_.playing()) {
      tape_skip_.at_read(cpu_, cassette_.deck(), clock_);
    }
    const auto columns = static_cast<std::uint16_t>(ppi_.port_a_bus() | ((port_c_output() & 0x0F) << 8));
    const bool tape = cassette_.playing() && cassette_.ear();
    return (keyboard_.rows(columns) << kKeyboardRowShift) | (keyboard_.shift() ? 0 : kShiftUp) | (tape ? kTapeIn : 0);
  }

  // ---- the picture ----
  // Draws every cell of eight dots that begins before `cycle`.
  void draw_until(int cycle) {
    constexpr int kCellsPerLine = kLineCycles / kCellCycles;
    const int end = std::min(cycle, kPictureLines * kLineCycles);
    while (next_cell_ * kCellCycles < end) {
      const int line = next_cell_ / kCellsPerLine;
      const int column = next_cell_ % kCellsPerLine;
      if (column >= kColumns) {
        next_cell_ += kCellsPerLine - column;
        continue;
      }
      draw_cell(line, column);
      ++next_cell_;
    }
  }

  void draw_cell(int line, int column) {
    const auto address = static_cast<std::size_t>(column * kPictureLines + line);
    const std::uint8_t dots = ram_[kPictureBase + address];
    const std::uint8_t colour = colour_ram_[address];
    std::uint32_t ink = kWhite;
    std::uint32_t paper = kBlack;
    if (mx_) {
      ink = kSixteenColours[colour >> 4];
      paper = kSixteenColours[colour & 0x0F];
    } else if (colours_ == Colours::Four) {
      ink = kFourColours[colour >> 6];
    } else if (colours_ == Colours::Eight) {
      ink = kEightColours[static_cast<std::size_t>(((colour >> 5) & 6) | ((colour >> 4) & 1))];
    }
    std::uint32_t* out =
        framebuffer_.data() + static_cast<std::ptrdiff_t>(line + kTopBorder) * kVisibleDots + kLeftBorder + column * 8;
    for (int dot = 0; dot < 8; ++dot) {
      out[dot] = ((dots << dot) & 0x80) != 0 ? ink : paper;
    }
  }

  // ---- a program put straight into memory ----
  void set_program(std::span<const std::uint8_t> image, bool restored) {
    if (image.empty()) {
      program_.reset();
      program_wait_ = 0;
      return;
    }
    program_ = read_rks(image);
    if (!restored) {
      program_wait_ = static_cast<int>(std::max<std::int64_t>(1, kProgramWaitFrames - clock_ / kFrameCycles));
    }
  }

  // Memory as the monitor's R would leave it, and the program started as G does.
  void load_program() {
    if (!program_) {
      return;
    }
    for (std::size_t index = 0; index < program_->data.size(); ++index) {
      poke(static_cast<std::uint16_t>(program_->load + index), program_->data[index]);
    }
    starting_ = false;
    cpu_.PC = program_->load;
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"specialist"}; }

  const std::string model_;
  const bool mx_;
  Link link_;
  Cpu cpu_;
  devices::Ppi8255<Specialist> ppi_;
  devices::I8253 timer_;
  specialist::Keyboard keyboard_;
  Cassette cassette_;
  ImageSlot program_slot_;
  std::unique_ptr<DiskStation> disks_;
  std::unique_ptr<TapeAndDiskLight> light_;
  SlotBay bay_;
  devices::OneBitBeeper beeper_{"beeper"};
  devices::OneBitBeeper tape_sound_{"tape_out"};
  std::array<devices::OneBitBeeper, 3> voices_{devices::OneBitBeeper{"timer0"}, devices::OneBitBeeper{"timer1"},
                                               devices::OneBitBeeper{"timer2"}};

  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> ram_disk_;
  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, kPictureSize> colour_ram_{};
  std::array<std::uint32_t, static_cast<std::size_t>(kVisibleDots* kVisibleLines)> framebuffer_ = [] {
    std::array<std::uint32_t, static_cast<std::size_t>(kVisibleDots * kVisibleLines)> black{};
    black.fill(kBlack);
    return black;
  }();
  int next_cell_ = 0; // the next cell to draw, counting every cell of the frame

  Colours colours_ = Colours::None;
  bool accelerate_ = true;
  bool starting_ = true;    // since the reset, the ROM has answered at every address
  std::uint8_t colour_ = 0; // what a write to the picture leaves in the colour memory
  std::array<std::uint8_t, 4> user_port_{};

  // the Specialist MX
  int page_ = kRomPage;
  int ram_disk_bank_ = 0;
  int disk_side_ = 0;
  int disk_drive_ = 0;
  int waited_ = 0; // cycles the disk held the CPU during this instruction
  std::int64_t timer_at_ = 0;

  std::optional<Program> program_;
  int program_wait_ = 0; // frames until it goes into memory

  I8080TapeSkip tape_skip_{kLoaderWindow};
  I8080Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
  ByteSpanDomain colour_domain_{"Colour RAM", std::span(colour_ram_)};
  ByteSpanDomain ram_disk_domain_{"RAM disk", std::span<std::uint8_t>{}};
};

std::uint8_t Link::fetch(std::uint16_t address) { return machine_->read_memory(address); }
std::uint8_t Link::read(std::uint16_t address) {
  if (machine_->main_ram_at(address)) {
    machine_->debug_.ram_access(address, false);
  }
  return machine_->read_memory(address);
}
void Link::write(std::uint16_t address, std::uint8_t value) {
  if (machine_->main_ram_at(address)) {
    machine_->debug_.ram_access(address, true);
  }
  machine_->tape_skip_.wrote(address, value);
  machine_->write_memory(address, value);
}
// The ports see the address bus, on whose two halves the 8080 puts the port's number.
std::uint8_t Link::input(std::uint8_t port) { return machine_->read_memory(static_cast<std::uint16_t>(port * 0x0101)); }
void Link::output(std::uint8_t port, std::uint8_t value) { write(static_cast<std::uint16_t>(port * 0x0101), value); }
void Link::instruction_start(std::uint16_t pc, bool interrupt) {
  if (machine_->accelerate_ && machine_->cassette_.playing()) {
    machine_->tape_skip_.at_instruction(machine_->cpu_, machine_->cassette_.deck(), machine_->clock_, pc,
                                        [this](std::uint16_t at) { return machine_->peek(at); });
  }
  machine_->debug_.instruction(pc, interrupt);
}

class SpecialistFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"specialist",
                                "",
                                "Specialist",
                                "Specialist",
                                "Vitrine contributors",
                                "The Specialist, a Soviet home-built computer from the magazine Modelist-Konstruktor: "
                                "an 8080 with a 384x256 bitmap; and the Lik and the Specialist MX.",
                                "USSR",
                                1985};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Soviet KR580VM80A (an Intel 8080), 2 MHz", "discrete logic, 384x256 bitmap", "beeper", "48K", "cassette"},
        {"specialist-mx", "", "", "beeper and Intel 8253 timer", "64K and a RAM disk",
         "cassette, floppy disk (WD1793)"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model",
                      "The plain machine, its factory-built relative the Lik, or the two later designs.", "specialist",
                      {{"specialist", "Specialist"},
                       {"lik", "Lik"},
                       {"specialist-m", "Specialist M"},
                       {"specialist-mx", "Specialist MX"}});
      std::vector<SettingOption> options;
      for (const RomSet& set : rom_sets()) {
        options.push_back({set.id, set.label});
      }
      schema.add_enum("monitor", "ROM", "The ROM set. A set for another model gives the model's first one.", "2",
                      std::move(options));
      schema.add_enum("colour", "Colour board",
                      "The boards that latch a colour with each byte written to the picture: four inks from two of the "
                      "port's bits, or eight from three. Programs for the plain machine leave them white. The "
                      "Specialist MX always has its own sixteen.",
                      "4", {{"none", "None (white)"}, {"4", "Four colours"}, {"8", "Eight colours"}});
      schema.add_enum(
          "ram_disk", "Specialist MX RAM disk",
          "The memory behind the machine's own 64K. Later software counts it in pages of 64K; the BIOS 4.40 "
          "works only with one.",
          "64", {{"64", "64K"}, {"128", "128K"}, {"256", "256K"}, {"512", "512K"}});
      schema.add_enum("keyboard", "Specialist MX keyboard",
                      "RAMFOS and its programs expect the MX's keyboard; programs for the plain machine, the "
                      "original one.",
                      "mx", {{"mx", "Specialist MX"}, {"original", "Original"}});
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
      schema.add_int("volume", "Sound volume", "The speaker, and the Specialist MX's timer.", 50, 0, 100);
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
          const bool listed =
              std::any_of(list.begin(), list.end(), [&](const auto& entry) { return entry.id == part.firmware; });
          if (!listed) {
            std::string label = std::string("Specialist: ") + set.label;
            if (set.parts.size() > 1) {
              label += ", ROM " + std::to_string(number);
            }
            const bool required = std::string_view(set.id) == "2";
            list.push_back({part.firmware, label, required, {{part.sha1, part.size, label}}});
          }
          ++number;
        }
      }
      return list;
    }();
    return kFirmware;
  }

  std::vector<std::string> per_model_sync_keys() const override { return {"monitor", "colour"}; }
  std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    const bool factory_built = model == "lik"; // and so without a colour board
    return {{"monitor", std::string(rom_set(std::string(model), {}).id)},
            {"colour", std::string(factory_built ? "none" : "4")}};
  }

  std::map<std::string, std::string> default_bindings() const override { return specialist::Keyboard::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Specialist>(params);
  }
};

} // namespace

const emu::CoreFactory& specialist_factory() {
  static const SpecialistFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
