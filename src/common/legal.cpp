// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/legal.h"

#include <cstddef>
#include <utility>

namespace vitrine::legal {

namespace {

std::string_view trimmed(std::string_view s) {
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) {
    s.remove_prefix(1);
  }
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) {
    s.remove_suffix(1);
  }
  return s;
}

// Without the marks of code and bold, and a link as its words.
std::string plain(std::string_view s) {
  std::string out;
  for (std::size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '`') {
      continue;
    }
    if (s.substr(i, 2) == "**") {
      ++i;
      continue;
    }
    if (s.substr(i, 2) == "\\|") {
      out += '|';
      ++i;
      continue;
    }
    if (s[i] == '[') {
      const auto middle = s.find("](", i);
      const auto end = middle == std::string_view::npos ? middle : s.find(')', middle);
      if (end != std::string_view::npos && s.substr(i + 1, middle - i - 1).find('[') == std::string_view::npos) {
        out += plain(s.substr(i + 1, middle - i - 1));
        i = end;
        continue;
      }
    }
    out += s[i];
  }
  return out;
}

std::vector<std::string> cells(std::string_view line) {
  std::vector<std::string> out;
  line.remove_prefix(1); // the first bar
  std::size_t from = 0;
  for (std::size_t i = 0; i < line.size(); ++i) {
    if (line[i] == '|' && (i == 0 || line[i - 1] != '\\')) {
      out.push_back(plain(trimmed(line.substr(from, i - from))));
      from = i + 1;
    }
  }
  return out;
}

template <typename F>
void each_line(std::string_view text, F&& take) {
  while (!text.empty()) {
    const auto end = text.find('\n');
    auto line = text.substr(0, end);
    text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
    if (!line.empty() && line.back() == '\r') {
      line.remove_suffix(1);
    }
    take(line);
  }
}

} // namespace

const std::vector<std::string>& notice() {
  static const std::vector<std::string> kNotice = {
      "Copyright (C) 2026 Vitrine contributors, and the authors of the software it is built with.",
      "Vitrine is free software: you can redistribute it and modify it under the terms of the GNU General Public "
      "License, version 3 or (at your option) any later version.",
      "It comes with ABSOLUTELY NO WARRANTY, to the extent permitted by law; not even the implied warranty of "
      "merchantability or fitness for a particular purpose.",
      "The licence is in the file LICENSE, and the software it is built with, whose it is and under which licence, in "
      "THIRD-PARTY-NOTICES.md. Both come with Vitrine.",
      "The source code: https://github.com/Asnivor/vitrine",
  };
  return kNotice;
}

std::vector<Row> third_party(std::string_view markdown) {
  std::vector<Row> rows;
  std::string heading;
  std::vector<std::string> names; // the table's columns
  each_line(markdown, [&](std::string_view line) {
    if (line.starts_with("## ")) {
      heading = plain(trimmed(line.substr(3)));
      names.clear();
      return;
    }
    if (!line.starts_with("|")) {
      names.clear();
      return;
    }
    if (line.starts_with("|--") || line.starts_with("| --")) {
      return;
    }
    const auto columns = cells(line);
    if (names.empty()) {
      names = columns;
      return;
    }
    if (columns.empty()) {
      return;
    }
    Row row{std::exchange(heading, {}), columns.front(), {}};
    for (std::size_t i = 1; i < columns.size(); ++i) {
      if (!columns[i].empty()) {
        row.text += (row.text.empty() ? "" : "\n") + (i < names.size() ? names[i] + ": " : std::string()) + columns[i];
      }
    }
    rows.push_back(std::move(row));
  });
  return rows;
}

std::vector<Row> paragraphs(std::string_view text) {
  std::vector<Row> rows;
  std::string paragraph;
  const auto end = [&] {
    if (!paragraph.empty()) {
      rows.push_back({{}, {}, std::exchange(paragraph, {})});
    }
  };
  each_line(text, [&](std::string_view line) {
    if (trimmed(line).empty()) {
      end();
      return;
    }
    paragraph += (paragraph.empty() ? "" : "\n") + std::string(line);
  });
  end();
  return rows;
}

} // namespace vitrine::legal
