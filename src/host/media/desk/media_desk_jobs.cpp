// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The desk's larger jobs: an image checked and repaired, whole folders at once, hard disks divided and formatted.

#include "host/media/desk/media_desk.h"
#include "host/media/image_tool.h"
#include "host/media/sparse_file.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <random>
#include <span>
#include <stdexcept>
#include <utility>

namespace vitrine::host {
namespace {

namespace fs = std::filesystem;
using Work = FolderJob::Work;

constexpr const char* kFolders = "paths/media_tool_folders"; // where whole folders are taken from
constexpr std::uint64_t kSmall = 16u << 20;                  // what is read while the user waits
constexpr std::size_t kMostLines = 500;
constexpr auto kSizes = std::to_array<std::uint32_t>(
    {5, 10, 20, 32, 40, 80, 120, 250, 504, 1024, 2047, 4095, 8192, 16384, 32768, 65536, 131072});

std::vector<std::uint32_t> sizes_of(const media::Blank& blank) {
  std::vector<std::uint32_t> out;
  for (const auto size : kSizes) {
    if (blank.sized && size >= blank.least && size <= blank.most) {
      out.push_back(size);
    }
  }
  return out;
}

std::string size_text(std::uint32_t megabytes) {
  return megabytes % 1024 == 0 ? std::format("{} GB", megabytes / 1024) : std::format("{} MB", megabytes);
}

// The work of the folder page's n-th choice: the files out, a check, then each format.
std::optional<FolderJob> job_of(std::size_t n) {
  FolderJob job;
  if (n == 0) {
    job.work = Work::Extract;
  } else if (n == 1) {
    job.work = Work::Check;
  } else {
    const auto formats = media::all_targets();
    if (n - 2 >= formats.size()) {
      return std::nullopt;
    }
    job.work = Work::Convert;
    job.format = formats[n - 2];
  }
  return job;
}

} // namespace

// ---- checking and repairing ----

void MediaDesk::check_shown() {
  auto* h = held(place().id);
  if (h == nullptr) {
    return;
  }
  const auto open = h->open;
  run_job(open->medium().size <= kSmall, "Checking it", [this, open] {
    auto report = media::check_medium(open->medium());
    return Finish([this, open, report = std::move(report)]() mutable {
      checked_ = std::move(report);
      folder_report_.reset();
      sums_.clear();
      closer_ = open;
      view_.page = Page::Report;
      return std::string{};
    });
  });
}

// Of the file as it is, without changes that haven't been saved.
void MediaDesk::work_out_sums() {
  auto* h = held(place().id);
  if (h == nullptr) {
    return;
  }
  const auto open = h->open;
  run_job(open->medium().size <= kSmall, "Working out the checksums, in MB", [this, open] {
    constexpr std::uint64_t kMegabyte = 1 << 20;
    auto sums = file_sums(to_utf8(open->path()), [this](std::uint64_t done, std::uint64_t all) {
      saved_ = static_cast<int>(done / kMegabyte);
      of_ = static_cast<int>((all + kMegabyte - 1) / kMegabyte);
      return !stop_;
    });
    return Finish([this, open, sums = std::move(sums)]() mutable {
      if (sums.empty()) {
        return std::string("Stopped.");
      }
      sums_ = std::move(sums);
      checked_.reset();
      folder_report_.reset();
      closer_ = open;
      view_.page = Page::Report;
      return std::string(open->changed() ? "They are the saved file's, without your changes." : "");
    });
  });
}

void MediaDesk::save_repaired() {
  if (!checked_ || !checked_->can_repair() || closer_ == nullptr) {
    return;
  }
  const auto open = closer_;
  run_job(open->medium().size <= kSmall, "Repairing a copy", [this, open] {
    auto repaired = media::repair_medium(open->medium());
    return Finish([this, open, repaired = std::move(repaired)]() mutable {
      const auto& name = open->name();
      const auto dot = name.rfind('.');
      const auto* f = open->medium().format();
      view_.note.clear();
      save_as(dot != std::string::npos ? name.substr(dot + 1) : "img", f != nullptr ? f->name : "Image",
              to_utf8(open->path().stem()) + " (repaired)", {.image = std::move(repaired.image)});
      return view_.note;
    });
  });
}

void MediaDesk::save_report() {
  if (!dialogs_.save || (!checked_ && !folder_report_ && sums_.empty())) {
    return;
  }
  std::string text;
  if (!sums_.empty()) {
    for (const auto& file : sums_) {
      text += std::format("{}, {} bytes\n", file.name, file.size);
      for (const auto& [name, sum] : named_sums(file.sums)) {
        text += std::format("  {:8} {}\n", name, sum);
      }
    }
  } else if (folder_report_) {
    text = folder_report_->text();
  } else {
    for (const auto& line : media::report_lines(*checked_)) {
      text += line + "\n";
    }
  }
  dialogs_.save("Text", "txt", folder_for(kFiles) / "Report.txt", [this, text](const fs::path& to) {
    try {
      save_new_file(to, std::span(reinterpret_cast<const std::uint8_t*>(text.data()), text.size()));
      view_.note = "Saved " + to_utf8(to) + ".";
    } catch (const std::exception& e) {
      view_.note = std::string("Not saved: ") + e.what() + ".";
    }
    stale_ = true;
  });
}

// ---- whole folders ----

void MediaDesk::choose_folders() {
  const auto job = job_of(folder_work_);
  if (!job || !dialogs_.folder) {
    return;
  }
  dialogs_.folder(folder_for(kFolders), [this, job = *job](const fs::path& from) mutable {
    keep_folder(kFolders, from);
    job.from = from;
    job.allow_loss = folder_loss_;
    if (job.work == Work::Check) {
      run_folder(job);
      return;
    }
    dialogs_.folder(folder_for(kFiles), [this, job](const fs::path& to) mutable {
      keep_folder(kFiles, to);
      // a folder of their own there, so that they mix with nothing
      const auto kind = job.work == Work::Extract ? std::string("files") : std::string(job.format->name);
      job.to = to / to_path(media::safe_file_name(std::format("{} ({})", to_utf8(job.from.filename()), kind)));
      run_folder(job);
    });
  });
}

void MediaDesk::run_folder(FolderJob job) {
  if (job_.valid()) {
    return;
  }
  stale_ = true;
  run_job(false,
          job.work == Work::Check     ? "Checking them"
          : job.work == Work::Extract ? "Taking the files out"
                                      : "Converting them",
          [this, job = std::move(job)] {
            auto report = run_folder_job(job, [this](const std::string&, std::size_t done, std::size_t all) {
              saved_ = static_cast<int>(done);
              of_ = static_cast<int>(all);
              return !stop_;
            });
            return Finish([this, report = std::move(report)]() mutable {
              folder_report_ = std::move(report);
              sums_.clear();
              checked_.reset();
              view_.page = Page::Report;
              return folder_report_->written.empty()
                         ? std::string{}
                         : "They are in " + to_utf8(folder_report_->written.parent_path()) + ", with this report.";
            });
          });
}

// ---- new media ----

void MediaDesk::save_blank() {
  media::BlankOptions options;
  options.label = blank_->labelled ? std::string_view(typed_) : std::string_view{};
  options.serial = static_cast<std::uint32_t>(std::random_device{}()) & 0xFFFFFF; // no two disks alike
  if (blank_->sized) {
    options.megabytes = blank_size_;
  }
  try {
    const auto parts = blank_->partitions != 0 ? media::parse_partitions(parts_) : std::vector<media::NewPartition>{};
    options.partitions = parts;
    if (!blank_->sized) {
      save_as(blank_->extension, blank_->name, options.label.empty() ? "blank" : media::safe_file_name(typed_),
              {.image = media::make_blank(*blank_, options)});
      return;
    }
    if (!dialogs_.save) {
      return;
    }
    const auto end = std::string(blank_->extension);
    const auto stem = options.label.empty() ? std::string("hard disk") : media::safe_file_name(typed_);
    dialogs_.save(std::string(blank_->name), end, folder_for(kFiles) / to_path(stem + "." + end),
                  [this, image = media::blank_image(*blank_, options), end](fs::path to) {
                    if (to.extension().empty()) {
                      to += "." + end;
                    }
                    try {
                      save_new_image(to, image);
                      keep_folder(kFiles, to.parent_path());
                      open({to});
                      view_.note = "Made " + to_utf8(to) + ". It is open here.";
                    } catch (const std::exception& e) {
                      view_.note = std::string("Not made: ") + e.what() + ".";
                    }
                    stale_ = true;
                  });
  } catch (const std::exception& e) {
    view_.note = std::string("Not made: ") + e.what() + ".";
  }
}

void MediaDesk::format_shown(const std::string& name) {
  auto* open = open_in(place());
  if (open == nullptr || open->disk() == nullptr) {
    return;
  }
  try {
    open->disk()->format_volume(place().volume, name, static_cast<std::uint32_t>(std::random_device{}()));
    for (auto& p : panes_) {
      if (p.id == place().id && p.volume == place().volume) {
        p.folders.clear();
      }
    }
    list_all(place().id);
    view_.note = "Formatted. The file on this computer is as it was until you save.";
  } catch (const std::exception& e) {
    view_.note = std::string("Not formatted: ") + e.what() + ".";
  }
}

// ---- what was clicked, and what there is to show ----

bool MediaDesk::act_jobs(std::string_view action, std::size_t i) {
  if (action == "check") {
    check_shown();
  } else if (action == "checksums") {
    work_out_sums();
  } else if (action == "save_repaired") {
    save_repaired();
  } else if (action == "save_report") {
    save_report();
  } else if (action == "whole_folder") {
    view_.page = Page::Folder;
  } else if (action == "folder_work") {
    if (job_of(i)) {
      folder_work_ = i;
    }
  } else if (action == "folder_loss") {
    folder_loss_ = !folder_loss_;
  } else if (action == "choose_folder") {
    choose_folders();
  } else if (action == "blank_size" && blank_ != nullptr) {
    const auto sizes = sizes_of(*blank_);
    if (i < sizes.size()) {
      blank_size_ = sizes[i];
    }
  } else if (action == "format_volume") {
    auto* open = open_in(place());
    if (open != nullptr && open->disk() != nullptr && open->disk()->formats_as(place().volume)) {
      view_.naming = "format";
      view_.typed = "";
      typed_.clear();
    }
  } else if (action == "pause") {
    const auto rows = chosen(place());
    if (!place().blocks || rows.size() != 1) {
      view_.note = "Pick one block first.";
    } else if (const auto pause = media::describe(open_in(place())->tape()->piece(rows[0])).pause_ms; pause < 0) {
      view_.note = "This kind of block has no silence of its own.";
    } else {
      view_.naming = "pause";
      view_.typed = std::to_string(pause);
      typed_ = *view_.typed;
    }
  } else {
    return false;
  }
  return true;
}

void MediaDesk::set_pause(const std::string& text) {
  change([&](OpenMedium& open) {
    const auto rows = chosen(place());
    int ms = -1;
    const auto [end, wrong] = std::from_chars(text.data(), text.data() + text.size(), ms);
    if (wrong != std::errc{} || end != text.data() + text.size() || ms < 0) {
      throw std::runtime_error("write the silence in thousandths of a second, such as 1000");
    }
    if (rows.size() != 1 || open.tape() == nullptr) {
      throw std::runtime_error("pick one block first");
    }
    open.tape()->set_pause(rows[0], ms);
    return std::format("{} ms of silence after it.", ms);
  });
}

void MediaDesk::show_jobs(View& v) {
  auto* open = open_in(place());
  const auto& p = place();
  v.can_check = open != nullptr && std::ranges::any_of(open->medium().volumes, [](const auto& volume) {
                  return volume.files != nullptr && volume.files->can_check();
                });
  v.can_format = open != nullptr && open->disk() != nullptr && open->disk()->formats_as(p.volume).has_value();
  v.works.clear();
  v.sizes.clear();
  v.report = {};
  v.divisible = v.page == Page::Create && blank_ != nullptr && blank_->partitions != 0;
  if (v.page == Page::Create && blank_ != nullptr) {
    for (const auto size : sizes_of(*blank_)) {
      v.sizes.push_back({size_text(size), "", size == blank_size_});
    }
  }
  if (v.page == Page::Folder) {
    v.works.push_back({"Take the files out", "of every image, each into a folder of its own", folder_work_ == 0});
    v.works.push_back({"Check them", "the files, lists and maps of every image", folder_work_ == 1});
    for (const auto* t : media::all_targets()) {
      v.works.push_back({"Convert to " + std::string(t->name), std::string(t->note), v.works.size() == folder_work_});
    }
    v.work_converts = folder_work_ >= 2;
    v.work_loss = folder_loss_;
  }
  if (v.page == Page::Report) {
    show_report(v.report);
  }
}

void MediaDesk::show_report(ReportView& r) const {
  using Result = FolderLine::Result;
  const auto add = [&](ReportLine line) {
    if (r.lines.size() < kMostLines) {
      r.lines.push_back(std::move(line));
    } else {
      ++r.more;
    }
  };
  if (!sums_.empty()) {
    r.title = "Checksums";
    r.about = "To look a file up in a list of ROMs, disks, tapes or CDs. Click one to copy it.";
    r.copies = true;
    for (const auto& file : sums_) {
      add({file.name, std::format("{} bytes", file.size), "good"});
      for (auto& [name, sum] : named_sums(file.sums)) {
        add({std::move(name), std::move(sum), "none"});
      }
    }
    return;
  }
  if (folder_report_) {
    r.title = "A whole folder";
    r.about = folder_report_->summary();
    for (const auto wanted : {Result::Failed, Result::Partly, Result::Done, Result::Skipped}) { // the worst first
      for (const auto& line : folder_report_->lines) {
        if (line.result != wanted) {
          continue;
        }
        add({line.file, line.about,
             wanted == Result::Failed   ? "bad"
             : wanted == Result::Partly ? "poor"
             : wanted == Result::Done   ? "good"
                                        : "none"});
        for (const auto& detail : line.details) {
          add({"", detail, "none"});
        }
      }
    }
    return;
  }
  if (!checked_) {
    return;
  }
  r.title = closer_ != nullptr ? "Checked: " + closer_->name() : "Checked";
  r.about = checked_->sound() ? "Nothing wrong with how its files are kept." : "Something is wrong with it.";
  r.can_repair = checked_->can_repair();
  for (const auto& volume : checked_->volumes) {
    const auto name = volume.name.empty() ? volume.system : volume.name;
    if (volume.system.empty()) {
      add({name, "no filing system that Vitrine knows", "none"});
      continue;
    }
    const bool minor = std::ranges::all_of(volume.faults, [](const auto& f) { return f.minor; });
    add({name,
         std::format("{} file{}{}", volume.files, volume.files == 1 ? "" : "s",
                     volume.looked ? "" : "; they were read, but the structure can't be checked yet"),
         volume.faults.empty() ? "good"
         : minor               ? "poor"
                               : "bad"});
    for (const auto& f : volume.faults) {
      add({f.path.empty() ? "The disk" : f.path,
           f.what + (f.repair.empty() ? std::string(f.minor ? "" : "  ·  can't be repaired") : "  ·  repair: " + f.repair),
           f.minor ? "poor" : "bad"});
    }
  }
}

} // namespace vitrine::host
