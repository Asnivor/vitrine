// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Every image in a folder extracted, converted or checked, and hard disk images written with their gaps.

#include "host/media/folder_job.h"
#include "host/media/image_tool.h"
#include "host/media/sparse_file.h"
#include "media/create/blank.h"
#include "media/edit/edit.h"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace fs = std::filesystem;
namespace media = vitrine::media;
using vitrine::host::FolderJob;
using vitrine::host::FolderLine;
using vitrine::host::FolderReport;
using vitrine::host::run_folder_job;

namespace {

struct Folder {
  fs::path path;
  Folder() {
    path = fs::temp_directory_path() /
           ("vitrine-job-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(path);
  }
  ~Folder() {
    std::error_code none;
    fs::remove_all(path, none);
  }
};

void put_disk(const fs::path& path, const char* kind, const std::string& file) {
  fs::create_directories(path.parent_path());
  media::ImageEdit edit(media::open_medium(media::make_blank(*media::find_blank(kind), {}), path.filename().string()));
  (void)edit.add(0, "", {file, {1, 2, 3}, {}, {}});
  vitrine::host::save_new_file(path, edit.image());
}

const FolderLine& line(const FolderReport& report, const std::string& end) {
  for (const auto& one : report.lines) {
    if (one.file.ends_with(end)) {
      return one;
    }
  }
  FAIL("no line for " << end);
  return report.lines.front();
}

bool go_on(const std::string&, std::size_t, std::size_t) { return true; }

} // namespace

TEST_CASE("Folder job: the files of every image, laid out as the images are", "[media][folder-job]") {
  const Folder t;
  put_disk(t.path / "in/a.adf", "amiga", "one");
  put_disk(t.path / "in/deep/b.img", "pc-720", "TWO.TXT");
  put_disk(t.path / "in/deep/b.st", "st", "THREE.TXT"); // the same name but for its extension
  const std::vector<std::uint8_t> words = {'n', 'o', 't', ' ', 'o', 'n', 'e'};
  vitrine::host::save_new_file(t.path / "in/readme.txt", words);

  FolderJob job;
  job.work = FolderJob::Work::Extract;
  job.from = t.path / "in";
  job.to = t.path / "in/out"; // within it: what is made isn't taken for something to do
  const auto report = run_folder_job(job, go_on);
  INFO(report.text());
  CHECK(report.lines.size() == 4);
  CHECK(report.count(FolderLine::Result::Done) == 3);
  CHECK(line(report, "readme.txt").result == FolderLine::Result::Skipped);
  CHECK(fs::exists(job.to / "a/one"));
  CHECK(fs::exists(job.to / "deep/b/TWO.TXT"));
  CHECK(fs::exists(job.to / "deep/b.st/THREE.TXT"));
  CHECK(fs::exists(job.to / "Report.txt"));

  // again: nothing is written over
  const auto again = run_folder_job(job, go_on);
  CHECK(again.lines.size() == 4);
  CHECK(again.count(FolderLine::Result::Skipped) == 4);
  CHECK(again.written.filename() == "Report (2).txt");
}

TEST_CASE("Folder job: converting, and what doesn't fit", "[media][folder-job]") {
  const Folder t;
  put_disk(t.path / "in/a.img", "pc-720", "ONE.TXT");
  put_disk(t.path / "in/b.d64", "c64", "two");
  FolderJob job;
  job.work = FolderJob::Work::Convert;
  job.from = t.path / "in";
  job.to = t.path / "out";
  job.format = media::find_target("edsk");
  REQUIRE(job.format != nullptr);
  const auto report = run_folder_job(job, go_on);
  INFO(report.text());
  CHECK(line(report, "a.img").result == FolderLine::Result::Done);
  CHECK(fs::exists(job.to / ("a." + std::string(job.format->extension))));
  CHECK(line(report, "b.d64").result == FolderLine::Result::Skipped); // no recording of its kind goes in it

  int asked = 0;
  job.to = t.path / "out2";
  const auto stopped = run_folder_job(job, [&](const std::string&, std::size_t, std::size_t) { return ++asked < 2; });
  CHECK(stopped.stopped);
  CHECK(stopped.lines.size() == 1);
}

TEST_CASE("Folder job: checking says which are damaged and writes nothing", "[media][folder-job]") {
  const Folder t;
  put_disk(t.path / "in/a.d64", "c64", "one");
  put_disk(t.path / "in/b.d64", "c64", "two");
  auto m = vitrine::host::open_image(t.path / "in/b.d64");
  media::ImageEdit edit(m);
  const auto start = m.sectors->bytes(358 * 256 + 3, 2); // the file's first track and sector
  REQUIRE(start[0] < 18);
  const std::vector<std::uint8_t> bad = {40, 40}; // which goes on to a track that isn't there
  edit.write(((start[0] - 1u) * 21 + start[1]) * 256, bad);
  vitrine::host::save_new_file(t.path / "in/c.d64", edit.image());
  FolderJob job;
  job.from = t.path / "in";
  const auto report = run_folder_job(job, go_on);
  INFO(report.text());
  CHECK(line(report, "a.d64").result == FolderLine::Result::Done);
  CHECK(line(report, "c.d64").result == FolderLine::Result::Partly);
  CHECK_FALSE(line(report, "c.d64").details.empty());
  CHECK(report.written.empty());
}

TEST_CASE("Sparse file: a large hard disk is written, opens, and is never written over", "[media][folder-job]") {
  const Folder t;
  const auto partitions = media::parse_partitions("500:SYSTEM rest:GAMES");
  media::BlankOptions options;
  options.megabytes = 4095;
  options.partitions = partitions;
  const auto image = media::blank_image(*media::find_blank("pc-hard-disk"), options);
  const auto path = t.path / "big.img";
  vitrine::host::save_new_image(path, image);
  CHECK(fs::file_size(path) == image.size);
  const auto m = vitrine::host::open_image(path);
  REQUIRE(m.volumes.size() == 2);
  REQUIRE(m.volumes[1].files != nullptr);
  CHECK(m.volumes[1].files->label() == "GAMES");
  CHECK_THROWS(vitrine::host::save_new_image(path, image));
}
