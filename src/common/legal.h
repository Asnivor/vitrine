// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace vitrine::legal {

// What the About windows and `vitrine-cli --version` say: the GPL's "Appropriate Legal Notices" (its sections 0 and
// 5(d)): whose it is, that there is no warranty, that it may be passed on, and where its licence is.
[[nodiscard]] const std::vector<std::string>& notice();

// A piece of a longer text, for a window that shows it as rows.
struct Row {
  std::string heading; // the section it starts (empty: it goes on with the one above)
  std::string title;
  std::string text;
};

// THIRD-PARTY-NOTICES.md: a row a component, its columns under their names, without the Markdown.
[[nodiscard]] std::vector<Row> third_party(std::string_view markdown);
// LICENSE: a row a paragraph, its lines kept.
[[nodiscard]] std::vector<Row> paragraphs(std::string_view text);

} // namespace vitrine::legal
