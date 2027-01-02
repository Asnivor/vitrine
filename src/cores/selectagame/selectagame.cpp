// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/mame/entex/sag.cpp (what the processors' pins are wired to, and their clocks)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Vitrine's own machine.

// Entex's Select-A-Game of 1981: a fluorescent display of 7 by 16 lamps, six digits, seven buttons for each of two
// players and a loudspeaker. The console has no processor. Every cartridge brings one with its program inside: a
// Hitachi HD38800 in five of the six, and a TMS1670 in Football 4.
//
//                          HD38800            TMS1670
//   the field's grids      D8, D7 to D1       R6 to R1 (its rows 1 to 6)
//   the digits' grids      D12 to D9          R12 to R7
//   the plates 0 to 13     R0 to R3           R14, R13 (plates 2 and 3), O0 to O7 (4 to 11)
//   the loudspeaker        D0                 R0
//   the buttons            D13 to D15         K1 to K4, asked for by the grids 1 to 6
//
// See docs/selectagame.md.

#include "cores/selectagame/selectagame.h"

#include "cores/selectagame/case.h"
#include "cores/selectagame/debug.h"
#include "common/crc32.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/hmcs40/hmcs40.h"
#include "devices/cpu/tms1000/tms1000.h"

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
#include <vector>

namespace vitrine::cores {
namespace {

using namespace emu;
using selectagame::kClockHz;
using selectagame::kGrids;

// A cartridge's file is an HD38800's program, or a TMS1670's with the file of its output array after it.
constexpr std::size_t kHitachiSize = 0x1100;
constexpr std::size_t kHitachiPadded = 0x2000; // with the patterns where the processor has them
constexpr std::size_t kPatternsAt = 0x1E80;
constexpr std::size_t kTmsSize = 0x1000;
constexpr std::array<std::size_t, 2> kOutputSizes = {557, 32}; // the array's terms, or what it gives for each value

[[nodiscard]] bool is_hitachi(std::size_t size) { return size == kHitachiSize || size == kHitachiPadded; }
// Space Invader 2's invaders come down towards the home side.
constexpr std::uint32_t kInvaders = 0x10E39521;

[[nodiscard]] bool is_tms(std::size_t size) {
  return std::ranges::any_of(kOutputSizes, [&](std::size_t outputs) { return size == kTmsSize + outputs; });
}

void check_cartridge(std::span<const std::uint8_t> image) {
  if (image.size() == kTmsSize) {
    throw std::runtime_error("A cartridge with a TMS1670 needs its output array's file as well: insert the zip with "
                             "both, or the program with the array's 557 bytes after it.");
  }
  if (!is_hitachi(image.size()) && !is_tms(image.size())) {
    throw std::runtime_error("This isn't a cartridge for the Select-A-Game: their programs have 4352 bytes, or 4096 "
                             "and an output array.");
  }
}

// A zip has the files of one cartridge.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_cartridge(std::span<const NamedFile> files) {
  const auto of_size = [&](std::size_t size) {
    return std::ranges::find_if(files, [&](const NamedFile& file) { return file.data.size() == size; });
  };
  for (const std::size_t size : {kHitachiSize, kHitachiPadded}) {
    if (const auto whole = of_size(size); whole != files.end()) {
      return std::vector<std::uint8_t>(whole->data.begin(), whole->data.end());
    }
  }
  const auto program = of_size(kTmsSize);
  const auto outputs = of_size(kOutputSizes.front());
  if (program == files.end() || outputs == files.end()) {
    return std::nullopt;
  }
  std::vector<std::uint8_t> image(program->data.begin(), program->data.end());
  image.insert(image.end(), outputs->data.begin(), outputs->data.end());
  return image;
}

[[nodiscard]] std::vector<std::uint8_t> hitachi_rom(std::span<const std::uint8_t> image) {
  std::vector<std::uint8_t> rom(image.begin(), image.end());
  rom.resize(kHitachiSize);
  if (image.size() == kHitachiPadded) {
    std::ranges::copy(image.subspan(kPatternsAt, kHitachiSize - kTmsSize), rom.begin() + kTmsSize);
  }
  return rom;
}
[[nodiscard]] devices::Tms1000Program tms_program(std::span<const std::uint8_t> image) {
  std::vector<std::uint8_t> rom(image.begin(), image.end());
  rom.resize(std::max(rom.size(), kTmsSize));
  devices::Tms1000Files files;
  files.rom = std::span(rom).first(kTmsSize);
  files.output_array = std::span(rom).subspan(kTmsSize);
  return {devices::Tms1000Model::Tms1670, files};
}

class Console final : public handhelds::HandheldMachine {
  using Hitachi = devices::Hmcs40<Console>;
  using Tms = devices::Tms1000<Console>;

public:
  explicit Console(const CoreCreateParams& params)
      : HandheldMachine(selectagame::machine(), params.message), program_(tms_program({})), tms_(*this, program_),
        hitachi_(std::in_place, *this, devices::Hmcs40Model::Hmcs44, false, hitachi_rom({})),
        debug_(*hitachi_, tms_, program_, clock_), ram_domain_("RAM", tms_.ram()),
        program_domain_("Program", std::span(listing_), false),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"bin", "rom", "sag"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) { check_cartridge(image); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              plug_in(image);
              if (!restored) {
                power_on();
              }
            },
            merge_cartridge) {
    bay_.attach(cartridge_slot_);
    add_domain(ram_domain_);
    add_domain(display_domain());
    add_domain(program_domain_);
    offer<MediaBay>(bay_);
    offer_debugger(debug_);
    put_settings(params.settings);
    plug_in({});
    power_on();
  }

  void put_settings(const SettingsValues& settings) override {
    HandheldMachine::put_settings(settings);
    side_ = settings.get_string("side");
    choose_side();
  }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_handheld_frame(input);
    while (frame_cycle_ < frame_cycles_) {
      if (chip_ == Chip::None) {
        advance_clock(frame_cycles_ - frame_cycle_);
      } else if (chip_ == Chip::Tms) {
        tms_.step();
        advance_clock(kTmsCycles);
      } else {
        hitachi_->step(); // which counts its own
      }
    }
    return end_handheld_frame(flags);
  }

  void sync_state(StateArchive& archive) override {
    sync_handheld(archive);
    cartridge_slot_.sync_state(archive); // the processor's state fits only its own cartridge
    tms_.sync_state(archive);
    hitachi_->sync_state(archive);
    archive.section("selectagame", 1, [&] {
      archive.sync("grids", grids_);
      archive.sync("plates", plates_);
      archive.sync("speaker", speaker_);
    });
  }

  // ---- the processors' pins ----
  void instruction_start(std::uint16_t address) {
    debug_.instruction(chip_ == Chip::Tms ? debug_.tms().order().order(address) : debug_.hitachi().place(address),
                       false);
  }
  void tick() { advance_clock(kHitachiCycles); }

  [[nodiscard]] std::uint8_t read_r(int /*port*/) { return 0; }
  [[nodiscard]] std::uint16_t read_d() { return static_cast<std::uint16_t>((answer() & 7) << 13); }
  void write_r(int port, std::uint8_t lines) {
    if (chip_ != Chip::Hitachi || port > 3) {
      return;
    }
    const int shift = port * 4;
    plates_ = (plates_ & ~(0xFu << shift)) | (lines & 0xFu) << shift;
    show();
  }
  void write_d(std::uint16_t lines) {
    if (chip_ != Chip::Hitachi) {
      return;
    }
    constexpr std::array<std::int8_t, kGrids> kPins = {8, 7, 6, 5, 4, 3, 2, 1, 12, 11, -1, -1, 10, 9};
    drive(lines, kPins);
  }

  [[nodiscard]] std::uint8_t read_k() { return static_cast<std::uint8_t>(answer() & 7); }
  void write_r(std::uint32_t lines) {
    if (chip_ != Chip::Tms) {
      return;
    }
    constexpr std::array<std::int8_t, kGrids> kPins = {-1, 6, 5, 4, 3, 2, 1, -1, 12, 11, 10, 9, 8, 7};
    plates_ = (plates_ & 0xFF0) | (lines >> 14 & 1) << 2 | (lines >> 13 & 1) << 3;
    drive(lines, kPins);
  }
  void write_o(std::uint16_t lines) {
    if (chip_ != Chip::Tms) {
      return;
    }
    plates_ = (plates_ & 0xF) | (lines & 0xFFu) << 4;
    show();
  }
  void power_off() {}

private:
  enum class Chip { None, Hitachi, Tms };
  static constexpr int kHitachiCycles = Hitachi::kPeriods * kClockHz / 450'000; // the clock is the console's
  static constexpr int kTmsCycles = Tms::kPeriods * kClockHz / 375'000;         // and this one the cartridge's, about

  void plug_in(std::span<const std::uint8_t> image) {
    chip_ = image.empty() ? Chip::None : is_hitachi(image.size()) ? Chip::Hitachi : Chip::Tms;
    const bool tms = chip_ == Chip::Tms;
    program_ = tms_program(tms ? image : std::span<const std::uint8_t>{});
    hitachi_.emplace(*this, devices::Hmcs40Model::Hmcs44, false,
                     hitachi_rom(tms ? std::span<const std::uint8_t>{} : image));
    debug_.choose(tms);
    from_home_ = crc32(image) == kInvaders;
    choose_side();
    listing_.clear();
    if (tms) {
      for (std::uint32_t at = 0; at < kTmsSize; ++at) { // in the order that it runs in
        listing_.push_back(image[debug_.tms().order().address(at)]);
      }
    } else {
      listing_ = debug_.hitachi().listing();
    }
    program_domain_.rebind(std::span(listing_));
    ram_domain_.rebind(tms ? tms_.ram() : hitachi_->ram());
  }

  void power_on() override {
    restart_handheld();
    grids_ = 0;
    plates_ = 0;
    speaker_ = false;
    show();
    tms_.power_on();
    hitachi_->power_on();
  }
  void reset_line() override { power_on(); } // there is no such button: the switch, off and on

  void choose_side() {
    const bool home = side_ == "home" || (side_ == "auto" && from_home_);
    if (home != shows_home_) {
      shows_home_ = home;
      show_as(home ? selectagame::machine_from_home() : selectagame::machine());
    }
  }

  // The pins that each grid is wired to, and the loudspeaker, which is on the first in both.
  void drive(std::uint32_t lines, std::span<const std::int8_t, kGrids> pins) {
    grids_ = 0;
    for (std::size_t grid = 0; grid < pins.size(); ++grid) {
      if (pins[grid] >= 0) {
        grids_ |= (lines >> pins[grid] & 1) << grid;
      }
    }
    speaker_ = (lines & 1) != 0;
    show();
  }
  void show() { put({grids_, plates_, grids_ >> 1 & 0x3F, speaker_ ? handhelds::Game::kSpeakerFull : 0}); }

  Chip chip_ = Chip::None; // the cartridge's (not state)
  std::string side_ = "auto";   // whose side the picture is seen from (a setting)
  bool from_home_ = false;      // the cartridge is meant for the home side
  bool shows_home_ = false;
  std::uint32_t grids_ = 0;
  std::uint32_t plates_ = 0;
  bool speaker_ = false;
  devices::Tms1000Program program_;
  Tms tms_;
  std::optional<Hitachi> hitachi_; // always there; made anew for each cartridge
  selectagame::ConsoleDebug<Hitachi, Tms> debug_;
  std::vector<std::uint8_t> listing_; // the program in the debugger's order
  ByteSpanDomain ram_domain_;
  ByteSpanDomain program_domain_;
  SlotBay bay_;
  ImageSlot cartridge_slot_;
};

class SelectAGameFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"selectagame",
                                "",
                                "Select-A-Game",
                                "Entex Select-A-Game Machine",
                                "Vitrine contributors",
                                "A tabletop console for two players at either end, with a fluorescent display and a "
                                "processor in every cartridge.",
                                "Entex",
                                1981};
    return kInfo;
  }

  bool flat_screen(std::string_view /*model*/) const override { return true; }
  std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {{"", "HD38800 or TMS1670, in the cartridge",
                                             "7 by 16 lamps and 6 digits, fluorescent display", "1-bit",
                                             "80 or 64 bytes, in the cartridge", "cartridge"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kNone;
    return kNone;
  }
  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema = handhelds::handheld_settings();
      schema.add_enum("side", "Seen from",
                      "The side of the table that you sit at. The other player's buttons are at the top. "
                      "Automatic takes the side that the cartridge is meant for: the home side for Space Invader 2, the "
                      "visitors' for the others.",
                      "auto",
                      {{"auto", "Automatic"}, {"visitors", "The visitors' side"}, {"home", "The home side"}});
      return schema;
    }();
    return kSettings;
  }

  std::map<std::string, std::string> default_bindings() const override {
    static const std::array<const handhelds::Game*, 1> kMachines = {&selectagame::machine()};
    return handhelds::handheld_bindings(kMachines);
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Console>(params);
  }
};

} // namespace

const emu::CoreFactory& selectagame_factory() {
  static const SelectAGameFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
