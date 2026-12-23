// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/media/folder_job.h"

#include "host/media/image_tool.h"
#include "media/check/check.h"
#include "media/filesystems/filing_system.h"
#include "media/registry/formats.h"

#include <algorithm>
#include <format>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace vitrine::host {
namespace {

namespace fs = std::filesystem;
using Result = FolderLine::Result;

std::string files_text(std::size_t n) { return std::format("{} file{}", n, n == 1 ? "" : "s"); }

bool is_within(const fs::path& path, const fs::path& folder) {
  const auto way = path.lexically_relative(folder);
  return !way.empty() && *way.begin() != "..";
}

// The files in the folder, those in `leave` not among them, in order.
std::vector<fs::path> find_files(const fs::path& folder, const fs::path& leave) {
  std::vector<fs::path> out;
  std::error_code gone; // a folder that may not be looked into is passed over, and one that can't be gone on in ends it
  auto it = fs::recursive_directory_iterator(folder, fs::directory_options::skip_permission_denied, gone);
  for (; !gone && it != fs::recursive_directory_iterator(); it.increment(gone)) {
    std::error_code none;
    if (!leave.empty() && it->is_directory(none) && is_within(it->path(), leave)) {
      it.disable_recursion_pending();
    } else if (it->is_regular_file(none)) {
      out.push_back(it->path());
    }
  }
  if (gone) {
    throw std::runtime_error("can't read " + to_utf8(folder) + ": " + gone.message());
  }
  std::ranges::sort(out);
  return out;
}

// Whether the file is an image, and not merely named or sized like one.
bool is_image(const media::Medium& m) {
  return m.format() != nullptr && (m.matches.front().certainty >= media::Certainty::Size ||
                                   std::ranges::any_of(m.volumes, [](const auto& v) { return v.files != nullptr; }));
}

class Job {
public:
  explicit Job(const FolderJob& job)
      : job_(job), from_(fs::absolute(job.from).lexically_normal()),
        to_(job.to.empty() ? fs::path{} : fs::absolute(job.to).lexically_normal()) {
    std::error_code none;
    if (!fs::is_directory(long_path(from_), none)) {
      throw std::runtime_error(to_utf8(job.from) + " isn't a folder");
    }
    if (job.work != FolderJob::Work::Check && to_.empty()) {
      throw std::runtime_error("the results need a folder");
    }
    if (job.work == FolderJob::Work::Convert && job.format == nullptr) {
      throw std::runtime_error("no format was chosen");
    }
    if (!to_.empty() && fs::equivalent(from_, to_, none)) {
      throw std::runtime_error("the results need a folder of their own");
    }
  }

  FolderReport run(const std::function<bool(const std::string&, std::size_t, std::size_t)>& progress) {
    FolderReport report;
    const auto files = find_files(from_, to_);
    for (std::size_t i = 0; i < files.size(); ++i) {
      const auto file = files[i].lexically_relative(from_);
      if (!progress(to_utf8(file), i, files.size())) {
        report.stopped = true;
        break;
      }
      FolderLine line;
      line.file = to_utf8(file);
      try {
        one(files[i], file, line);
      } catch (const std::exception& e) {
        line.result = Result::Failed;
        line.about = e.what();
      }
      report.lines.push_back(std::move(line));
    }
    if (!to_.empty() && !report.lines.empty()) {
      fs::create_directories(long_path(to_));
      auto path = to_ / "Report.txt";
      for (int n = 2; fs::exists(fs::symlink_status(long_path(path))); ++n) {
        path = to_ / std::format("Report ({}).txt", n);
      }
      const auto text = report.text();
      save_new_file(path, std::span(reinterpret_cast<const std::uint8_t*>(text.data()), text.size()));
      report.written = path;
    }
    return report;
  }

private:
  void one(const fs::path& path, const fs::path& file, FolderLine& line) {
    const auto skip = [&](std::string why) {
      line.result = Result::Skipped;
      line.about = std::move(why);
    };
    if (media::upper(to_utf8(file.extension())) == ".BIN") {
      auto sheet = path;
      std::error_code none;
      if (fs::exists(sheet.replace_extension(".cue"), none)) {
        skip("part of " + to_utf8(sheet.filename()));
        return;
      }
    }
    const auto m = open_image(path);
    if (!is_image(m)) {
      skip("not an image that Vitrine knows");
      return;
    }
    if (job_.work == FolderJob::Work::Check) {
      check(m, line);
    } else if (job_.work == FolderJob::Work::Extract) {
      extract(m, file, line);
    } else {
      convert(m, file, line);
    }
  }

  // Where an image's results go: its own name, without the extension unless another in its folder is called the same.
  fs::path place(const fs::path& file, const std::string& extension) {
    auto out = to_ / file.parent_path() / file.stem();
    out += extension;
    if (!used_.insert(media::upper(to_utf8(out))).second) {
      out = to_ / file;
      out += extension;
      used_.insert(media::upper(to_utf8(out)));
    }
    return out;
  }

  void check(const media::Medium& m, FolderLine& line) const {
    const auto report = media::check_medium(m);
    if (std::ranges::all_of(report.volumes, [](const auto& v) { return v.system.empty(); })) {
      line.result = Result::Skipped;
      line.about = "no filing system that Vitrine knows";
      return;
    }
    std::size_t faults = 0, files = 0;
    for (const auto& v : report.volumes) {
      faults += v.faults.size();
      files += static_cast<std::size_t>(v.files);
    }
    line.result = report.sound() ? Result::Done : Result::Partly;
    line.about = files_text(files) + ", " +
                 (faults == 0      ? std::string("nothing wrong")
                  : report.sound() ? std::format("{} trifle{}", faults, faults == 1 ? "" : "s")
                                   : std::format("{} thing{} wrong", faults, faults == 1 ? "" : "s"));
    if (faults != 0) {
      line.details = media::report_lines(report);
    }
  }

  void extract(const media::Medium& m, const fs::path& file, FolderLine& line) {
    const auto known = std::ranges::count_if(m.volumes, [](const auto& v) { return v.files != nullptr; });
    if (known == 0) {
      line.result = Result::Skipped;
      line.about = "no files that Vitrine can read";
      return;
    }
    const auto folder = place(file, "");
    if (fs::exists(fs::symlink_status(long_path(folder)))) {
      line.result = Result::Skipped;
      line.about = "its folder is there already";
      return;
    }
    std::size_t count = 0;
    for (std::size_t i = 0; i < m.volumes.size(); ++i) {
      const auto& v = m.volumes[i];
      if (v.files == nullptr) {
        line.details.push_back(v.name + ": no files that Vitrine can read");
        continue;
      }
      auto into = folder;
      if (m.volumes.size() > 1) {
        into /= to_path(std::format("{} {}", i + 1, media::safe_file_name(v.name)));
      }
      save_files(*v.files, nullptr, into, [&](const SavedFile& saved) {
        ++count;
        if (!saved.problem.empty()) {
          line.details.push_back(to_utf8(saved.path.lexically_relative(long_path(folder))) + ": " + saved.problem);
        }
        return true;
      });
    }
    line.about = files_text(count);
    line.result = line.details.empty() ? Result::Done : Result::Partly;
  }

  void convert(const media::Medium& m, const fs::path& file, FolderLine& line) {
    line.result = Result::Skipped;
    if (m.format()->id == job_.format->id) {
      line.about = "it is one already";
      return;
    }
    const auto fit = media::targets_for(m);
    if (std::ranges::find(fit, job_.format) == fit.end()) {
      line.about = std::format("{} isn't made from {}", job_.format->name, m.format()->name);
      return;
    }
    const auto out = place(file, "." + std::string(job_.format->extension));
    if (fs::exists(fs::symlink_status(long_path(out)))) {
      line.about = to_utf8(out.filename()) + " is there already";
      return;
    }
    auto made = media::convert(m, *job_.format);
    line.details = made.losses;
    if (made.image.empty() || (!made.losses.empty() && !job_.allow_loss)) {
      line.about = "not all of it fits";
      return;
    }
    fs::create_directories(long_path(out.parent_path()));
    for (const auto& one : media::output_files(std::move(made), out)) {
      save_new_file(one.path, one.bytes);
    }
    line.result = line.details.empty() ? Result::Done : Result::Partly;
    line.about = to_utf8(out.filename());
  }

  const FolderJob& job_;
  fs::path from_, to_;
  std::set<std::string> used_;
};

} // namespace

std::size_t FolderReport::count(Result result) const {
  return static_cast<std::size_t>(std::ranges::count(lines, result, &FolderLine::result));
}

std::string FolderReport::summary() const {
  return std::format("{}{} done, {} partly, {} passed over, {} failed", stopped ? "Stopped: " : "", count(Result::Done),
                     count(Result::Partly), count(Result::Skipped), count(Result::Failed));
}

std::string FolderReport::text() const {
  auto out = summary() + "\n";
  for (const auto& [result, title] : {std::pair{Result::Failed, "Failed"}, std::pair{Result::Partly, "Partly"},
                                      std::pair{Result::Done, "Done"}, std::pair{Result::Skipped, "Passed over"}}) {
    if (count(result) == 0) {
      continue;
    }
    out += std::format("\n{}\n", title);
    for (const auto& line : lines) {
      if (line.result != result) {
        continue;
      }
      out += std::format("  {}: {}\n", line.file, line.about);
      for (const auto& detail : line.details) {
        out += "      " + detail + "\n";
      }
    }
  }
  return out;
}

FolderReport run_folder_job(const FolderJob& job,
                            const std::function<bool(const std::string&, std::size_t, std::size_t)>& progress) {
  return Job(job).run(progress);
}

} // namespace vitrine::host
