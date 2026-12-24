// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/twiggy_disk.h"

#include <cstdint>
#include <span>
#include <stdexcept>
#include <vector>

namespace vitrine::devices {

class TwiggyImageError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

// A Twiggy disk and what its image said beside the sectors.
struct TwiggyImage {
  TwiggyDisk disk;
  std::vector<std::uint8_t> header;  // the DiskCopy image's 84 bytes (its name, encoding and format)
};

// Whether an image of `size` bytes that starts so is a DiskCopy 4.2 image of a Twiggy disk's 1702 sectors.
[[nodiscard]] bool is_twiggy_image(std::span<const std::uint8_t> start, std::uint64_t size);

// Throws TwiggyImageError if it is not one.
[[nodiscard]] TwiggyImage load_twiggy_image(std::span<const std::uint8_t> image);

// The disk as it now is, as an image of the same kind. A sector that can't be read back is empty in it.
[[nodiscard]] std::vector<std::uint8_t> write_twiggy_image(const TwiggyImage& source);

} // namespace vitrine::devices
