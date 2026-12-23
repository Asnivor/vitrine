// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The media tool in Vitrine (docs/media-library.md): the desk is host::MediaDesk, its window window/media_tool.

#include "frontend/app.h"
#include "host/media/image_tool.h"
#include "window/program_files.h"

namespace vitrine::frontend {

void App::open_media_tool(const std::vector<std::filesystem::path>& files) {
  if (!files.empty()) {
    media_desk_->open(files);
  }
  ui_->media_tool().open();
}

// Once a loop.
void App::update_media_tool() {
  auto& window = ui_->media_tool();
  if (window.is_open()) {
    window.update();
    media_tool_busy_ = media_desk_->view().busy;
  } else if (media_tool_busy_ && media_desk_->update() && !media_desk_->view().busy) { // it went on saving by itself
    media_tool_busy_ = false;
    notify(media_desk_->view().note);
  }
}

host::MediaDesk::Around App::media_tool_around() {
  host::MediaDesk::Around around;
  media_sound_ = std::make_unique<SoundPlayer>();
  add_sound(around, *media_sound_);
  around.run = [this](const std::filesystem::path& file) {
    ui_->media_tool().close();
    play_files({file});
  };
  around.run_label = "Run it";
  if (has_program("vitrine-media")) {
    around.pass_on = [](const std::vector<std::filesystem::path>& files) {
      std::vector<std::string> names;
      for (const auto& f : files) {
        names.push_back(host::to_utf8(f));
      }
      start_program("vitrine-media", names);
    };
    around.pass_label = "Open in its own window";
  }
  return around;
}

// Whether Vitrine may close: not over changes that aren't saved, before the user has said what becomes of them.
bool App::media_tool_may_close() {
  if (media_desk_->may_close()) {
    return true;
  }
  if (state_ == State::Running || state_ == State::Halted) {
    set_state(State::Menu);
  }
  ui_->media_tool().open();
  return false;
}

} // namespace vitrine::frontend
