// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::cores::cpschanger {

// The files of an archive as a ".cps", whatever their names are. Of several versions the one for the CPS Changer comes
// first and then a Japanese one. Nothing if no game is whole.
std::optional<std::vector<std::uint8_t>> cps_from_set(std::span<const emu::NamedFile> files);

} // namespace vitrine::cores::cpschanger
