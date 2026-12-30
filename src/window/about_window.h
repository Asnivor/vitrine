// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <filesystem>
#include <memory>
#include <string>

namespace Rml {
class Context;
}

namespace vitrine::frontend {

// The About window of Vitrine and of the media tool: the version and the notices that the GPL asks a program with an
// interface to show, the licence itself, and what the program is built with (common/legal.h).
class AboutWindow {
public:
  // `program`: its name, as shown.
  AboutWindow(Rml::Context* context, const std::filesystem::path& ui_dir, const std::string& program);
  ~AboutWindow();
  AboutWindow(const AboutWindow&) = delete;
  AboutWindow& operator=(const AboutWindow&) = delete;

  // page: "about", "licence" or "components".
  void open(const std::string& page = "about");
  void close();
  void raise();
  [[nodiscard]] bool is_open() const;

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace vitrine::frontend
