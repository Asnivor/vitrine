// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/contents/contents.h"

namespace vitrine::media {

Contents open_contents(const Format& format, std::span<const std::uint8_t> data, std::string_view name) {
  switch (format.kind) {
  case Kind::Archive:
    return open_archive(format, data);
  case Kind::Cartridge:
    return open_cartridge(format, data, name);
  case Kind::Snapshot:
    return open_snapshot(format, data);
  case Kind::Music:
    return open_music(format, data, name);
  case Kind::Program:
    return open_program(format, data, name);
  default:
    return {};
  }
}

} // namespace vitrine::media
