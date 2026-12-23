// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/music/ay/ay_file.h"
#include "devices/sound/music/sid/sid_file.h"
#include "devices/sound/music/tracker/tracker.h"
#include "devices/sound/music/vgm/vgm.h"
#include "media/contents/contents.h"
#include "media/contents/parts.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace vitrine::media {
namespace {

using View = std::span<const std::uint8_t>;

// The texts in these files are Latin-1.
void add_text(Contents& c, std::string_view name, std::string_view text) {
  std::string out;
  for (const char letter : text) {
    const auto b = static_cast<std::uint8_t>(letter);
    if (b < 0x20) {
      out += ' ';
    } else if (b < 0x80) {
      out += letter;
    } else {
      out += static_cast<char>(0xC0 | b >> 6);
      out += static_cast<char>(0x80 | (b & 0x3F));
    }
  }
  out.erase(out.find_last_not_of(' ') + 1);
  if (!out.empty()) {
    c.facts.push_back({std::string(name), std::move(out)});
  }
}

std::string minutes(std::uint64_t seconds) { return std::format("{}:{:02}", seconds / 60, seconds % 60); }

Contents ay(View data) {
  Contents c;
  const auto file = devices::ay::parse(data, &c.problem);
  if (!file) {
    return c;
  }
  add_text(c, "author", file->author);
  add_text(c, "notes", file->misc);
  c.facts.push_back({"tunes", std::to_string(file->songs.size())});
  auto files = std::make_unique<TapeFiles>("music");
  std::size_t number = 0;
  for (const auto& song : file->songs) {
    ++number;
    add_text(c, std::format("tune {}", number),
             song.name + (song.length_frames != 0 ? std::format(" ({})", minutes(song.length_frames / 50)) : ""));
    for (const auto& block : song.blocks) {
      add_part(*files, std::format("tune-{:02}-{:04X}.bin", number, block.address), "at " + address(block.address),
               block.data);
    }
  }
  c.files = std::move(files);
  return c;
}

Contents sid(View data) {
  Contents c;
  const auto tune = devices::sid::parse_sid(data, &c.problem);
  if (!tune) {
    return c;
  }
  // from the file: the reader keeps only what the player's font has
  const auto text = [&](std::string_view name, std::size_t at) {
    const auto field = data.subspan(at, 32);
    add_text(c, name, {reinterpret_cast<const char*>(field.data()),
                       static_cast<std::size_t>(std::ranges::find(field, std::uint8_t{0}) - field.begin())});
  };
  text("title", 0x16);
  text("author", 0x36);
  text("released", 0x56);
  c.facts.push_back({"type", std::format("{} version {}", tune->rsid ? "RSID" : "PSID", tune->version)});
  c.facts.push_back(
      {"tunes", tune->songs == 1 ? "1" : std::format("{}, starting with {}", tune->songs, tune->start_song)});
  static constexpr const char* kClocks[] = {"", "PAL", "NTSC", "PAL or NTSC"};
  static constexpr const char* kModels[] = {"", "6581", "8580", "6581 or 8580"};
  add_text(c, "clock", kClocks[tune->clock & 3]);
  add_text(c, "SID", kModels[tune->model & 3]);
  if (tune->sids() > 1) {
    c.facts.push_back({"SIDs", std::to_string(tune->sids())});
  }
  c.facts.push_back({"loads at", address(tune->load)});
  c.facts.push_back({"starts at", address(tune->init)});
  c.facts.push_back({"plays at", tune->play != 0 ? address(tune->play) : "its own interrupt"});
  auto files = std::make_unique<TapeFiles>("music");
  add_memory(*files, tune->load, tune->data);
  c.files = std::move(files);
  return c;
}

Contents vgm(View data) {
  Contents c;
  const auto log = devices::vgm::parse(data, &c.problem);
  if (!log) {
    return c;
  }
  add_text(c, "title", log->title);
  add_text(c, "game", log->game);
  add_text(c, "machine", log->system);
  add_text(c, "author", log->author);
  add_text(c, "date", log->date);
  add_text(c, "made by", log->ripper);
  std::string chips;
  for (const auto& [name, clock] :
       {std::pair{"AY", log->ay_clock}, std::pair{"SAA 1099", log->saa_clock}, std::pair{"SN76489", log->sn_clock}}) {
    if (clock != 0) {
      chips += std::format("{}{} at {:.3f} MHz", chips.empty() ? "" : ", ", name, (clock & 0x3FFFFFFF) / 1e6);
    }
  }
  add_text(c, "chips", chips);
  c.facts.push_back({"length", minutes(log->total_samples / devices::vgm::kSampleRate)});
  c.facts.push_back({"repeats", yes_no(log->loop_at != 0)});
  auto files = std::make_unique<TapeFiles>("music");
  add_part(*files, "log.vgm", "unpacked", log->bytes);
  c.files = std::move(files);
  return c;
}

Contents tracker(View data, std::string_view name) {
  Contents c;
  std::string extension(name.substr(std::min(name.rfind('.'), name.size())));
  for (auto& letter : extension) {
    letter = letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter + 32) : letter;
  }
  if (!devices::ay::is_tracker_extension(extension)) {
    extension = ".pt3"; // the ones with a mark of their own are told by that
  }
  const auto module = devices::ay::parse_tracker_module(data, extension, &c.problem);
  if (module == nullptr) {
    return c;
  }
  add_text(c, "title", module->title);
  add_text(c, "author", module->author);
  add_text(c, "made with", module->program);
  c.facts.push_back({"chip", module->saa ? "SAA 1099" : module->turbosound ? "two AYs" : "AY"});
  c.facts.push_back({"length", minutes(devices::ay::tracker_length(*module) / 50)});
  return c;
}

} // namespace

Contents open_music(const Format& format, View data, std::string_view name) {
  const auto id = format.id;
  return id == "ay" ? ay(data) : id == "sid" ? sid(data) : id == "vgm" ? vgm(data) : tracker(data, name);
}

} // namespace vitrine::media
