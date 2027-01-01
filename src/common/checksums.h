// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "common/crc32.h"
#include "common/md5.h"
#include "common/sha1.h"
#include "common/sha256.h"

#include <cstddef>
#include <span>
#include <string>
#include <string_view>

namespace vitrine {

// The four by which lists of ROMs, disks and tapes name a file, in lower-case hex. Vitrine itself goes by the SHA-1.
struct Checksums {
  std::string crc32;
  std::string md5;
  std::string sha1;
  std::string sha256;

  // Whether `text` is one of them, in capitals or not.
  [[nodiscard]] bool has(std::string_view text) const;
};

// Works them out together, for a file that is read in parts.
class ChecksumMaker {
public:
  void add(std::span<const std::byte> data);
  [[nodiscard]] Checksums finish(); // the object is then spent

private:
  Crc32 crc32_;
  Md5 md5_;
  Sha1 sha1_;
  Sha256 sha256_;
};

[[nodiscard]] Checksums checksums(std::span<const std::byte> data);

} // namespace vitrine
