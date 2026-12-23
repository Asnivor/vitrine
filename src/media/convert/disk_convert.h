// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "media/convert/convert.h"

// Hard disks and CDs written in another format (convert.h has the floppy disks' and the way in).

namespace vitrine::media {

[[nodiscard]] std::span<const Target> hard_disk_targets();
[[nodiscard]] std::span<const Target> cd_targets();
[[nodiscard]] Conversion convert_hard_disk(const Medium& medium, std::string_view target);
[[nodiscard]] Conversion convert_cd(const Medium& medium, std::string_view target);

} // namespace vitrine::media
