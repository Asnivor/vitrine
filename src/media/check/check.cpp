// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/check/check.h"

#include "media/edit/edit.h"

#include <algorithm>
#include <format>
#include <functional>
#include <map>
#include <set>
#include <stdexcept>

namespace vitrine::media {
namespace {

constexpr int kDeepest = 32;
// A repair may bring more to light (a folder's files, once it is back): how often a disk is gone over at most.
constexpr int kMostLooks = 600;

using Visit = std::function<void(const std::string& path, const FileEntry& entry)>;

void walk(const FilingSystem& files, const FileEntry* folder, const std::string& above, int depth,
          std::set<std::uint64_t>& seen, const Visit& visit) {
  for (const auto& e : files.list(folder)) {
    visit(above + e.name, e);
    if (e.folder && depth < kDeepest && seen.insert(e.where).second) { // a damaged folder may be in itself
      walk(files, &e, above + e.name + "/", depth + 1, seen, visit);
    }
  }
}

void walk(const FilingSystem& files, const Visit& visit) {
  std::set<std::uint64_t> seen;
  walk(files, nullptr, {}, 0, seen, visit);
}

VolumeCheck check_volume(const FilingSystem& files) {
  VolumeCheck out;
  out.system = files.name();
  out.looked = files.can_check();
  Faults faults;
  files.check(faults);
  out.faults = faults.found();
  walk(files, [&](const std::string& path, const FileEntry& e) {
    ++(e.folder ? out.folders : out.files);
    if (e.folder) {
      return;
    }
    const auto data = files.read(e);
    if (std::ranges::any_of(out.faults,
                            [&](const Fault& f) { return f.path == path && (!f.minor || f.repair.empty()); })) {
      return; // it is said why
    }
    if (!data.problem.empty()) {
      out.faults.push_back({path, data.problem, {}});
    }
    std::uint64_t bad = 0;
    for (const auto& r : data.bad) {
      bad += r.length;
    }
    if (bad != 0) {
      out.faults.push_back(
          {path, std::format("{} of its {} bytes can't be read as they were written", bad, e.size), {}});
    }
  });
  return out;
}

// Every file that has nothing wrong, with what is in it.
std::multiset<std::pair<std::string, std::vector<std::uint8_t>>> whole_files(const FilingSystem& files,
                                                                             const std::vector<Fault>& faults) {
  std::multiset<std::pair<std::string, std::vector<std::uint8_t>>> out;
  walk(files, [&](const std::string& path, const FileEntry& e) {
    const auto touched = [&](const Fault& f) {
      // a folder's faults may be its files' too; and both files of a shared piece are named
      return f.path == path || (!f.path.empty() && path.starts_with(f.path + "/")) ||
             f.what.find("\"" + path + "\"") != std::string::npos;
    };
    if (!e.folder && std::ranges::none_of(faults, touched)) {
      out.emplace(path, files.read(e).bytes);
    }
  });
  return out;
}

// Everything the filing system can put right by itself.
void mend(ImageEdit& edit, std::size_t volume) {
  for (int look = 0; look < kMostLooks; ++look) {
    bool mended = false;
    edit.work_on(volume, [&](const FilingSystem& files, EditSource& disk) {
      Faults faults(&disk);
      files.check(faults);
      mended = faults.mended();
    });
    if (!mended) {
      return;
    }
  }
  throw std::runtime_error("the disk is too badly damaged to be repaired: copy off it what can be read");
}

// Gives a file that shares part of the disk with another a place of its own.
void move_file(ImageEdit& edit, std::size_t volume, const std::string& path) {
  edit.step("Move " + path, [&] {
    const auto& files = *edit.medium().volumes[volume].files;
    const auto entry = find_file(files, path);
    if (!entry || entry->folder) {
      throw std::runtime_error("it isn't a file");
    }
    auto data = files.read(*entry);
    edit.remove(volume, path); // which marks the other's part as free too, so the map is put right before it is used
    mend(edit, volume);
    const auto end = path.size() - std::min(path.size(), entry->name.size());
    const auto folder = end > 0 ? path.substr(0, end - 1) : std::string{};
    const auto name = edit.add(volume, folder, {entry->name, data.bytes, entry->kind, entry->date});
    if (name != entry->name) {
      (void)edit.rename(volume, folder.empty() ? name : folder + "/" + name, entry->name);
    }
    // a file of GEOS's, say, is more than its bytes in a row
    const auto now = find_file(*edit.medium().volumes[volume].files, path);
    const auto sort = [](const std::string& kind) { return kind.substr(0, kind.find_first_of(" ,&$0123456789")); };
    if (!now || sort(now->kind) != sort(entry->kind) || now->more != entry->more) {
      throw std::runtime_error("it can't be written again as it was");
    }
  });
}

} // namespace

bool CheckReport::sound() const {
  return std::ranges::all_of(volumes, [](const VolumeCheck& v) {
    return std::ranges::all_of(v.faults, [](const Fault& f) { return f.minor; });
  });
}

bool CheckReport::can_repair() const {
  return std::ranges::any_of(volumes, [](const VolumeCheck& v) {
    return std::ranges::any_of(v.faults, [](const Fault& f) { return !f.repair.empty(); });
  });
}

CheckReport check_medium(const Medium& medium) {
  CheckReport report;
  for (const auto& v : medium.volumes) {
    auto check = v.files != nullptr ? check_volume(*v.files) : VolumeCheck{};
    check.name = v.name;
    report.volumes.push_back(std::move(check));
  }
  return report;
}

Repaired repair_medium(const Medium& medium) {
  ImageEdit edit(medium);
  std::map<std::size_t, std::multiset<std::pair<std::string, std::vector<std::uint8_t>>>> wholes;
  for (std::size_t v = 0; v < edit.medium().volumes.size(); ++v) {
    const auto& files = edit.medium().volumes[v].files;
    if (files == nullptr || !files->can_check()) {
      continue;
    }
    const auto before = check_volume(*files);
    if (std::ranges::none_of(before.faults, [](const Fault& f) { return !f.repair.empty(); })) {
      continue;
    }
    const auto& whole = wholes[v] = whole_files(*files, before.faults);
    const auto kept = [&] {
      const auto& now = edit.medium().volumes[v].files;
      return now != nullptr && std::ranges::includes(whole_files(*now, {}), whole);
    };
    edit.step("Repair", [&] {
      mend(edit, v);
      if (!kept()) {
        throw std::runtime_error("the repair would have changed files that have nothing wrong, so it wasn't made");
      }
    });
    std::set<std::string> tried;
    const auto rest = check_volume(*edit.medium().volumes[v].files);
    for (const auto& f : rest.faults) {
      if (!f.shared || f.repair.empty() || !tried.insert(f.path).second) {
        continue;
      }
      try {
        edit.step("Move " + f.path, [&] {
          move_file(edit, v, f.path);
          if (!kept()) {
            throw std::runtime_error("another file changed");
          }
        });
      } catch (const std::runtime_error&) { // no room for it, or its kind can't be written: it stays, and is said
      }
    }
  }
  Repaired out;
  out.image = edit.image();
  const auto again = open_medium(out.image, medium.name);
  for (const auto& [v, whole] : wholes) {
    if (v >= again.volumes.size() || again.volumes[v].files == nullptr ||
        !std::ranges::includes(whole_files(*again.volumes[v].files, {}), whole)) {
      throw std::runtime_error("the repaired image didn't read back as it should, so it is not to be used");
    }
  }
  out.left = check_medium(again);
  return out;
}

std::vector<std::string> report_lines(const CheckReport& report) {
  std::vector<std::string> out;
  for (const auto& v : report.volumes) {
    const auto name = v.name.empty() ? std::string{} : v.name + ": ";
    if (v.system.empty()) {
      out.push_back(name + "no filing system that Vitrine knows");
      continue;
    }
    out.push_back(std::format("{}{}, {} file{}{}{}", name, v.system, v.files, v.files == 1 ? "" : "s",
                              v.folders == 0   ? std::string{}
                              : v.folders == 1 ? std::string(" and 1 folder")
                                               : std::format(" and {} folders", v.folders),
                              v.looked ? "" : " (its files were read; its structure can't be checked yet)"));
    for (const auto& f : v.faults) {
      out.push_back(std::format("  {}{}", f.path.empty() ? "" : f.path + ": ", f.what));
      out.push_back("    " + (f.repair.empty() ? (f.minor ? "nothing needs doing" : "can't be repaired")
                                               : "repair: " + f.repair));
    }
    if (v.faults.empty()) {
      out.emplace_back("  nothing wrong");
    }
  }
  return out;
}

} // namespace vitrine::media
