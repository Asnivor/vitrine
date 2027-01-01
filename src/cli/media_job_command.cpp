// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cli/media_job_command.h"

#include "host/media/folder_job.h"
#include "host/media/image_tool.h"
#include "media/check/check.h"
#include "media/convert/convert.h"
#include "media/edit/edit.h"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <random>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace vitrine::cli {
namespace {

using nlohmann::json;
namespace fs = std::filesystem;
using Result = host::FolderLine::Result;

void print(const json& j) { std::printf("%s\n", j.dump(1, ' ', false, json::error_handler_t::replace).c_str()); }

json to_json(const media::CheckReport& report) {
  json volumes = json::array();
  for (const auto& v : report.volumes) {
    json faults = json::array();
    for (const auto& f : v.faults) {
      json fault = {{"what", f.what}, {"minor", f.minor}};
      if (!f.path.empty()) {
        fault["path"] = f.path;
      }
      if (!f.repair.empty()) {
        fault["repair"] = f.repair;
      }
      faults.push_back(std::move(fault));
    }
    volumes.push_back({{"name", v.name},
                       {"filing_system", v.system},
                       {"structure_checked", v.looked},
                       {"files", v.files},
                       {"folders", v.folders},
                       {"faults", std::move(faults)}});
  }
  return {{"sound", report.sound()}, {"can_repair", report.can_repair()}, {"volumes", std::move(volumes)}};
}

void print_lines(const media::CheckReport& report) {
  for (const auto& line : media::report_lines(report)) {
    std::printf("%s\n", line.c_str());
  }
}

const char* result_name(Result result) {
  switch (result) {
  case Result::Done:
    return "done";
  case Result::Partly:
    return "partly";
  case Result::Skipped:
    return "skipped";
  case Result::Failed:
    return "failed";
  }
  return "";
}

} // namespace

int check_image(const MediaJobOptions& o) {
  const auto report = media::check_medium(host::open_image(host::to_path(o.file)));
  if (o.json) {
    print(to_json(report));
  } else {
    print_lines(report);
    if (report.can_repair()) {
      std::printf("`media repair <image> <new image>` makes a repaired copy\n");
    }
  }
  return report.sound() ? 0 : 1;
}

int repair_image(const MediaJobOptions& o) {
  if (o.to.empty()) {
    throw std::invalid_argument("repair needs the new image's name: the old one stays as it is");
  }
  if (fs::exists(fs::symlink_status(host::long_path(host::to_path(o.to))))) {
    throw std::runtime_error(o.to + " is there already");
  }
  const auto m = host::open_image(host::to_path(o.file));
  if (!media::check_medium(m).can_repair()) {
    throw std::runtime_error("there is nothing on it that can be repaired; `media check` says how it is");
  }
  const auto repaired = media::repair_medium(m);
  host::save_new_file(host::to_path(o.to), repaired.image);
  if (o.json) {
    print({{"file", o.to}, {"left", to_json(repaired.left)}});
  } else {
    std::printf("written: %s, %zu bytes; as it is now:\n", o.to.c_str(), repaired.image.size());
    print_lines(repaired.left);
  }
  return repaired.left.sound() ? 0 : 1;
}

int format_partition(const MediaJobOptions& o) {
  const auto m = host::open_image(host::to_path(o.file));
  if (o.part == 0 && m.volumes.size() != 1) {
    throw std::invalid_argument("format needs --part: which of the partitions, from 1");
  }
  const auto volume = o.part == 0 ? std::size_t{0} : static_cast<std::size_t>(o.part) - 1;
  if (volume >= m.volumes.size()) {
    throw std::invalid_argument("it has no such partition");
  }
  media::ImageEdit edit(m);
  edit.format_volume(volume, o.label, static_cast<std::uint32_t>(std::random_device{}()));
  if (o.to.empty()) {
    if (m.data != nullptr) {
      const auto image = edit.image();
      host::save_over(host::to_path(o.file), *m.data, image);
    } else {
      host::save_over(host::to_path(o.file), m.sectors, edit.changed_units());
    }
  } else {
    if (m.data != nullptr) {
      const auto image = edit.image();
      host::save_new_file(host::to_path(o.to), image);
    } else {
      host::save_new_over(host::to_path(o.to), host::to_path(o.file), m.sectors, edit.changed_units());
    }
  }
  const auto& written = o.to.empty() ? o.file : o.to;
  if (o.json) {
    print({{"file", written}, {"free", edit.medium().volumes[volume].files->free_bytes().value_or(0)}});
  } else {
    std::printf("written: %s\n", written.c_str());
  }
  return 0;
}

bool is_folder(const std::string& path) {
  std::error_code none;
  return fs::is_directory(host::long_path(host::to_path(path)), none);
}

int folder_job(const std::string& action, const MediaJobOptions& o) {
  host::FolderJob job;
  job.from = host::to_path(o.file);
  job.to = host::to_path(o.to);
  job.allow_loss = o.allow_loss;
  job.work = action == "extract"   ? host::FolderJob::Work::Extract
             : action == "convert" ? host::FolderJob::Work::Convert
                                   : host::FolderJob::Work::Check;
  if (action != "check" && o.to.empty()) {
    throw std::invalid_argument("a whole folder's results need a new folder");
  }
  if (action == "convert") {
    job.format = media::find_target(o.format);
    if (job.format == nullptr) {
      throw std::invalid_argument("a whole folder needs --format; `media formats` lists them");
    }
  }
  const auto report = host::run_folder_job(job, [&](const std::string& file, std::size_t done, std::size_t all) {
    if (!o.json) {
      std::fprintf(stderr, "%zu of %zu: %s\n", done + 1, all, file.c_str());
    }
    return true;
  });
  if (o.json) {
    json lines = json::array();
    for (const auto& line : report.lines) {
      lines.push_back({{"file", line.file},
                       {"result", result_name(line.result)},
                       {"about", line.about},
                       {"details", line.details}});
    }
    print({{"files", std::move(lines)}, {"report", host::to_utf8(report.written)}});
  } else {
    std::printf("%s", report.text().c_str());
    if (!report.written.empty()) {
      std::printf("\nthis report is in %s\n", host::to_utf8(report.written).c_str());
    }
  }
  const bool wrong = action == "check" && report.count(Result::Partly) != 0;
  return report.count(Result::Failed) == 0 && !wrong ? 0 : 1;
}

} // namespace vitrine::cli
