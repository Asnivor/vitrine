// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// Media conversions for the Amiga core: images vAmiga doesn't read itself, turned into ones it does.

#pragma once

#include "devices/storage/floppy/media/flux_disk.h"
#include "devices/storage/optical/cd_image/cd_image.h"
#include "emu/services.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::cores::amiga {

// vAmiga reads raw MFM tracks from the extended ADF ("UAE-1ADF"): a 12-byte header, a 12-byte entry per track (type 1
// is raw MFM; then the bytes stored and the bits used, big-endian) and the tracks' bits, first bit in the top of each
// byte. An IPF is decoded by Vitrine's own reader (formats/ipf) and its tracks' cells, one per MFM bit, written out
// that way. Weak cells are read as stored: the extended ADF has no place for them.
[[nodiscard]] std::vector<std::uint8_t> eadf_from_flux(const devices::FluxDisk& disk);

// A CD as one medium: a cue sheet and the files it names (from a zip, or the files beside a .cue), as Vitrine's own
// image ("VTRCDIM1", then each file's name and bytes); nullopt when the files hold no cue sheet.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> cd_bundle_from_files(std::span<const emu::NamedFile> files);
// The disc in an image the CD slot was given: such a bundle, or an ISO. Throws std::runtime_error when it can't be
// read (a cue sheet alone, without its files).
[[nodiscard]] std::shared_ptr<const devices::optical::CdImage> cd_from_image(std::span<const std::uint8_t> image);

} // namespace vitrine::cores::amiga
