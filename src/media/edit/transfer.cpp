// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/edit/transfer.h"

#include <algorithm>
#include <format>
#include <functional>
#include <stdexcept>
#include <utility>

namespace vitrine::media {
namespace {

constexpr int kDeepest = 32;                    // a damaged folder can hold itself
constexpr std::uint64_t kMostHeld = 256u << 20; // no image that can be changed is as large

std::vector<CopySource> gather(const FilingSystem& from, std::span<const FileEntry> entries, int depth,
                               std::uint64_t& held) {
  std::vector<CopySource> out;
  for (const auto& e : entries) {
    CopySource s;
    s.entry = e;
    if (e.folder) {
      if (depth < kDeepest) {
        s.inside = gather(from, from.list(&e), depth + 1, held);
      }
    } else {
      if (e.size > kMostHeld - held) {
        throw std::runtime_error("that is too much to copy at once");
      }
      s.data = from.read(e);
      held += std::min<std::uint64_t>(s.data.bytes.size(), kMostHeld - held);
    }
    out.push_back(std::move(s));
  }
  return out;
}

int count_files(std::span<const CopySource> files) {
  int n = 0;
  for (const auto& f : files) {
    n += f.entry.folder ? count_files(f.inside) : 1;
  }
  return n;
}

std::string step_name(std::span<const CopySource> files) {
  const int n = count_files(files);
  return n == 1 && !files.front().entry.folder ? "Copy " + files.front().entry.name
                                               : std::format("Copy {} file{}", n, n == 1 ? "" : "s");
}

std::string wrong_with(const FileData& data) {
  return !data.problem.empty() ? data.problem : data.bad.empty() ? std::string{} : "parts of it can't be read";
}

// One file, whatever puts it there.
void copy_one(const CopySource& file, const std::string& path, Home from, Home to, CopyReport& report,
              const std::function<std::string(const NewFile&)>& add) {
  auto carried = carry(file.entry, file.data.bytes, from, to);
  CopyItem item;
  item.name = path + file.entry.name;
  item.size = file.data.bytes.size();
  item.lost = std::move(carried.lost);
  item.problem = wrong_with(file.data);
  try {
    item.becomes = add(carried.file);
    ++report.copied;
  } catch (const std::exception& e) {
    item.problem = e.what();
    ++report.refused;
  }
  report.items.push_back(std::move(item));
}

} // namespace

std::vector<CopySource> gather(const FilingSystem& from, std::span<const FileEntry> entries) {
  std::uint64_t held = 0;
  return gather(from, entries, 0, held);
}

bool CopyReport::loses() const {
  return std::ranges::any_of(items, [](const CopyItem& i) { return !i.lost.empty() || !i.problem.empty(); });
}

CopyReport copy_files(std::span<const CopySource> files, std::string_view from, ImageEdit& to, std::size_t volume,
                      std::string_view folder, CopyMode mode) {
  if (!to.can_change(volume)) {
    throw std::runtime_error("the files on this kind of disk can't be changed yet");
  }
  CopyReport report;
  const auto& target = *to.medium().volumes[volume].files;
  const auto home = home_of(target.name());
  const auto source = home_of(from);
  const bool folders = target.has_folders();

  std::function<void(std::span<const CopySource>, const std::string&, const std::string&)> copy =
      [&](std::span<const CopySource> list, const std::string& path, const std::string& into) {
        for (const auto& f : list) {
          if (!f.entry.folder) {
            copy_one(f, path, source, home, report, [&](const NewFile& file) { return to.add(volume, into, file); });
            continue;
          }
          CopyItem item;
          item.name = path + f.entry.name;
          item.folder = true;
          auto inside = into;
          if (!folders) {
            item.lost.emplace_back("the folder: what is in it goes in with the rest");
          } else {
            try {
              // one of that name that is there already takes the files too
              const auto wanted = into.empty() ? f.entry.name : into + "/" + f.entry.name;
              const auto there = find_file(*to.medium().volumes[volume].files, wanted);
              item.becomes = there && there->folder ? there->name : to.make_folder(volume, into, f.entry.name);
              inside = into.empty() ? item.becomes : into + "/" + item.becomes;
            } catch (const std::exception& e) {
              item.problem = e.what();
              ++report.refused;
              report.items.push_back(std::move(item));
              continue;
            }
          }
          report.items.push_back(std::move(item));
          copy(f.inside, path + f.entry.name + "/", inside);
        }
      };
  const auto work = [&] { copy(files, "", std::string(folder)); };
  if (mode == CopyMode::Trial) {
    to.trial(work);
  } else if (!files.empty()) {
    to.step(step_name(files), work);
  }
  return report;
}

CopyReport copy_files(std::span<const CopySource> files, std::string_view from, TapeEdit& to, std::size_t at,
                      CopyMode mode) {
  CopyReport report;
  const auto source = home_of(from);
  const auto id = to.medium().format()->id;
  const auto home = id == "uef" || id == "mzf" ? Home::AcornTape : id == "msxcas" ? Home::Msx : Home::Spectrum;
  std::function<void(TapeEdit&, std::span<const CopySource>, const std::string&)> copy =
      [&](TapeEdit& tape, std::span<const CopySource> list, const std::string& path) {
        for (const auto& f : list) {
          if (f.entry.folder) {
            copy(tape, f.inside, path + f.entry.name + "/"); // a tape has no folders to lose
            continue;
          }
          copy_one(f, path, source, home, report, [&](const NewFile& file) {
            at += tape.add_file(at, file);
            return file.name;
          });
        }
      };
  if (mode == CopyMode::Trial) {
    auto trial = to;
    trial.step("", [&] { copy(trial, files, ""); });
  } else if (!files.empty()) {
    to.step(step_name(files), [&] { copy(to, files, ""); });
  }
  return report;
}

CopyReport copy_blocks(std::span<const TapePiece> blocks, TapeEdit& to, std::size_t at, CopyMode mode) {
  CopyReport report;
  std::vector<TapePiece> pieces;
  const auto id = to.medium().format()->id;
  for (std::size_t n = 0; n < blocks.size(); ++n) {
    const auto info = describe(blocks[n]);
    CopyItem item;
    item.name = info.name;
    item.size = info.size;
    try {
      pieces.push_back(convert_piece(blocks[n], id, item.lost));
      item.becomes = info.name;
      ++report.copied;
    } catch (const std::exception& e) {
      item.problem = e.what();
      ++report.refused;
    }
    report.items.push_back(std::move(item));
  }
  if (mode == CopyMode::Do && !pieces.empty()) {
    to.insert(at, pieces);
  }
  return report;
}

} // namespace vitrine::media
