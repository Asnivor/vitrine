// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/testrom/test_rom.h"

#include "common/hash.h"
#include "host/session.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <span>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace vitrine::host {

namespace {

using Json = nlohmann::ordered_json;

constexpr const char* kFile = "test.json";

std::vector<std::uint8_t> read_bytes(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    throw std::runtime_error("can't read " + path.string());
  }
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

Json read_json(const std::filesystem::path& folder) {
  const auto bytes = read_bytes(folder / kFile);
  return Json::parse(bytes.begin(), bytes.end());
}

std::vector<std::string> strings(const Json& j, const char* key) {
  return j.contains(key) ? j.at(key).get<std::vector<std::string>>() : std::vector<std::string>{};
}

TestRomCase read_case(const Json& j) {
  TestRomCase c;
  c.name = j.at("name").get<std::string>();
  c.frames = j.at("frames").get<std::uint64_t>();
  if (j.contains("sync")) {
    for (const auto& [key, value] : j.at("sync").items()) {
      c.sync.emplace_back(key, value.get<std::string>());
    }
  }
  if (j.contains("keys")) {
    for (const auto& k : j.at("keys")) {
      c.presses.push_back({k.at("from").get<std::uint64_t>(), k.at("to").get<std::uint64_t>(), strings(k, "press")});
    }
  }
  if (j.contains("media")) {
    for (const auto& [slot, file] : j.at("media").items()) {
      c.media.emplace_back(slot, file.get<std::string>());
    }
  }
  if (j.contains("text")) {
    const auto& t = j.at("text");
    TestRomCase::Text text;
    text.domain = t.at("domain").get<std::string>();
    text.mask = t.value("mask", std::uint8_t{0xFF});
    text.add = t.value("add", std::uint8_t{0});
    text.wanted = strings(t, "wanted");
    text.unwanted = strings(t, "unwanted");
    c.text = std::move(text);
  }
  if (j.contains("digests")) {
    const auto& d = j.at("digests");
    c.digests = TestRomCase::Digests{d.at("video").get<std::string>(), d.at("audio").get<std::string>(),
                                     d.at("memory").get<std::string>(), d.at("lag_frames").get<std::uint64_t>()};
  }
  return c;
}

std::string contents(const emu::MemoryDomain& domain, const TestRomCase::Text& text) {
  std::string all;
  all.reserve(static_cast<std::size_t>(domain.size()));
  for (std::uint64_t a = 0; a < domain.size(); ++a) {
    all.push_back(static_cast<char>((domain.peek(a) & text.mask) + text.add));
  }
  return all;
}

// What is there where a missing text begins, to go with the fault.
std::string instead(const std::string& all, const std::string& want) {
  constexpr std::size_t kMore = 12;
  const auto word = want.substr(0, want.find(' '));
  const auto at = word.size() < 2 ? std::string::npos : all.rfind(word);
  if (at == std::string::npos) {
    return {};
  }
  std::string found = all.substr(at, want.size() + kMore);
  std::ranges::replace_if(found, [](char c) { return c < ' ' || c > '~'; }, '.');
  return std::format("; there is \"{}\"", found);
}

void check_text(const TestRomCase::Text& text, emu::MemoryDomains* memory, std::vector<std::string>& faults) {
  const auto* domain = memory == nullptr ? nullptr : memory->find(text.domain);
  if (domain == nullptr) {
    faults.push_back("no memory called " + text.domain);
    return;
  }
  const auto all = contents(*domain, text);
  for (const auto& want : text.wanted) {
    if (all.find(want) == std::string::npos) {
      faults.push_back(std::format("\"{}\" isn't in {}{}", want, text.domain, instead(all, want)));
    }
  }
  for (const auto& bad : text.unwanted) {
    if (const auto at = all.find(bad); at != std::string::npos) {
      faults.push_back(std::format("\"{}\" is in {} at {:X}", bad, text.domain, at));
    }
  }
}

void compare(const char* what, const std::string& got, const std::string& want, std::vector<std::string>& faults) {
  if (got != want) {
    faults.push_back(std::format("{} {}, not {}", what, got, want));
  }
}

} // namespace

TestRom load_test_rom(const std::filesystem::path& folder) {
  const auto j = read_json(folder);
  TestRom rom;
  rom.folder = folder;
  rom.core = j.at("core").get<std::string>();
  std::map<std::string, std::vector<std::uint8_t>, std::less<>> files;
  const auto piece = [&folder](const std::string& id, const nlohmann::json& part) {
    const auto all = read_bytes(folder / part.at("file").get<std::string>());
    const auto offset = part.value("offset", std::size_t{0});
    if (offset > all.size()) {
      throw std::runtime_error(id + " starts after the end of its file");
    }
    const auto size = part.value("size", all.size() - offset);
    if (size > all.size() - offset) {
      throw std::runtime_error(id + " ends after the end of its file");
    }
    const auto from = all.begin() + static_cast<std::ptrdiff_t>(offset);
    std::vector<std::uint8_t> bytes;
    for (auto times = part.value("times", std::size_t{1}); times != 0; --times) {
      bytes.insert(bytes.end(), from, from + static_cast<std::ptrdiff_t>(size));
    }
    return bytes;
  };
  for (const auto& [id, parts] : j.at("firmware").items()) {
    auto& bytes = files[id];
    if (parts.is_object()) {
      bytes = piece(id, parts);
      continue;
    }
    for (const auto& part : parts) { // several, one after another
      const auto more = piece(id, part);
      bytes.insert(bytes.end(), more.begin(), more.end());
    }
  }
  rom.firmware = [files = std::move(files)](std::string_view id) -> std::optional<std::vector<std::uint8_t>> {
    const auto it = files.find(id);
    return it == files.end() ? std::nullopt : std::optional(it->second);
  };
  for (const auto& c : j.at("cases")) {
    rom.cases.push_back(read_case(c));
  }
  if (rom.cases.empty()) {
    throw std::runtime_error((folder / kFile).string() + " has no cases");
  }
  return rom;
}

std::vector<std::filesystem::path> find_test_roms(const std::filesystem::path& root) {
  std::vector<std::filesystem::path> found;
  std::error_code ec;
  for (auto it = std::filesystem::directory_iterator(root, ec); !ec && it != std::filesystem::directory_iterator();
       it.increment(ec)) {
    if (std::filesystem::is_regular_file(it->path() / kFile)) {
      found.push_back(it->path());
    }
  }
  std::ranges::sort(found);
  return found;
}

TestRomResult run_test_rom(const emu::CoreFactory& factory, const TestRom& rom, const TestRomCase& c,
                           const std::function<void(const emu::VideoView&)>& picture) {
  emu::SettingsValues sync(factory.sync_schema());
  for (const auto& [key, value] : c.sync) {
    sync.set_from_string(key, value);
  }
  SessionOptions options;
  options.firmware = rom.firmware;
  Session session(factory, sync, emu::SettingsValues(factory.settings_schema()), options);

  TestRomResult result;
  auto* bay = session.core().service<emu::MediaBay>();
  for (const auto& [id, file] : c.media) {
    const auto slots = bay == nullptr ? std::span<const emu::MediaSlot>() : bay->slots();
    const auto slot = std::ranges::find(slots, id, &emu::MediaSlot::id);
    if (slot == slots.end()) {
      result.faults.push_back("no slot called " + id);
      continue;
    }
    session.insert_media(static_cast<std::size_t>(slot - slots.begin()), read_bytes(rom.folder / file), file);
  }
  std::vector<std::vector<std::size_t>> buttons;
  for (const auto& press : c.presses) {
    auto& these = buttons.emplace_back();
    for (const auto& name : press.controls) {
      if (const auto button = session.controller().find_button(name)) {
        these.push_back(*button);
      } else {
        result.faults.push_back("no control called " + name);
      }
    }
  }

  auto input = session.make_input();
  Fnv1a64 video;
  Fnv1a64 audio;
  for (std::uint64_t f = 0; f < c.frames; ++f) {
    input.clear();
    for (std::size_t p = 0; p < buttons.size(); ++p) {
      if (f >= c.presses[p].from && f < c.presses[p].to) {
        for (const auto button : buttons[p]) {
          input.set_pressed(button, true);
        }
      }
    }
    session.run_frame(input);
    const auto digest = session.digest();
    video.update(std::as_bytes(std::span(&digest.video, 1)));
    audio.update(std::as_bytes(std::span(&digest.audio, 1)));
    result.digests.lag_frames += digest.lagged ? 1 : 0;
  }
  result.digests.video = to_hex(video.value());
  result.digests.audio = to_hex(audio.value());

  auto* memory = session.core().service<emu::MemoryDomains>();
  Fnv1a64 ram;
  if (const auto* main = memory == nullptr ? nullptr : memory->main_memory(); main != nullptr) {
    const auto all = contents(*main, {});
    ram.update(std::as_bytes(std::span(all)));
  }
  result.digests.memory = to_hex(ram.value());

  if (c.text) {
    check_text(*c.text, memory, result.faults);
  }
  if (!c.digests) {
    result.faults.emplace_back("no digests in test.json yet");
  } else if (result.digests != *c.digests) {
    compare("picture", result.digests.video, c.digests->video, result.faults);
    compare("sound", result.digests.audio, c.digests->audio, result.faults);
    compare("memory", result.digests.memory, c.digests->memory, result.faults);
    compare("lag frames", std::to_string(result.digests.lag_frames), std::to_string(c.digests->lag_frames),
            result.faults);
  }
  if (picture) {
    picture(session.core().video());
  }
  return result;
}

void update_test_rom(const std::filesystem::path& folder, const std::vector<TestRomCase::Digests>& digests) {
  auto j = read_json(folder);
  auto& cases = j.at("cases");
  if (cases.size() != digests.size()) {
    throw std::runtime_error("one set of digests for each case, please");
  }
  for (std::size_t i = 0; i < digests.size(); ++i) {
    const auto& d = digests[i];
    cases[i]["digests"] = {
        {"video", d.video}, {"audio", d.audio}, {"memory", d.memory}, {"lag_frames", d.lag_frames}};
  }
  std::ofstream out(folder / kFile, std::ios::binary);
  out << j.dump(2) << '\n';
  if (!out) {
    throw std::runtime_error("can't write " + (folder / kFile).string());
  }
}

} // namespace vitrine::host
