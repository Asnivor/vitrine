// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Elektronika BK-0010 (Электроника БК-0010, 1985), the Soviet Union's first mass-produced home computer: an
// 1801VM1, which is a PDP-11 on one chip, with 32K of RAM, half of it the picture. The BK-0010-01 has a mechanical
// keyboard and a BASIC compiler in ROM; the BK-0011M has 128K in pages, a faster processor, palettes and a disk system.
//
//   000000  RAM; the BK-0011M has page 0 in the first 16K and any page at 040000 and 100000
//   040000  the picture's RAM on the BK-0010
//   100000  ROM: the monitor, 120000 FOCAL or BASIC and, above 160000, the tests or the disk controller's
//   177660  the keyboard, 177664 the scroll register, 177706 the processor's timer
//   177714  the user's port, 177716 the cassette, the speaker and the memory's pages
//
// Written from the machines' circuit diagrams and documents and from facts in MAME's BK driver (src/mame/ussr/bk.cpp
// and bk_m.cpp, BSD-3-Clause, Miodrag Milanovic). See docs/bk.md.

#include "cores/bk/bk.h"

#include "cores/bk/keyboard.h"
#include "cores/bk/smk512.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/pdp11_debug.h"
#include "cores/shared/pdp11_tape_skip.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/vp128_station.h"
#include "devices/cpu/k1801vm1/k1801vm1.h"
#include "devices/io/k1801vp014/k1801vp014.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/bk_tape/bk_tape.h"
#include "devices/video/k1801vp037/k1801vp037.h"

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
using bk::KeyboardKind;
using devices::K1801Vp014;
using devices::K1801Vp037;

constexpr const char* k0010Model = "bk-0010";
constexpr const char* k0010v1Model = "bk-0010-01";
constexpr const char* k0011Model = "bk-0011m";

// The machine counts in halves of the processor's clock, as the processor does.
constexpr int kSlowHz = 2 * 3'000'000;
constexpr int kFastHz = 2 * 4'000'000;
constexpr int half_clocks_per_frame(int hz) {
  return static_cast<int>(std::int64_t{K1801Vp037::kFrameClocks} * hz / K1801Vp037::kClockHz);
}

// What a television shows: 52 us of the line and 288 lines. The controller's line and frame synchronisation put the
// picture a little left of the middle and below it.
constexpr int kDotsPerWord = 16;
constexpr int kPictureDots = K1801Vp037::kWordsPerLine * kDotsPerWord;
constexpr int kVisibleDots = 624; // at 12 MHz
constexpr int kLeftBorder = 50;
constexpr int kVisibleLines = 288;
constexpr int kTopBorder = 20;
constexpr int kVirtualWidth = 384;

constexpr std::size_t kBlockSize = 0x1000; // the unit the memory map is made of
constexpr std::size_t kBlocks = 16;
constexpr std::size_t kSmkBlock = 8;      // the first that the SMK-512 can take
constexpr std::size_t kPageSize = 0x4000; // the BK-0011M's
constexpr std::size_t kSmallRam = 0x8000;
constexpr std::size_t kLargeRam = 0x20000;
constexpr std::size_t kDiskRam = 0x4000; // that the disk controller brings to a BK-0010, at 120000
constexpr std::size_t kRomPages = 2;     // of the four that the BK-0011M can put at 100000
constexpr std::uint16_t kDeviceBase = 0177600;
constexpr std::uint16_t kDiskRomEnd = 0170000;

// The device registers.
constexpr std::uint16_t kDiskControl = 0177130;
constexpr std::uint16_t kDiskData = 0177132;
constexpr std::uint16_t kHardDisk = 0177740; // the SMK-512's, of eight words
constexpr std::uint16_t kHardDiskEnd = 0177760;
constexpr std::uint16_t kNoHardDisk = 0xFFFF; // the data lines are inverted
constexpr std::uint16_t kKeyboardStatus = 0177660;
constexpr std::uint16_t kKeyboardData = 0177662; // and the BK-0011M's palette, when written
constexpr std::uint16_t kScroll = 0177664;
constexpr std::uint16_t kUserPort = 0177714;
constexpr std::uint16_t kSystemPort = 0177716;

// 177716, read. The high byte is the start address.
constexpr std::uint16_t kSlowStart = 0100000;
constexpr std::uint16_t kFastStart = 0140000;
constexpr std::uint16_t kWritten = 0x04; // since the last reading
constexpr std::uint16_t kTapeIn = 0x20;
constexpr std::uint16_t kKeyUp = 0x40;
constexpr std::uint16_t kAlwaysSet = 0x80;
// and written
constexpr std::uint16_t kTapeLow = 0x20;
constexpr std::uint16_t kTapeHigh = 0x40; // the speaker too
constexpr std::uint16_t kMotorOff = 0x80;
constexpr std::uint16_t kSelectPages = 0x0800; // the BK-0011M: the word is for the memory's pages
constexpr std::uint16_t kStopOff = 0x1000;     // and otherwise this disables the STOP key

// 177662 of the BK-0011M.
constexpr std::uint16_t kSecondScreen = 0x8000;
constexpr std::uint16_t kFrameInterruptOff = 0x4000;
constexpr std::size_t kFirstScreenPage = 5;

// The BK-0011M's frame interrupt comes as the frame's synchronisation ends.
constexpr int kFrameInterruptClock = (K1801Vp037::kSyncLine + 3) * K1801Vp037::kLineClocks;

// The keyboard controller's capacitor and its resistor differ between the boards.
constexpr double kMembraneBounce = 0.0068;
constexpr double kMechanicalBounce = 0.033;
constexpr double kFastBounce = 0.0122;
constexpr double kInterruptShare = 0.25; // of that, until the controller takes the key
constexpr double kKeyDownShare = 0.74;   // and until the system port shows it

constexpr std::uint16_t kProgramStart = 0120000; // where the monitor jumps once it has set the machine up
constexpr std::uint16_t kLoadedAddress = 0264;   // the monitor's cells for the last file loaded
constexpr std::uint16_t kLoadedLength = 0266;
constexpr std::uint16_t kFoundAddress = 0346; // and the tape loader's, of the file it found: packed programs read them
constexpr std::uint16_t kFoundLength = 0350;
constexpr std::uint16_t kReturnAddress = 0774; // of the tape loader, which a file that covers the stack replaces

constexpr int kAyClockHz = 12'000'000 / 7; // as D. Nerobeev's and A. Sorokin's circuit of 1995 divides it
constexpr std::int64_t kIdleClocks = 64;

constexpr std::uint32_t rgb(std::uint32_t value) { return 0xFF000000u | value; }
constexpr std::uint32_t kBlack = rgb(0x000000);
constexpr std::uint32_t kBlue = rgb(0x0000FF);
constexpr std::uint32_t kGreen = rgb(0x00FF00);
constexpr std::uint32_t kCyan = rgb(0x00FFFF);
constexpr std::uint32_t kRed = rgb(0xFF0000);
constexpr std::uint32_t kMagenta = rgb(0xFF00FF);
constexpr std::uint32_t kYellow = rgb(0xFFFF00);
constexpr std::uint32_t kWhite = rgb(0xFFFFFF);
// The BK-0011M's sixteen palettes, each four colours; the first is the BK-0010's only one. The dim shades are MAME's.
constexpr std::array<std::array<std::uint32_t, 4>, 16> kPalettes = {{
    {kBlack, kBlue, kGreen, kRed},
    {kBlack, kYellow, kMagenta, kRed},
    {kBlack, kCyan, kBlue, kMagenta},
    {kBlack, kGreen, kCyan, kYellow},
    {kBlack, kMagenta, kCyan, kWhite},
    {kBlack, kWhite, kWhite, kWhite},
    {kBlack, rgb(0xC00000), rgb(0x8E0000), kRed},
    {kBlack, rgb(0xC0FF00), rgb(0x8EFF00), kYellow},
    {kBlack, rgb(0xC000FF), rgb(0x8E00FF), kMagenta},
    {kBlack, rgb(0x8EFF00), rgb(0x8E00FF), rgb(0x8E0000)},
    {kBlack, rgb(0xC0FF00), rgb(0xC000FF), rgb(0xC00000)},
    {kBlack, kCyan, kYellow, kRed},
    {kBlack, kRed, kGreen, kCyan},
    {kBlack, kCyan, kYellow, kWhite},
    {kBlack, kYellow, kGreen, kWhite},
    {kBlack, kCyan, kGreen, kWhite},
}};

struct RomPart {
  const char* firmware;
  const char* label;
  std::size_t size;
  const char* sha1;
};
constexpr std::size_t kSmallRom = 0x2000;
constexpr std::size_t kDiskRom = 0x1000;
constexpr std::size_t kTopRom = 0x1F80; // what is left below the device registers
constexpr RomPart kMonitor{"bk.monitor", "BK-0010 monitor", kSmallRom, "4e83a94ae5155bbea14d7331a5a8db82457bd5ae"};
constexpr RomPart kFocal{"bk.focal", "BK-0010 FOCAL", kSmallRom, "75df26f81ebd281bcb5c55ba81a7d97f31e388b2"};
constexpr RomPart kTests{"bk.tests", "BK-0010 tests", kTopRom, "6b14d552045194a3004bb6b795a2538110921519"};
constexpr std::array<RomPart, 3> kBasic = {{
    {"bk.basic1", "BK-0010-01 BASIC, ROM 1", kSmallRom, "5ea4db1eaac87bd0ac96e52a608bc783709f5042"},
    {"bk.basic2", "BK-0010-01 BASIC, ROM 2", kSmallRom, "acf068925e4052989b05dd5cf736a1dab5438011"},
    {"bk.basic3", "BK-0010-01 BASIC, ROM 3", kTopRom, "b5463f08e7c5f9f5aa31a2e7b6c1ed94fe029d65"},
}};
constexpr RomPart kDisk{"bk.disk327", "BK disk controller, 327", kDiskRom, "28eefbb63047b26e4aec104aeeca74e2f9d0276c"};
constexpr RomPart kDisk326{"bk.disk326", "BK disk controller, 326", kDiskRom,
                           "14f29dcb0fa81f7f1a8efade0bda66b042e47aba"};
constexpr RomPart kSmkRom{"bk.smk512", "SMK-512 BIOS 2.05", kDiskRom, "4796f373e343460b2c9acf769fd4ddfa46e6e90f"};
constexpr RomPart kBos{"bk.bos", "BK-0011M system ROM", kSmallRom, "7e9a30e38d7b78981999821640a68a201bb6df01"};
constexpr std::array<RomPart, 3> kBasic11 = {{
    {"bk.basic11m0", "BK-0011M BASIC, ROM 1", 2 * kSmallRom, "9d76f3eefd64e032c763fa1ebf9cd3d9bd22317a"},
    {"bk.basic11m1", "BK-0011M BASIC, ROM 2", kSmallRom, "34fa37599f2f9eb607390ef2458a3c22d87f09a9"},
    {"bk.bosext", "BK-0011M system ROM's extension", kSmallRom, "f087af69044432a1ef2431a72ac06946e32f2dd3"},
}};

std::vector<devices::TapeBlock> read_tape(std::span<const std::uint8_t> image, std::string_view name) {
  return devices::bk_tape_blocks(devices::read_bk_bin(image), devices::bk_tape_name(name));
}

class Bk final : public MachineBase, private OnScreenKeyboard {
  using Cpu = devices::K1801Vm1<Bk>;
  friend Cpu;

public:
  explicit Bk(const CoreCreateParams& params)
      : MachineBase("Elektronika BK", is_fast(params) ? kFastHz : kSlowHz,
                    half_clocks_per_frame(is_fast(params) ? kFastHz : kSlowHz)),
        fast_(is_fast(params)), membrane_(params.sync_settings.get_string("model") == k0010Model), cpu_(*this),
        disks_("bk_disks", devices::K1801Vp128::Wiring::Lines, {"Disk drive A", "Disk drive B"}, {"bkd", "img", "dsk"},
               clock_hz_),
        keyboard_(controller_, membrane_ ? KeyboardKind::Membrane : KeyboardKind::Mechanical),
        cassette_({"bin"}, read_tape, clock_, clock_hz_),
        program_slot_(
            {"program", "Program (straight into memory)", {"bin"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) {
              static_cast<void>(devices::read_bk_bin(image));
            },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              set_program(image, restored);
            }),
        tape_skip_(clock_hz_ / 50), debug_(cpu_, "1801VM1", [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    disk_fitted_ = sync.get_bool("disk");
    ram_.resize(fast_ ? kLargeRam : disk_fitted_ ? kSmallRam + kDiskRam : kSmallRam);
    if (disk_fitted_ && sync.get_string("controller") == "smk512") {
      smk_.emplace(fast_);
      smk_ram_ = ram_.size();
      ram_.resize(smk_ram_ + bk::Smk512::kRam);
    }
    load_rom(params);
    accelerate_ = sync.get_bool("accelerate");
    const std::string sound = sync.get_string("sound");
    ay_fitted_ = sound == "ay";
    covox_stereo_ = sound == "covox-stereo";
    covox_fitted_ = sound == "covox" || covox_stereo_;
    ay_.init(kAyClockHz, clock_hz_, frame_cycles_);
    ay_.set_pan(devices::Ay3891x::Pan::Mono);
    const double bounce = clock_hz_ * (membrane_ ? kMembraneBounce : fast_ ? kFastBounce : kMechanicalBounce);
    keyboard_chip_.set_bounce(static_cast<std::int64_t>(bounce * kInterruptShare));
    key_seen_after_ = static_cast<std::int64_t>(bounce * kKeyDownShare);

    for (std::size_t index = 0; index < kJoystickLines; ++index) {
      joystick_buttons_[index] =
          controller_.add_button(kJoystickNames[index], index < kLinesPerJoystick ? "Joystick 1" : "Joystick 2");
    }
    cassette_.add_buttons(controller_);
    add_power_buttons();
    if (!fast_) {
      bay_.attach(program_slot_);
    }
    if (disk_fitted_) {
      disks_.attach(bay_);
    }
    cassette_.set_slot_number(bay_.attach(cassette_));

    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    rom_domain_.rebind(std::span<std::uint8_t>(rom_));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    if (disk_fitted_) {
      offer<DriveActivity>(disks_);
      offer<DiskInfo>(disks_);
    }
    offer<DriveLight>(light_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    video_.begin_frame();
    frame_interrupt_due_ = true;
    keyboard_.sample(input);
    cassette_.sample(input);
    keyboard_chip_.set_key(keyboard_.key(), keyboard_.shifts(), clock_);
    if (keyboard_.stop_pressed() && !stop_disabled_) {
      stop_requested_ = true;
    }
    joystick_ = 0;
    for (std::size_t index = 0; index < kJoystickLines; ++index) {
      if (input.pressed(joystick_buttons_[index])) {
        joystick_ = static_cast<std::uint16_t>(joystick_ | (1u << index));
      }
    }
    while (frame_cycle_ < frame_cycles_) {
      if (reset_held_) {
        cpu_.skip(kIdleClocks);
      } else {
        cpu_.step();
      }
      catch_up(cpu_.time());
    }
    draw_until(K1801Vp037::kFrameClocks);
    disks_.controller().catch_up(clock_);
    if (ay_fitted_) {
      ay_.end_frame(synth_);
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {framebuffer_.data(), kVisibleDots, kVisibleLines, kVisibleDots, kVirtualWidth, kVisibleLines, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    colour_ = settings.get_string("monitor") == "colour";
    beeper_.set_volume(static_cast<int>(settings.get_int("volume")));
    ay_.set_volume(static_cast<int>(settings.get_int("port_volume")));
    covox_volume_ = static_cast<int>(settings.get_int("port_volume"));
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("bk", 2, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("pages", pages_);
      archive.sync("palette", palette_);
      archive.sync("system_written", system_written_);
      archive.sync("stop_requested", stop_requested_);
      archive.sync("stop_disabled", stop_disabled_);
      archive.sync("frame_interrupt_due", frame_interrupt_due_);
      archive.sync("frame_interrupt", frame_interrupt_);
      archive.sync("program_due", program_due_);
      archive.sync_array("covox_levels", std::span(covox_levels_));
      cpu_.sync_state(archive);
      video_.sync_state(archive);
      keyboard_chip_.sync_state(archive);
      keyboard_.sync_state(archive);
      beeper_.sync_state(archive);
      tape_sound_.sync_state(archive);
      ay_.sync_state(archive);
      cassette_.sync_state(archive);
      tape_skip_.sync_state(archive);
      if (disk_fitted_) {
        disks_.sync_state(archive);
      }
      if (smk_) {
        smk_->sync_state(archive);
      }
      if (!fast_) {
        program_slot_.sync_state(archive);
      }
      if (archive.is_reading()) {
        map_memory();
        if (smk_) {
          map_smk();
        }
      }
    });
  }

private:
  static constexpr std::size_t kLinesPerJoystick = 8; // the second is on the port's upper byte
  static constexpr std::size_t kJoystickLines = 2 * kLinesPerJoystick;
  static constexpr std::array<const char*, kJoystickLines> kJoystickNames = {
      "P1 Up", "P1 Right", "P1 Down", "P1 Left", "P1 Fire", "P1 Fire 2", "P1 Fire 3", "P1 Fire 4",
      "P2 Up", "P2 Right", "P2 Down", "P2 Left", "P2 Fire", "P2 Fire 2", "P2 Fire 3", "P2 Fire 4"};

  // Where a block of the address space is.
  enum class Store : std::uint8_t { Nothing, Ram, Rom, ProtectedRam, Machine };
  struct Block {
    Store store = Store::Nothing;
    std::size_t offset = 0;
    bool waits = true; // RAM behind the video controller
  };

  class Light final : public DriveLight {
  public:
    Light(const DriveLight& tape, const DriveLight& disks) : tape_(tape), disks_(disks) {}
    [[nodiscard]] bool light_on() const override { return disks_.light_on() || tape_.light_on(); }
    [[nodiscard]] std::string light_label() const override {
      return disks_.light_on() ? disks_.light_label() : tape_.light_label();
    }

  private:
    const DriveLight& tape_;
    const DriveLight& disks_;
  };

  [[nodiscard]] static bool is_fast(const CoreCreateParams& params) {
    return params.sync_settings.get_string("model") == k0011Model;
  }

  // ---- what is fitted ----
  // Adds a ROM and returns where it begins.
  std::size_t add_rom(const CoreCreateParams& params, const RomPart& part) {
    const auto data = params.firmware ? params.firmware(part.firmware) : std::nullopt;
    if (!data || data->size() != part.size) {
      throw std::runtime_error(std::string("The Elektronika BK needs its firmware (") + part.label +
                               "): see the firmware manager.");
    }
    const std::size_t offset = rom_.size();
    rom_.insert(rom_.end(), data->begin(), data->end());
    rom_.resize((rom_.size() + kSmallRom - 1) / kSmallRom * kSmallRom);
    return offset;
  }

  void load_rom(const CoreCreateParams& params) {
    if (fast_) {
      for (const RomPart& part : kBasic11) { // the pages, first: map_memory() counts them from the start
        add_rom(params, part);
      }
      put_rom(12, 2, add_rom(params, kBos));
    }
    if (disk_fitted_) {
      disk_rom_ = add_rom(params, smk_                                                     ? kSmkRom
                                  : params.sync_settings.get_string("controller") == "326" ? kDisk326
                                                                                           : kDisk);
      if (!smk_) { // the SMK-512 says itself where its own is
        put_rom(14, 1, disk_rom_);
      }
    }
    if (fast_) {
      return;
    }
    put_rom(8, 2, add_rom(params, kMonitor));
    if (disk_fitted_) {
      // the board's ROM and RAM take the place of the language
      for (std::size_t block = 0; block < kDiskRam / kBlockSize && !smk_; ++block) {
        blocks_[10 + block] = {Store::Ram, kSmallRam + block * kBlockSize, false};
      }
      return;
    }
    if (params.sync_settings.get_string("rom") == "focal") {
      put_rom(10, 2, add_rom(params, kFocal));
      put_rom(14, 2, add_rom(params, kTests));
      return;
    }
    for (std::size_t index = 0; index < kBasic.size(); ++index) {
      put_rom(10 + 2 * index, 2, add_rom(params, kBasic[index]));
    }
  }
  void put_rom(std::size_t block, std::size_t count, std::size_t offset) {
    for (std::size_t index = 0; index < count; ++index) {
      blocks_[block + index] = {Store::Rom, offset + index * kBlockSize};
    }
  }

  // ---- power and reset ----
  void power_on() override {
    // The ROMs clear what they use, so what the chips come up with doesn't matter.
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    video_.power_on();
    keyboard_chip_.power_on();
    keyboard_.power_on();
    pages_ = 0;
    palette_ = kFrameInterruptOff;
    system_written_ = false;
    program_due_ = program_.has_value();
    reset_smk();
    map_memory();
    cassette_.motor(false);
    restart_requests();
    cpu_.power_on();
    catch_up(cpu_.time());
  }
  // The machines have no reset button; this is the processor's DCLO line.
  void reset_line() override {
    program_due_ = program_.has_value();
    reset_smk();
    restart_requests();
    cpu_.restart();
    catch_up(cpu_.time());
  }
  void reset_smk() {
    if (smk_) {
      smk_->reset();
      map_smk();
    }
  }
  void restart_requests() {
    ay_.reset();
    stop_requested_ = false;
    stop_disabled_ = false;
    frame_interrupt_ = false;
  }

  // ---- time ----
  void catch_up(std::int64_t time) {
    if (time > clock_) {
      advance_clock(static_cast<int>(time - clock_));
    }
  }
  [[nodiscard]] int video_clock(std::int64_t time) const {
    const std::int64_t in_frame = frame_cycle_ + (time - clock_);
    return static_cast<int>(fast_ ? K1801Vp037::clock_at_4_mhz(in_frame) : K1801Vp037::clock_at_3_mhz(in_frame));
  }

  // ---- memory ----
  void map_memory() {
    if (!fast_) {
      for (std::size_t block = 0; block < kSmallRam / kBlockSize; ++block) {
        blocks_[block] = {Store::Ram, block * kBlockSize};
      }
      return;
    }
    // the page that each code of the page register selects
    constexpr std::array<std::size_t, 8> kPages = {1, 5, 2, 3, 4, 7, 0, 6};
    map_page(0, Store::Ram, 0);
    map_page(4, Store::Ram, kPages[(pages_ >> 12) & 7]);
    constexpr std::array<int, 4> kRomBits = {0, 1, 3, 4};
    for (std::size_t rom = 0; rom < kRomBits.size(); ++rom) {
      if (((pages_ >> kRomBits[rom]) & 1) != 0) {
        map_page(8, rom < kRomPages ? Store::Rom : Store::Nothing, rom);
        return;
      }
    }
    map_page(8, Store::Ram, kPages[(pages_ >> 8) & 7]);
  }
  void map_page(std::size_t block, Store store, std::size_t page) {
    for (std::size_t index = 0; index < kPageSize / kBlockSize; ++index) {
      blocks_[block + index] = {store, page * kPageSize + index * kBlockSize};
    }
  }
  // What the SMK-512 has in the upper half, over the computer's own.
  void map_smk() {
    using bk::Smk512;
    static_assert(Smk512::kSegment == kBlockSize && kSmkBlock + Smk512::kSegments == kBlocks);
    for (std::size_t index = 0; index < Smk512::kSegments; ++index) {
      Block& block = smk_blocks_[index];
      switch (const int segment = smk_->segment(index); segment) {
      case Smk512::kMachine:
        block.store = Store::Machine;
        break;
      case Smk512::kNothing:
        block.store = Store::Nothing;
        break;
      case Smk512::kRom:
        block = {Store::Rom, disk_rom_, false};
        break;
      default:
        block = {smk_->write_protected(index) ? Store::ProtectedRam : Store::Ram,
                 smk_ram_ + static_cast<std::size_t>(segment) * kBlockSize, false};
      }
    }
  }
  // The device registers begin at 177600, and at 170000 beside the disk controller's ROM.
  // The SMK-512 decides it for itself, and differently for reading and for writing.
  [[nodiscard]] bool is_device(std::uint16_t address) const {
    return smk_ ? smk_->reads_registers(address) : address >= (disk_fitted_ ? kDiskRomEnd : kDeviceBase);
  }
  [[nodiscard]] bool writes_device(std::uint16_t address) const {
    return smk_ ? address >= bk::Smk512::kRegisters : is_device(address);
  }
  [[nodiscard]] const Block& block_of(std::uint16_t address) const {
    const std::size_t block = address / kBlockSize;
    if (smk_ && block >= kSmkBlock && smk_blocks_[block - kSmkBlock].store != Store::Machine) {
      return smk_blocks_[block - kSmkBlock];
    }
    return blocks_[block];
  }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (is_device(address)) {
      const std::uint16_t word = peek_device(address & 0xFFFE);
      return static_cast<std::uint8_t>((address & 1) != 0 ? word >> 8 : word & 0xFF);
    }
    const Block& block = block_of(address);
    const std::size_t offset = block.offset + address % kBlockSize;
    switch (block.store) {
    case Store::Ram:
    case Store::ProtectedRam:
      return ram_[offset];
    case Store::Rom:
      return rom_[offset];
    default:
      return 0xFF;
    }
  }
  [[nodiscard]] std::uint16_t peek_word(std::uint16_t address) const {
    return static_cast<std::uint16_t>(peek(address) | (peek(static_cast<std::uint16_t>(address + 1)) << 8));
  }
  // Without the effects that reading has.
  [[nodiscard]] std::uint16_t peek_device(int address) const {
    switch (address) {
    case kKeyboardData:
      return keyboard_chip_.peek_data();
    case kScroll:
      return video_.scroll();
    case kUserPort:
      return joystick_;
    default:
      return 0;
    }
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (!writes_device(address) && block_of(address).store == Store::Ram) {
      ram_[block_of(address).offset + address % kBlockSize] = value;
    }
  }
  void poke_word(std::uint16_t address, std::uint16_t value) {
    poke(address, static_cast<std::uint8_t>(value & 0xFF));
    poke(static_cast<std::uint16_t>(address + 1), static_cast<std::uint8_t>(value >> 8));
  }

  // ---- the processor's bus ----
  [[nodiscard]] bool has_register(std::uint16_t address) const {
    return address == kKeyboardStatus || address == kScroll ||
           (disk_fitted_ && (address == kDiskControl || address == kDiskData)) ||
           (smk_ && address >= kHardDisk && address < kHardDiskEnd);
  }
  [[nodiscard]] std::int64_t ram_reply(std::int64_t strobe) const {
    return fast_ ? K1801Vp037::reply_at_4_mhz(strobe) : K1801Vp037::reply_at_3_mhz(strobe);
  }
  [[nodiscard]] std::int64_t read_reply(std::uint16_t address, std::int64_t strobe) {
    const auto even = static_cast<std::uint16_t>(address & 0xFFFE);
    if (is_device(address)) {
      const bool answers = has_register(even) || even == kKeyboardData;
      return answers ? strobe + Cpu::kReadAtOnce : devices::kK1801NoReply;
    }
    switch (block_of(address).store) {
    case Store::Ram:
    case Store::ProtectedRam:
      return block_of(address).waits ? ram_reply(strobe) : strobe + Cpu::kReadAtOnce;
    case Store::Rom:
      return strobe + Cpu::kReadAtOnce;
    default:
      return devices::kK1801NoReply;
    }
  }
  [[nodiscard]] std::int64_t write_reply(std::uint16_t address, std::int64_t strobe) {
    const auto even = static_cast<std::uint16_t>(address & 0xFFFE);
    if (writes_device(address)) {
      // On the BK-0010 a write to 177662 is an error; that is how programs tell the machines apart.
      const bool answers = has_register(even) || (fast_ && even == kKeyboardData);
      return answers ? strobe + Cpu::kWriteAtOnce : devices::kK1801NoReply;
    }
    const Block& block = block_of(address);
    if (block.store != Store::Ram) {
      return devices::kK1801NoReply;
    }
    return block.waits ? ram_reply(strobe) : strobe + Cpu::kWriteAtOnce;
  }

  [[nodiscard]] std::uint16_t read_word(std::uint16_t address, std::int64_t time) {
    catch_up(time);
    const auto even = static_cast<std::uint16_t>(address & 0xFFFE);
    if (!is_device(address)) {
      const Block& block = block_of(even);
      const std::uint8_t* bytes =
          (block.store == Store::Rom ? rom_.data() : ram_.data()) + block.offset + even % kBlockSize;
      if (block.store == Store::Ram) {
        debug_.ram_access(even, false);
      }
      return static_cast<std::uint16_t>(bytes[0] | (bytes[1] << 8));
    }
    switch (even) {
    case kDiskControl:
      return disks_.controller().read_status(clock_);
    case kDiskData:
      return disks_.controller().read_data(clock_);
    case kKeyboardStatus:
      polled_ = true;
      return keyboard_chip_.status(clock_);
    case kKeyboardData:
      polled_ = true;
      return keyboard_chip_.read_data(clock_);
    case kScroll:
      return video_.scroll();
    case kUserPort:
      polled_ = true;
      return joystick_;
    case kSystemPort:
      return read_system_port();
    default:
      return smk_ && even >= kHardDisk && even < kHardDiskEnd ? kNoHardDisk : 0;
    }
  }

  void write_word(std::uint16_t address, std::uint16_t value, std::int64_t time) {
    catch_up(time);
    tape_skip_.wrote(address, value);
    const auto even = static_cast<std::uint16_t>(address & 0xFFFE);
    if (!writes_device(address)) {
      std::uint8_t* bytes = start_ram_write(even, time);
      bytes[0] = static_cast<std::uint8_t>(value & 0xFF);
      bytes[1] = static_cast<std::uint8_t>(value >> 8);
      return;
    }
    debug_.port_write(even, static_cast<std::uint8_t>(value & 0xFF));
    debug_.port_write(static_cast<std::uint16_t>(even + 1), static_cast<std::uint8_t>(value >> 8));
    if (smk_ && smk_->shadows_registers()) {
      const std::size_t at = block_of(even).offset + even % kBlockSize;
      ram_[at] = static_cast<std::uint8_t>(value & 0xFF);
      ram_[at + 1] = static_cast<std::uint8_t>(value >> 8);
    }
    write_device(even, value, true);
  }

  void write_byte(std::uint16_t address, std::uint8_t value, std::int64_t time) {
    catch_up(time);
    tape_skip_.wrote(address, value);
    if (!writes_device(address)) {
      *start_ram_write(address, time) = value;
      return;
    }
    debug_.port_write(address, value);
    if (smk_ && smk_->shadows_registers()) {
      ram_[block_of(address).offset + address % kBlockSize] = value;
    }
    write_device(static_cast<std::uint16_t>(address & 0xFFFE),
                 static_cast<std::uint16_t>((address & 1) != 0 ? value << 8 : value), false);
  }

  // Where a write to RAM goes, with the picture drawn up to the processor's turn in which it happens.
  [[nodiscard]] std::uint8_t* start_ram_write(std::uint16_t address, std::int64_t strobe) {
    const std::size_t offset = block_of(address).offset + address % kBlockSize;
    if (offset / kPageSize == screen_page()) {
      constexpr int kLeastAfterTurn = 5; // the reply comes 5 to 8 of the controller's clocks after the turn began
      constexpr int kTurnPhase = 5;
      const int before = video_clock(ram_reply(strobe)) - kLeastAfterTurn;
      draw_until(before - (before - kTurnPhase) % K1801Vp037::kWordClocks);
    }
    debug_.ram_access(address, true);
    return ram_.data() + offset;
  }

  void write_device(std::uint16_t address, std::uint16_t value, bool word) {
    switch (address) {
    case kDiskControl:
      disks_.controller().write_control(value, clock_);
      if (smk_ && smk_->write_control(value)) {
        map_smk();
      }
      break;
    case kDiskData:
      disks_.controller().write_data(value, clock_);
      break;
    case kKeyboardStatus:
      keyboard_chip_.write_status(value);
      break;
    case kKeyboardData:
      draw_until(video_clock(clock_));
      palette_ = value;
      if ((palette_ & kFrameInterruptOff) != 0) {
        frame_interrupt_ = false;
      }
      break;
    case kScroll:
      draw_until(video_clock(clock_));
      video_.write_scroll(value);
      break;
    case kUserPort:
      write_user_port(value, word);
      break;
    case kSystemPort:
      write_system_port(value, word);
      break;
    default:
      break;
    }
  }

  [[nodiscard]] std::uint8_t interrupt_requests(std::int64_t time) {
    catch_up(time);
    std::uint8_t requests = 0;
    if (stop_requested_) {
      requests |= devices::kK1801Halt;
    }
    if (fast_) {
      if (frame_interrupt_due_ && video_clock(time) >= kFrameInterruptClock) {
        frame_interrupt_due_ = false;
        frame_interrupt_ = (palette_ & kFrameInterruptOff) == 0;
      }
      if (frame_interrupt_) {
        requests |= devices::kK1801Radial2;
      }
    }
    if (keyboard_chip_.interrupt(clock_)) {
      requests |= devices::kK1801Vectored;
    }
    return requests;
  }
  std::uint16_t take_interrupt(devices::K1801Vm1Request request, std::int64_t time) {
    catch_up(time);
    debug_.interrupt();
    switch (request) {
    case devices::kK1801Halt:
      stop_requested_ = false;
      polled_ = true;
      return 0;
    case devices::kK1801Radial2:
      frame_interrupt_ = false;
      return 0;
    case devices::kK1801Vectored:
      polled_ = true;
      return keyboard_chip_.acknowledge();
    default:
      return 0;
    }
  }
  void bus_reset(std::int64_t time) {
    catch_up(time);
    keyboard_chip_.bus_reset(clock_);
    disks_.controller().bus_reset(clock_);
  }

  void instruction(std::uint16_t pc) {
    if (program_due_ && pc == kProgramStart) {
      program_due_ = false;
      start_program();
      pc = cpu_.instruction_address();
    }
    if (accelerate_ && cassette_.playing()) {
      tape_skip_.at_instruction(cpu_, cassette_.deck(), clock_, pc, peek_word(pc));
    }
    debug_.instruction(pc);
  }

  // ---- 177716 ----
  [[nodiscard]] std::uint16_t read_system_port() {
    std::uint16_t value = (fast_ ? kFastStart : kSlowStart) | kAlwaysSet;
    if (cassette_.playing()) {
      if (accelerate_) {
        tape_skip_.at_read(cpu_, cassette_.deck(), clock_);
      }
      if (cassette_.ear()) {
        value |= kTapeIn;
      }
    }
    if (keyboard_chip_.key() == K1801Vp014::kNoKey || clock_ - keyboard_chip_.key_since() < key_seen_after_) {
      value |= kKeyUp;
    }
    if (system_written_) {
      value |= kWritten;
    }
    system_written_ = false;
    polled_ = true;
    return value;
  }

  void write_system_port(std::uint16_t value, bool word) {
    system_written_ = true;
    if (fast_ && word && (value & kSelectPages) != 0) {
      pages_ = value;
      map_memory();
      return;
    }
    stop_disabled_ = fast_ && (value & kStopOff) != 0;
    const bool high = (value & kTapeHigh) != 0;
    beeper_.set_level(synth_, sound_time(), high);
    tape_sound_.set_level(synth_, sound_time(), high != ((value & kTapeLow) != 0));
    cassette_.output(high);
    cassette_.motor((value & kMotorOff) == 0);
  }

  // ---- 177714: two joysticks, and one of the sound boards ----
  void write_user_port(std::uint16_t value, bool word) {
    if (ay_fitted_) {
      // the port's outputs are inverted; a word selects a register and a byte writes it
      const auto inverted = static_cast<std::uint8_t>(~value & 0xFF);
      ay_.update(synth_, static_cast<int>(sound_time()));
      if (word) {
        ay_.select_register(inverted & 0x0F);
      } else {
        ay_.write(inverted);
      }
    } else if (covox_fitted_) {
      constexpr int kLevelsPerVolume = 32767 / 3 / 100;
      const auto level = [&](unsigned byte) {
        return static_cast<std::int32_t>(byte & 0xFF) * covox_volume_ * kLevelsPerVolume / 0xFF;
      };
      const std::int32_t left = level(value);
      const std::int32_t right = covox_stereo_ ? level(value >> 8u) : left;
      synth_.add_delta(sound_time(), left - covox_levels_[0], right - covox_levels_[1]);
      covox_levels_ = {left, right};
    }
  }

  // ---- the picture ----
  [[nodiscard]] std::size_t screen_page() const {
    if (!fast_) {
      return 1;
    }
    return kFirstScreenPage + ((palette_ & kSecondScreen) != 0 ? 1 : 0);
  }

  void draw_until(int clock) {
    const std::uint8_t* screen = ram_.data() + screen_page() * kPageSize;
    const auto& colours = kPalettes[fast_ ? (palette_ >> 8) & 0x0F : 0];
    video_.run_to(clock, [&](const K1801Vp037::Word& word) {
      std::uint32_t* out = framebuffer_.data() + static_cast<std::ptrdiff_t>(word.line + kTopBorder) * kVisibleDots +
                           kLeftBorder + static_cast<std::ptrdiff_t>(word.column) * kDotsPerWord;
      const int bits = word.shown ? screen[word.address] | (screen[word.address + 1] << 8) : 0;
      if (colour_) {
        for (int pixel = 0; pixel < kDotsPerWord / 2; ++pixel) {
          const std::uint32_t colour = colours[static_cast<std::size_t>((bits >> (2 * pixel)) & 3)];
          out[2 * pixel] = colour;
          out[2 * pixel + 1] = colour;
        }
      } else {
        for (int dot = 0; dot < kDotsPerWord; ++dot) {
          out[dot] = ((bits >> dot) & 1) != 0 ? kWhite : kBlack;
        }
      }
    });
  }

  // ---- a program put straight into memory ----
  // The machine is switched off and on, and the monitor, when it is ready, starts the program instead of the ROM.
  void set_program(std::span<const std::uint8_t> image, bool restored) {
    if (image.empty()) {
      program_.reset();
      program_due_ = false;
      return;
    }
    program_ = devices::read_bk_bin(image);
    if (!restored) {
      power_on();
    }
  }

  void start_program() {
    if (!program_) {
      return;
    }
    const devices::BkFile& file = *program_;
    for (std::size_t index = 0; index < file.data.size(); ++index) {
      poke(static_cast<std::uint16_t>(file.address + index), file.data[index]);
    }
    const auto length = static_cast<std::uint16_t>(file.data.size());
    std::uint16_t start = file.address;
    if (file.address <= kReturnAddress && file.address + file.data.size() > std::size_t{kReturnAddress} + 1) {
      start = static_cast<std::uint16_t>(peek_word(kReturnAddress) & 0xFFFE);
      cpu_.set_register(Cpu::kStackPointer, kReturnAddress + 2);
    }
    if (file.address > kLoadedLength) {
      poke_word(kLoadedAddress, file.address);
      poke_word(kLoadedLength, length);
    }
    if (file.address > kFoundLength) {
      poke_word(kFoundAddress, file.address);
      poke_word(kFoundLength, length);
    }
    cpu_.continue_at(start, peek_word(start));
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {membrane_ ? "bk0010" : "bk001001"}; }

  const bool fast_; // the BK-0011M
  const bool membrane_;
  Cpu cpu_;
  Vp128Station disks_;
  K1801Vp037 video_;
  K1801Vp014 keyboard_chip_;
  bk::Keyboard keyboard_;
  Cassette cassette_;
  ImageSlot program_slot_;
  Light light_{cassette_, disks_};
  SlotBay bay_;
  devices::OneBitBeeper beeper_{"beeper"};
  devices::OneBitBeeper tape_sound_{"tape_out"};
  devices::Ay3891x ay_;

  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> rom_;
  std::array<Block, kBlocks> blocks_{};
  std::vector<std::uint32_t> framebuffer_ =
      std::vector<std::uint32_t>(static_cast<std::size_t>(kVisibleDots) * kVisibleLines, kBlack);
  bool colour_ = true;

  bool accelerate_ = true;
  bool disk_fitted_ = false;
  std::size_t disk_rom_ = 0;
  std::optional<bk::Smk512> smk_;
  std::size_t smk_ram_ = 0; // where the board's begins
  std::array<Block, bk::Smk512::kSegments> smk_blocks_{};
  bool ay_fitted_ = false;
  bool covox_fitted_ = false;
  bool covox_stereo_ = false; // the upper byte is a second one, for the right
  int covox_volume_ = 0;
  std::array<std::int32_t, 2> covox_levels_{};
  std::array<std::size_t, kJoystickLines> joystick_buttons_{};
  std::uint16_t joystick_ = 0;      // set again at the start of every frame
  std::int64_t key_seen_after_ = 0; // how long a key is down before 177716 shows it

  std::uint16_t pages_ = 0;   // the BK-0011M's last write to 177716 that set them
  std::uint16_t palette_ = 0; // and to 177662
  bool system_written_ = false;
  bool stop_requested_ = false;
  bool stop_disabled_ = false;
  bool frame_interrupt_due_ = false; // this frame's is still to come
  bool frame_interrupt_ = false;

  std::optional<devices::BkFile> program_;
  bool program_due_ = false;

  Pdp11TapeSkip tape_skip_;
  Pdp11Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
};

class BkFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"bk",
                                "",
                                "Elektronika BK",
                                "Elektronika BK",
                                "Vitrine contributors",
                                "The Elektronika BK-0010 and its successors, the Soviet home computers with a PDP-11 "
                                "on a chip: 256x256 in four colours or 512x256, FOCAL and a BASIC compiler.",
                                "Elektronika",
                                1985};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Soviet 1801VM1 (a DEC PDP-11), 3 MHz", "1801VP1-037 gate array, 256x256 or 512x256 bitmap",
         "beeper and General Instrument AY-3-8910", "32K", "cassette, floppy disk (1801VP1-128)"},
        {"bk-0011m", "Soviet 1801VM1 (a DEC PDP-11), 4 MHz", "", "", "128K", ""},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model",
                      "The first machine with its flat keys, the one with a real keyboard and BASIC, or the last, with "
                      "128K and palettes.",
                      k0010v1Model, {{k0010Model, "BK-0010"}, {k0010v1Model, "BK-0010-01"}, {k0011Model, "BK-0011M"}});
      schema.add_enum("rom", "ROM",
                      "The language of the BK-0010 and the BK-0010-01. Either could be plugged into either. The "
                      "BK-0011M has its own BASIC.",
                      "basic", {{"focal", "FOCAL and the tests"}, {"basic", "BASIC"}});
      schema.add_bool(
          "disk", "Disk controller",
          "The floppy controller with two drives. On a BK-0010 its ROM and 16K of RAM take the place of the "
          "language: S160000 in the monitor starts a disk.",
          false);
      schema.add_enum("controller", "Disk controller's type",
                      "The usual one with one of its two ROMs, or AltPro's SMK-512, which has 512K of memory for the "
                      "programs that ask for it.",
                      "327", {{"327", "ROM 327"}, {"326", "ROM 326"}, {"smk512", "SMK-512"}});
      schema.add_enum("sound", "Sound board",
                      "What is plugged into the user's port beside the joysticks: an AY sound chip or a Covox.", "none",
                      {{"none", "None"}, {"ay", "AY-3-8910"}, {"covox", "Covox"}, {"covox-stereo", "Stereo Covox"}});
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
      schema.add_enum("monitor", "Monitor",
                      "In colour two dots make one of four colours; a black and white set shows all 512 of a line.",
                      "colour", {{"colour", "Colour"}, {"mono", "Black and white"}});
      schema.add_int("volume", "Sound volume", "The speaker.", 50, 0, 100);
      schema.add_int("port_volume", "Sound board volume", "The AY or the Covox on the user's port.", 75, 0, 100);
      schema.add_int("tape_volume", "Tape output volume", "The signal sent to the cassette recorder.", 0, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      const auto add = [&list](const RomPart& part, bool required) {
        list.push_back({part.firmware, part.label, required, {{part.sha1, part.size, part.label}}});
      };
      add(kMonitor, true);
      for (const RomPart& part : kBasic) {
        add(part, true);
      }
      add(kFocal, false);
      add(kTests, false);
      add(kDisk, false);
      add(kDisk326, false);
      add(kSmkRom, false);
      add(kBos, false);
      for (const RomPart& part : kBasic11) {
        add(part, false);
      }
      return list;
    }();
    return kFirmware;
  }

  std::vector<std::string> per_model_sync_keys() const override { return {"rom", "disk", "sound"}; }
  std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    return {{"rom", std::string(model == k0010Model ? "focal" : "basic")},
            {"disk", model == k0011Model},
            {"sound", std::string(model == k0011Model ? "ay" : "none")}};
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = bk::Keyboard::bindings();
    bindings["P1 Up"] = "Pad1 Up, Pad1 LStickUp";
    bindings["P1 Down"] = "Pad1 Down, Pad1 LStickDown";
    bindings["P1 Left"] = "Pad1 Left, Pad1 LStickLeft";
    bindings["P1 Right"] = "Pad1 Right, Pad1 LStickRight";
    bindings["P1 Fire"] = "Pad1 A";
    bindings["P1 Fire 2"] = "Pad1 B";
    bindings["P1 Fire 3"] = "Pad1 X";
    bindings["P1 Fire 4"] = "Pad1 Y";
    bindings["P2 Up"] = "Pad2 Up, Pad2 LStickUp";
    bindings["P2 Down"] = "Pad2 Down, Pad2 LStickDown";
    bindings["P2 Left"] = "Pad2 Left, Pad2 LStickLeft";
    bindings["P2 Right"] = "Pad2 Right, Pad2 LStickRight";
    bindings["P2 Fire"] = "Pad2 A";
    bindings["P2 Fire 2"] = "Pad2 B";
    bindings["P2 Fire 3"] = "Pad2 X";
    bindings["P2 Fire 4"] = "Pad2 Y";
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Bk>(params); }
};

} // namespace

const emu::CoreFactory& bk_factory() {
  static const BkFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
