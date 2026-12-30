// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Every line that says where ported code comes from names a commit or a version, and licenses/sources.json knows that
// commit: a project may change its licence later, and ours is the one that held then (docs/licensing.md).

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace fs = std::filesystem;

std::string read(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

bool is_hex(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }
bool is_digit(char c) { return c >= '0' && c <= '9'; }

// The commits that follow "@" or "commit".
std::vector<std::string> commits(std::string_view text) {
  std::vector<std::string> found;
  for (std::size_t i = 0; i < text.size(); ++i) {
    std::size_t at = 0;
    if (text[i] == '@') {
      at = i + 1;
    } else if (text.substr(i, 7) == "commit ") {
      at = i + 7;
    } else {
      continue;
    }
    while (at < text.size() && text[at] == ' ') {
      ++at;
    }
    std::size_t end = at;
    while (end < text.size() && is_hex(text[end])) {
      ++end;
    }
    if (end - at >= 7 && (end == text.size() || !std::isalnum(static_cast<unsigned char>(text[end])))) {
      found.emplace_back(text.substr(at, end - at));
    }
  }
  return found;
}

// A version ("4.40"), a date, or the words for a source that has no public commit.
bool names_a_version(std::string_view text) {
  for (std::size_t i = 1; i + 1 < text.size(); ++i) {
    if (text[i] == '.' && is_digit(text[i - 1]) && is_digit(text[i + 1])) {
      return true;
    }
  }
  return text.find("(not upstream)") != text.npos || text.find("as of 20") != text.npos ||
         text.find("(2004)") != text.npos;
}

// The comment that begins with "Derived from:", its lines run together.
std::string whole_comment(std::string_view text, std::size_t from) {
  std::string all;
  for (int line = 0; line < 16; ++line) {
    const std::size_t end = std::min(text.find('\n', from), text.size());
    std::string_view part = text.substr(from, end - from);
    if (line > 0) {
      const std::size_t start = part.find_first_not_of(" \t");
      if (start == part.npos || (part.substr(start, 2) != "//" && part[start] != '*') ||
          part.find("Derived from:") != part.npos || part.find("Modifications") != part.npos ||
          part.find("SPDX") != part.npos) {
        break;
      }
    }
    all += part;
    all += ' ';
    if (end == text.size()) {
      break;
    }
    from = end + 1;
  }
  return all;
}

} // namespace

TEST_CASE("Ported code names the commit or version that it came from", "[licences]") {
  const fs::path root = VITRINE_SOURCE_DIR;
  std::vector<std::string> known;
  const auto list = nlohmann::json::parse(read(root / "licenses/sources.json"));
  for (const auto& source : list.at("sources")) {
    CHECK_FALSE(source.at("licence").get<std::string>().empty());
    for (const auto& commit : source.value("commits", nlohmann::json::array())) {
      known.push_back(commit.at("commit"));
    }
  }
  REQUIRE(known.size() > 50);
  std::size_t lines = 0;
  for (const auto& entry : fs::recursive_directory_iterator(root / "src")) {
    const auto type = entry.path().extension();
    if (type != ".cpp" && type != ".h" && type != ".inl" && type != ".inc" && type != ".hpp" && type != ".c") {
      continue;
    }
    const std::string text = read(entry.path());
    for (std::size_t at = 0; (at = text.find("Derived from:", at)) != text.npos; at += 13) {
      ++lines;
      const std::string comment = whole_comment(text, at);
      const auto named = commits(comment);
      if (named.empty() && !names_a_version(comment)) {
        FAIL_CHECK(entry.path().generic_string() << " names no commit or version: " << comment);
      }
      for (const auto& commit : named) {
        if (std::none_of(known.begin(), known.end(), [&](const std::string& k) {
              const std::size_t n = std::min(k.size(), commit.size());
              return k.compare(0, n, commit, 0, n) == 0;
            })) {
          FAIL_CHECK(entry.path().generic_string() << ": " << commit << " is not in licenses/sources.json");
        }
      }
    }
  }
  CHECK(lines > 1500);
}
