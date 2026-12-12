// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/long_path.h"

#include <string>

namespace vitrine {

std::filesystem::path long_path(const std::filesystem::path& path) {
#ifdef _WIN32
  constexpr std::size_t kLimit = 240; // (MAX_PATH less room for a name the caller adds)
  std::error_code ec;
  // (a relative path counts at its full length once Windows resolves it)
  const auto full = path.is_absolute() ? path : std::filesystem::absolute(path, ec);
  if (ec || !full.is_absolute()) {
    return path;
  }
  std::wstring p = full.lexically_normal().native();
  if (p.size() < kLimit || p.starts_with(L"\\\\?\\")) {
    return path;
  }
  for (auto& c : p) {
    c = c == L'/' ? L'\\' : c;
  }
  if (p.starts_with(L"\\\\")) {
    return std::filesystem::path(L"\\\\?\\UNC\\" + p.substr(2));
  }
  return std::filesystem::path(L"\\\\?\\" + p);
#else
  return path;
#endif
}

} // namespace vitrine
