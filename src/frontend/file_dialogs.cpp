// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/file_dialogs.h"

namespace vitrine::frontend {

namespace {

void prepare(std::vector<FileDialogs::Filter>& filters, std::vector<SDL_DialogFileFilter>& sdl) {
  sdl.clear();
  for (const auto& f : filters) {
    sdl.push_back({f.name.c_str(), f.pattern.c_str()});
  }
}

} // namespace

void FileDialogs::open(std::vector<Filter> filters, const std::filesystem::path& start, Done done) {
  auto* request = new Request{this, std::move(filters), {}, start.string(), std::move(done)};
  prepare(request->filters, request->sdl_filters);
  SDL_ShowOpenFileDialog(on_result, request, window_, request->sdl_filters.data(),
                         static_cast<int>(request->sdl_filters.size()),
                         request->start.empty() ? nullptr : request->start.c_str(), false);
}

void FileDialogs::save(std::vector<Filter> filters, const std::filesystem::path& start, Done done) {
  auto* request = new Request{this, std::move(filters), {}, start.string(), std::move(done)};
  prepare(request->filters, request->sdl_filters);
  SDL_ShowSaveFileDialog(on_result, request, window_, request->sdl_filters.data(),
                         static_cast<int>(request->sdl_filters.size()),
                         request->start.empty() ? nullptr : request->start.c_str());
}

void SDLCALL FileDialogs::on_result(void* userdata, const char* const* files, int /*filter*/) {
  auto* request = static_cast<Request*>(userdata);
  if (files != nullptr && files[0] != nullptr) {
    std::lock_guard lock(request->owner->mutex_);
    request->owner->ready_.emplace_back(std::move(request->done), path_from_utf8(files[0]));
  }
  delete request;
}

void FileDialogs::pump() {
  std::vector<std::pair<Done, std::filesystem::path>> ready;
  {
    std::lock_guard lock(mutex_);
    ready.swap(ready_);
  }
  for (auto& [done, path] : ready) {
    done(path);
  }
}

} // namespace vitrine::frontend
