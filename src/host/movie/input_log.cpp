// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b src/BizHawk.Emulation.Common/Base Implementations/Bk2MnemonicLookup.cs and
//               src/BizHawk.Client.Common/movie/bk2/Bk2LogEntryGenerator.cs, Bk2Controller.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "host/movie/input_log.h"

#include <charconv>
#include <format>
#include <stdexcept>
#include <unordered_map>

namespace vitrine::host {

namespace {

// BizHawk's base table (the entries relevant to computers and generic pads).
const std::unordered_map<std::string_view, char>& base_table() {
  static const std::unordered_map<std::string_view, char> table = {
      {"Power", 'P'},  {"Reset", 'r'},     {"Pause", 'p'},  {"Up", 'U'},       {"Down", 'D'},
      {"Left", 'L'},   {"Right", 'R'},     {"Select", 's'}, {"Start", 'S'},    {"Button", 'B'},
      {"Button 1", '1'}, {"Button 2", '2'}, {"Button 3", '3'}, {"Fire", 'F'},  {"Trigger", '1'},
      {"Next Disk", '>'}, {"Previous Disk", '<'}, {"F1", '1'}, {"F2", '2'},    {"F3", '3'},
      {"F4", '4'},     {"F5", '5'},        {"F6", '6'},     {"F7", '7'},       {"F8", '8'},
      {"F9", '9'},     {"F10", '0'},
  };
  return table;
}

// BizHawk's per-system overrides (ZX Spectrum now; CPC added with its core).
const std::unordered_map<std::string_view, std::unordered_map<std::string_view, char>>& system_overrides() {
  static const std::unordered_map<std::string_view, std::unordered_map<std::string_view, char>> table = {
      {"ZXSpectrum",
       {{"Caps Shift", '^'},       {"Caps Lock", 'L'},         {"Period", '_'},          {"Symbol Shift", 'v'},
        {"Semi-Colon", ';'},       {"Quote", '"'},             {"Comma", ','},           {"True Video", 'T'},
        {"Inv Video", 'I'},        {"Break", 'B'},             {"Delete", 'D'},          {"Graph", 'G'},
        {"Extend Mode", 'M'},      {"Edit", 'E'},              {"Play Tape", 'P'},       {"Stop Tape", 'S'},
        {"RTZ Tape", 'r'},         {"Record Tape", 'R'},       {"Insert Next Tape", '>'}, {"Insert Previous Tape", '<'},
        {"Next Tape Block", ']'},  {"Prev Tape Block", '['},   {"Get Tape Status", 'S'}, {"Insert Next Disk", '}'},
        {"Insert Previous Disk", '{'}, {"Get Disk Status", 's'}, {"Return", 'e'},        {"Space", '-'},
        {"Up Cursor", 'u'},        {"Down Cursor", 'd'},       {"Left Cursor", 'l'},     {"Right Cursor", 'r'}}},
  };
  return table;
}

std::vector<std::string_view> split(std::string_view s, char sep) {
  std::vector<std::string_view> parts;
  std::size_t start = 0;
  while (start <= s.size()) {
    const auto at = s.find(sep, start);
    const auto end = at == std::string_view::npos ? s.size() : at;
    parts.push_back(s.substr(start, end - start));
    start = end + 1;
  }
  return parts;
}

} // namespace

char mnemonic(std::string_view control, std::string_view system_id) {
  std::string key(control);
  if (key.starts_with("Key ")) {
    key.erase(0, 4);
  }
  // Strip a "P<n> " player prefix (1-2 digits), as BizHawk does.
  if (key.size() > 2 && key[0] == 'P' && key[1] >= '0' && key[1] <= '9') {
    const std::size_t digits = (key.size() > 3 && key[2] >= '0' && key[2] <= '9') ? 2 : 1;
    if (key.size() > 1 + digits && key[1 + digits] == ' ') {
      key.erase(0, 2 + digits);
    }
  }
  if (const auto sys = system_overrides().find(system_id); sys != system_overrides().end()) {
    if (const auto it = sys->second.find(key); it != sys->second.end()) {
      return it->second;
    }
  }
  if (const auto it = base_table().find(key); it != base_table().end()) {
    return it->second;
  }
  if (key.size() == 1) {
    return key[0] == '.' ? 'p' : key[0];
  }
  return '!';
}

InputLogCodec::InputLogCodec(const emu::ControllerDefinition& def, std::string system_id) {
  for (const auto& group : def.log_groups()) {
    std::vector<Column> cols;
    for (const auto& c : group) {
      const std::string& name = c.is_axis ? def.axes()[c.index].name : def.buttons()[c.index].name;
      cols.push_back({name, c.is_axis, static_cast<int>(c.index), mnemonic(name, system_id)});
    }
    groups_.push_back(std::move(cols));
  }
  for (const auto& g : groups_) {
    log_key_ += '#';
    for (const auto& c : g) {
      log_key_ += c.name + '|';
    }
  }
}

InputLogCodec::InputLogCodec(const emu::ControllerDefinition& def, std::string system_id, std::string_view log_key)
    : log_key_(log_key) {
  // "#a|b|#c|d|" -> groups [a, b] [c, d]
  for (const auto group_text : split(log_key, '#')) {
    if (group_text.empty()) {
      continue;
    }
    std::vector<Column> cols;
    for (const auto name : split(group_text, '|')) {
      if (name.empty()) {
        continue;
      }
      Column col{std::string(name), false, -1, mnemonic(name, system_id)};
      if (const auto axis = def.find_axis(name)) {
        col.is_axis = true;
        col.index = static_cast<int>(*axis);
      } else if (const auto button = def.find_button(name)) {
        col.index = static_cast<int>(*button);
      }
      cols.push_back(std::move(col));
    }
    groups_.push_back(std::move(cols));
  }
}

std::string InputLogCodec::encode(const emu::InputFrame& input) const {
  std::string line = "|";
  for (const auto& group : groups_) {
    for (const auto& c : group) {
      if (c.is_axis) {
        const auto v = c.index >= 0 ? input.axis(static_cast<std::size_t>(c.index)) : 0;
        line += std::format("{:>5},", v);  // BizHawk: value padded to 5, then a comma
      } else {
        line += c.index >= 0 && input.pressed(static_cast<std::size_t>(c.index)) ? c.mnemonic : '.';
      }
    }
    line += '|';
  }
  return line;
}

void InputLogCodec::decode(std::string_view line, emu::InputFrame& out) const {
  out.clear();
  std::size_t pos = 0;
  const auto skip_bars = [&] {
    while (pos < line.size() && line[pos] == '|') {
      ++pos;
    }
  };
  for (const auto& group : groups_) {
    skip_bars();
    for (const auto& c : group) {
      if (c.is_axis) {
        const auto comma = line.find(',', pos);
        if (comma == std::string_view::npos) {
          throw std::runtime_error("malformed input log line (axis): " + std::string(line));
        }
        auto text = line.substr(pos, comma - pos);
        while (!text.empty() && text.front() == ' ') {
          text.remove_prefix(1);
        }
        std::int32_t v = 0;
        const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), v);
        if (ec != std::errc{} || ptr != text.data() + text.size()) {
          throw std::runtime_error("malformed input log line (axis value): " + std::string(line));
        }
        if (c.index >= 0) {
          out.set_axis(static_cast<std::size_t>(c.index), v);
        }
        pos = comma + 1;
      } else {
        if (pos >= line.size()) {
          throw std::runtime_error("input log line is too short: " + std::string(line));
        }
        if (c.index >= 0 && line[pos] != '.') {
          out.set_pressed(static_cast<std::size_t>(c.index), true);
        }
        ++pos;
      }
    }
  }
}

} // namespace vitrine::host
