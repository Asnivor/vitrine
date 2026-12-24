// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/homelab/common.h"

#include "cores/homelab/keyboard.h"
#include "devices/storage/tape/formats/homelab_htp/homelab_htp.h"

#include <algorithm>
#include <optional>
#include <span>
#include <stdexcept>

namespace vitrine::cores::homelab {
namespace {

using namespace vitrine::emu;

constexpr const char* kCharacters2 = "homelab.characters2";
constexpr const char* kCharacters3 = "homelab.characters3";

constexpr RomChip kChips[] = {
    {"homelab2", "homelab.hl2_1", "HomeLab 2 ROM, 0000", 0x800, 0x0000, true,
     "da93b65befd83513dc762663b234227ba804124d"},
    {"homelab2", "homelab.hl2_2", "HomeLab 2 ROM, 0800", 0x800, 0x0800, true,
     "b53bc6ae2b75975618fc90e7181fa5d21409fce1"},
    {"homelab2", "homelab.hl2_3", "HomeLab 2 ROM, 1000", 0x800, 0x1000, true,
     "e98510abb715dbf513e1b29fb6b09ab54e9483b7"},
    {"homelab2", "homelab.hl2_4", "HomeLab 2 ROM, 1800", 0x800, 0x1800, true,
     "34f0bad41302b059322018abc3d1c2336ecfbea8"},
    {"homelab2", "homelab.hl2_m", "HomeLab 2 monitor, 2000", 0x800, 0x2000, false,
     "e121dfb97cc8ea99193a9396a9f7af08585e0ff0"},
    {"homelab3", "homelab.hl3_1", "HomeLab 3 ROM, 0000", 0x1000, 0x0000, true,
     "8ac40ca889b8c26cdf74ca309fbafd70dcfdfbec"},
    {"homelab3", "homelab.hl3_2", "HomeLab 3 ROM, 1000", 0x1000, 0x1000, true,
     "aff371d17f61cb60c464998e092f04d5d85c4d52"},
    {"homelab3", "homelab.hl3_3", "HomeLab 3 ROM, 2000", 0x1000, 0x2000, true,
     "ad74c7793f5dc22061a88ef31d3407267ad08719"},
    {"homelab3", "homelab.hl3_4", "HomeLab 3 ROM, 3000", 0x1000, 0x3000, true,
     "2ef5d46f359616e7d0e5a124df528de44f0e850b"},
    {"homelab4", "homelab.hl4_1", "HomeLab 4 ROM, 0000", 0x1000, 0x0000, true,
     "90fc5595da8431616aee56eb5143b9f04281e798"},
    {"homelab4", "homelab.hl4_2", "HomeLab 4 ROM, 1000", 0x1000, 0x1000, true,
     "d32004bc1553f802b9d3266709552f7d5315fe44"},
    {"homelab4", "homelab.hl4_3", "HomeLab 4 ROM, 2000", 0x1000, 0x2000, true,
     "8470cff2e3442101e6a0bc655358b3a6fc1ef944"},
    {"homelab4", "homelab.hl4_4", "HomeLab 4 ROM, 3000", 0x1000, 0x3000, true,
     "ffbdb3c1819c7357e2a0fc6317c111a8a7ecfcd5"},
    {"brailab4", "homelab.brl1", "BraiLab 4 ROM, 0000", 0x1000, 0x0000, true,
     "3a2e853e0a39e05a04a8db58e1a76de1eda579c9"},
    {"brailab4", "homelab.brl2", "BraiLab 4 ROM, 1000", 0x1000, 0x1000, true,
     "1c01398e16a1cbe4103e1be769347ceae873e090"},
    {"brailab4", "homelab.brl3", "BraiLab 4 ROM, 2000", 0x1000, 0x2000, true,
     "1a24e6c5f9c370ff6cb25045cb9d95e664467eb5"},
    {"brailab4", "homelab.brl4", "BraiLab 4 ROM, 3000", 0x1000, 0x3000, true,
     "00fe40c4c2c64a49bb429fb2b27cc7e0d0025a85"},
    {"brailab4", "homelab.brl5", "BraiLab 4 ROM, D000", 0x1000, 0xD000, true,
     "4b683b9be23b47117901fe874072eb7aa481e4ff"},
};
constexpr const char* kCharacters2Sha1 = "639dd82ed29985dc69830aca3b904b6acc8fe54a";
constexpr const char* kCharacters3Sha1 = "49399c42d60a11b218a225856da86a9f3975a78a";

struct CharacterSet {
  const char* choice;
  const char* id;
  const char* label;
  const char* sha1;
};
constexpr std::array<CharacterSet, 4> kOtherSets = {{
    {"1", "homelab.characters_1", "HomeLab character ROM 1", "bf4b1ab49dd3fcdedadb58abad59f48e3b895121"},
    {"2", "homelab.characters_2", "HomeLab character ROM 2", "4d1596019013d88b1732ed961cda431fe69e811e"},
    {"3", "homelab.characters_3", "HomeLab character ROM 3", "9886e7e6f38f52e4af15f64697c65bef37f54d16"},
    {"4", "homelab.characters_4", "HomeLab character ROM 4", "bf83350c192351589bb6b3b08db626a030aeebc8"},
}};

std::vector<devices::TapeBlock> read_tape(std::span<const std::uint8_t> image, std::string_view /*name*/) {
  return devices::homelab_tape_blocks(image);
}

std::optional<std::vector<std::uint8_t>> find_rom(const CoreCreateParams& params, const char* id, const char* label,
                                                  std::size_t size, bool needed) {
  auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (data && data->size() == size) {
    return data;
  }
  if (needed) {
    throw std::runtime_error(std::string("The HomeLab needs its firmware (") + label + "): see the firmware manager.");
  }
  return std::nullopt;
}

} // namespace

std::vector<RomChip> chips_of(std::string_view model) {
  std::vector<RomChip> chips;
  for (const RomChip& chip : kChips) {
    if (chip.model == model) {
      chips.push_back(chip);
    }
  }
  return chips;
}

std::vector<FirmwareRequirement> firmware_list() {
  std::vector<FirmwareRequirement> list;
  for (const RomChip& chip : kChips) {
    const bool required = chip.model == "homelab4"; // the model that is chosen to begin with
    list.push_back({chip.id, chip.label, required, {{chip.sha1, chip.size, chip.label}}});
  }
  list.push_back({kCharacters2, "HomeLab 2 characters", false, {{kCharacters2Sha1, kCharacterRomSize, "HomeLab 2"}}});
  list.push_back(
      {kCharacters3, "HomeLab 3 characters", true, {{kCharacters3Sha1, kCharacterRomSize, "HomeLab 3 and later"}}});
  for (const CharacterSet& set : kOtherSets) {
    list.push_back({set.id, set.label, false, {{set.sha1, kCharacterRomSize, set.label}}});
  }
  return list;
}

std::vector<std::uint8_t> load_program(const CoreCreateParams& params, std::size_t size) {
  std::vector<std::uint8_t> program(size, 0xFF);
  for (const RomChip& chip : chips_of(params.sync_settings.get_string("model"))) {
    if (const auto data = find_rom(params, chip.id, chip.label, chip.size, chip.needed)) {
      std::ranges::copy(*data, program.begin() + static_cast<std::ptrdiff_t>(chip.address));
    }
  }
  return program;
}

std::array<std::uint8_t, kCharacterRomSize> load_characters(const CoreCreateParams& params) {
  const bool second = params.sync_settings.get_string("model") == "homelab2";
  const char* id = second ? kCharacters2 : kCharacters3;
  const char* label = second ? "HomeLab 2 characters" : "HomeLab 3 characters";
  const std::string choice = params.sync_settings.get_string("characters");
  for (const CharacterSet& set : kOtherSets) {
    if (choice == set.choice) {
      id = set.id;
      label = set.label;
    }
  }
  const auto data = find_rom(params, id, label, kCharacterRomSize, true);
  std::array<std::uint8_t, kCharacterRomSize> characters{};
  std::ranges::copy(*data, characters.begin());
  return characters;
}

HomelabBase::HomelabBase(const CoreCreateParams& params, const std::string& name, int clock_hz, int frame_cycles,
                         int width)
    : MachineBase(name, clock_hz, frame_cycles),
      keyboard_(controller_, keyboard_rows(params.sync_settings.get_string("model"))),
      cassette_({"htp"}, read_tape, clock_, clock_hz), characters_(load_characters(params)), width_(width),
      framebuffer_(static_cast<std::size_t>(width) * kVisibleLines, kBlack),
      accelerate_(params.sync_settings.get_bool("accelerate")) {}

void HomelabBase::fit_common() {
  cassette_.add_buttons(controller_);
  add_power_buttons();
  cassette_.set_slot_number(bay_.attach(cassette_));
  offer<MediaBay>(bay_);
  offer<OnScreenKeyboard>(*this);
  offer<TapeDeckStatus>(cassette_);
  offer<DriveLight>(cassette_);
}

VideoView HomelabBase::video() const {
  return {framebuffer_.data(), width_, kVisibleLines, width_, kVirtualWidth, kVisibleLines, 1};
}

void HomelabBase::put_settings(const SettingsValues& settings) {
  const std::string colour = settings.get_string("colour");
  ink_ = colour == "green" ? 0xFF44FF60u : colour == "amber" ? 0xFFFFB044u : 0xFFFFFFFFu;
  speaker_.set_volume(static_cast<int>(settings.get_int("volume")));
  tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
}

void HomelabBase::set_output(bool level) {
  speaker_.set_level(synth_, sound_time(), level);
  cassette_.output(level);
}

void HomelabBase::sync_common(StateArchive& archive) {
  sync_base(archive);
  speaker_.sync_state(archive);
  tape_sound_.sync_state(archive);
  cassette_.sync_state(archive);
}

} // namespace vitrine::cores::homelab
