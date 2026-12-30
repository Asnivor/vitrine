// SPDX-License-Identifier: LGPL-2.1-or-later AND GPL-3.0-or-later
// copyright-holders:Michael Zapf
// Derived from: MAME @ db241df3f0
//               src/mame/ti/ti99_8.cpp and src/devices/bus/ti99/internal/998board.cpp (what the TMS9901's pins
//   are, both address maps, the waits, the serial bus's switches)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// Texas Instruments' TI-99/8 (1983), meant to follow the TI-99/4A and dropped with it: only prototypes exist. It has a
// TMS9995 without its on-chip memory, 64K behind a mapper, Extended BASIC II and a Pascal system built in, speech, and
// the Hexbus. It starts with its chips where the 4A has them, for the 4A's modules, and BASIC moves them out of the
// way. See docs/ti998.md.

#include "cores/ti998/ti998.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/ti99/grom.h"
#include "cores/ti99/speech.h"
#include "cores/ti998/keyboard.h"
#include "cores/ti998/mapper.h"
#include "cores/ti998/slots.h"
#include "cores/tutor/tms9995_debug.h"
#include "devices/bus/hexbus/hexbus.h"
#include "devices/bus/hexbus/oso.h"
#include "devices/cpu/tms9900/tms9995.h"
#include "devices/io/tms9901/tms9901.h"
#include "devices/sound/sn76489/sn76489.h"
#include "devices/storage/drives/hx5102/hx5102.h"
#include "devices/video/tms9918/tms9918.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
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
using devices::Tms9918;
using ti99::GromPort;

constexpr int kTwiceDotHz = 10'738'635;         // the crystal
constexpr int kClockHz = (kTwiceDotHz + 1) / 4; // the processor's cycles
constexpr int kDotsPerCycle = 2;                // the video chip's
constexpr int kSoundHz = 3'579'545;             // a third of the crystal
constexpr int kSoundTick = 12;                  // of the processor's cycles: sixteen of the sound chip's
constexpr std::int64_t kTapeHz = 3'000'000;     // the recorder's time, the TI-99/4A's
constexpr int kFrameCycles = 262 * Tms9918::kLineDots / kDotsPerCycle;

constexpr std::size_t kRom0Bytes = 0x2000;
constexpr std::size_t kRom1Bytes = 0x8000;
constexpr std::size_t kPascalBytes = 0x4000;
constexpr std::size_t kSramBytes = 0x800;
constexpr std::size_t kDramBytes = 0x10000;

// The four ports with GROMs.
enum Library : std::size_t { kSystem, kSpeechText, kPascal1, kPascal2, kLibraries };
constexpr std::array<const char*, kLibraries> kLibraryNames{"sys", "tts", "pas1_", "pas2_"};
constexpr std::array<const char*, 3> kSystemSha{"7327095bf4f390476e69d9fd8424e98ea1f2325a",
                                                "19be8a07d674bc7554c2bc9c7a5725d81e888e6e",
                                                "f65e0fcb2c63e230b4a9563c72f91259b94ce955"};
constexpr std::array<const char*, 8> kSpeechTextSha{
    "4b5ef7f1aa43a87e7ae4f02090944be5c39b1f26", "bb95befa2ffba2cc17ac437386e069e8ff621248",
    "17063e33ee8709d0df8030f38bb92c4322d55e1e", "119b6df9211b5399245e017721fc51b88b60879f",
    "dcb044f71d7f8a165b41f39e35a368d8f2d63b67", "dff714da68de352db93fba309db8e5a8ae7cab1a",
    "e927d8b3f8b32aa4fb9f7d080d5262c566a77fc7", "1e6f9f8ec7df4b997a7579be742d0a7d54bc8763"};
constexpr std::array<const char*, 8> kPascal1Sha{
    "cf15912d6dae5a450e0cfd796aa36ea5e521dc56", "d5884bb2af21c8027311478ee506beac6f46203d",
    "03826882ce10fb5a6b3a9ccc85d3d1fe51979d0b", "fdbe163773b8a30fa6b9508e679be6fa4f99bf7a",
    "5ab06aa75ca694b1035ce5ac0bebacc928721388", "44b2cef29c2d5304a0dcfedbdcdf9f21f2201bf9",
    "e29049f0597d5de0bfd5c9c7bfea902abe858010", "75e87123efde885e27dd749e07cb189eb2cc45a8"};
constexpr std::array<const char*, 3> kPascal2Sha{"b89957fbff094b758746391a69dea6907c66b950",
                                                 "4695b7f979f59a01ec16c55e4587c3379482b658",
                                                 "6ffe501981a1112be1af596a489d96e287fc6be5"};

std::span<const char* const> library_roms(std::size_t library) {
  switch (library) {
  case kSystem:
    return kSystemSha;
  case kSpeechText:
    return kSpeechTextSha;
  case kPascal1:
    return kPascal1Sha;
  default:
    return kPascal2Sha;
  }
}
std::string library_rom_id(std::size_t library, std::size_t chip) {
  return std::string("ti998.") + kLibraryNames[library] + std::to_string(chip);
}

class Ti998;

struct Link {
  Ti998* machine_;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  bool cru_read(int bit);
  void cru_write(int bit, bool level);
  void external(int /*opcode*/) {}
};
using Cpu = devices::Tms9995<Link, false>;

class Ti998 final : public MachineBase {
  friend struct Link;

public:
  explicit Ti998(const CoreCreateParams& params)
      : MachineBase("TI-99/8", kClockHz, kFrameCycles), link_{this}, cpu_(link_),
        rom0_(load(params, "ti998.rom0", kRom0Bytes)), rom1_(load(params, "ti998.rom1", kRom1Bytes)),
        pascal_rom_(load(params, "ti998.pascal", kPascalBytes)), video_(Tms9918::Model::Tms9918A),
        speech_(kClockHz, params, "ti998.speech"), keyboard_(controller_, ti998::keyboard_rows()),
        module_([this] { reset_line(); }), tape_(recorder_),
        debug_(
            cpu_, clock_, [this](std::uint16_t address) { return peek(address); },
            [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }),
        ram_domain_("RAM", std::span(dram_)), sram_domain_("Static RAM", std::span(sram_)),
        vram_domain_("VRAM", video_.vram()), rom_domain_("ROM", std::span(rom1_), false) {
    for (std::size_t library = 0; library < kLibraries; ++library) {
      for (std::size_t chip = 0; chip < library_roms(library).size(); ++chip) {
        groms_[library].load(chip, load(params, library_rom_id(library, chip), GromPort::kChipBytes));
      }
    }
    if (params.sync_settings.get_string("disk_drive") == "HX5102") {
      fit_drive(params);
    }
    // TI's ROM reads a byte 15 cycles after its address, sooner than a TMS9918 can always answer in the picture's
    // middle, and the board's wait is 8. How it worked isn't known, so the chip answers at once here.
    video_.set_ideal_timing(true);
    add_controls();
    offer_services();
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    for (std::size_t player = 0; player < joysticks_.size(); ++player) {
      unsigned levels = 0;
      for (std::size_t action = 0; action < kSticks.size(); ++action) {
        levels |= input.pressed(joystick_buttons_[player][action]) ? 1U << action : 0U;
      }
      joysticks_[player] = levels;
    }
    recorder_.buttons(input);
    while (frame_cycle_ < kFrameCycles) {
      video_.run_to(dot_of(clock_));
      interface_.advance(clock_);
      update_interrupt();
      debug_.instruction();
      advance_clock(cpu_.step());
      run_hexbus(clock_);
      if (reset_asked_) {
        reset_line();
      }
    }
    const std::int64_t end = clock_ - frame_cycle_ + kFrameCycles;
    video_.run_to(dot_of(end));
    sound_to(end);
    recorder_.advance(tape_time(clock_));
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    constexpr int kWidth = Tms9918::kVisibleWidth;
    const int height = video_.visible_lines();
    return {video_.pixels(), kWidth, height, kWidth, kWidth * 16 / 7, height * 2};
  }
  [[nodiscard]] Rational refresh_rate() const override {
    return {static_cast<std::uint64_t>(kTwiceDotHz), static_cast<std::uint64_t>(4 * kFrameCycles)};
  }

  void put_settings(const SettingsValues& settings) override {
    sound_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    module_.sync_state(archive);
    archive.section("ti998", 1, [&] {
      archive.sync_array("sram", std::span(sram_));
      archive.sync_array("dram", std::span(dram_));
      archive.sync("sound_tick", sound_tick_);
      archive.sync("video_ready", video_ready_);
      archive.sync_array("grom_ready", std::span(grom_ready_));
      archive.sync("hexbus_rom", hexbus_rom_);
      archive.sync("internal_rom", internal_rom_);
      archive.sync("reset_asked", reset_asked_);
      archive.sync_array("joysticks", std::span(joysticks_));
      cpu_.sync_state(archive);
      mapper_.sync_state(archive);
      interface_.sync_state(archive, "tms9901");
      video_.sync_state(archive);
      sound_.sync_state(archive);
      for (std::size_t library = 0; library < kLibraries; ++library) {
        archive.section(std::string("groms_") + kLibraryNames[library], 1,
                        [&] { groms_[library].sync_state(archive); });
      }
      speech_.sync_state(archive);
      recorder_.sync_state(archive);
      archive.sync("hexbus_cycle", hexbus_cycle_);
      archive.sync("drive_cycles", drive_cycles_);
      hexbus_chip_.sync_state(archive);
      if (drive_) {
        drive_->sync_state(archive);
      }
    });
    for (ti998::DiskSlot& slot : disks_) {
      slot.sync_state(archive);
    }
  }

private:
  static constexpr std::size_t kDriveOnBus = 1;
  static constexpr std::array<const char*, 5> kSticks{"Fire", "Left", "Right", "Down", "Up"};

  static std::vector<std::uint8_t> load(const CoreCreateParams& params, const std::string& id, std::size_t size) {
    auto image = params.firmware ? params.firmware(id) : std::nullopt;
    if (!image || image->size() != size) {
      throw std::runtime_error("The TI-99/8 needs its ROMs (" + id + "): see the firmware manager.");
    }
    return std::move(*image);
  }

  void fit_drive(const CoreCreateParams& params) {
    constexpr std::size_t kDriveRomBytes = devices::Hx5102::kRomBytes / 2;
    std::vector<std::uint8_t> rom = load(params, "ti998.hx5102_1", kDriveRomBytes);
    const std::vector<std::uint8_t> second = load(params, "ti998.hx5102_2", kDriveRomBytes);
    rom.insert(rom.end(), second.begin(), second.end());
    drive_ = std::make_unique<devices::Hx5102>(std::move(rom), hexbus_, kDriveOnBus);
    for (std::size_t number = 0; number < devices::Hx5102::kDrives; ++number) {
      const std::string name = std::to_string(number + 1);
      disks_.emplace_back("disk" + name, "Disk drive " + name, drive_->drive(number));
    }
  }

  void add_controls() {
    for (std::size_t player = 0; player < joystick_buttons_.size(); ++player) {
      for (std::size_t action = 0; action < kSticks.size(); ++action) {
        joystick_buttons_[player][action] =
            controller_.add_button("P" + std::to_string(player + 1) + " " + kSticks[action], "Joysticks");
      }
    }
    bay_.attach(module_);
    recorder_.configure(bay_.attach(tape_), controller_);
    for (ti998::DiskSlot& slot : disks_) {
      bay_.attach(slot);
    }
    add_power_buttons();
  }

  void offer_services() {
    offer<MediaBay>(bay_);
    offer<SaveRam>(module_);
    offer<TapeDeckStatus>(recorder_);
    offer<OnScreenKeyboard>(screen_keyboard_);
    offer_debugger(debug_);
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(sram_domain_);
    add_domain(vram_domain_);
    add_domain(rom_domain_);
  }

  // ---- power and reset ----
  void power_on() override {
    sram_.fill(0);
    dram_.fill(0);
    mapper_.power_on();
    video_.power_on();
    speech_.restart_clock(clock_);
    sound_tick_ = clock_ / kSoundTick;
    hexbus_cycle_ = clock_;
    drive_cycles_ = 0;
    if (drive_) {
      drive_->power_on();
    }
    reset_line();
  }
  void reset_line() override {
    reset_asked_ = false;
    hexbus_rom_ = false;
    internal_rom_ = false;
    interface_.reset(clock_);
    video_.reset();
    sound_.reset(false);
    speech_.reset();
    recorder_.reset();
    hexbus_chip_.reset();
    for (GromPort& port : groms_) {
      port.reset();
    }
    grom_ready_.fill(clock_);
    video_ready_ = clock_;
    if (auto* module = module_.module()) {
      module->bank_ = 0;
    }
    update_interrupt();
    cpu_.reset();
  }

  // ---- time ----
  static std::int64_t dot_of(std::int64_t cycle) { return cycle * kDotsPerCycle; }
  static std::int64_t tape_time(std::int64_t cycle) { return cycle * 4 * kTapeHz / kTwiceDotHz; }
  // Within an instruction.
  [[nodiscard]] std::int64_t now() const { return clock_ + cpu_.elapsed(); }
  void wait_until(std::int64_t cycle) { cpu_.stall(static_cast<int>(std::max<std::int64_t>(cycle - now(), 0))); }

  // The bus's chip at each cycle, and the disk drive's processor beside it.
  void run_hexbus(std::int64_t cycle) {
    for (; hexbus_cycle_ < cycle; ++hexbus_cycle_) {
      hexbus_chip_.tick();
      if (drive_) {
        drive_cycles_ += devices::Hx5102::kClockHz;
        while (drive_cycles_ >= kClockHz) {
          drive_cycles_ -= std::int64_t{kClockHz} * drive_->step();
        }
      }
    }
  }

  void sound_to(std::int64_t cycle) {
    const std::int64_t begun = clock_ - frame_cycle_;
    speech_.run_to(cycle, synth_, begun);
    for (; sound_tick_ * kSoundTick < cycle; ++sound_tick_) {
      const std::int64_t at = std::max<std::int64_t>(sound_tick_ * kSoundTick - begun, 0);
      sound_.tick(false, 0, synth_, static_cast<std::uint32_t>(at));
    }
  }

  // ---- the TMS9901's pins ----
  enum Port { kColumn = 0, kCompatible = 4, kNoLibraries = 5, kMotor = 6, kTapeOut = 9 };
  enum Input {
    kExternal = 1,
    kVideo = 2,
    kFirstRow = 6,
    kLastRow = 10,
    kTapeIn = 11,
    kTapePort = 27
  }; // the tape is at both

  void update_interrupt() {
    interface_.set_interrupt_pin(kExternal, !(mapper_.interrupt() || hexbus_chip_.interrupt()));
    interface_.set_interrupt_pin(kVideo, !video_.interrupt());
    cpu_.set_interrupt1(interface_.interrupt());
  }
  [[nodiscard]] bool compatible() const { return interface_.port(kCompatible, true); }
  [[nodiscard]] bool libraries_on() const { return !interface_.port(kNoLibraries, true); }

  void set_row_pins() {
    constexpr std::size_t kFirstStick = 14;
    constexpr std::array<int, 5> kStickOrder{0, 4, 1, 2, 3}; // Fire, Up, Left, Right, Down
    std::size_t column = 0;
    for (int line = 0; line < 4; ++line) {
      column |= interface_.port(kColumn + line, true) ? std::size_t{1} << line : 0;
    }
    for (int row = 0; row <= kLastRow - kFirstRow; ++row) {
      const bool down = column >= kFirstStick
                            ? (joysticks_[column - kFirstStick] >> kStickOrder[static_cast<std::size_t>(row)] & 1) != 0
                            : (keyboard_.line(column) >> row & 1) != 0;
      interface_.set_interrupt_pin(kFirstRow + row, !down);
    }
  }

  // ---- memory ----
  // Where an address of the processor's leads: to a chip on the board, or through the mapper.
  enum class Target {
    kMapped,
    kStaticRam,
    kMapperPort,
    kRom0,
    kSound,
    kVideo,
    kSpeech,
    kGroms, // the libraries follow in their order
  };
  struct Place {
    Target target = Target::kMapped;
    std::size_t library = 0;
  };

  [[nodiscard]] Place decode(std::uint16_t address, bool writing) const {
    constexpr std::uint16_t kPorts = 0xFFF1; // only the even addresses of sixteen
    const std::uint16_t port = address & kPorts;
    if (libraries_on()) {
      constexpr std::uint16_t kFirstLibrary = 0xF840;
      for (std::size_t library = kSpeechText; library < kLibraries; ++library) {
        if (port == kFirstLibrary + 0x10 * (library - kSpeechText)) {
          return {Target::kGroms, library};
        }
      }
    }
    return compatible() ? decode_compatible(address, port, writing) : decode_native(address, port, writing);
  }
  // As on the TI-99/4A.
  static Place decode_compatible(std::uint16_t address, std::uint16_t port, bool writing) {
    switch (port) {
    case 0x8400:
      if (writing) {
        return {Target::kSound};
      }
      break;
    case 0x8810:
      return {Target::kMapperPort};
    case 0x8800:
    case 0x8C00:
      if (writing == (port == 0x8C00)) {
        return {Target::kVideo};
      }
      break;
    case 0x9000:
    case 0x9400:
      if (writing == (port == 0x9400)) {
        return {Target::kSpeech};
      }
      break;
    case 0x9800:
    case 0x9C00:
      if (writing == (port == 0x9C00)) {
        return {Target::kGroms, kSystem};
      }
      break;
    default:
      break;
    }
    if (address >= 0x8000 && address < 0x8000 + kSramBytes) {
      return {Target::kStaticRam};
    }
    return {address < kRom0Bytes && !writing ? Target::kRom0 : Target::kMapped};
  }
  static Place decode_native(std::uint16_t address, std::uint16_t port, bool writing) {
    switch (port) {
    case 0xF800:
      return {writing ? Target::kSound : Target::kMapped};
    case 0xF810:
      return {Target::kVideo};
    case 0xF820:
      return {Target::kSpeech};
    case 0xF830:
      return {Target::kGroms, kSystem};
    case 0xF870:
      return {Target::kMapperPort};
    default:
      return {address >= 0xF000 && address < 0xF000 + kSramBytes ? Target::kStaticRam : Target::kMapped};
    }
  }

  // The physical addresses above the DRAM.
  static constexpr std::uint32_t kPascalRom = 0xF00000;
  static constexpr std::uint32_t kDeviceRom = 0xFF4000;
  static constexpr std::uint32_t kHexbusChip = 0xFF5FF8; // in the Hexbus ROM's last eight bytes
  static constexpr std::uint32_t kModuleRom = 0xFF6000;
  static constexpr std::uint32_t kSystemRom = 0xFFA000;
  static constexpr std::uint32_t kSystemRomEnd = 0xFFE000;

  [[nodiscard]] bool is_hexbus_chip(std::uint32_t physical) const {
    return hexbus_rom_ && physical >= kHexbusChip && physical < kModuleRom;
  }
  static int hexbus_register(std::uint32_t physical) { return static_cast<int>(physical >> 1 & 3); }

  [[nodiscard]] std::uint8_t peek_physical(std::uint32_t physical) const {
    constexpr std::uint32_t kEightK = 0x2000;
    constexpr std::size_t kInternalRom = 0x4000; // its places in ROM 1
    constexpr std::size_t kHexbusRom = 0x6000;
    if (physical < kDramBytes) {
      return dram_[physical];
    }
    if (physical >= kPascalRom && physical < kPascalRom + kPascalBytes) {
      return pascal_rom_[physical - kPascalRom];
    }
    if (is_hexbus_chip(physical)) {
      return hexbus_chip_.peek(hexbus_register(physical));
    }
    if (physical >= kDeviceRom && physical < kModuleRom) {
      const std::size_t at = physical - kDeviceRom;
      if (hexbus_rom_) {
        return rom1_[kHexbusRom + at];
      }
      return internal_rom_ ? rom1_[kInternalRom + at] : std::uint8_t{0};
    }
    if (physical >= kModuleRom && physical < kSystemRom) {
      const ti99::Cartridge* module = module_.module();
      return module != nullptr ? module->read(static_cast<std::uint16_t>(ti99::Cartridge::kBase + physical % kEightK))
                               : std::uint8_t{0};
    }
    return physical >= kSystemRom && physical < kSystemRomEnd ? rom1_[physical - kSystemRom] : std::uint8_t{0};
  }
  void poke_physical(std::uint32_t physical, std::uint8_t value) {
    if (physical < kDramBytes) {
      dram_[physical] = value;
    } else if (ti99::Cartridge* module = module_.module();
               module != nullptr && physical >= kModuleRom && physical < kSystemRom) {
      module->write(static_cast<std::uint16_t>(ti99::Cartridge::kBase + physical % 0x2000), value);
    }
  }

  // For the debugger.
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    switch (decode(address, false).target) {
    case Target::kRom0:
      return rom0_[address];
    case Target::kStaticRam:
      return sram_[address % kSramBytes];
    case Target::kMapped:
      return peek_physical(mapper_.physical(address));
    default:
      return 0;
    }
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    const Target target = decode(address, false).target;
    if (target == Target::kStaticRam) {
      sram_[address % kSramBytes] = value;
    } else if (target == Target::kMapped) {
      poke_physical(mapper_.physical(address), value);
    }
  }

  // The waits of an access, before its byte is there. The processor always adds one; the mapper takes three to put the
  // address out. The video chip and the GROMs don't say when they are ready again, so the board counts for them.
  void hold(const Place& place) {
    constexpr int kVideoRest = 8;
    if (place.target == Target::kMapped) {
      cpu_.stall(3);
      return;
    }
    cpu_.stall(1);
    if (place.target == Target::kVideo) {
      wait_until(video_ready_);
      video_ready_ = now() + kVideoRest;
    }
  }
  // The GROMs' clock is a sixth of the processor's. A chip is ready `edges` of it later (tmc0430.cpp's timing notes).
  void hold_grom(std::size_t library, int edges) {
    constexpr int kRest = 16;
    constexpr int kGromClock = 6;
    wait_until(grom_ready_[library]);
    wait_until((now() / kGromClock + edges) * kGromClock);
    grom_ready_[library] = now() + kRest;
  }

  static constexpr std::uint16_t kSecondPort = 2; // of a chip's two
  std::uint8_t use_speech(bool writing, std::uint8_t value) {
    const std::int64_t frame = clock_ - frame_cycle_;
    speech_.run_to(now(), synth_, frame);
    return speech_.access(writing, value, [this, frame] {
      cpu_.stall(4);
      speech_.run_to(now(), synth_, frame);
    });
  }
  // A module's GROMs are on the system's port.
  [[nodiscard]] const ti99::Cartridge* module_on(std::size_t library) const {
    return library == kSystem ? module_.module() : nullptr;
  }

  std::uint8_t read(std::uint16_t address) {
    const Place place = decode(address, false);
    const bool second = (address & kSecondPort) != 0;
    hold(place);
    switch (place.target) {
    case Target::kRom0:
      return rom0_[address];
    case Target::kStaticRam:
      debug_.ram_access(address, false);
      return sram_[address % kSramBytes];
    case Target::kMapperPort: {
      const std::uint8_t status = mapper_.read_status();
      update_interrupt();
      return status;
    }
    case Target::kVideo: {
      const std::uint8_t value = second ? video_.read_status(dot_of(now())) : video_.read_data(dot_of(now()));
      update_interrupt();
      return value;
    }
    case Target::kSpeech:
      return use_speech(false, 0);
    case Target::kGroms:
      hold_grom(place.library, 4);
      return second ? groms_[place.library].read_address() : groms_[place.library].read_data(module_on(place.library));
    default: {
      const std::uint32_t physical = mapper_.physical(address);
      if (!mapper_.allows(address, false)) {
        update_interrupt();
      }
      if (physical < kDramBytes) {
        debug_.ram_access(address, false);
      }
      if (is_hexbus_chip(physical)) {
        run_hexbus(now());
        return (physical & 1) == 0 ? hexbus_chip_.read(hexbus_register(physical)) : std::uint8_t{0};
      }
      return peek_physical(physical);
    }
    }
  }

  void write(std::uint16_t address, std::uint8_t value) {
    const Place place = decode(address, true);
    const bool second = (address & kSecondPort) != 0;
    hold(place);
    switch (place.target) {
    case Target::kStaticRam:
      debug_.ram_access(address, true);
      sram_[address % kSramBytes] = value;
      break;
    case Target::kMapperPort:
      if (mapper_.command(value, sram_)) {
        cpu_.stall(ti998::Mapper::kLoadCycles);
      }
      break;
    case Target::kSound:
      sound_to(now());
      sound_.write_byte(value);
      cpu_.stall(32 * (kClockHz / 1000) / (kSoundHz / 1000)); // the chip's 32 cycles to take a byte
      break;
    case Target::kVideo:
      if (second) {
        video_.write_control(value, dot_of(now()));
      } else {
        video_.write_data(value, dot_of(now()));
      }
      update_interrupt();
      break;
    case Target::kSpeech:
      use_speech(true, value);
      break;
    case Target::kGroms: {
      GromPort& port = groms_[place.library];
      hold_grom(place.library, second && port.half_written() ? 3 : 4);
      if (second) {
        port.write_address(value, module_on(place.library));
      } else {
        port.write_data(module_on(place.library));
      }
      break;
    }
    default: {
      const std::uint32_t physical = mapper_.physical(address);
      if (!mapper_.allows(address, true)) {
        update_interrupt();
        break;
      }
      if (physical < kDramBytes) {
        debug_.ram_access(address, true);
      }
      if (is_hexbus_chip(physical)) {
        if ((physical & 1) == 0) {
          run_hexbus(now());
          hexbus_chip_.write(hexbus_register(physical), value);
        }
        break;
      }
      poke_physical(physical, value);
      break;
    }
    }
  }

  // ---- the serial I/O bus ----
  bool cru_read(int bit) {
    if (bit >= devices::Tms9901::kBits) {
      return false;
    }
    if (bit >= kFirstRow && bit <= kLastRow) {
      polled_ = true;
      set_row_pins();
    } else if (bit == kTapeIn || bit == kTapePort) {
      interface_.set_interrupt_pin(kTapeIn, recorder_.input(tape_time(now())));
    }
    return interface_.read(bit, now());
  }
  void cru_write(int bit, bool level) {
    constexpr int kPageBits = 7; // 100h of the bus's addresses
    constexpr int kHexbusPage = 0x17;
    constexpr int kInternalPage = 0x27;
    if (bit < devices::Tms9901::kBits) {
      constexpr int kFirstPort = 16;
      interface_.write(bit, level, now());
      if (bit == kFirstPort + kMotor) {
        recorder_.motor(level, tape_time(now()));
      } else if (bit == kFirstPort + kTapeOut) {
        recorder_.output(level, tape_time(now()));
      }
      update_interrupt();
    } else if (bit >> kPageBits == kHexbusPage) {
      hexbus_rom_ = level;
    } else if (bit >> kPageBits == kInternalPage) {
      if ((bit & 1) != 0) {
        reset_asked_ = true;
      } else {
        internal_rom_ = level;
      }
    }
  }

  // The keyboard on the screen.
  struct ScreenKeyboard final : OnScreenKeyboard {
    explicit ScreenKeyboard(const MatrixKeyboard& keys) : keys_(keys) {}
    [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"ti99"}; }
    [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keys_.layout(); }
    const MatrixKeyboard& keys_;
  };

  Link link_;
  Cpu cpu_;
  ti998::Mapper mapper_;
  devices::Tms9901 interface_;
  std::vector<std::uint8_t> rom0_;
  std::vector<std::uint8_t> rom1_;
  std::vector<std::uint8_t> pascal_rom_;
  std::array<GromPort, kLibraries> groms_;
  std::array<std::uint8_t, kSramBytes> sram_{};
  std::array<std::uint8_t, kDramBytes> dram_{};
  Tms9918 video_;
  devices::Sn76489 sound_;
  ti99::SpeechUnit speech_;
  MatrixKeyboard keyboard_;
  ScreenKeyboard screen_keyboard_{keyboard_};
  ti99::Cassette recorder_;
  ti998::ModuleSlot module_;
  ti998::TapeSlot tape_;
  devices::Hexbus hexbus_;
  devices::HexbusOso hexbus_chip_{hexbus_, 0};
  std::unique_ptr<devices::Hx5102> drive_;
  std::deque<ti998::DiskSlot> disks_;
  SlotBay bay_;

  std::int64_t hexbus_cycle_ = 0;
  std::int64_t drive_cycles_ = 0; // what the drive is behind by, in shares of a cycle
  std::int64_t sound_tick_ = 0;
  std::int64_t video_ready_ = 0;
  std::array<std::int64_t, kLibraries> grom_ready_{};
  bool hexbus_rom_ = false;   // at the devices' addresses
  bool internal_rom_ = false; // the text-to-speech part of ROM 1 there
  bool reset_asked_ = false;  // by the program

  std::array<std::array<std::size_t, kSticks.size()>, 2> joystick_buttons_{};
  std::array<std::uint32_t, 2> joysticks_{};

  tutor::Tms9995Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_;
  ByteSpanDomain sram_domain_;
  ByteSpanDomain vram_domain_;
  ByteSpanDomain rom_domain_;
};

std::uint8_t Link::read(std::uint16_t address) { return machine_->read(address); }
void Link::write(std::uint16_t address, std::uint8_t value) { machine_->write(address, value); }
bool Link::cru_read(int bit) { return machine_->cru_read(bit); }
void Link::cru_write(int bit, bool level) { machine_->cru_write(bit, level); }

class Ti998Factory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"ti998",
                                "",
                                "TI-99/8",
                                "Texas Instruments TI-99/8",
                                "Vitrine contributors",
                                "The TI-99/4A's successor, dropped before its release: 64K, Extended BASIC II, Pascal "
                                "and speech built in.",
                                "Texas Instruments",
                                1983};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "TI TMS9995, 10.7 MHz", "TI TMS9118, 256x192, 15 colours, sprites", "TI SN76496, TMS5200 speech",
         "64K, 2K static, 16K video", "cartridge, cassette, disk"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("disk_drive", "Hexbus disk drive", "Texas Instruments' HX5102, with its second drive.", "HX5102",
                      {{"None", "None"}, {"HX5102", "HX5102"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Volume", "The sound chip.", 100, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      const auto add = [&](const std::string& id, const std::string& label, std::size_t size, const char* sha1,
                           bool required) { list.push_back({id, label, required, {{sha1, size, label}}}); };
      add("ti998.rom0", "TI-99/8 ROM 0", kRom0Bytes, "13190c5e834baa9c0a70066b566cfcef438ed88a", true);
      add("ti998.rom1", "TI-99/8 ROM 1", kRom1Bytes, "42c6aed44802cfabdd26b565d6e5ddfcd689f11e", true);
      add("ti998.pascal", "TI-99/8 Pascal ROM", kPascalBytes, "32212ce6426ceccbff73d342d4a3ef699c0ae1e4", true);
      constexpr std::array<const char*, kLibraries> kLabels{"system", "text-to-speech", "first Pascal",
                                                            "second Pascal"};
      for (std::size_t library = 0; library < kLibraries; ++library) {
        const auto roms = library_roms(library);
        for (std::size_t chip = 0; chip < roms.size(); ++chip) {
          add(library_rom_id(library, chip),
              std::string("TI-99/8 ") + kLabels[library] + " GROM " + std::to_string(chip), GromPort::kChipBytes,
              roms[chip], true);
        }
      }
      add("ti998.speech1", "Speech chip's first ROM", 16384, "0ef4f178716b575a1c0c970c56af8a8d97561ffe", false);
      add("ti998.speech2", "Speech chip's second ROM", 16384, "a367242c2c96cebf0e2bf21862f3f6734b2b3020", false);
      add("ti998.hx5102_1", "HX5102 disk drive ROM 1", 8192, "1532f6f23e0104326c21909cb0ec46936242a12a", false);
      add("ti998.hx5102_2", "HX5102 disk drive ROM 2", 8192, "2f1d01378943436f0abd5b20710f6c8c175fde13", false);
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = MatrixKeyboard::bindings(ti998::keyboard_rows());
    for (const char* player : {"1", "2"}) {
      for (const char* action : {"Up", "Down", "Left", "Right", "Fire"}) {
        bindings[std::string("P") + player + " " + action] =
            std::string("Pad") + player + " " + (std::string_view(action) == "Fire" ? "A" : action);
      }
    }
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Ti998>(params);
  }
};

} // namespace

const emu::CoreFactory& ti998_factory() {
  static const Ti998Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
