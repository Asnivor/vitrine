// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// What the media tool's window shows, from what is open and picked in it.

#include "host/media/desk/media_desk.h"
#include "host/media/image_tool.h"

#include <algorithm>
#include <format>
#include <initializer_list>
#include <string_view>
#include <utility>

namespace vitrine::host {
namespace {

constexpr std::string_view kRecentKey = "media_tool/recent";

std::string amount(std::uint64_t bytes) {
  return bytes < 10'000            ? std::format("{} bytes", bytes)
         : bytes < 10ull << 20     ? std::format("{} KB", bytes >> 10)
         : bytes < 10'240ull << 20 ? std::format("{} MB", bytes >> 20)
                                   : std::format("{} GB", bytes >> 30);
}

const char* sure(media::Certainty c) {
  switch (c) {
  case media::Certainty::Signature:
  case media::Certainty::Contents:
    return "certain";
  case media::Certainty::Size:
    return "likely";
  case media::Certainty::Name:
    return "by its name only";
  case media::Certainty::Possible:
    break;
  }
  return "possible";
}

std::string joined(std::initializer_list<std::string_view> parts) {
  std::string out;
  for (const auto p : parts) {
    if (!p.empty()) {
      out += (out.empty() ? "" : "  ·  ") + std::string(p);
    }
  }
  return out;
}

std::string counted(std::size_t n, std::string_view what) { return std::format("{} {}{}", n, what, n == 1 ? "" : "s"); }

} // namespace

const MediaDesk::View& MediaDesk::view() {
  auto& v = view_;
  // the text field is told what to say once, so that it isn't put back while it is typed in
  if (!std::exchange(stale_, false)) {
    v.typed.reset();
    v.parts.reset();
    return v;
  }
  v.busy = job_.valid();
  show_tabs(v);
  v.panes.clear();
  v.panes.resize(split_ ? 2 : 1);
  for (std::size_t n = 0; n < v.panes.size(); ++n) {
    show_pane(v, n);
  }
  v.recent.clear();
  if (media_.empty()) {
    for (const auto& file : config_.get_string_list(kRecentKey)) {
      const auto path = to_path(file);
      v.recent.push_back({to_utf8(path.filename()), to_utf8(path.parent_path()), false});
    }
  }
  const auto* open = open_in(place());
  v.changed = open != nullptr && open->changed();
  v.undo = open != nullptr ? open->undo_name() : "";
  v.redo = open != nullptr ? open->redo_name() : "";
  const auto* f = open != nullptr ? open->medium().format() : nullptr;
  v.can_convert = f != nullptr && f->kind == media::Kind::Disk && open->medium().data != nullptr;

  v.has_settings = around_.associations != nullptr;
  v.run = open != nullptr && around_.run ? around_.run_label : "";
  v.pass = open != nullptr && around_.pass_on ? around_.pass_label : "";

  show_closer(v);
  show_jobs(v);
  show_sound(v);
  show_shown(v);
  v.formats.clear();
  v.settings.clear();
  v.blanks.clear();
  v.losses.clear();
  v.converted = false;
  v.labelled = false;
  if (v.page == Page::Convert && open != nullptr) {
    for (const auto* t : media::targets_for(open->medium())) {
      v.formats.push_back({std::string(t->name), std::string(t->note), t == target_});
    }
    v.losses = conversion_.losses;
    v.converted = target_ != nullptr && !conversion_.image.empty();
  } else if (v.page == Page::Create) {
    for (const auto& b : media::blanks()) {
      v.blanks.push_back({std::string(b.name), std::string(b.note), &b == blank_});
    }
    v.labelled = blank_ != nullptr && blank_->labelled;
  } else if (v.page == Page::Settings && v.has_settings) {
    v.settings.push_back(
        {"Open the last images again when it starts", "", config_.get_bool("media_tool/reopen", false)});
    for (const auto& extension : extensions_) {
      std::string names; // the formats that go by it
      for (const auto& format : media::formats()) {
        if ((" " + std::string(format.extensions) + " ").find(" " + extension + " ") != std::string::npos) {
          names += (names.empty() ? "" : ", ") + std::string(format.name);
        }
      }
      const auto state = around_.associations->state(extension);
      if (state == FileAssociations::State::Others) {
        names += "  ·  opens with another program now";
      }
      v.settings.push_back({"." + extension, names, state == FileAssociations::State::Ours});
    }
  }
  return v;
}

void MediaDesk::show_tabs(View& view) {
  view.tabs.clear();
  for (const auto& h : media_) {
    Tab tab;
    tab.label = h->open->name();
    tab.path = to_utf8(h->open->path());
    tab.selected = h->id == place().id;
    tab.other = split_ && h->id == panes_[1 - active_].id;
    tab.changed = h->open->changed();
    view.tabs.push_back(std::move(tab));
  }
}

void MediaDesk::show_pane(View& view, std::size_t n) {
  auto& pane = view.panes[n];
  auto& place = panes_[n];
  pane.active = n == active_;
  auto* open = open_in(place);
  pane.empty = open == nullptr;
  if (open == nullptr) {
    return;
  }
  pane.can_change = changeable(place) && !view.busy;
  pane.tape = open->tape() != nullptr;
  pane.blocks = place.blocks;
  pane.picked = static_cast<int>(place.picked.size());
  const auto& m = open->medium();
  const auto* files = open->files(place.volume);
  pane.folders = files != nullptr && files->has_folders();
  pane.title = m.name;
  pane.problem = m.problem;
  for (const auto& fact : m.facts) {
    pane.facts += (pane.facts.empty() ? "" : "  ·  ") + fact.name + ": " + fact.value;
  }
  if (const auto* f = m.format()) {
    std::string on_it;
    if (files != nullptr) {
      on_it = files->name() + (files->label().empty() ? "" : " “" + files->label() + "”");
    }
    const auto free = files != nullptr ? files->free_bytes() : std::nullopt;
    pane.what = joined({std::string(f->name) + " (" + sure(m.matches.front().certainty) + ")", amount(m.size), on_it,
                        free ? amount(*free) + " free" : std::string()});
    if (files == nullptr && !pane.tape && pane.problem.empty()) {
      pane.problem = "Vitrine doesn't know how the files on it are kept.";
    }
  } else if (pane.problem.empty()) {
    pane.problem = "Vitrine doesn't know this kind of file.";
  }
  if (m.volumes.size() > 1) {
    for (std::size_t i = 0; i < m.volumes.size(); ++i) {
      const auto& part = m.volumes[i];
      pane.volumes.push_back(
          {part.name.empty() ? std::format("Part {}", i + 1) : part.name, amount(part.size), i == place.volume});
    }
  }
  pane.folder = folder_path(place);

  const auto shown = std::min(place.count, place.most);
  pane.more = static_cast<int>(place.count - shown);
  for (std::size_t i = 0; i < shown; ++i) {
    Row row;
    if (place.blocks) {
      const auto info = media::describe(open->tape()->piece(i));
      row.name = std::format("{}  {}", i + 1, info.name);
      row.about = info.about;
      row.size = info.size != 0 ? std::to_string(info.size) : "";
      row.wrong = !info.good;
    } else {
      const auto& e = place.files[i];
      row.name = e.name;
      row.size = e.folder ? "" : std::to_string(e.size);
      row.about = e.kind;
      row.date = e.date.substr(0, 10);
      row.folder = e.folder;
    }
    row.selected = place.picked.contains(i);
    row.cursor = pane.active && i == place.cursor && !place.picked.empty();
    pane.rows.push_back(std::move(row));
  }
  const auto* const what = place.blocks ? "block" : "file";
  if (place.picked.size() > 1) {
    std::uint64_t bytes = 0;
    for (const auto i : place.picked) {
      bytes += place.blocks ? open->tape()->piece(i).raw.size() : place.files[i].folder ? 0 : place.files[i].size;
    }
    pane.status = std::format("{} of {} picked, {}", place.picked.size(), counted(place.count, what), amount(bytes));
  } else {
    pane.status = counted(place.count, what);
  }
}

} // namespace vitrine::host
