// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/registry/formats.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

// Whatever file a machine's slot takes, the media tool has to know. A core can't be made without its firmware, so the
// slots are read out of the cores' sources: {"drive_a", "Drive A", {"dsk", "hfe"}}, and the lists that have a name.

namespace vitrine {
namespace {

bool is_space(char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; }

// The words of the list that opens at `at`, if it has nothing but short words in small letters.
std::optional<std::vector<std::string>> word_list(std::string_view text, std::size_t at) {
  std::vector<std::string> words;
  bool comma = true;
  for (++at; at < text.size(); ++at) {
    if (is_space(text[at])) {
      continue;
    }
    if (text[at] == '}') {
      return words.empty() ? std::nullopt : std::optional(words);
    }
    if (text[at] == ',') {
      comma = true;
      continue;
    }
    const auto end = text[at] == '"' ? text.find('"', at + 1) : std::string_view::npos;
    if (!comma || end == std::string_view::npos) {
      return std::nullopt;
    }
    const auto word = text.substr(at + 1, end - at - 1);
    const auto small = [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); };
    if (word.empty() || word.size() > 9 || !std::ranges::all_of(word, small)) {
      return std::nullopt;
    }
    words.emplace_back(word);
    comma = false;
    at = end;
  }
  return std::nullopt;
}

// Whether the list at `at` is the third thing in braces, after a slot's id and its label.
bool is_slot(std::string_view text, std::size_t at) {
  int depth = 0, commas = 0;
  std::size_t open = at;
  while (open-- > 0) {
    const char c = text[open];
    if (c == '"') {
      const auto start = open == 0 ? std::string_view::npos : text.rfind('"', open - 1);
      if (start == std::string_view::npos) {
        return false;
      }
      open = start;
    } else if (c == ')' || c == '}') {
      ++depth;
    } else if ((c == '(' || c == '{') && depth-- == 0) {
      break;
    } else if (c == ';') {
      return false;
    } else if (c == ',' && depth == 0) {
      ++commas;
    }
  }
  if (open >= text.size() || text[open] != '{' || commas != 2) {
    return false;
  }
  const auto first = text.find_first_not_of(" \n\r\t", open + 1);
  return first != std::string_view::npos && text[first] != '{';
}

// Whether what comes before the list says that it is one of file types: kFloppyTypes = {...}
bool is_named(std::string_view before) {
  constexpr std::string_view kVector = "std::vector<std::string>";
  before = before.substr(0, before.find_last_not_of(" \n\r\t=[]") + 1);
  if (before.ends_with(kVector) || before.ends_with("cassette_(")) {
    return true;
  }
  const auto start = before.find_last_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_");
  const auto name = before.substr(start == std::string_view::npos ? 0 : start + 1);
  return name.find("Types") != std::string_view::npos || name == "floppies";
}

} // namespace

TEST_CASE("Media: every file type that a core's slot takes is in the registry", "[media]") {
  std::set<std::string> known = {"cartridge"}; // the Enterprise's name for what is in its slot, no file type
  for (const auto& format : media::formats()) {
    std::istringstream words{std::string(format.extensions)};
    known.insert(std::istream_iterator<std::string>(words), {});
  }
  std::set<std::string> types, cores;
  const auto root = std::filesystem::path(VITRINE_SOURCE_DIR) / "src" / "cores";
  for (auto it = std::filesystem::recursive_directory_iterator(root); it != std::filesystem::end(it); ++it) {
    const auto file = it->path();
    if (it->is_directory() && (file.filename() == "tests" || file.filename() == "vamiga")) {
      it.disable_recursion_pending();
      continue;
    }
    if (file.extension() != ".cpp" && file.extension() != ".h") {
      continue;
    }
    std::ifstream in(file, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    for (auto at = text.find('{'); at != std::string::npos; at = text.find('{', at + 1)) {
      const auto words = word_list(text, at);
      if (!words) {
        continue;
      }
      const auto before = std::string_view(text).substr(0, at);
      const auto last = before.find_last_not_of(" \n\r\t");
      const bool list = last != std::string_view::npos && (before[last] == ',' || before[last] == '{');
      if (!(list && is_slot(text, at)) && !is_named(before)) {
        continue;
      }
      cores.insert(file.lexically_relative(root).begin()->string());
      for (const auto& word : *words) {
        INFO(file.string() << " takes ." << word);
        CHECK(known.contains(word));
        types.insert(word);
      }
    }
  }
  // the reading itself still works: there are more than these
  CHECK(cores.size() > 70);
  CHECK(types.size() > 240);
}

} // namespace vitrine
