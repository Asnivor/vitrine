// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/media/desk/open_medium.h"

#include "host/media/image_tool.h"

#include <stdexcept>
#include <utility>

namespace vitrine::host {

OpenMedium::OpenMedium(const std::filesystem::path& path)
    : path_(path), opened_(std::make_unique<media::Medium>(open_image(path))) {}

const media::Medium& OpenMedium::medium() const {
  return disk_ != nullptr ? disk_->medium() : tape_ != nullptr ? tape_->medium() : *opened_;
}

const media::FilingSystem* OpenMedium::files(std::size_t volume) const {
  const auto& m = medium();
  return volume < m.volumes.size() ? m.volumes[volume].files.get() : nullptr;
}

// Finding out reads the whole of it, so that waits until it is asked.
void OpenMedium::look_for_edit() {
  if (std::exchange(looked_, true)) {
    return;
  }
  const auto* f = opened_->format();
  try {
    if (f != nullptr && f->kind == media::Kind::Tape) {
      tape_ = std::make_unique<media::TapeEdit>(*opened_);
    } else {
      disk_ = std::make_unique<media::ImageEdit>(*opened_);
    }
    if (opened_->data != nullptr) {
      in_file_ = *opened_->data;
    }
  } catch (const std::exception& e) {
    why_not_ = e.what();
  }
}

media::ImageEdit* OpenMedium::disk() {
  look_for_edit();
  return disk_.get();
}

media::TapeEdit* OpenMedium::tape() {
  look_for_edit();
  return tape_.get();
}

bool OpenMedium::changed() const {
  return (disk_ != nullptr && disk_->changed()) || (tape_ != nullptr && tape_->changed());
}

std::string OpenMedium::undo_name() const {
  return disk_ != nullptr ? disk_->undo_name() : tape_ != nullptr ? tape_->undo_name() : std::string{};
}

std::string OpenMedium::redo_name() const {
  return disk_ != nullptr ? disk_->redo_name() : tape_ != nullptr ? tape_->redo_name() : std::string{};
}

void OpenMedium::undo() {
  if (disk_ != nullptr) {
    disk_->undo();
  } else if (tape_ != nullptr) {
    tape_->undo();
  }
}

void OpenMedium::redo() {
  if (disk_ != nullptr) {
    disk_->redo();
  } else if (tape_ != nullptr) {
    tape_->redo();
  }
}

std::vector<std::uint8_t> OpenMedium::image() const {
  if (disk_ != nullptr) {
    return disk_->image();
  }
  if (tape_ != nullptr) {
    return tape_->image();
  }
  if (opened_->data == nullptr) {
    throw std::runtime_error("it is too large to be written here");
  }
  return *opened_->data;
}

void OpenMedium::save() {
  if (!changed()) {
    return;
  }
  if (disk_ != nullptr) {
    if (opened_->data == nullptr) {
      save_over(path_, opened_->sectors, disk_->changed_units());
      in_file_.clear();
    } else {
      auto now = image();
      save_over(path_, in_file_, now);
      in_file_ = std::move(now);
    }
    disk_->saved();
  } else {
    auto now = image();
    save_over(path_, in_file_, now);
    in_file_ = std::move(now);
    tape_->saved();
  }
}

void OpenMedium::save_as(const std::filesystem::path& path) {
  if (disk_ != nullptr && opened_->data == nullptr) {
    save_new_over(path, path_, opened_->sectors, disk_->changed_units());
  } else {
    save_new_file(path, image());
  }
  *this = OpenMedium(path);
}

void OpenMedium::discard() {
  while (changed() && !undo_name().empty()) {
    undo();
  }
  if (changed()) { // saved after a step that has been undone since
    *this = OpenMedium(path_);
  }
}

} // namespace vitrine::host
