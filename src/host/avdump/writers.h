// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

// The writers behind make_dump_writer, one file each.

#include "host/avdump/dump_settings.h"

namespace vitrine::host {

[[nodiscard]] std::unique_ptr<AvWriter> make_nut_writer(const std::filesystem::path& path);
[[nodiscard]] std::unique_ptr<AvWriter> make_jmd_writer(const std::filesystem::path& path, int compression, int threads,
                                                        const std::optional<DumpMovie>& movie);
[[nodiscard]] std::unique_ptr<AvWriter> make_gif_writer(const std::filesystem::path& path, int frameskip, int delay);
[[nodiscard]] std::unique_ptr<AvWriter> make_image_sequence_writer(const std::filesystem::path& path);
[[nodiscard]] std::unique_ptr<AvWriter> make_syncless_writer(const std::filesystem::path& path);
#ifdef _WIN32
[[nodiscard]] std::unique_ptr<AvWriter> make_avi_writer(const std::filesystem::path& path, const std::string& codec);
#endif

} // namespace vitrine::host
