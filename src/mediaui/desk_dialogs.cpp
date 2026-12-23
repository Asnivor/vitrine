// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "mediaui/desk_dialogs.h"

#include <utility>

namespace vitrine::frontend {

host::MediaDesk::Dialogs desk_dialogs(FileDialogs& dialogs, std::function<void()> keep_config,
                                      std::function<void()> close) {
  host::MediaDesk::Dialogs out;
  out.open = [&dialogs](const std::filesystem::path& start, std::function<void(host::MediaDesk::Paths)> chosen) {
    dialogs.open_many({{"Every file", "*"}}, start, std::move(chosen));
  };
  out.save = [&dialogs](const std::string& kind, const std::string& extension, const std::filesystem::path& start,
                        std::function<void(std::filesystem::path)> chosen) {
    dialogs.save({{kind, extension}}, start, std::move(chosen));
  };
  out.folder = [&dialogs](const std::filesystem::path& start, std::function<void(std::filesystem::path)> chosen) {
    dialogs.open_folder(start, std::move(chosen));
  };
  out.keep_config = std::move(keep_config);
  out.close = std::move(close);
  return out;
}

} // namespace vitrine::frontend
