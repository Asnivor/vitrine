// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Andrei I. Holub
// Derived from: MAME @ db241df3f0
//               src/mame/sinclair/next/specnext.cpp, specnext_dma.cpp, specnext_im2.cpp, specnext_ctc.cpp and
//               snapshot_nex.cpp (the registers, ports, resets and interrupts)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

// The ZX Spectrum Next: a Spectrum of 2020 with a Z80N at 3.5 to 28 MHz, 2 MB, sprites, a tilemap, Layer 2, a copper,
// a DMA and three sound chips. Everything is behind the Next's own registers: port &243B chooses one, &253B is its
// value, and NEXTREG writes one at once.
//
// It starts NextZXOS from the SD card, whose own files are its ROMs. Without a card its ROM is the 48K Spectrum's, and
// a .nex program goes straight into the memory. See docs/specnext.md.
//
// The clock counts 28 MHz, which everything in the Next divides.

#include "cores/specnext/specnext.h"

#include "common/least.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/image_file_slot.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "cores/specnext/copper.h"
#include "cores/specnext/divmmc.h"
#include "cores/specnext/file_calls.h"
#include "cores/specnext/keyboard.h"
#include "cores/specnext/memory.h"
#include "cores/specnext/multiface.h"
#include "cores/specnext/program_card.h"
#include "cores/specnext/timing.h"
#include "cores/specnext/video.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/z80ctc/z80ctc.h"
#include "devices/io/z80dma/z80dma.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/dac/dac8.h"
#include "devices/storage/hard_disk/disk_image.h"
#include "devices/storage/sd_card/fat32_files.h"
#include "devices/storage/sd_card/fat_volume.h"
#include "devices/storage/sd_card/sd_card.h"
#include "devices/storage/snapshot/nex/nex.h"

#include <algorithm>
#include <array>
#include <bit>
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
using devices::NexProgram;
using specnext::Copper;
using specnext::DivMmc;
using specnext::kMasterHz;
using specnext::Memory;
using specnext::Palette;
using specnext::Timing;
using specnext::Video;

constexpr std::uint8_t kFloating = 0xFF;
constexpr std::int64_t kNever = Copper::kNever;
constexpr int kSlowestStep = 8; // clocks in a cycle of the CPU's at 3.5 MHz
constexpr int kFastest = 3;     // 28 MHz, where memory needs one more cycle to be read
constexpr int kAyHz = 1'750'000;
constexpr int kPrescalerClocks = 32; // of the DMA's 875 kHz

// The copper counts a line from 12 pixels before the picture's first, and so does the line that programs read.
constexpr int kLineLead = 12;
constexpr int kLineInterruptColumn = 255;

constexpr std::uint8_t kMachineId = 0x08;   // an emulator
constexpr std::uint8_t kCoreVersion = 0x32; // 3.02.04
constexpr std::uint8_t kCoreSubVersion = 0x04;

// A program from a .nex starts when BASIC has set up its variables, at 28 MHz.
constexpr int kStartFrames = 40;

// The hardware's own interrupt mode has a vector for each of these; the lowest number goes first.
constexpr int kLineInterrupt = 0;
constexpr int kCtcInterrupt = 3; // to 6
constexpr int kUlaInterrupt = 11;

// The registers with something to them. The rest only keep what is written.
enum Reg : std::uint8_t {
  kRegMachineId = 0x00,
  kRegVersion = 0x01,
  kRegReset = 0x02,
  kRegMachine = 0x03,
  kRegConfigBank = 0x04,
  kRegPeripheral1 = 0x05,
  kRegPeripheral2 = 0x06,
  kRegSpeed = 0x07,
  kRegPeripheral3 = 0x08,
  kRegPeripheral4 = 0x09,
  kRegPeripheral5 = 0x0A,
  kRegSubVersion = 0x0E,
  kRegBoard = 0x0F,
  kRegCore = 0x10,
  kRegLayer2Bank = 0x12,
  kRegLayer2ShadowBank = 0x13,
  kRegTransparent = 0x14,
  kRegLayers = 0x15,
  kRegClipLayer2 = 0x18,
  kRegClipTilemap = 0x1B,
  kRegClipControl = 0x1C,
  kRegLineHigh = 0x1E,
  kRegLineLow = 0x1F,
  kRegRaiseInterrupt = 0x20,
  kRegLineInterrupt = 0x22,
  kRegLineInterruptLow = 0x23,
  kRegStoredPalette = 0x28,
  kRegDacLeft = 0x2C,
  kRegDacMono = 0x2D,
  kRegDacRight = 0x2E,
  kRegSprite = 0x34,
  kRegSpriteFirst = 0x35,
  kRegSpriteLast = 0x39,
  kRegPaletteIndex = 0x40,
  kRegPalette = 0x41,
  kRegUlaNextFormat = 0x42,
  kRegPaletteControl = 0x43,
  kRegPalette9 = 0x44,
  kRegFallback = 0x4A,
  kRegSpriteTransparent = 0x4B,
  kRegTileTransparent = 0x4C,
  kRegFirstPage = 0x50,
  kRegLastPage = 0x57,
  kRegCopperData = 0x60,
  kRegCopperLow = 0x61,
  kRegCopperControl = 0x62,
  kRegCopperData16 = 0x63,
  kRegLineOffset = 0x64,
  kRegUlaControl = 0x68,
  kRegDisplayControl = 0x69,
  kRegTilemapBase = 0x6E,
  kRegTilesBase = 0x6F,
  kRegLayer2Control = 0x70,
  kRegSpriteNextFirst = 0x75,
  kRegSpriteNextLast = 0x79,
  kRegUser = 0x7F,
  kRegPorts = 0x82, // to &85
  kRegBusPorts = 0x86,
  kRegAlternativeRom = 0x8C,
  kRegPaging = 0x8E,
  kRegMapping = 0x8F,
  kRegKeys0 = 0xB0,
  kRegKeys1 = 0xB1,
  kRegDivMmcRestarts = 0xB8, // to &BB: where it comes in by itself
  kRegInterruptControl = 0xC0,
  kRegNmiReturnLow = 0xC2,
  kRegNmiReturnHigh = 0xC3,
  kRegInterruptEnable = 0xC4,
  kRegCtcEnable = 0xC5,
  kRegInterruptStatus = 0xC8,
  kRegCtcStatus = 0xC9,
};

// Register &08
constexpr int kUnlockPaging = 0x80;
constexpr int kNoContention = 0x40;
constexpr int kStereoAcb = 0x20;
constexpr int kSpeakerOn = 0x10;
constexpr std::uint8_t kRomPage = 0xFF; // in the registers for the lowest two pages
constexpr std::uint8_t kReturn = 0xC9;  // RET
constexpr int kCarryFlag = 0x01;
constexpr int kZeroFlag = 0x40;
constexpr int kCallCycles = 4000; // about what NextZXOS takes for a call, and for each byte from the card
constexpr int kCyclesForByte = 20;
constexpr int kDacsOn = 0x08;
constexpr int kTimexReads = 0x04;
constexpr int kThreeAys = 0x02;

// Register &02, asked for or going on
constexpr int kMultifaceNmi = 0x08;
constexpr int kDivMmcNmi = 0x04;
// Register &06: the buttons that may ask for them
constexpr int kDriveButtonOn = 0x10;
constexpr int kNmiButtonOn = 0x08;
constexpr int kEntersByItself = 0x10; // register &0A: divMMC
constexpr int kStacklessNmi = 0x08;   // register &C0

// Registers &82 to &85: a bit for each kind of port, on when set.
enum PortKind {
  kPortTimex = 0,
  kPort7ffd = 1,
  kPortDffd = 2,
  kPort1ffd = 3,
  kPortDma = 5,
  kPortJoystick1 = 6,
  kPortJoystick2 = 7,
  kPortDivMmc = 8,
  kPortMultiface = 9,
  kPortI2c = 10,
  kPortSpi = 11,
  kPortUart = 12,
  kPortMouse = 13,
  kPortSprites = 14,
  kPortLayer2 = 15,
  kPortAy = 16,
  kPortDacSoundrive1 = 17,
  kPortDacSoundrive2 = 18,
  kPortDacStereoAd = 19,
  kPortDacStereoBc = 20,
  kPortDacMonoAdFb = 21,
  kPortDacMonoBc = 22,
  kPortDacMonoAdDf = 23,
  kPortUlaPlus = 24,
  kPortZ80Dma = 25,
  kPortEff7 = 26,
  kPortCtc = 27,
};

// The bits that can be read back of the registers that only keep them; the others read as 0.
constexpr std::array<std::uint8_t, 256> readable_bits() {
  std::array<std::uint8_t, 256> bits{};
  struct Range {
    int first;
    int last;
    std::uint8_t mask;
  };
  constexpr Range kRanges[] = {
      {0x05, 0x05, 0xFF}, {0x06, 0x06, 0xFF}, {0x09, 0x09, 0xF7}, {0x0A, 0x0A, 0xDB}, {0x0B, 0x0B, 0xB1},
      {0x12, 0x13, 0x7F}, {0x14, 0x17, 0xFF}, {0x23, 0x23, 0xFF}, {0x26, 0x27, 0xFF}, {0x2F, 0x2F, 0x03},
      {0x30, 0x33, 0xFF}, {0x40, 0x40, 0xFF}, {0x42, 0x43, 0xFF}, {0x4A, 0x4B, 0xFF}, {0x4C, 0x4C, 0x0F},
      {0x64, 0x64, 0xFF}, {0x68, 0x68, 0xFD}, {0x6A, 0x6A, 0x3F}, {0x6B, 0x6C, 0xFF}, {0x6E, 0x6F, 0xBF},
      {0x70, 0x70, 0x3F}, {0x71, 0x71, 0x01}, {0x7F, 0x80, 0xFF}, {0x81, 0x81, 0x73}, {0x82, 0x84, 0xFF},
      {0x85, 0x85, 0x8F}, {0x86, 0x88, 0xFF}, {0x89, 0x89, 0x8F}, {0x8A, 0x8A, 0x3F}, {0x90, 0x90, 0xFC},
      {0x91, 0x92, 0xFF}, {0x93, 0x93, 0x0F}, {0xA0, 0xA0, 0x39}, {0xA2, 0xA2, 0xDD}, {0xA8, 0xA8, 0x01},
      {0xB8, 0xBB, 0xFF}, {0xC0, 0xC0, 0xE9}, {0xC2, 0xC3, 0xFF}, {0xC6, 0xC6, 0x77}, {0xCC, 0xCC, 0x83},
      {0xCD, 0xCD, 0xFF}, {0xCE, 0xCE, 0x77}, {0xD8, 0xD8, 0x01}, {0xD9, 0xD9, 0xFF}};
  for (const Range& range : kRanges) {
    for (int number = range.first; number <= range.last; ++number) {
      bits[static_cast<std::size_t>(number)] = range.mask;
    }
  }
  return bits;
}
constexpr auto kReadable = readable_bits();

// What a joystick socket is set to be, by register &05's three bits for each.
struct JoystickMode {
  const char* id;
  const char* name;
};
constexpr std::array<JoystickMode, 7> kJoystickModes{{{"Sinclair2", "Sinclair 2 (keys 6 to 0)"},
                                                      {"Kempston1", "Kempston 1 (port 1F)"},
                                                      {"Cursor", "Cursor (keys 5 to 8 and 0)"},
                                                      {"Sinclair1", "Sinclair 1 (keys 1 to 5)"},
                                                      {"Kempston2", "Kempston 2 (port 37)"},
                                                      {"MegaDrive1", "Mega Drive pad 1 (port 1F)"},
                                                      {"MegaDrive2", "Mega Drive pad 2 (port 37)"}}};

class SpecNext;

struct Link {
  SpecNext* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t /*address*/) {}
  void IRQCallback() {}
  void NMICallback();
  void IRQACKCallback();
  void WriteNextRegister(std::uint8_t number, std::uint8_t value);
  void OnRetn();
};
using Cpu = devices::Z80<Link, true>;

class SpecNext final : public MachineBase, private OnScreenKeyboard, private DriveLight {
  friend struct Link;

public:
  explicit SpecNext(const CoreCreateParams& params)
      : MachineBase("ZX Spectrum Next", kMasterHz, specnext::kLongestFrame), cpu_(Link{this}),
        video_(registers_, memory_.all()), keyboard_(controller_),
        program_slot_({"program", "Program", {"nex"}, false},
                      [this](std::shared_ptr<devices::DiskImage> image, bool restored) {
                        change_program(std::move(image), restored);
                      }),
        card_slot_({"sd",
                    "SD card",
                    {"img"},
                    false,
                    "No SD card is in, so this Next runs only a 48K Spectrum's BASIC. Its own system, NextZXOS, is on "
                    "the card: put an image of the official distribution in the SD card slot."},
                   [this](std::shared_ptr<devices::DiskImage> image, bool restored) {
                     change_card(std::move(image), restored);
                   }),
        debug_(cpu_, [this](std::uint16_t address) { return memory_.read(address); }),
        bus_([this](std::uint16_t address) { return memory_.read(address); },
             [this](std::uint16_t address, std::uint8_t value) { memory_.write(address, value); }) {
    load_roms(params);
    sixty_hz_ = params.sync_settings.get_string("refresh") == "60";
    full_start_ = params.sync_settings.get_string("start") == "full";
    if (full_start_ && !has_boot_rom_) {
      throw std::runtime_error("This start needs the ZX Spectrum Next's boot ROM: see the firmware manager.");
    }
    joystick_modes_ = {joystick_mode(params.sync_settings.get_string("joystick_1")),
                       joystick_mode(params.sync_settings.get_string("joystick_2"))};
    add_controls();
    wire_chips();
    bay_.attach(card_slot_);
    program_slot_.make_cards({specnext::is_card_image,
                              [](std::span<const emu::NamedFile> files) {
                                for (const emu::NamedFile& file : files) {
                                  if (files.size() == 1 && !devices::is_nex(file.data)) {
                                    static_cast<void>(devices::read_nex(file.data)); // which says what is wrong with it
                                  }
                                }
                                return specnext::card_with(files);
                              },
                              "This holds no .nex program for the ZX Spectrum Next."});
    bay_.attach(program_slot_);

    add_domain(ram_domain_);
    add_domain(bus_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<DriveLight>(*this);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
    timing_ = specnext::timing_for(machine_timing_, sixty_hz_);
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    sample_controls(input);
    card_used_ = false;
    begin_picture(flags.render_video);
    if (start_in_ > 0 && --start_in_ == 0) {
      start_program();
    }
    const int length = timing_.frame_length();
    while (frame_cycle_ < length) {
      if (clock_ >= next_event_) {
        run_events();
      }
      if (dma_.enabled() && dma_step()) {
        continue;
      }
      if (stall_ > 0) {
        --stall_;
      } else {
        cpu_.FlagI = interrupt_;
        cpu_.ExecuteOne();
        if (reset_wanted_ != ResetKind::kNone) {
          reset_from_program();
        }
      }
      advance_clock(step_);
    }
    if (reset_wanted_ != ResetKind::kNone) { // the copper's or the DMA's
      reset_from_program();
    }
    video_.end_frame();
    for (auto& chip : sound_) {
      chip.end_frame(synth_, length);
    }
    return end_frame(flags, length);
  }

  [[nodiscard]] VideoView video() const override { return video_.view(); }
  [[nodiscard]] Rational refresh_rate() const override {
    return {static_cast<std::uint64_t>(kMasterHz), static_cast<std::uint64_t>(timing_.frame_length())};
  }

  void put_settings(const SettingsValues& settings) override {
    for (auto& chip : sound_) {
      chip.set_volume(static_cast<int>(settings.get_int("volume")));
    }
    beeper_.set_volume(static_cast<int>(settings.get_int("beeper_volume")));
    const int dac = static_cast<int>(settings.get_int("dac_volume"));
    dac_ad_.set_volume(dac);
    dac_bc_.set_volume(dac);
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    program_slot_.sync_state(archive);
    card_slot_.sync_state(archive);
    archive.section("specnext", 3, [&] {
      if (archive.section_version() >= 2) {
        files_.sync_state(archive);
      }
      archive.sync_array("registers", std::span(registers_));
      archive.sync("register", register_);
      archive.sync("machine_timing", machine_timing_);
      archive.sync("frame_pixels", timing_.line_pixels);
      archive.sync("frame_lines", timing_.lines);
      archive.sync("reset_kind", reset_kind_);
      archive.sync("start_in", start_in_);
      archive.sync("has_system", has_system_);
      archive.sync("machine_type", machine_type_);
      archive.sync("timing_locked", timing_locked_);
      archive.sync("setting_up", setting_up_);
      archive.sync("nmi", nmi_);
      archive.sync("nmi_bytes", nmi_bytes_);
      archive.sync("nmi_stackless", nmi_stackless_);
      archive.sync("nmi_buttons", nmi_held_);
      archive.sync("card_byte", card_byte_);
      archive.sync("card_used", card_used_);
      divmmc_.sync_state(archive);
      multiface_.sync_state(archive);
      card_.sync_state(archive);
      archive.sync("stall", stall_);
      archive.sync("last_fetch", last_fetch_);
      archive.sync("timex", timex_);
      archive.sync("ear", ear_);
      archive.sync("palette_second_byte", palette_second_byte_);
      archive.sync("palette_first", palette_first_);
      archive.sync("ula_plus_mode", ula_plus_mode_);
      archive.sync("ula_plus_index", ula_plus_index_);
      archive.sync("copper_address", copper_address_);
      archive.sync("copper_first", copper_first_);
      archive.sync("ay", ay_);
      if (archive.section_version() >= 3) {
        archive.sync_array("ay_sides", std::span(ay_sides_));
      }
      archive.sync("dma_due", dma_due_);
      archive.sync("dma_exact", dma_exact_);
      archive.sync("ctc_enabled", ctc_enabled_);
      archive.sync("asking", asking_);
      archive.sync("in_service", in_service_);
      archive.sync("raised", raised_);
      archive.sync("pulse_end", pulse_end_);
      archive.sync("vector", vector_);
      archive.sync("mouse_x", mouse_x_);
      archive.sync("mouse_y", mouse_y_);
      cpu_.sync_state(archive);
      memory_.sync_state(archive);
      video_.sync_state(archive);
      copper_.sync_state(archive);
      ctc_.sync_state(archive);
      dma_.sync_state(archive);
      for (auto& chip : sound_) {
        chip.sync_state(archive);
      }
      beeper_.sync_state(archive);
      dac_ad_.sync_state(archive);
      dac_bc_.sync_state(archive);
    });
    if (archive.is_reading()) {
      set_speed();
      update_divmmc();
      set_sound_mode();
      dma_.set_exact_length(dma_exact_);
      update_interrupt();
    }
  }

private:
  enum class ResetKind : std::uint8_t { kNone, kSoft, kHard };

  // ---- power and reset ----
  void load_roms(const CoreCreateParams& params) {
    const auto rom = params.firmware ? params.firmware("specnext.rom48") : std::nullopt;
    if (!rom || rom->size() != Memory::kRomSize) {
      throw std::runtime_error("The ZX Spectrum Next needs the 48K Spectrum's ROM: see the firmware manager.");
    }
    basic_ = *rom;
    const auto boot = params.firmware("specnext.boot");
    has_boot_rom_ = boot && boot->size() == Memory::kPageSize;
    if (has_boot_rom_) {
      memory_.load_boot_rom(*boot);
    }
  }

  // Puts the ROMs in the memory, as the Next's firmware does at every start. Without NextZXOS there is one ROM: it is
  // in the places of all four, and of both alternatives.
  void place_roms() {
    has_system_ = program_.empty() && (full_start_ ? card_.inserted() : place_system());
    for (int number = 0; number < 8 && !has_system_; ++number) {
      if (number != kDivMmcRom && number != kMultifaceRom) {
        memory_.load_rom(number, basic_);
      }
    }
  }

  // The ROMs from the card, where NextZXOS and its emulators have them. The Multiface's and the alternative ones may be
  // missing.
  bool place_system() {
    const devices::DiskImage* card = card_slot_.image();
    if (card == nullptr) {
      return false;
    }
    const auto file = [card](std::string_view name, std::size_t size) {
      auto bytes = devices::read_fat32_file(*card, "machines/next/" + std::string(name), size);
      bytes.resize(bytes.size() == size ? size : 0);
      return bytes;
    };
    const auto system = file("enNextZX.rom", 4 * Memory::kRomSize);
    const auto divmmc = file("enNxtmmc.rom", Memory::kPageSize);
    if (system.empty() || divmmc.empty()) {
      return false;
    }
    const std::span<const std::uint8_t> roms(system);
    for (int number = 0; number < 4; ++number) {
      memory_.load_rom(number, roms.subspan(static_cast<std::size_t>(number) * Memory::kRomSize, Memory::kRomSize));
    }
    memory_.load_rom(kDivMmcRom, divmmc);
    memory_.load_rom(kMultifaceRom, file("enNextMf.rom", Memory::kPageSize));
    const auto alternative = file("enAltZX.rom", 2 * Memory::kRomSize);
    if (!alternative.empty()) {
      memory_.load_rom(6, std::span(alternative).first(Memory::kRomSize));
      memory_.load_rom(7, std::span(alternative).last(Memory::kRomSize));
    }
    return true;
  }

  void wire_chips() {
    for (auto& chip : sound_) {
      chip.set_variant(devices::Ay3891x::Variant::YM2149);
      chip.init_variable(kAyHz, kMasterHz);
    }
    ctc_.set_zero_count_listener(
        [](void* context, int channel, std::int64_t cycle) {
          static_cast<SpecNext*>(context)->timer_output(channel, cycle);
        },
        this);
    dma_.set_next(true);
  }

  void power_on() override {
    memory_.power_on();
    place_roms();
    video_.palette().reset();
    registers_.fill(0);
    registers_[kRegPeripheral1] = static_cast<std::uint8_t>(joystick_bits() | (sixty_hz_ ? 0x04 : 0));
    registers_[kRegPeripheral2] = 0xA0;
    registers_[kRegPeripheral3] = kSpeakerOn;
    registers_[kRegPeripheral5] = 0x11;
    registers_[kRegUser] = 0xFF;
    registers_[0x89] = 0x8F;
    registers_[0x8A] = 0x3F;
    std::fill_n(registers_.begin() + kRegBusPorts, 3, std::uint8_t{0xFF});
    setting_up_ = full_start_ && has_system_;
    if (has_system_ && !setting_up_) { // what the firmware sets from the card's CONFIG.INI
      registers_[kRegPeripheral2] |= kDriveButtonOn | kNmiButtonOn;
      registers_[kRegPeripheral3] |= kDacsOn | kTimexReads | kThreeAys;
    } else if (!has_system_) {
      registers_[kRegPeripheral5] = 0x01; // no divMMC to come in
    }
    machine_timing_ = specnext::kTimingPlus3;
    machine_type_ = specnext::kTimingPlus3;
    timing_locked_ = false;
    multiface_.set_type(specnext::Multiface::kPlus3);
    mouse_x_ = 0;
    mouse_y_ = 0;
    set_standard_palettes();
    restart(ResetKind::kHard);
  }
  void reset_line() override { restart(ResetKind::kSoft); }

  void restart(ResetKind kind) {
    if (kind == ResetKind::kHard) {
      reset_kind_ = setting_up_ ? 4 : 2; // with the firmware's part done, the reset after it is done too
    } else {
      reset_kind_ = reset_kind_ == 4 ? 2 : 1;
    }
    // kept over a reset: the settings of the machine, not of the program
    const auto before = registers_;
    registers_.fill(0);
    for (const int kept : {0x04, 0x05, 0x06, 0x08, 0x09, 0x0A, 0x7F, 0x80, 0x81, 0x86, 0x87, 0x88, 0x89, 0x8A}) {
      registers_[static_cast<std::size_t>(kept)] = before[static_cast<std::size_t>(kept)];
    }
    registers_[kRegPeripheral3] &= static_cast<std::uint8_t>(~kNoContention);
    registers_[kRegPeripheral4] &= 0xEF;
    registers_[0x0B] = 0x01;
    registers_[kRegLayer2Bank] = 8;
    registers_[kRegLayer2ShadowBank] = 11;
    registers_[kRegTransparent] = 0xE3;
    registers_[kRegUlaNextFormat] = 0x07;
    registers_[kRegFallback] = 0xE3;
    registers_[kRegSpriteTransparent] = 0xE3;
    registers_[kRegTileTransparent] = 0x0F;
    registers_[kRegTilemapBase] = 0x2C;
    registers_[kRegTilesBase] = 0x0C;
    std::fill_n(registers_.begin() + kRegPorts, 3, std::uint8_t{0xFF});
    registers_[kRegPorts + 3] = 0x8F;
    registers_[kRegDivMmcRestarts] = 0x83;
    registers_[kRegDivMmcRestarts + 1] = 0x01;
    registers_[kRegDivMmcRestarts + 3] = 0xCD;

    memory_.reset();
    memory_.set_machine(machine_type_);
    memory_.set_config(setting_up_, registers_[kRegConfigBank]);
    memory_.set_boot_rom(setting_up_);
    divmmc_.reset();
    multiface_.reset();
    card_.select(false);
    card_byte_ = kFloating;
    nmi_ = 0;
    nmi_bytes_ = 0;
    nmi_stackless_ = false;
    cpu_.SetNonMaskableInterrupt(false);
    update_divmmc();
    video_.reset();
    copper_.reset();
    ctc_.reset();
    dma_.reset();
    dma_due_ = 0;
    dma_exact_ = true;
    dma_.set_exact_length(true);
    register_ = 0x24;
    timex_ = 0;
    palette_second_byte_ = false;
    palette_first_ = 0;
    ula_plus_mode_ = 0;
    ula_plus_index_ = 0;
    copper_address_ = 0;
    copper_first_ = 0;
    ay_sides_.fill(0x03);
    ctc_enabled_ = 0;
    asking_ = 0;
    in_service_ = 0;
    raised_ = 0;
    pulse_end_ = 0;
    vector_ = kFloating;
    stall_ = 0;
    last_fetch_ = 0;
    silence();
    cpu_.ResetLine();
    set_speed();
    set_sound_mode();
    start_in_ = 0;
    if (!program_.empty()) {
      // it runs without an operating system: a reset starts the program again
      registers_[kRegSpeed] = kFastest;
      set_speed();
      start_in_ = kStartFrames;
    }
    line_interrupt_at_ = kNever;
    copper_frame_at_ = kNever;
    schedule();
    update_interrupt();
  }

  void silence() {
    const int now = sound_now();
    ay_ = 0;
    for (auto& chip : sound_) {
      chip.update(synth_, now);
      chip.reset();
      chip.select_register(7);
      chip.write(0xFF); // every tone and noise off
      chip.select_register(0);
    }
    const auto time = static_cast<std::uint32_t>(now);
    dac_ad_.set_both(synth_, time, 0x80);
    dac_bc_.set_both(synth_, time, 0x80);
    beeper_.set_level(synth_, time, false);
    ear_ = false;
  }

  // Register &02's resets, asked for by an instruction that has now finished with the bus.
  void reset_from_program() {
    const ResetKind kind = reset_wanted_;
    reset_wanted_ = ResetKind::kNone;
    if (kind == ResetKind::kHard) {
      power_on();
    } else {
      reset_line();
    }
  }

  // The colours that NextZXOS and the loader of .nex files begin with: the Spectrum's for the ULA, and each number as
  // its own colour for the other layers.
  void set_standard_palettes() {
    static constexpr std::uint8_t kSpectrum[16] = {0x00, 0x02, 0xA0, 0xA2, 0x14, 0x16, 0xB4, 0xB6,
                                                   0x00, 0x03, 0xE0, 0xE7, 0x1C, 0x1F, 0xFC, 0xFF};
    for (int palette = 0; palette < 8; ++palette) {
      const bool ula = (palette & 3) == Palette::kUla;
      for (int index = 0; index < 256; ++index) {
        const std::uint8_t colour = ula ? kSpectrum[index & 15] : static_cast<std::uint8_t>(index);
        video_.palette().set(palette, index, Palette::widen(colour));
      }
    }
  }

  // ---- .nex programs ----
  // It is on a card of its own, with the files that came with it. That card is in the socket while the program is.
  void change_program(std::shared_ptr<devices::DiskImage> image, bool restored) {
    program_.clear();
    program_path_.clear();
    if (image != nullptr) {
      program_path_ = specnext::program_on(*image);
      const devices::FatVolume volume(std::as_const(*image));
      if (const auto file = volume.find(program_path_); file && !program_path_.empty()) {
        program_.resize(file->size);
        program_.resize(volume.read(*file, 0, program_));
      }
    }
    nex_ = program_.empty() ? NexProgram{} : devices::read_nex(program_);
    files_.insert(program_.empty() ? nullptr : image);
    card_.insert(program_.empty() ? system_card_ : std::move(image));
    if (!restored && !program_.empty()) {
      power_on();
    }
  }

  // ---- the SD card ----
  // A card with an operating system starts it, unless one is running already: then it is a card like any other.
  void change_card(std::shared_ptr<devices::DiskImage> image, bool restored) {
    const bool starts = image != nullptr && !restored && !has_system_ && program_.empty();
    system_card_ = std::move(image);
    if (program_.empty()) {
      card_.insert(system_card_);
    }
    if (starts) {
      power_on();
    }
  }

  // Port &E7 chooses what the SPI bus reaches: FE is the card. The second socket is empty.
  void select_card(std::uint8_t value) {
    const bool swapped = (registers_[kRegPeripheral5] & 0x20) != 0;
    card_.select((value & 3) == (swapped ? 1 : 2));
  }
  // A read of port &EB gives the byte that came with the last one sent, and sends FF for the next.
  std::uint8_t exchange(std::uint8_t value) {
    card_used_ = true;
    return std::exchange(card_byte_, card_.exchange(value));
  }

  // ---- divMMC, the Multiface and NMIs ----
  void update_divmmc() {
    const bool there = port_on(kPortDivMmc);
    divmmc_enters_ = there && (registers_[kRegPeripheral5] & kEntersByItself) != 0;
    if (!divmmc_enters_) {
      divmmc_.leave();
    }
    memory_.set_divmmc(there && divmmc_.in(), divmmc_.ram_for_rom(), divmmc_.page());
  }
  void update_multiface() { memory_.set_multiface(multiface_.in()); }

  // The rest of a fetch below &4000, where divMMC and the Multiface come in and go out.
  std::uint8_t fetch_low(std::uint16_t address) {
    if (address == 0x0008 && !program_.empty() && start_in_ == 0 && memory_.page(0) == kRomPage && answer_call()) {
      return kReturn;
    }
    if (address == 0x0066 && !multiface_.in()) {
      multiface_.fetch_nmi();
      update_multiface();
    }
    if (!divmmc_enters_) {
      return memory_.read(address);
    }
    const DivMmc::EntryPoints entries{registers_[kRegDivMmcRestarts], registers_[kRegDivMmcRestarts + 1],
                                      registers_[kRegDivMmcRestarts + 2], registers_[kRegDivMmcRestarts + 3]};
    if (divmmc_.begin_fetch(address, entries, memory_.rom3(address))) {
      update_divmmc();
    }
    const std::uint8_t opcode = memory_.read(address);
    if (divmmc_.end_fetch()) {
      update_divmmc();
    }
    return opcode;
  }

  void ask_nmi(int which) {
    if (setting_up_ || nmi_ != 0) {
      return;
    }
    nmi_ = static_cast<std::uint8_t>(which);
    if (which == kMultifaceNmi) {
      multiface_.press();
    } else {
      divmmc_.press_button();
    }
    cpu_.SetNonMaskableInterrupt(true);
  }

  // Register &C0 bit 3: the address to go back to is in registers &C2 and &C3, and the stack isn't touched.
  void accept_nmi() {
    nmi_stackless_ = (registers_[kRegInterruptControl] & kStacklessNmi) != 0;
    nmi_bytes_ = nmi_stackless_ ? 2 : 0;
  }
  void return_from_nmi() {
    nmi_ = 0;
    nmi_stackless_ = false;
    cpu_.SetNonMaskableInterrupt(false);
    multiface_.leave();
    divmmc_.leave();
    update_multiface();
    update_divmmc();
  }

  // What the Multiface reads of the paging ports.
  [[nodiscard]] std::uint8_t multiface_answer(std::uint16_t port) const {
    if (multiface_.type() != specnext::Multiface::kPlus3) {
      return static_cast<std::uint8_t>(((memory_.port_7ffd() & 8) << 4) | 0x7F);
    }
    switch (port >> 12) {
    case 0x1:
      return memory_.port_1ffd();
    case 0x7:
      return memory_.port_7ffd();
    case 0xD:
      return memory_.port_dffd();
    case 0xE:
      return memory_.port_eff7() & 0xC0;
    default:
      return static_cast<std::uint8_t>(video_.border());
    }
  }

  // ---- emu::DriveLight ----
  [[nodiscard]] bool light_on() const override { return card_used_; }
  [[nodiscard]] std::string light_label() const override { return "SD card"; }

  // A program calls NextZXOS for its files with RST 8 and the call's number after it. The ROM has no such numbers: its
  // own, for BASIC's messages, are below &80 or &FF.
  bool answer_call() {
    using specnext::FileCalls;
    const std::uint16_t stack = cpu_.reg16(Cpu::SPl, Cpu::SPh);
    const auto above = static_cast<std::uint16_t>(stack + 1);
    const auto from = static_cast<std::uint16_t>(memory_.read(stack) | (memory_.read(above) << 8));
    const std::uint8_t number = memory_.read(from);
    if (number < FileCalls::kFirst || number > FileCalls::kLast) {
      return false;
    }
    const auto back = static_cast<std::uint16_t>(from + 1);
    memory_.write(stack, static_cast<std::uint8_t>(back));
    memory_.write(above, static_cast<std::uint8_t>(back >> 8));

    FileCalls::Registers r;
    const std::uint16_t af = cpu_.reg16(Cpu::F, Cpu::A);
    r.a = static_cast<std::uint8_t>(af >> 8);
    r.bc = cpu_.reg16(Cpu::C, Cpu::B);
    r.de = cpu_.reg16(Cpu::E, Cpu::D);
    r.hl = cpu_.reg16(Cpu::L, Cpu::H);
    r.ix = cpu_.reg16(Cpu::Ixl, Cpu::Ixh);
    r.de2 = cpu_.reg16(Cpu::E_s, Cpu::D_s);
    r.hl2 = cpu_.reg16(Cpu::L_s, Cpu::H_s);
    const FileCalls::Answer answer = files_.call(number, r);
    if (answer.streaming != FileCalls::Streaming::kNone) {
      stream_blocks(answer);
    }
    cpu_.set_reg16(Cpu::F, Cpu::A,
                   static_cast<std::uint16_t>((r.a << 8) | (r.a == 0 ? kZeroFlag : 0) | (r.carry ? kCarryFlag : 0)));
    cpu_.set_reg16(Cpu::C, Cpu::B, r.bc);
    cpu_.set_reg16(Cpu::E, Cpu::D, r.de);
    cpu_.set_reg16(Cpu::L, Cpu::H, r.hl);
    card_used_ = true;
    stall_ += kCallCycles + static_cast<int>(answer.bytes) * kCyclesForByte;
    return true;
  }

  // The card gives one block after another, for the program to read from port &EB.
  void stream_blocks(const specnext::FileCalls::Answer& answer) {
    const auto command = [this](int number, std::uint32_t argument) {
      static_cast<void>(exchange(static_cast<std::uint8_t>(0x40 | number)));
      for (int shift = 24; shift >= 0; shift -= 8) {
        static_cast<void>(exchange(static_cast<std::uint8_t>(argument >> shift)));
      }
      static_cast<void>(exchange(0xFF));
    };
    card_.select(true);
    if (answer.streaming == specnext::FileCalls::Streaming::kStop) {
      command(12, 0);
      card_.select(false);
      return;
    }
    // what a system does with a card before it uses it
    command(0, 0);
    command(55, 0);
    command(41, 0x40000000);
    command(18, answer.block);
    constexpr int kPatience = 1024;
    constexpr std::uint8_t kBlockStart = 0xFE;
    for (int tries = 0; answer.waits && tries < kPatience && exchange(0xFF) != kBlockStart; ++tries) {
    }
  }

  // Does what NextZXOS's loader does, at once.
  void start_program() {
    const NexProgram& program = nex_;
    if (!program.keeps_registers) {
      set_standard_palettes();
      write_register(kRegSpeed, kFastest, clock_);
      write_register(kRegPeripheral3, kUnlockPaging | kNoContention | kSpeakerOn | kDacsOn | kThreeAys, clock_);
      reset_registers();
    }
    memory_.write_123b(0);
    write_timex(0);
    for (int address = 0x5800; address < 0x5B00; ++address) { // black, until the program draws
      memory_.write(static_cast<std::uint16_t>(address), 0);
    }
    auto ram = memory_.ram();
    // BASIC's variables, which the ROM's routines need. A program made for an emulator may bring zeros for them.
    constexpr std::size_t kVariables = 5 * 0x4000 + 0x1C00;
    constexpr std::size_t kVariablesSize = 0xB6;
    const auto variables = ram.subspan(kVariables, kVariablesSize);
    const std::vector<std::uint8_t> before(variables.begin(), variables.end());
    for (const NexProgram::Block& block : program.blocks) {
      const std::size_t at = static_cast<std::size_t>(block.bank) * 0x4000 + block.offset;
      if (at + block.data.size() <= ram.size()) {
        std::ranges::copy(block.data, ram.begin() + static_cast<std::ptrdiff_t>(at));
      }
    }
    if (std::ranges::all_of(variables, [](std::uint8_t byte) { return byte == 0; })) {
      std::ranges::copy(before, variables.begin());
    }
    show_program_screen(program);
    video_.set_border(program.border);
    write_register(kRegLastPage - 1, static_cast<std::uint8_t>(program.entry_bank * 2), clock_);
    write_register(kRegLastPage, static_cast<std::uint8_t>(program.entry_bank * 2 + 1), clock_);
    if (program.program_counter == 0) {
      return;
    }
    cpu_.Reset();
    cpu_.DiscardResetSequence();
    cpu_.set_reg16(Cpu::SPl, Cpu::SPh, program.stack_pointer);
    cpu_.set_reg16(Cpu::PCl, Cpu::PCh, program.program_counter);
    cpu_.set_reg16(Cpu::Iyl, Cpu::Iyh, 0x5C3A); // as BASIC has it
    cpu_.set_reg16(Cpu::L, Cpu::H, program.program_counter);
    cpu_.SetInterruptMode(1);
    stall_ = 0;
    files_.reset(program_path_);
    if (program.file_handle != 0) {
      // left open where the last bank ends: its number goes to an address, or to BC
      const std::uint8_t handle =
          files_.open(program_path_, static_cast<std::uint32_t>(program_.size() - program.appended));
      if (program.file_handle >= 0x4000) {
        memory_.write(program.file_handle, handle);
      } else {
        cpu_.set_reg16(Cpu::C, Cpu::B, handle);
      }
    }
  }

  // The registers that the loader sets for every program: the layers where they begin and each window whole.
  void reset_registers() {
    const auto set = [this](int number, int value) {
      write_register(number, static_cast<std::uint8_t>(value), clock_);
    };
    set(kRegCopperControl, 0);
    set(kRegCopperLow, 0);
    set(kRegLayer2Bank, 9);
    set(kRegLayer2ShadowBank, 12);
    set(kRegTransparent, 0xE3);
    set(kRegLayers, 1);
    set(kRegClipControl, 0x0F);
    for (int layer = kRegClipLayer2; layer <= kRegClipTilemap; ++layer) {
      const bool tiles = layer == kRegClipTilemap;
      for (const int edge : {0, tiles ? 159 : 255, 0, tiles ? 255 : 191}) {
        set(layer, edge);
      }
    }
    for (const int scroll : {0x16, 0x17, 0x32, 0x33}) {
      set(scroll, 0);
    }
    set(kRegDacMono, 0);
    set(kRegPaletteControl, 0);
    set(kRegUlaNextFormat, 0x0F);
    set(kRegFallback, 0);
    set(kRegSpriteTransparent, 0xE3);
  }

  void show_program_screen(const NexProgram& program) {
    using Screen = NexProgram::Screen;
    const auto set_register = [this](std::uint8_t number, int value) {
      write_register(number, static_cast<std::uint8_t>(value), clock_);
    };
    int palette = Palette::kLayer2;
    switch (program.screen) {
    case Screen::Layer2:
    case Screen::Layer2Wide:
    case Screen::Layer2Fine: {
      const int resolution = program.screen == Screen::Layer2 ? 0 : program.screen == Screen::Layer2Wide ? 1 : 2;
      set_register(kRegLayer2Bank, 9);
      set_register(kRegLayer2Control, (resolution << 4) | (resolution != 0 ? program.screen_colour & 0x0F : 0));
      if (resolution != 0) {
        set_register(kRegClipControl, 1);
        for (const int edge : {0, 159, 0, 255}) {
          set_register(kRegClipLayer2, edge);
        }
      }
      set_register(kRegDisplayControl, 0x80);
      break;
    }
    case Screen::LoRes:
      palette = Palette::kUla;
      set_register(kRegLayers, 0x80);
      break;
    case Screen::HiRes:
      set_register(kRegDisplayControl, (program.screen_colour & 0x38) | 6);
      break;
    case Screen::HiColour:
      set_register(kRegDisplayControl, 2);
      break;
    case Screen::Tilemap:
      palette = Palette::kTiles;
      set_register(0x6B, program.tilemap[0]);
      set_register(0x6C, program.tilemap[1]);
      set_register(kRegTilemapBase, program.tilemap[2]);
      set_register(kRegTilesBase, program.tilemap[3]);
      break;
    default:
      break;
    }
    for (std::size_t index = 0; index * 2 + 1 < program.palette.size(); ++index) {
      const int colour = (program.palette[index * 2] << 1) | (program.palette[index * 2 + 1] & 1);
      const int priority = (program.palette[index * 2 + 1] & 0x80) != 0 ? Palette::kPriority : 0;
      video_.palette().set(palette, static_cast<int>(index), static_cast<std::uint16_t>(colour | priority));
    }
    if (!program.copper.empty()) {
      for (std::size_t at = 0; at < program.copper.size(); ++at) {
        copper_.write_list(at, program.copper[at]);
      }
      copper_.set_mode(Copper::kFromStart, clock_);
      schedule();
    }
  }

  // ---- the frame's events ----
  [[nodiscard]] std::int64_t frame_start() const { return clock_ - frame_cycle_; }

  void begin_picture(bool render) {
    timing_ = specnext::timing_for(machine_timing_, (registers_[kRegPeripheral1] & 0x04) != 0);
    video_.set_render(render);
    video_.begin_frame(timing_);
    ula_interrupt_at_ =
        frame_start() + timing_.interrupt_y * timing_.line_length() + timing_.interrupt_x * specnext::kMasterPerPixel;
    picture_at_ = frame_start() + timing_.active_y * timing_.line_length() +
                  (timing_.active_x - kLineLead) * specnext::kMasterPerPixel;
    const int into = beam(frame_start());
    copper_frame_at_ = frame_start() + (into == 0 ? 0 : timing_.frame_length() - into);
    place_line_interrupt();
    schedule();
  }

  // Where the beam is, in clocks from the first of the lines that programs count (register &64 moves it).
  [[nodiscard]] int beam(std::int64_t at) const {
    const int length = timing_.frame_length();
    const std::int64_t from_picture = at - picture_at_ + registers_[kRegLineOffset] * timing_.line_length();
    const auto place = static_cast<int>(from_picture % length);
    return place < 0 ? place + length : place;
  }

  void place_line_interrupt() {
    line_interrupt_at_ = kNever;
    const int wanted = registers_[kRegLineInterruptLow] | ((registers_[kRegLineInterrupt] & 1) << 8);
    if ((registers_[kRegLineInterrupt] & 2) == 0 || wanted >= timing_.lines) {
      return;
    }
    const int line = wanted == 0 ? timing_.lines - 1 : wanted - 1; // it comes at the end of the line before
    const int target = line * timing_.line_length() + kLineInterruptColumn * specnext::kMasterPerPixel;
    const int length = timing_.frame_length();
    const std::int64_t start = frame_start();
    const int ahead = (target - beam(start) + length) % length;
    if (start + ahead >= clock_) {
      line_interrupt_at_ = start + ahead;
    }
  }

  void schedule() {
    next_event_ = least(ula_interrupt_at_, line_interrupt_at_, copper_frame_at_, copper_.due(), ctc_.next_event(),
                        pulse_end_ != 0 ? pulse_end_ : kNever);
  }

  void run_events() {
    if (clock_ >= copper_frame_at_) {
      copper_.start_frame(copper_frame_at_);
      copper_frame_at_ = kNever;
    }
    if (clock_ >= ula_interrupt_at_) {
      ula_interrupt_at_ = kNever;
      if ((timex_ & 0x40) == 0) {
        ask(kUlaInterrupt);
      }
    }
    if (clock_ >= line_interrupt_at_) {
      line_interrupt_at_ = kNever;
      ask(kLineInterrupt);
    }
    copper_.run_to(
        clock_, [this](int line, int column, std::int64_t at) { return copper_wait(line, column, at); },
        [this](std::uint8_t number, std::uint8_t value, std::int64_t at) { write_register(number, value, at); });
    ctc_.run_to(clock_);
    if (pulse_end_ != 0 && clock_ >= pulse_end_) {
      pulse_end_ = 0;
    }
    update_interrupt();
    schedule();
  }

  [[nodiscard]] std::int64_t copper_wait(int line, int column, std::int64_t at) const {
    column += kLineLead;
    if (line >= timing_.lines || column >= timing_.line_pixels) {
      return kNever; // the way to stop it
    }
    const int now = beam(at);
    const int target = line * timing_.line_length() + column * specnext::kMasterPerPixel;
    if (now >= target && now / timing_.line_length() == line) {
      return at;
    }
    return at + (target > now ? target - now : target - now + timing_.frame_length());
  }

  void timer_output(int channel, std::int64_t cycle) {
    if (((ctc_enabled_ >> channel) & 1) != 0) {
      ask(kCtcInterrupt + channel);
    }
    ctc_.pulse_trigger((channel + 1) & 3, cycle);
  }

  // ---- interrupts ----
  // Register &C0 bit 0: a chain of devices with vectors of their own, or a pulse on /INT as the Spectrum's.
  [[nodiscard]] bool vectored() const { return (registers_[kRegInterruptControl] & 1) != 0; }

  void ask(int source) {
    const auto bit = static_cast<std::uint16_t>(1 << source);
    raised_ |= bit;
    if (!vectored()) {
      pulse_end_ = clock_ + timing_.interrupt_cycles * step_;
    } else if ((in_service_ & bit) == 0) {
      asking_ |= bit;
    }
    update_interrupt();
  }

  void update_interrupt() {
    if (vectored()) {
      interrupt_ = asking_ != 0 && std::countr_zero(asking_) < std::countr_zero(in_service_);
    } else {
      interrupt_ = pulse_end_ != 0;
    }
  }

  void acknowledge_interrupt() {
    vector_ = kFloating;
    if (vectored() && asking_ != 0) {
      const int source = std::countr_zero(asking_);
      const auto bit = static_cast<std::uint16_t>(1 << source);
      asking_ = static_cast<std::uint16_t>(asking_ & ~bit);
      in_service_ |= bit;
      vector_ = static_cast<std::uint8_t>((registers_[kRegInterruptControl] & 0xE0) | (source << 1));
      update_interrupt();
    }
  }

  void return_from_interrupt() {
    in_service_ = static_cast<std::uint16_t>(in_service_ & (in_service_ - 1)); // the one that goes first
    update_interrupt();
  }

  // ---- memory ----
  void set_speed() { step_ = kSlowestStep >> (registers_[kRegSpeed] & 3); }

  // At 28 MHz the memory needs a cycle more. At 3.5 MHz a program may have the ULA's contention, as the machine whose
  // timing the Next has: here for the memory only, not for ports.
  void wait_for_memory(std::uint16_t address) {
    if (step_ == 1) {
      ++stall_;
    } else if (step_ == kSlowestStep && (registers_[kRegPeripheral3] & kNoContention) == 0) {
      stall_ += contention(address);
    }
  }
  [[nodiscard]] int contention(std::uint16_t address) const {
    const int bank = memory_.ram_page(address) >> 1;
    int lead = 7; // cycles before the picture's first pixel
    const std::array<int, 8>* delays = nullptr;
    static constexpr std::array<int, 8> kSinclair{6, 5, 4, 3, 2, 1, 0, 0};
    static constexpr std::array<int, 8> kAmstrad{1, 0, 7, 6, 5, 4, 3, 2};
    if (machine_timing_ == specnext::kTimingPlus3) {
      delays = bank >= 4 && bank < 8 ? &kAmstrad : nullptr;
      lead = 4;
    } else if (machine_timing_ == specnext::kTiming128K) {
      delays = bank >= 0 && bank < 8 && (bank & 1) != 0 ? &kSinclair : nullptr;
    } else if (machine_timing_ == specnext::kTiming48K) {
      delays = bank == 5 ? &kSinclair : nullptr;
    }
    if (delays == nullptr) {
      return 0;
    }
    const int first = timing_.active_y * timing_.line_length() + timing_.active_x * specnext::kMasterPerPixel;
    const int place = frame_cycle_ - first + lead * kSlowestStep;
    if (place < 0 || place >= 192 * timing_.line_length()) {
      return 0;
    }
    const int cycle = place % timing_.line_length() / kSlowestStep;
    return cycle < 128 ? (*delays)[static_cast<std::size_t>(cycle & 7)] : 0;
  }

  void store(std::uint16_t address, std::uint8_t value) {
    if (memory_.shows(address)) {
      video_.before_write(frame_cycle_);
    }
    memory_.write(address, value);
  }

  std::uint8_t fetch(std::uint16_t address) {
    wait_for_memory(address);
    const std::uint8_t opcode = address < 0x4000 ? fetch_low(address) : memory_.read(address);
    if (last_fetch_ == 0xED && opcode == 0x4D) {
      return_from_interrupt();
    }
    if (nmi_stackless_ && last_fetch_ == 0xED && opcode == 0x45) {
      nmi_bytes_ = 2;
    }
    last_fetch_ = opcode;
    return opcode;
  }

  // ---- the DMA ----
  // Moves a byte when one is due. False: the CPU has the bus.
  bool dma_step() {
    if (clock_ < dma_due_) {
      if (dma_.burst()) {
        return false;
      }
      const std::int64_t until = least(dma_due_, next_event_, clock_ + kPrescalerClocks);
      advance_clock(static_cast<int>(until - clock_));
      return true;
    }
    const std::int64_t start = clock_;
    const bool from_port = dma_.source_io();
    const std::uint8_t value = from_port ? read_port(dma_.source()) : memory_.read(dma_.source());
    if (dma_.destination_io()) {
      write_port(dma_.destination(), value);
    } else {
      store(dma_.destination(), value);
    }
    const int cycles = dma_.complete(value) + (step_ == 1 && !from_port ? 1 : 0);
    dma_due_ = start + dma_.prescaler() * kPrescalerClocks;
    advance_clock(cycles * step_);
    return true;
  }

  void write_dma(std::uint8_t value, bool exact) {
    const bool ran = dma_.enabled();
    dma_exact_ = exact;
    dma_.set_exact_length(exact);
    dma_.write(value);
    if (!ran && dma_.enabled()) {
      dma_due_ = clock_;
    }
  }

  // ---- sound ----
  [[nodiscard]] int sound_now() const { return std::clamp(frame_cycle_, 0, timing_.frame_length() - 1); }

  void set_sound_mode() {
    using devices::Ay3891x;
    const int mode = registers_[kRegPeripheral2] & 3;
    const int mono = registers_[kRegPeripheral4] >> 5;
    const bool acb = (registers_[kRegPeripheral3] & kStereoAcb) != 0;
    for (std::size_t chip = 0; chip < sound_.size(); ++chip) {
      sound_[chip].set_variant(mode == 1 ? Ay3891x::Variant::AY_3_8910 : Ay3891x::Variant::YM2149);
      const bool alone = ((mono >> chip) & 1) != 0;
      sound_[chip].set_pan(alone ? Ay3891x::Pan::Mono : acb ? Ay3891x::Pan::ACB : Ay3891x::Pan::ABC);
      sound_[chip].set_side_outputs((ay_sides_[chip] & 0x01) != 0, (ay_sides_[chip] & 0x02) != 0);
    }
  }

  devices::Ay3891x& chosen_chip() {
    return sound_[(registers_[kRegPeripheral3] & kThreeAys) != 0 ? ay_ : 0u];
  }

  // Port &FFFD: a register's number, or 1xx111nn for one of the three chips, the first being 11.
  // Bit 6 enables the left output and bit 5 the right output for the selected chip.
  void select_sound(std::uint8_t value) {
    if ((registers_[kRegPeripheral3] & kThreeAys) != 0 && (value & 0x9C) == 0x9C) {
      if ((value & 3) != 0) {
        update_sound();
        ay_ = static_cast<std::uint8_t>(3 - (value & 3));
        ay_sides_[ay_] = static_cast<std::uint8_t>(
            ((value & 0x40) != 0 ? 0x01 : 0) | ((value & 0x20) != 0 ? 0x02 : 0));
        sound_[ay_].set_side_outputs((ay_sides_[ay_] & 0x01) != 0, (ay_sides_[ay_] & 0x02) != 0);
      }
    } else if ((value & 0xE0) == 0) {
      chosen_chip().select_register(value & 0x0F);
    }
  }
  void write_sound(std::uint8_t value) {
    for (auto& chip : sound_) {
      chip.update(synth_, sound_now());
    }
    chosen_chip().write(value);
  }

  // Four DACs: A and B on the left, C and D on the right.
  static constexpr int kDacA = 1;
  static constexpr int kDacB = 2;
  static constexpr int kDacC = 4;
  static constexpr int kDacD = 8;
  void write_dacs(int which, std::uint8_t value) {
    if ((registers_[kRegPeripheral3] & kDacsOn) == 0) {
      return;
    }
    const auto now = static_cast<std::uint32_t>(sound_now());
    if ((which & kDacA) != 0) {
      dac_ad_.set_left(synth_, now, value);
    }
    if ((which & kDacB) != 0) {
      dac_bc_.set_left(synth_, now, value);
    }
    if ((which & kDacC) != 0) {
      dac_bc_.set_right(synth_, now, value);
    }
    if ((which & kDacD) != 0) {
      dac_ad_.set_right(synth_, now, value);
    }
  }
  // The DACs that a port reaches: the Soundrive's two sets, the Profi's and the General Sound's Covoxes, the SpecDrum.
  [[nodiscard]] int dacs_at(int port) const {
    switch (port) {
    case 0x1F:
      return port_on(kPortDacSoundrive1) ? kDacA : 0;
    case 0x0F:
      return port_on(kPortDacSoundrive1) || port_on(kPortDacStereoBc) ? kDacB : 0;
    case 0x4F:
      return port_on(kPortDacSoundrive1) || port_on(kPortDacStereoBc) ? kDacC : 0;
    case 0x5F:
      return port_on(kPortDacSoundrive1) || port_on(kPortDacStereoAd) ? kDacD : 0;
    case 0x3F:
      return port_on(kPortDacStereoAd) ? kDacA : 0;
    case 0xF1:
      return port_on(kPortDacSoundrive2) ? kDacA : 0;
    case 0xF3:
      return port_on(kPortDacSoundrive2) ? kDacB : 0;
    case 0xF9:
      return port_on(kPortDacSoundrive2) ? kDacC : 0;
    case 0xFB:
      return (port_on(kPortDacMonoAdFb) ? kDacA | kDacD : 0) | (port_on(kPortDacSoundrive2) ? kDacD : 0);
    case 0xDF:
      return port_on(kPortDacMonoAdDf) ? kDacA | kDacD : 0;
    case 0xB3:
      return port_on(kPortDacMonoBc) ? kDacB | kDacC : 0;
    default:
      return 0;
    }
  }

  // ---- ports ----
  [[nodiscard]] bool port_on(PortKind kind) const {
    const auto at = static_cast<std::size_t>(kRegPorts + kind / 8);
    return ((registers_[at] >> (kind % 8)) & 1) != 0;
  }

  std::uint8_t read_port(std::uint16_t port) {
    const int low = port & 0xFF;
    if ((low & 0x5F) == 0x1F && port_on(kPortMultiface)) { // 1F, 3F, 9F or BF
      const bool answers = low == multiface_.port_in() && multiface_.answers();
      multiface_.read_port(low);
      update_multiface();
      if (answers) {
        return multiface_answer(port);
      }
    }
    if ((port & 1) == 0) {
      polled_ = true;
      const int keys = keyboard_.read(static_cast<std::uint8_t>(port >> 8));
      return static_cast<std::uint8_t>(0xA0 | (ear_ ? 0x40 : 0) | keys);
    }
    switch (low) {
    case 0x3B:
      return read_next_port(port);
    case 0xFF:
      return port_on(kPortTimex) && (registers_[kRegPeripheral3] & kTimexReads) != 0 ? timex_ : kFloating;
    case 0x1F:
      return read_joysticks(kPortJoystick1, 1);
    case 0x37:
      return read_joysticks(kPortJoystick2, 4);
    case 0x6B:
    case 0x0B:
      return port_on(low == 0x6B ? kPortDma : kPortZ80Dma) ? dma_.read() : kFloating;
    case 0xDF:
      return read_mouse(port);
    case 0xE3:
      return port_on(kPortDivMmc) ? divmmc_.read() : std::uint8_t{0};
    case 0xEB:
      return port_on(kPortSpi) ? exchange(0xFF) : kFloating;
    default:
      break;
    }
    if (port == 0xBFF5) {
      return ay_;
    }
    if ((port & 0xC007) == 0xC005 && port_on(kPortAy)) {
      return static_cast<std::uint8_t>(chosen_chip().read());
    }
    return kFloating;
  }

  std::uint8_t read_next_port(std::uint16_t port) {
    switch (port) {
    case 0x243B:
      return register_;
    case 0x253B:
      return read_register(register_);
    case 0x123B:
      return port_on(kPortLayer2) ? memory_.read_123b(layer2_shown()) : 0;
    case 0x303B:
      return port_on(kPortSprites) ? video_.sprites().read_status() : 0;
    case 0xFF3B:
      return read_ula_plus();
    case 0x103B:
    case 0x113B: // I2C: nothing answers, there is no clock chip yet
      return kFloating;
    case 0x133B: // the UARTs' status: all sent and nothing received
      return 0x10;
    default:
      break;
    }
    if ((port & 0xFCFF) == 0x183B && port_on(kPortCtc)) {
      const std::uint8_t value = ctc_.read((port >> 8) & 3, clock_);
      schedule();
      return value;
    }
    return 0;
  }

  void write_port(std::uint16_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    const int low = port & 0xFF;
    if ((port & 1) == 0) {
      write_ula(value);
      return;
    }
    if ((low & 0x5F) == 0x1F && port_on(kPortMultiface)) {
      multiface_.write_port(low);
    }
    switch (low) {
    case 0x3B:
      write_next_port(port, value);
      return;
    case 0xE3:
      if (port_on(kPortDivMmc)) {
        divmmc_.write(value);
        update_divmmc();
      }
      return;
    case 0xE7:
      if (port_on(kPortSpi)) {
        select_card(value);
      }
      return;
    case 0xEB:
      if (port_on(kPortSpi)) {
        card_byte_ = kFloating;
        static_cast<void>(exchange(value));
      }
      return;
    case 0xFF:
      if (port_on(kPortTimex)) {
        write_timex(value);
      }
      return;
    case 0x57:
    case 0x5B:
      if (port_on(kPortSprites)) {
        if (low == 0x57) {
          video_.sprites().write_attribute(value);
        } else {
          video_.sprites().write_pattern(value);
        }
      }
      return;
    case 0x6B:
    case 0x0B:
      if (port_on(low == 0x6B ? kPortDma : kPortZ80Dma)) {
        write_dma(value, low == 0x6B);
      }
      return;
    default:
      break;
    }
    if (const int dacs = dacs_at(low); dacs != 0) {
      write_dacs(dacs, value); // two of them are among the paging ports' addresses, and go first
      return;
    }
    if ((port & 0xF0FF) == 0xE0F7) {
      if (port_on(kPortEff7)) {
        memory_.write_eff7(value);
      }
    } else if ((port & 2) == 0) {
      write_paging_or_sound(port, value);
    }
  }

  void write_paging_or_sound(std::uint16_t port, std::uint8_t value) {
    const int high = port & 0xF000;
    if (high == 0xD000 && port_on(kPortDffd)) {
      memory_.write_dffd(value);
    } else if (high == 0x1000 && port_on(kPort1ffd)) {
      memory_.write_1ffd(value);
    } else if ((port & 0x8000) == 0) {
      // with the +3's timing the port has A14 too
      if (port_on(kPort7ffd) && ((port & 0x4000) != 0 || machine_timing_ != specnext::kTimingPlus3)) {
        write_7ffd(value);
      }
    } else if ((port & 4) != 0 && port_on(kPortAy)) {
      if ((port & 0x4000) != 0) {
        select_sound(value);
      } else {
        write_sound(value);
      }
    }
  }

  void write_7ffd(std::uint8_t value) {
    video_.run_until(frame_cycle_);
    memory_.write_7ffd(value);
    video_.set_shadow_screen(memory_.shadow_screen());
  }

  void write_next_port(std::uint16_t port, std::uint8_t value) {
    switch (port) {
    case 0x243B:
      register_ = value;
      break;
    case 0x253B:
      write_register(register_, value, clock_);
      break;
    case 0x123B:
      if (port_on(kPortLayer2)) {
        if ((value & 0x10) == 0) {
          show_layer2((value & 2) != 0);
        }
        memory_.write_123b(value);
      }
      break;
    case 0x303B:
      if (port_on(kPortSprites)) {
        video_.sprites().select(value);
      }
      break;
    case 0xBF3B:
      ula_plus_mode_ = static_cast<std::uint8_t>(value >> 6);
      if (ula_plus_mode_ == 0) {
        ula_plus_index_ = value & 0x3F;
      }
      break;
    case 0xFF3B:
      write_ula_plus(value);
      break;
    default:
      if ((port & 0xFCFF) == 0x183B && port_on(kPortCtc)) {
        write_ctc((port >> 8) & 3, value);
      }
      break;
    }
  }

  // A control word's interrupt bit is also register &C5's.
  void write_ctc(int channel, std::uint8_t value) {
    ctc_.write(channel, value, clock_);
    const int bit = 1 << channel;
    const bool on = (ctc_.control(channel) & devices::Z80Ctc::kInterrupt) != 0;
    ctc_enabled_ = static_cast<std::uint8_t>(on ? ctc_enabled_ | bit : ctc_enabled_ & ~bit);
    schedule();
  }

  // ---- the ULA's ports ----
  void write_ula(std::uint8_t value) {
    if ((value & 7) != video_.border()) {
      video_.run_until(frame_cycle_);
      video_.set_border(value);
    }
    ear_ = (value & 0x10) != 0;
    if ((registers_[kRegPeripheral3] & kSpeakerOn) != 0) {
      beeper_.set_level(synth_, static_cast<std::uint32_t>(sound_now()), ear_);
    }
  }

  // Bits 0 to 5 are Timex's screens and colours, bit 6 turns the ULA's interrupt off.
  void write_timex(std::uint8_t value) {
    video_.run_until(frame_cycle_);
    timex_ = value;
    video_.set_timex(value);
  }

  // ULA+: 64 colours of GGGRRRBB, in the last quarter of the ULA's palette.
  [[nodiscard]] int ula_plus_palette() const {
    return Palette::kUla + ((registers_[kRegPaletteControl] & 0x40) != 0 ? Palette::kSecond : 0);
  }
  std::uint8_t read_ula_plus() {
    if (!port_on(kPortUlaPlus)) {
      return 0;
    }
    if (ula_plus_mode_ != 0) {
      return (registers_[kRegUlaControl] >> 3) & 1;
    }
    const int colour = video_.palette().get(ula_plus_palette(), 0xC0 | ula_plus_index_);
    return static_cast<std::uint8_t>((((colour >> 3) & 7) << 5) | (((colour >> 6) & 7) << 2) | ((colour >> 1) & 3));
  }
  void write_ula_plus(std::uint8_t value) {
    if (!port_on(kPortUlaPlus)) {
      return;
    }
    if (ula_plus_mode_ == 1) {
      const int others = registers_[kRegUlaControl] & ~0x08;
      write_register(kRegUlaControl, static_cast<std::uint8_t>(others | ((value & 1) << 3)), clock_);
    } else if (ula_plus_mode_ == 0) {
      video_.run_until(frame_cycle_);
      const int rgb = (((value >> 2) & 7) << 5) | ((value >> 5) << 2) | (value & 3);
      video_.palette().set(ula_plus_palette(), 0xC0 | ula_plus_index_, Palette::widen(static_cast<std::uint8_t>(rgb)));
    }
  }

  // ---- the Next's registers ----
  [[nodiscard]] bool layer2_shown() const { return (registers_[kRegDisplayControl] & 0x80) != 0; }
  void show_layer2(bool on) {
    video_.run_until(frame_cycle_);
    video_.set_layer2(on);
    registers_[kRegDisplayControl] = on ? 0x80 : 0;
  }

  // `at` is the time of the write: the copper's are a little before the CPU's.
  void write_register(int number, std::uint8_t value, std::int64_t at) {
    const bool shows = number >= kRegLayer2Bank && number < kRegSpriteNextLast + 1 &&
                       (number < kRegFirstPage || number > kRegLineOffset);
    if (shows) {
      video_.run_until(static_cast<int>(at - frame_start()));
    }
    const auto index = static_cast<std::size_t>(number);
    if (number >= kRegFirstPage && number <= kRegLastPage) {
      memory_.set_page(number - kRegFirstPage, value);
      return;
    }
    if (number >= kRegClipLayer2 && number <= kRegClipTilemap) {
      video_.write_clip(number - kRegClipLayer2, value);
      return;
    }
    if ((number >= kRegSpriteFirst && number <= kRegSpriteLast) ||
        (number >= kRegSpriteNextFirst && number <= kRegSpriteNextLast)) {
      video_.sprites().write_mirror_attribute((number & 0x3F) - kRegSpriteFirst, value, number >= kRegSpriteNextFirst);
      return;
    }
    switch (number) {
    case kRegMachineId:
    case kRegVersion:
    case kRegSubVersion:
    case kRegBoard:
    case kRegLineHigh:
    case kRegLineLow:
      return; // only read
    case kRegReset:
      if ((value & 3) != 0) {
        reset_wanted_ = (value & 2) != 0 ? ResetKind::kHard : ResetKind::kSoft;
      } else if ((value & (kMultifaceNmi | kDivMmcNmi)) != 0) {
        ask_nmi((value & kMultifaceNmi) != 0 ? kMultifaceNmi : kDivMmcNmi);
      }
      return;
    case kRegMachine:
      choose_machine(value);
      return;
    case kRegConfigBank:
      registers_[index] = value & 0x7F;
      memory_.set_config(setting_up_, value);
      return;
    case kRegPeripheral5:
      // what the Multiface is and which socket is first are only for the menu before the machine starts
      registers_[index] = static_cast<std::uint8_t>(setting_up_ ? value : (registers_[index] & 0xE0) | (value & 0x1F));
      multiface_.set_type(registers_[index] >> 6);
      update_divmmc();
      return;
    case kRegPorts:
    case kRegPorts + 1:
    case kRegPorts + 2:
    case kRegPorts + 3:
      registers_[index] = value;
      update_divmmc();
      return;
    case kRegPeripheral2:
    case kRegPeripheral4:
      update_sound();
      registers_[index] = value;
      set_sound_mode();
      video_.sprites().set_tied((registers_[kRegPeripheral4] & 0x10) != 0);
      if (number == kRegPeripheral4 && (value & 0x08) != 0) {
        divmmc_.release_ram();
        update_divmmc();
      }
      return;
    case kRegSpeed:
      registers_[index] = value & 3;
      set_speed();
      return;
    case kRegPeripheral3:
      if ((value & kUnlockPaging) != 0) {
        memory_.unlock();
      }
      update_sound();
      registers_[index] = value;
      set_sound_mode();
      return;
    case kRegLayer2Bank:
    case kRegLayer2ShadowBank:
      registers_[index] = value;
      memory_.set_layer2_banks(registers_[kRegLayer2Bank], registers_[kRegLayer2ShadowBank]);
      return;
    case kRegClipControl:
      video_.reset_clip_indexes(value & 0x0F);
      return;
    case kRegRaiseInterrupt:
      raise_interrupts(value);
      return;
    case kRegLineInterrupt:
      registers_[index] = value & 3;
      timex_ = static_cast<std::uint8_t>((timex_ & 0xBF) | ((value & 4) << 4));
      place_line_interrupt();
      schedule();
      return;
    case kRegLineInterruptLow:
    case kRegLineOffset:
      registers_[index] = value;
      place_line_interrupt();
      schedule();
      return;
    case kRegDacLeft:
      write_dacs(kDacB, value);
      return;
    case kRegDacMono:
      write_dacs(kDacA | kDacD, value);
      return;
    case kRegDacRight:
      write_dacs(kDacC, value);
      return;
    case kRegSprite:
      video_.sprites().write_mirror_sprite(value);
      return;
    case kRegPaletteIndex:
      registers_[index] = value;
      palette_second_byte_ = false;
      return;
    case kRegPalette:
      set_colour(Palette::widen(value));
      palette_second_byte_ = false;
      return;
    case kRegPaletteControl:
      registers_[index] = value;
      palette_second_byte_ = false;
      return;
    case kRegPalette9:
      if (palette_second_byte_) {
        const int priority = (value & 0x80) != 0 ? Palette::kPriority : 0;
        set_colour(static_cast<std::uint16_t>((palette_first_ << 1) | (value & 1) | priority));
      } else {
        palette_first_ = value;
      }
      palette_second_byte_ = !palette_second_byte_;
      return;
    case kRegCopperData:
    case kRegCopperData16:
      write_copper_list(value, number == kRegCopperData16);
      return;
    case kRegCopperLow:
      copper_address_ = static_cast<std::uint16_t>((copper_address_ & 0x700) | value);
      return;
    case kRegCopperControl:
      copper_address_ = static_cast<std::uint16_t>((copper_address_ & 0xFF) | ((value & 7) << 8));
      copper_.set_mode(value >> 6, at);
      schedule();
      return;
    case kRegUlaControl:
      registers_[index] = value;
      video_.set_ula_plus((value & 0x08) != 0);
      return;
    case kRegDisplayControl:
      show_layer2((value & 0x80) != 0);
      memory_.set_shadow_screen((value & 0x40) != 0);
      video_.set_shadow_screen((value & 0x40) != 0);
      write_timex(static_cast<std::uint8_t>((timex_ & 0xC0) | (value & 0x3F)));
      return;
    case kRegAlternativeRom:
      memory_.set_alternative_rom(value);
      return;
    case kRegPaging:
      memory_.write_all(value);
      return;
    case kRegMapping:
      memory_.set_mapping_mode(value);
      return;
    case kRegInterruptControl:
      registers_[index] = value;
      asking_ = 0;
      in_service_ = 0;
      update_interrupt();
      return;
    case kRegInterruptEnable:
      registers_[kRegLineInterrupt] =
          static_cast<std::uint8_t>((registers_[kRegLineInterrupt] & 1) | (value & 2));
      timex_ = static_cast<std::uint8_t>((timex_ & 0xBF) | ((value & 1) != 0 ? 0 : 0x40));
      place_line_interrupt();
      schedule();
      return;
    case kRegCtcEnable:
      ctc_enabled_ = value & 0x0F;
      return;
    case kRegInterruptStatus:
      raised_ = static_cast<std::uint16_t>(raised_ & ~((((value >> 1) & 1) << kLineInterrupt) |
                                                       ((value & 1) << kUlaInterrupt)));
      return;
    case kRegCtcStatus:
      raised_ = static_cast<std::uint16_t>(raised_ & ~((value & 0x0F) << kCtcInterrupt));
      return;
    default:
      registers_[index] = value;
      return;
    }
  }

  std::uint8_t read_register(int number) {
    const auto index = static_cast<std::size_t>(number);
    if (number >= kRegFirstPage && number <= kRegLastPage) {
      return memory_.page(number - kRegFirstPage);
    }
    if (number >= kRegClipLayer2 && number <= kRegClipTilemap) {
      return video_.read_clip(number - kRegClipLayer2);
    }
    const int raised = raised_ | asking_;
    switch (number) {
    case kRegMachineId:
      return kMachineId;
    case kRegVersion:
      return kCoreVersion;
    case kRegSubVersion:
      return kCoreSubVersion;
    case kRegReset:
      return static_cast<std::uint8_t>(nmi_ | (reset_kind_ & 3));
    case kRegCore: // the two buttons on the case
      return nmi_held_;
    case kRegMachine:
      return static_cast<std::uint8_t>((palette_second_byte_ ? 0x80 : 0) | (machine_timing_ << 4) |
                                       (timing_locked_ ? 0x08 : 0) | machine_type_);
    case kRegSpeed:
      return static_cast<std::uint8_t>(registers_[index] * 0x11);
    case kRegPeripheral3:
      return static_cast<std::uint8_t>((registers_[index] & 0x7F) | (memory_.locked() ? 0 : 0x80));
    case kRegClipControl:
      return video_.clip_indexes();
    case kRegLineHigh:
      return static_cast<std::uint8_t>((beam(clock_) / timing_.line_length()) >> 8);
    case kRegLineLow:
      return static_cast<std::uint8_t>((beam(clock_) / timing_.line_length()) & 0xFF);
    case kRegRaiseInterrupt:
      return static_cast<std::uint8_t>((((raised >> kLineInterrupt) & 1) << 7) |
                                       (((raised >> kUlaInterrupt) & 1) << 6) | ((raised >> kCtcInterrupt) & 0x0F));
    case kRegLineInterrupt:
      return static_cast<std::uint8_t>((pulse_end_ != 0 ? 0x80 : 0) | ((timex_ & 0x40) >> 4) | registers_[index]);
    case kRegStoredPalette:
      return palette_first_;
    case kRegSprite:
      return video_.sprites().mirror_sprite();
    case kRegPalette:
      return static_cast<std::uint8_t>((chosen_colour() >> 1) & 0xFF);
    case kRegPalette9: {
      const int colour = chosen_colour();
      return static_cast<std::uint8_t>((colour & 1) | ((colour & Palette::kPriority) != 0 ? 0x80 : 0));
    }
    case kRegCopperLow:
      return static_cast<std::uint8_t>(copper_address_ & 0xFF);
    case kRegCopperControl:
      return static_cast<std::uint8_t>((copper_.mode() << 6) | (copper_address_ >> 8));
    case kRegDisplayControl:
      return static_cast<std::uint8_t>((layer2_shown() ? 0x80 : 0) | (memory_.shadow_screen() ? 0x40 : 0) |
                                       (timex_ & 0x3F));
    case kRegAlternativeRom:
      return memory_.alternative_rom();
    case kRegPaging:
      return memory_.read_all();
    case kRegMapping:
      return memory_.mapping_mode();
    case kRegKeys0:
    case kRegKeys1:
      polled_ = true;
      return keyboard_.extended(number - kRegKeys0);
    case kRegInterruptEnable:
      return static_cast<std::uint8_t>((registers_[kRegLineInterrupt] & 2) | ((timex_ & 0x40) != 0 ? 0 : 1));
    case kRegCtcEnable:
      return ctc_enabled_;
    case kRegInterruptStatus:
      return static_cast<std::uint8_t>((((raised >> kLineInterrupt) & 1) << 1) | ((raised >> kUlaInterrupt) & 1));
    case kRegCtcStatus:
      return static_cast<std::uint8_t>((raised >> kCtcInterrupt) & 0x0F);
    default:
      return registers_[index] & kReadable[index];
    }
  }

  // Register &03: bits 6-4 choose the timing, if bit 7 is set, and bit 3 locks it or lets it go. Before the machine
  // starts bits 2-0 are the machine, which ends the setting up; 7 begins it again.
  void choose_machine(std::uint8_t value) {
    memory_.set_boot_rom(false);
    if ((value & 0x88) == 0x80 && !timing_locked_) {
      set_machine_timing((value >> 4) & 7);
    }
    if ((value & 0x08) != 0) {
      timing_locked_ = !timing_locked_;
    }
    const int machine = value & 7;
    if (setting_up_ && machine >= 1 && machine <= 4) {
      machine_type_ = static_cast<std::uint8_t>(machine);
      memory_.set_machine(machine);
    }
    if (machine != 0) {
      setting_up_ = machine == 7;
      memory_.set_config(setting_up_, registers_[kRegConfigBank]);
    }
  }

  void set_machine_timing(int wanted) {
    machine_timing_ = static_cast<std::uint8_t>(wanted == 0   ? specnext::kTiming48K
                                                : wanted <= 4 ? wanted
                                                              : specnext::kTimingPlus3);
  }

  void raise_interrupts(std::uint8_t value) {
    if ((value & 0x80) != 0) {
      ask(kLineInterrupt);
    }
    if ((value & 0x40) != 0) {
      ask(kUlaInterrupt);
    }
    for (int channel = 0; channel < 4; ++channel) {
      if (((value >> channel) & 1) != 0) {
        ask(kCtcInterrupt + channel);
      }
    }
    schedule();
  }

  [[nodiscard]] int chosen_palette() const { return (registers_[kRegPaletteControl] >> 4) & 7; }
  [[nodiscard]] int chosen_colour() {
    return video_.palette().get(chosen_palette(), registers_[kRegPaletteIndex]);
  }
  void set_colour(std::uint16_t colour) {
    video_.palette().set(chosen_palette(), registers_[kRegPaletteIndex], colour);
    if ((registers_[kRegPaletteControl] & 0x80) == 0) {
      ++registers_[kRegPaletteIndex];
    }
  }

  // Register &60 writes each byte at once, &63 both of an instruction with its second.
  void write_copper_list(std::uint8_t value, bool whole) {
    const bool second = (copper_address_ & 1) != 0;
    if (!second) {
      copper_first_ = value;
    } else if (whole) {
      copper_.write_list(copper_address_ - 1u, copper_first_);
    }
    if (second || !whole) {
      copper_.write_list(copper_address_, value);
    }
    copper_address_ = static_cast<std::uint16_t>((copper_address_ + 1) & 0x7FF);
  }

  void update_sound() {
    for (auto& chip : sound_) {
      chip.update(synth_, sound_now());
    }
  }

  // ---- the controls ----
  static int joystick_mode(std::string_view id) {
    for (std::size_t mode = 0; mode < kJoystickModes.size(); ++mode) {
      if (id == kJoystickModes[mode].id) {
        return static_cast<int>(mode);
      }
    }
    return 1;
  }
  // Register &05: each socket's low two bits, then the third apart.
  [[nodiscard]] int joystick_bits() const {
    const auto [first, second] = joystick_modes_;
    return ((first & 3) << 6) | ((second & 3) << 4) | ((first >> 2) << 3) | ((second >> 2) << 1);
  }

  void add_controls() {
    static constexpr std::array<const char*, 8> kContacts{"Right", "Left",     "Down",     "Up",
                                                          "Button", "Button 2", "Button 3", "Start"};
    for (std::size_t player = 0; player < pads_.size(); ++player) {
      const std::string prefix = "P" + std::to_string(player + 1) + " ";
      const std::string group = "Joystick " + std::to_string(player + 1);
      for (std::size_t contact = 0; contact < kContacts.size(); ++contact) {
        pads_[player][contact] = controller_.add_button(prefix + kContacts[contact], group);
      }
    }
    mouse_axes_[0] = controller_.add_axis("Mouse X", {-127, 127, 0}, "Mouse");
    mouse_axes_[1] = controller_.add_axis("Mouse Y", {-127, 127, 0}, "Mouse");
    mouse_buttons_[0] = controller_.add_button("Mouse Right", "Mouse");
    mouse_buttons_[1] = controller_.add_button("Mouse Left", "Mouse");
    mouse_buttons_[2] = controller_.add_button("Mouse Middle", "Mouse");
    nmi_buttons_[0] = controller_.add_button("NMI Button", "Case");
    nmi_buttons_[1] = controller_.add_button("Drive Button", "Case");
    add_power_buttons();
  }

  void sample_controls(const InputFrame& input) {
    keyboard_.sample(input, (registers_[kRegUlaControl] & 0x10) != 0);
    for (std::size_t player = 0; player < pads_.size(); ++player) {
      int down = 0;
      for (std::size_t contact = 0; contact < pads_[player].size(); ++contact) {
        down |= input.pressed(pads_[player][contact]) ? 1 << contact : 0;
      }
      pad_down_[player] = static_cast<std::uint8_t>(down);
      press_pad_keys(pad_mode(player), down);
    }
    sample_nmi_buttons(input);
    mouse_x_ = static_cast<std::uint8_t>(mouse_x_ + input.axis(mouse_axes_[0]));
    mouse_y_ = static_cast<std::uint8_t>(mouse_y_ - input.axis(mouse_axes_[1])); // it counts upwards
    mouse_down_ = 0;
    for (std::size_t button = 0; button < mouse_buttons_.size(); ++button) {
      if (input.pressed(mouse_buttons_[button])) {
        mouse_down_ = static_cast<std::uint8_t>(mouse_down_ | (1 << button));
      }
    }
  }

  void sample_nmi_buttons(const InputFrame& input) {
    const int before = nmi_held_;
    nmi_held_ = static_cast<std::uint8_t>((input.pressed(nmi_buttons_[0]) ? 1 : 0) |
                                          (input.pressed(nmi_buttons_[1]) ? 2 : 0));
    const int pressed = nmi_held_ & ~before;
    if ((pressed & 1) != 0 && (registers_[kRegPeripheral2] & kNmiButtonOn) != 0) {
      ask_nmi(kMultifaceNmi);
    } else if ((pressed & 2) != 0 && (registers_[kRegPeripheral2] & kDriveButtonOn) != 0) {
      ask_nmi(kDivMmcNmi);
    }
  }

  [[nodiscard]] int pad_mode(std::size_t player) const {
    const int modes = registers_[kRegPeripheral1];
    return player == 0 ? (modes >> 6) | ((modes >> 1) & 4) : ((modes >> 4) & 3) | ((modes << 1) & 4);
  }

  // The modes that press number keys, in the order right, left, down, up, fire.
  void press_pad_keys(int mode, int down) {
    struct Key {
      std::size_t row;
      int bit;
    };
    static constexpr Key kSinclair2[5] = {{4, 3}, {4, 4}, {4, 2}, {4, 1}, {4, 0}}; // 7 6 8 9 0
    static constexpr Key kCursor[5] = {{4, 2}, {3, 4}, {4, 4}, {4, 3}, {4, 0}};    // 8 5 6 7 0
    static constexpr Key kSinclair1[5] = {{3, 1}, {3, 0}, {3, 2}, {3, 3}, {3, 4}}; // 2 1 3 4 5
    const Key* keys = mode == 0 ? kSinclair2 : mode == 2 ? kCursor : mode == 3 ? kSinclair1 : nullptr;
    for (int contact = 0; keys != nullptr && contact < 5; ++contact) {
      if (((down >> contact) & 1) != 0) {
        keyboard_.press(keys[contact].row, keys[contact].bit);
      }
    }
  }

  // `kempston` is the mode of a Kempston stick on this port; a Mega Drive's pad, with two more buttons, is 5 or 6.
  std::uint8_t read_joysticks(PortKind kind, int kempston) {
    const int pad = kempston == 1 ? 5 : 6;
    int value = 0;
    if (port_on(kind)) {
      polled_ = true;
      for (std::size_t player = 0; player < pads_.size(); ++player) {
        const int mode = pad_mode(player);
        value |= mode == pad ? pad_down_[player] : mode == kempston ? pad_down_[player] & 0x3F : 0;
      }
    }
    return static_cast<std::uint8_t>(value);
  }

  std::uint8_t read_mouse(std::uint16_t port) {
    const int which = (port >> 8) & 0x0F;
    if (!port_on(kPortMouse) || which < 0x0A) {
      return kFloating;
    }
    polled_ = true;
    if (which == 0x0B) {
      return mouse_x_;
    }
    if (which == 0x0F) {
      return mouse_y_;
    }
    return which == 0x0A ? static_cast<std::uint8_t>(~mouse_down_ & 0x0F) : kFloating;
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"specnext"}; }

  static constexpr int kDivMmcRom = 4;
  static constexpr int kMultifaceRom = 5;

  // ---- the parts ----
  specnext::Registers registers_{};
  Memory memory_;
  Cpu cpu_;
  Video video_;
  specnext::Keyboard keyboard_;
  Copper copper_;
  devices::Z80Ctc ctc_;
  devices::Z80Dma dma_;
  std::array<devices::Ay3891x, 3> sound_;
  devices::Dac8 dac_ad_{"ad"};
  devices::Dac8 dac_bc_{"bc"};
  devices::OneBitBeeper beeper_{"speaker"};
  DivMmc divmmc_;
  specnext::Multiface multiface_;
  devices::SdCard card_;
  SlotBay bay_;
  ImageFileSlot program_slot_;
  ImageFileSlot card_slot_;
  specnext::FileCalls files_{{[this](std::uint16_t address) { return memory_.read(address); },
                              [this](std::uint16_t address, std::uint8_t value) { store(address, value); }}};
  std::shared_ptr<devices::DiskImage> system_card_; // of slot sd
  std::string program_path_;                        // on the program's own card
  std::vector<std::uint8_t> program_; // the .nex that is in
  NexProgram nex_;                    // what is in it
  std::vector<std::uint8_t> basic_;   // the 48K's ROM
  bool has_boot_rom_ = false;
  bool full_start_ = false; // through the boot ROM and the firmware on the card

  // ---- time ----
  Timing timing_ = specnext::timing_for(specnext::kTimingPlus3, false);
  std::uint8_t machine_timing_ = specnext::kTimingPlus3;
  int step_ = kSlowestStep; // clocks in one of the CPU's cycles
  int stall_ = 0;           // cycles that the CPU still waits
  std::int64_t next_event_ = 0;
  // worked out again for each frame
  std::int64_t ula_interrupt_at_ = kNever;
  std::int64_t line_interrupt_at_ = kNever;
  std::int64_t picture_at_ = 0;
  std::int64_t copper_frame_at_ = kNever; // where the first of the counted lines begins

  // ---- state ----
  std::uint8_t register_ = 0;
  std::uint8_t reset_kind_ = 2; // register &02: 1 after a soft reset, 2 after power-on
  ResetKind reset_wanted_ = ResetKind::kNone;
  int start_in_ = 0; // frames until the program starts
  bool has_system_ = false; // the ROMs are the card's, or its firmware puts them in
  std::uint8_t machine_type_ = specnext::kTimingPlus3; // register &03, with the numbers of the timings
  bool timing_locked_ = false;
  bool setting_up_ = false; // the firmware's part, before the machine starts
  bool divmmc_enters_ = false; // by itself: worked out from the registers
  std::uint8_t nmi_ = 0; // which one is going on, as in register &02
  int nmi_bytes_ = 0; // of the address to go back to, still to be kept in or read from the registers
  bool nmi_stackless_ = false;
  std::uint8_t nmi_held_ = 0;
  std::uint8_t card_byte_ = kFloating; // the last that the card sent
  bool card_used_ = false; // in this frame
  std::uint8_t last_fetch_ = 0;
  std::uint8_t timex_ = 0;
  bool ear_ = false;
  bool palette_second_byte_ = false;
  std::uint8_t palette_first_ = 0;
  std::uint8_t ula_plus_mode_ = 0;
  std::uint8_t ula_plus_index_ = 0;
  std::uint16_t copper_address_ = 0; // in bytes
  std::uint8_t copper_first_ = 0;
  std::uint8_t ay_ = 0;
  std::array<std::uint8_t, 3> ay_sides_{0x03, 0x03, 0x03}; // left and right enable, as bits 6 and 5
  std::int64_t dma_due_ = 0;
  bool dma_exact_ = true;
  std::uint8_t ctc_enabled_ = 0;
  std::uint16_t asking_ = 0; // interrupts, a bit for each source
  std::uint16_t in_service_ = 0;
  std::uint16_t raised_ = 0;
  std::int64_t pulse_end_ = 0; // 0: no pulse
  std::uint8_t vector_ = kFloating;
  bool interrupt_ = false;

  // ---- the controls ----
  bool sixty_hz_ = false;
  std::array<int, 2> joystick_modes_{};
  std::array<std::array<std::size_t, 8>, 2> pads_{};
  std::array<std::uint8_t, 2> pad_down_{};
  std::array<std::size_t, 2> mouse_axes_{};
  std::array<std::size_t, 3> mouse_buttons_{};
  std::array<std::size_t, 2> nmi_buttons_{};
  std::uint8_t mouse_x_ = 0;
  std::uint8_t mouse_y_ = 0;
  std::uint8_t mouse_down_ = 0;

  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", memory_.ram()};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->fetch(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  machine_->wait_for_memory(address);
  if (machine_->nmi_bytes_ != 0) {
    return machine_->registers_[--machine_->nmi_bytes_ == 1 ? kRegNmiReturnLow : kRegNmiReturnHigh];
  }
  return machine_->memory_.read(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  if (machine_->step_ != 1) {
    machine_->wait_for_memory(address);
  }
  if (machine_->nmi_bytes_ != 0) {
    machine_->registers_[--machine_->nmi_bytes_ == 1 ? kRegNmiReturnHigh : kRegNmiReturnLow] = value;
    return;
  }
  machine_->store(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) { machine_->write_port(port, value); }
std::uint8_t Link::FetchDB() { return machine_->vector_; }
void Link::NMICallback() { machine_->accept_nmi(); }
void Link::OnRetn() { machine_->return_from_nmi(); }
void Link::IRQACKCallback() { machine_->acknowledge_interrupt(); }
void Link::WriteNextRegister(std::uint8_t number, std::uint8_t value) {
  machine_->write_register(number, value, machine_->clock_);
}

class SpecNextFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "specnext",
        "",
        "ZX Spectrum Next",
        "SpecNext ZX Spectrum Next",
        "MAME and Vitrine contributors",
        "A modern computer based on the ZX Spectrum, running at up to 28 MHz, with hardware sprites, 256-colour "
        "layers, a copper, DMA and three sound chips. It runs NextZXOS from an SD card, and .nex programs.",
        "SpecNext",
        2020};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Z80N (in an FPGA), 3.5 to 28 MHz",
         "ULA with Timex's modes and ULA+; Layer 2 up to 640x256; tilemap; 128 sprites; 512 colours",
         "Three AY-3-8912 or YM2149, four 8-bit DACs, beeper", "2 MB", "SD card, .nex programs"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The machine of the first two Kickstarter campaigns.", "next",
                      {{"next", "ZX Spectrum Next"}});
      schema.add_enum("refresh", "Picture", "Pictures a second at power-on. A program may change it.", "50",
                      {{"50", "50 Hz"}, {"60", "60 Hz"}});
      schema.add_enum("start", "Start", "How the machine comes to the SD card's operating system.", "fast",
                      {{"fast", "At once, with the ROMs that are on the card"},
                       {"full", "Through the boot ROM and the card's firmware"}});
      std::vector<SettingOption> modes;
      for (const JoystickMode& mode : kJoystickModes) {
        modes.push_back({mode.id, mode.name});
      }
      schema.add_enum("joystick_1", "Joystick 1", "What the left joystick socket is, until a program sets it.",
                      "Kempston1", modes);
      schema.add_enum("joystick_2", "Joystick 2", "What the right joystick socket is, until a program sets it.",
                      "Sinclair2", modes);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound chips", "The three sound chips together.", 45, 0, 100);
      schema.add_int("beeper_volume", "Beeper", "The speaker.", 40, 0, 100);
      schema.add_int("dac_volume", "DACs", "The four 8-bit DACs, which play samples.", 60, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"specnext.rom48",
         "ZX Spectrum 48K ROM",
         true,
         {{"5ea7c2b824672e914525d1d5c419d71b84a426a2", Memory::kRomSize, "48K ROM"}}},
        {"specnext.boot",
         "ZX Spectrum Next boot ROM, for the full start",
         false,
         {{"acf5112e831be8c73952b8513fab33a427e88cf8", Memory::kPageSize, "3.02.04, a release candidate"}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = MatrixKeyboard::bindings(specnext::keyboard_rows());
    const std::map<std::string, std::string> others{{"P1 Up", "Pad1 Up, Pad1 LStickUp"},
                                                    {"P1 Down", "Pad1 Down, Pad1 LStickDown"},
                                                    {"P1 Left", "Pad1 Left, Pad1 LStickLeft"},
                                                    {"P1 Right", "Pad1 Right, Pad1 LStickRight"},
                                                    {"P1 Button", "Pad1 A"},
                                                    {"P1 Button 2", "Pad1 B"},
                                                    {"P1 Button 3", "Pad1 X"},
                                                    {"P1 Start", "Pad1 Start"},
                                                    {"P2 Up", "Pad2 Up, Pad2 LStickUp"},
                                                    {"P2 Down", "Pad2 Down, Pad2 LStickDown"},
                                                    {"P2 Left", "Pad2 Left, Pad2 LStickLeft"},
                                                    {"P2 Right", "Pad2 Right, Pad2 LStickRight"},
                                                    {"P2 Button", "Pad2 A"},
                                                    {"P2 Button 2", "Pad2 B"},
                                                    {"P2 Button 3", "Pad2 X"},
                                                    {"P2 Start", "Pad2 Start"},
                                                    {"Mouse Left", "Mouse Left"},
                                                    {"Mouse Right", "Mouse Right"},
                                                    {"Mouse Middle", "Mouse Middle"}};
    bindings.insert(others.begin(), others.end());
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<SpecNext>(params);
  }
};

} // namespace

const emu::CoreFactory& specnext_factory() {
  static const SpecNextFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
