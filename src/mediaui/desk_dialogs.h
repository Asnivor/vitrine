// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "host/media/desk/media_desk.h"
#include "mediaui/file_dialogs.h"

#include <functional>

namespace vitrine::frontend {

// The computer's own file dialogs for a media tool. `dialogs` outlives it.
[[nodiscard]] host::MediaDesk::Dialogs desk_dialogs(FileDialogs& dialogs, std::function<void()> keep_config,
                                                    std::function<void()> close);

} // namespace vitrine::frontend
