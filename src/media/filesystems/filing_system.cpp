// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/filing_system.h"

#include <algorithm>

namespace vitrine::media {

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

} // namespace vitrine::media
