// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <nlohmann/json_fwd.hpp>

#include <functional>
#include <span>

namespace vitrine::host {

// What the cores say about themselves, for the documentation site (docs/site.md): each system with its models, parts,
// settings, firmware, keys and media. A machine's sockets are known only once it is made, which needs its firmware, so
// `firmware` gives a core's; without it, or where a file is missing, a system's "slots" are left out.
using FirmwareFor = std::function<emu::FirmwareProvider(const emu::CoreFactory&)>;
[[nodiscard]] nlohmann::ordered_json catalogue(std::span<const emu::CoreFactory* const> cores,
                                               const FirmwareFor& firmware = {});

// One system of it.
[[nodiscard]] nlohmann::ordered_json catalogue_entry(const emu::CoreFactory& core, const FirmwareFor& firmware = {});

// Gives the systems of `fresh` whose sockets aren't known those that an older catalogue has.
void keep_known_slots(nlohmann::ordered_json& fresh, const nlohmann::ordered_json& older);

} // namespace vitrine::host
