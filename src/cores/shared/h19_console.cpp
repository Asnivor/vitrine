// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/h19_console.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <stdexcept>
#include <utility>

namespace vitrine::cores {
namespace {

using Terminal = devices::H19Terminal;

constexpr std::uint32_t kPaper = 0xFF000000u;
constexpr int kLeft = (H19Console::kWidth - Terminal::kWidth) / 2;
constexpr int kTop = (H19Console::kHeight - Terminal::kHeight) / 2;

struct Phosphor {
  const char* id;
  const char* label;
  std::uint32_t ink;
};
constexpr Phosphor kPhosphors[] = {
    {"white", "White (P4)", 0xFFE8F0F4u},
    {"green", "Green (P31)", 0xFF5CF27Au},
    {"amber", "Amber", 0xFFFFB02Fu},
};

} // namespace

std::vector<std::uint8_t> required_firmware(const emu::CoreCreateParams& params, const std::string& id,
                                            std::size_t size) {
  auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (!data || data->size() != size) {
    throw std::runtime_error("The machine needs its firmware (" + id + "): see the firmware manager.");
  }
  return std::move(*data);
}

H19Console::H19Console(emu::ControllerDefinition& controller, const emu::CoreCreateParams& params)
    : keyboard_(controller), framebuffer_(static_cast<std::size_t>(kWidth) * kHeight, kPaper), ink_(kPhosphors[0].ink) {
  terminal_.set_roms(required_firmware(params, "heathkit.h19_program", Terminal::kProgramSize),
                     required_firmware(params, "heathkit.h19_font", Terminal::kFontSize),
                     required_firmware(params, "heathkit.h19_keys", Terminal::kKeyRomSize));

  constexpr int kBaud9600 = 0x0C;
  constexpr int kBaud19200 = 0x0D;
  constexpr int kFullDuplex = 0x80;
  constexpr int kBlockCursor = 0x01;
  constexpr int kNoKeyClick = 0x02;
  constexpr int kWrap = 0x04;
  constexpr int kFiftyHertz = 0x80;
  const auto& sync = params.sync_settings;
  const int s401 = (sync.get_string("baud") == "19200" ? kBaud19200 : kBaud9600) | kFullDuplex;
  const int s402 = (sync.get_bool("block_cursor") ? kBlockCursor : 0) | (sync.get_bool("key_click") ? 0 : kNoKeyClick) |
                   (sync.get_bool("wrap") ? kWrap : 0) | (sync.get_string("field_rate") == "50" ? kFiftyHertz : 0);
  terminal_.set_switches(static_cast<std::uint8_t>(s401), static_cast<std::uint8_t>(s402));
}

int H19Console::frame_clocks(const emu::SettingsValues& sync) {
  return sync.get_string("field_rate") == "50" ? Terminal::kFrameClocks50 : Terminal::kFrameClocks60;
}

void H19Console::add_sync_settings(emu::SettingsSchema& schema) {
  schema.add_enum("baud", "Terminal's speed", "Between the computer and the terminal: switches in both.", "9600",
                  {{"9600", "9600 baud"}, {"19200", "19,200 baud"}});
  schema.add_enum("field_rate", "Field rate", "A switch in the terminal, set to the mains.", "60",
                  {{"60", "60 Hz"}, {"50", "50 Hz"}});
  schema.add_bool("block_cursor", "Block cursor", "A switch in the terminal. Off, the cursor is a line.", false);
  schema.add_bool("key_click", "Key click", "A switch in the terminal.", true);
  schema.add_bool("wrap", "Wrap at the end of a line",
                  "A switch in the terminal. Off, the last column is written over.", false);
}

void H19Console::add_settings(emu::SettingsSchema& schema) {
  schema.add_int("volume", "Sound volume", "The terminal's key click and bell.", 40, 0, 100);
  std::vector<emu::SettingOption> phosphors;
  for (const Phosphor& phosphor : kPhosphors) {
    phosphors.push_back({phosphor.id, phosphor.label});
  }
  schema.add_enum("phosphor", "Screen", "The picture tube's colour.", kPhosphors[0].id, std::move(phosphors));
}

void H19Console::add_firmware(std::vector<emu::FirmwareRequirement>& list) {
  list.push_back({"heathkit.h19_program",
                  "Heathkit H19: terminal program",
                  true,
                  {{"fb4093d5b763be21a9580a0defebed664b1f7a7b", Terminal::kProgramSize, "Heath 444-46"}}});
  list.push_back({"heathkit.h19_font",
                  "Heathkit H19: characters",
                  true,
                  {{"130fb4ea8754106340c318592eec2d8a0deaf3d0", Terminal::kFontSize, "Heath 444-29"}}});
  list.push_back({"heathkit.h19_keys",
                  "Heathkit H19: keyboard",
                  true,
                  {{"df49ce64ae48652346a91648c58178a34fb37d3c", Terminal::kKeyRomSize, "Heath 444-37"}}});
}

void H19Console::put_settings(const emu::SettingsValues& settings) {
  beeper_.set_volume(static_cast<int>(settings.get_int("volume")));
  const std::string wanted = settings.get_string("phosphor");
  for (const Phosphor& phosphor : kPhosphors) {
    if (wanted == phosphor.id) {
      ink_ = phosphor.ink;
    }
  }
}

void H19Console::draw() {
  const auto picture = terminal_.picture();
  for (int line = 0; line < Terminal::kHeight; ++line) {
    const std::uint8_t* from = picture.data() + static_cast<std::ptrdiff_t>(line) * Terminal::kWidth;
    std::uint32_t* to = framebuffer_.data() + static_cast<std::ptrdiff_t>(line + kTop) * kWidth + kLeft;
    std::transform(from, from + Terminal::kWidth, to, [this](std::uint8_t lit) { return lit != 0 ? ink_ : kPaper; });
  }
}

void H19Console::sync_state(emu::StateArchive& archive) {
  archive.section("console", 1, [&] {
    terminal_.sync_state(archive);
    keyboard_.sync_state(archive);
    beeper_.sync_state(archive);
  });
}

} // namespace vitrine::cores
