// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "window/about_window.h"

#include "common/legal.h"
#include "common/version.h"
#include "host/media/image_tool.h"

#include <RmlUi/Core.h>
#include <SDL3/SDL.h>

#include <fstream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace vitrine::frontend {

namespace {

struct RowView {
  Rml::String heading;
  Rml::String title;
  Rml::String text;
};

// The folder with LICENSE, THIRD-PARTY-NOTICES.md and licenses/: beside ui/ (Windows, the sources), or an installed
// tree's share/doc (Linux, the Mac: cmake/VitrinePackaging.cmake). Empty if they are nowhere.
std::filesystem::path find_legal_dir(const std::filesystem::path& ui_dir) {
  for (const auto& dir : {ui_dir / "..", ui_dir / "../../doc/Vitrine", ui_dir / "../../doc/vitrine"}) {
    std::error_code none;
    if (std::filesystem::is_regular_file(dir / "THIRD-PARTY-NOTICES.md", none)) {
      return dir.lexically_normal();
    }
  }
  return {};
}

std::string read(const std::filesystem::path& file) {
  std::ifstream in(file, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), {}};
}

} // namespace

struct AboutWindow::Impl {
  Rml::ElementDocument* document = nullptr;
  Rml::DataModelHandle model;
  std::filesystem::path dir;
  Rml::String program;
  Rml::String version = version::full();
  Rml::String page = "about";
  Rml::Vector<RowView> rows;
  bool has_folder = false;

  void show(const Rml::String& name) {
    page = name;
    rows.clear();
    std::vector<legal::Row> from;
    if (page == "licence") {
      from = legal::paragraphs(read(dir / "LICENSE"));
    } else if (page == "components") {
      from = legal::third_party(read(dir / "THIRD-PARTY-NOTICES.md"));
    } else {
      for (const auto& line : legal::notice()) {
        from.push_back({{}, {}, line});
      }
    }
    if (from.empty()) {
      from.push_back({{},
                      {},
                      "This text isn't beside the program. It is with the source code, at "
                      "https://github.com/Asnivor/vitrine"});
    }
    for (auto& row : from) {
      rows.push_back({std::move(row.heading), std::move(row.title), std::move(row.text)});
    }
    model.DirtyAllVariables();
    if (auto* text = document != nullptr ? document->GetElementById("about-text") : nullptr) {
      text->SetScrollTop(0);
    }
  }
};

AboutWindow::AboutWindow(Rml::Context* context, const std::filesystem::path& ui_dir, const std::string& program)
    : impl_(std::make_unique<Impl>()) {
  auto& s = *impl_;
  s.program = program;
  s.dir = find_legal_dir(ui_dir);
  s.has_folder = !s.dir.empty();
  auto ctor = context->CreateDataModel("about");
  if (!ctor) {
    throw std::runtime_error("could not create the About window's data model");
  }
  if (auto row = ctor.RegisterStruct<RowView>()) {
    row.RegisterMember("heading", &RowView::heading);
    row.RegisterMember("title", &RowView::title);
    row.RegisterMember("text", &RowView::text);
  }
  ctor.RegisterArray<Rml::Vector<RowView>>();
  ctor.Bind("program", &s.program);
  ctor.Bind("version", &s.version);
  ctor.Bind("page", &s.page);
  ctor.Bind("rows", &s.rows);
  ctor.Bind("has_folder", &s.has_folder);
  using Args = const Rml::VariantList&;
  ctor.BindEventCallback("show", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (!args.empty()) {
      s.show(args[0].Get<Rml::String>());
    }
  });
  ctor.BindEventCallback("folder", [&s](Rml::DataModelHandle, Rml::Event&, Args) {
    const auto path = host::to_utf8(s.dir / "licenses");
    SDL_OpenURL(("file://" + std::string(path.starts_with('/') ? "" : "/") + path).c_str());
  });
  ctor.BindEventCallback("close", [this](Rml::DataModelHandle, Rml::Event&, Args) { close(); });
  s.model = ctor.GetModelHandle();
  const auto path = host::to_utf8(ui_dir / "about.rml");
  s.document = context->LoadDocument(path);
  if (s.document == nullptr) {
    throw std::runtime_error("could not load UI document " + path);
  }
}

AboutWindow::~AboutWindow() = default;

void AboutWindow::open(const std::string& page) {
  impl_->show(page);
  impl_->document->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
  raise();
}

void AboutWindow::close() {
  impl_->document->Hide();
  impl_->rows.clear(); // the components are many
  impl_->model.DirtyVariable("rows");
}

void AboutWindow::raise() { impl_->document->PullToFront(); }

bool AboutWindow::is_open() const { return impl_->document->IsVisible(); }

} // namespace vitrine::frontend
