// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/logic/pla/berkeley_pla.h"

#include <algorithm>
#include <charconv>
#include <stdexcept>
#include <string_view>
#include <system_error>

namespace vitrine::devices {
namespace {

constexpr int kMostColumns = 32;
constexpr std::string_view kBlank = " \t\r|";

// The next word of a line, which is cut from it; empty at its end.
std::string_view next_word(std::string_view& line) {
  const std::size_t begin = line.find_first_not_of(kBlank);
  if (begin == std::string_view::npos) {
    line = {};
    return {};
  }
  line.remove_prefix(begin);
  const std::size_t length = std::min(line.find_first_of(kBlank), line.size());
  const std::string_view word = line.substr(0, length);
  line.remove_prefix(length);
  return word;
}

int read_columns(std::string_view word) {
  int columns = 0;
  const auto result = std::from_chars(word.data(), word.data() + word.size(), columns);
  if (result.ec != std::errc{} || columns < 1 || columns > kMostColumns) {
    throw std::runtime_error("This logic array has a number of inputs or outputs that can't be.");
  }
  return columns;
}

} // namespace

BerkeleyPla::BerkeleyPla(std::span<const std::uint8_t> text) {
  std::string_view rest(reinterpret_cast<const char*>(text.data()), text.size());
  while (!rest.empty()) {
    const std::size_t end = std::min(rest.find('\n'), rest.size());
    std::string_view line = rest.substr(0, end);
    rest.remove_prefix(std::min(end + 1, rest.size()));
    line = line.substr(0, line.find('#')); // a remark
    const std::string_view first = next_word(line);
    if (first.empty()) {
      continue;
    }
    if (first == ".i") {
      inputs_ = read_columns(next_word(line));
    } else if (first == ".o") {
      outputs_ = read_columns(next_word(line));
    } else if (first.front() != '.') {
      const std::string_view driven = next_word(line);
      if (inputs_ == 0 || first.size() != static_cast<std::size_t>(inputs_) ||
          driven.size() != static_cast<std::size_t>(outputs_)) {
        throw std::runtime_error("This isn't a logic array in Berkeley's format.");
      }
      Term term;
      for (std::size_t column = 0; column < first.size(); ++column) {
        const std::uint32_t bit = 1u << column;
        term.mask |= first[column] == '0' || first[column] == '1' ? bit : 0u;
        term.value |= first[column] == '1' ? bit : 0u;
      }
      for (std::size_t column = 0; column < driven.size(); ++column) {
        term.drives |= driven[column] == '1' ? 1u << column : 0u;
      }
      terms_.push_back(term);
    }
  }
  if (terms_.empty()) {
    throw std::runtime_error("This isn't a logic array in Berkeley's format.");
  }
}

std::uint32_t BerkeleyPla::read(std::uint32_t inputs) const {
  std::uint32_t outputs = 0;
  for (const Term& term : terms_) {
    outputs |= (inputs & term.mask) == term.value ? term.drives : 0u;
  }
  return outputs;
}

} // namespace vitrine::devices
