// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cassette.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/slot_bay.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "emu/core.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

// What the HomeLab 2 (homelab2.cpp) and the HomeLab 3, 4 and BraiLab (homelab3.cpp) have in common.
namespace vitrine::cores::homelab {

// What a television shows of a frame, with the dots at 8 MHz.
constexpr int kVisibleLines = 288;
constexpr int kVirtualWidth = 384; // 52 us in the square pixels of a 7.375 MHz PAL line
constexpr std::uint32_t kBlack = 0xFF000000u;

constexpr std::size_t kCharacterRomSize = 0x800; // 256 characters: their top lines, then the next, and so on

// ---- the ROMs ----
struct RomChip {
  std::string_view model;
  const char* id;
  const char* label;
  std::size_t size;
  std::uint16_t address;
  bool needed;
  const char* sha1;
};
[[nodiscard]] std::vector<RomChip> chips_of(std::string_view model);
[[nodiscard]] std::vector<emu::FirmwareRequirement> firmware_list();

// The model's program ROMs where the processor has them, FFh in between.
[[nodiscard]] std::vector<std::uint8_t> load_program(const emu::CoreCreateParams& params, std::size_t size);
[[nodiscard]] std::array<std::uint8_t, kCharacterRomSize> load_characters(const emu::CoreCreateParams& params);

// ---- the parts of every model ----
class HomelabBase : public MachineBase, private emu::OnScreenKeyboard {
public:
  [[nodiscard]] emu::VideoView video() const override;
  void put_settings(const emu::SettingsValues& settings) override;

protected:
  HomelabBase(const emu::CoreCreateParams& params, const std::string& name, int clock_hz, int frame_cycles, int width);

  // The deck's buttons, the power's and the services that every model has. The memory's domains are the machine's.
  void fit_common();
  void sync_common(emu::StateArchive& archive);
  // The speaker, which the tape records too.
  void set_output(bool level);

  MatrixKeyboard keyboard_;
  Cassette cassette_;
  SlotBay bay_;
  devices::OneBitBeeper speaker_{"speaker"};
  devices::OneBitBeeper tape_sound_{"tape_in"};
  std::array<std::uint8_t, kCharacterRomSize> characters_;
  int width_; // of the picture with its borders
  std::vector<std::uint32_t> framebuffer_;
  std::uint32_t ink_ = 0xFFFFFFFFu;
  bool accelerate_;

private:
  [[nodiscard]] std::vector<emu::KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] emu::KeyboardStyle keyboard_style() const override { return {"homelab"}; }
};

[[nodiscard]] std::unique_ptr<emu::Core> make_homelab2(const emu::CoreCreateParams& params);
[[nodiscard]] std::unique_ptr<emu::Core> make_homelab3(const emu::CoreCreateParams& params);

} // namespace vitrine::cores::homelab
