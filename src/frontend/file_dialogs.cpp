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
  auto* request = new Request{this, std::move(filters), {}, start.string(),
                              [done = std::move(done)](std::vector<std::filesystem::path> chosen) { done(chosen.front()); }};
  prepare(request->filters, request->sdl_filters);
  SDL_ShowOpenFileDialog(on_result, request, window_, request->sdl_filters.data(),
                         static_cast<int>(request->sdl_filters.size()),
                         request->start.empty() ? nullptr : request->start.c_str(), false);
}

void FileDialogs::open_many(std::vector<Filter> filters, const std::filesystem::path& start, DoneMany done) {
  auto* request = new Request{this, std::move(filters), {}, start.string(), std::move(done)};
  prepare(request->filters, request->sdl_filters);
  SDL_ShowOpenFileDialog(on_result, request, window_, request->sdl_filters.data(),
                         static_cast<int>(request->sdl_filters.size()),
                         request->start.empty() ? nullptr : request->start.c_str(), true);
}

void FileDialogs::save(std::vector<Filter> filters, const std::filesystem::path& start, Done done) {
  auto* request = new Request{this, std::move(filters), {}, start.string(),
                              [done = std::move(done)](std::vector<std::filesystem::path> chosen) { done(chosen.front()); }};
  prepare(request->filters, request->sdl_filters);
  SDL_ShowSaveFileDialog(on_result, request, window_, request->sdl_filters.data(),
                         static_cast<int>(request->sdl_filters.size()),
                         request->start.empty() ? nullptr : request->start.c_str());
}

void FileDialogs::open_folder(const std::filesystem::path& start, Done done) {
  auto* request = new Request{this, {}, {}, start.string(),
                              [done = std::move(done)](std::vector<std::filesystem::path> chosen) { done(chosen.front()); }};
  SDL_ShowOpenFolderDialog(on_result, request, window_, request->start.empty() ? nullptr : request->start.c_str(), false);
}

void SDLCALL FileDialogs::on_result(void* userdata, const char* const* files, int /*filter*/) {
  auto* request = static_cast<Request*>(userdata);
  if (files != nullptr && files[0] != nullptr) {
    std::vector<std::filesystem::path> chosen;
    for (const char* const* f = files; *f != nullptr; ++f) {
      chosen.push_back(path_from_utf8(*f));
    }
    std::lock_guard lock(request->owner->mutex_);
    request->owner->ready_.emplace_back(std::move(request->done), std::move(chosen));
  }
  delete request;
}

void FileDialogs::pump() {
  std::vector<std::pair<DoneMany, std::vector<std::filesystem::path>>> ready;
  {
    std::lock_guard lock(mutex_);
    ready.swap(ready_);
  }
  for (auto& [done, paths] : ready) {
    done(std::move(paths));
  }
}

} // namespace vitrine::frontend
