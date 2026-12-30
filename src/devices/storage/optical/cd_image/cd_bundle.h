// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/optical/cd_image/cd_image.h"
#include "emu/services.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::devices::optical {

// A CD as one medium: a cue sheet and the files it names (from a zip, or the files beside a .cue), as Vitrine's own
// image ("VTRCDIM1", then each file's name and bytes); nullopt when the files hold no cue sheet.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> cd_bundle_from_files(std::span<const emu::NamedFile> files,
                                                                           bool subcode = false);
// The disc in an image the CD slot was given: such a bundle, or an ISO. Throws std::runtime_error when it can't be
// read (a cue sheet alone, without its files).
[[nodiscard]] std::shared_ptr<const CdImage> cd_from_image(std::span<const std::uint8_t> image, bool subcode = false);

} // namespace vitrine::devices::optical
