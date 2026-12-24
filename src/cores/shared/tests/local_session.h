// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <exception>
#include <memory>
#include <string>

namespace vitrine::cores {

// Starts a session, or skips the test where the core's firmware isn't here: continuous integration has only what the
// repository may hold. Not for use inside CHECK or REQUIRE, which take the skip for a failure.
inline std::unique_ptr<host::Session> start_or_skip(const emu::CoreFactory& factory, const emu::SettingsValues& sync,
                                                    const host::SessionOptions& options) {
  try {
    return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
  } catch (const std::exception& error) {
    const std::string message = error.what();
    if (message.find("irmware") != std::string::npos || message.find("ROM") != std::string::npos) {
      SKIP("Local firmware is missing: " << message);
    }
    throw;
  }
}

} // namespace vitrine::cores
