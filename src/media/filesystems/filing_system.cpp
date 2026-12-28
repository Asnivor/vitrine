// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::media {

std::optional<std::size_t> free_run(const std::vector<bool>& used, std::size_t length) {
  std::size_t run = 0;
  for (std::size_t n = 0; n < used.size(); ++n) {
    run = used[n] ? 0 : run + 1;
    if (run == length) {
      return n + 1 - length;
    }
  }
  return std::nullopt;
}

FileData read_run(const Source& source, std::uint64_t offset, std::uint64_t size) {
  FileData data;
  const auto there = offset < source.size() ? std::min(size, source.size() - offset) : 0;
  if (there < size) {
    data.problem = "its end is past the end of the disk";
  }
  data.bytes.resize(static_cast<std::size_t>(there));
  constexpr std::size_t kStep = 2048; // so that what is bad is told closely
  for (std::size_t at = 0; at < data.bytes.size(); at += kStep) {
    const auto part = std::span(data.bytes).subspan(at, std::min(kStep, data.bytes.size() - at));
    if (!source.read(offset + at, part)) {
      if (!data.bad.empty() && data.bad.back().offset + data.bad.back().length == at) {
        data.bad.back().length += part.size();
      } else {
        data.bad.push_back({at, part.size()});
      }
    }
  }
  return data;
}

std::string FilingSystem::add(EditSource&, const FileEntry*, const NewFile&) const {
  throw std::runtime_error("the tool can't put files on this kind of disk yet");
}

std::string FilingSystem::make_folder(EditSource&, const FileEntry*, std::string_view) const {
  throw std::runtime_error("this kind of disk has no folders the tool can make");
}

void FilingSystem::remove(EditSource&, const FileEntry*, const FileEntry&) const {
  throw std::runtime_error("the tool can't delete files on this kind of disk yet");
}

std::string FilingSystem::rename(EditSource&, const FileEntry*, const FileEntry&, std::string_view) const {
  throw std::runtime_error("the tool can't rename files on this kind of disk yet");
}

std::string upper(std::string_view text) {
  std::string out(text);
  std::ranges::transform(out, out.begin(), [](char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c; });
  return out;
}

std::pair<std::string, std::string> split_name(std::string_view name) {
  const auto dot = name.rfind('.');
  if (dot == std::string_view::npos || dot == 0) {
    return {std::string(name), {}};
  }
  return {std::string(name.substr(0, dot)), std::string(name.substr(dot + 1))};
}

std::string plain_letters(std::string_view name, std::string_view forbidden) {
  std::string out;
  for (const char c : name) {
    const auto u = static_cast<unsigned char>(c);
    if (u >= 0x80 && u < 0xC0) {
      continue; // the rest of a letter that has already become one
    }
    out += u <= 0x20 || u >= 0x7F || forbidden.find(c) != std::string_view::npos ? '_' : c;
  }
  return out;
}

} // namespace vitrine::media
