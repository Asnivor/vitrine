// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/media_tool.h"

#include <RmlUi/Core.h>

#include <stdexcept>

namespace vitrine::frontend {

namespace {

struct RowView {
  int index = 0;
  Rml::String name, size, about;
  bool folder = false, selected = false;
};
struct ChoiceView {
  int index = 0;
  Rml::String label, note;
  bool selected = false;
};

} // namespace

struct MediaTool::Impl {
  Rml::ElementDocument* document = nullptr;
  Rml::DataModelHandle model;
  Callbacks callbacks;
  Rml::String page, title, what, facts, problem, folder, selected, selected_about, note, label;
  bool converted = false, labelled = false, can_convert = false, busy = false;
  bool can_change = false, changed = false;
  Rml::String naming;
  Rml::Vector<RowView> files;
  Rml::Vector<ChoiceView> volumes, formats, blanks;
  Rml::Vector<Rml::String> preview, losses;
};

MediaTool::MediaTool(Rml::Context* context, const std::filesystem::path& ui_dir, Callbacks callbacks)
    : impl_(std::make_unique<Impl>()) {
  auto& s = *impl_;
  s.callbacks = std::move(callbacks);
  Rml::DataModelConstructor ctor = context->CreateDataModel("mediatool");
  if (!ctor) {
    throw std::runtime_error("could not create the media tool's data model");
  }
  if (auto r = ctor.RegisterStruct<RowView>()) {
    r.RegisterMember("index", &RowView::index);
    r.RegisterMember("name", &RowView::name);
    r.RegisterMember("size", &RowView::size);
    r.RegisterMember("about", &RowView::about);
    r.RegisterMember("folder", &RowView::folder);
    r.RegisterMember("selected", &RowView::selected);
  }
  ctor.RegisterArray<Rml::Vector<RowView>>();
  if (auto c = ctor.RegisterStruct<ChoiceView>()) {
    c.RegisterMember("index", &ChoiceView::index);
    c.RegisterMember("label", &ChoiceView::label);
    c.RegisterMember("note", &ChoiceView::note);
    c.RegisterMember("selected", &ChoiceView::selected);
  }
  ctor.RegisterArray<Rml::Vector<ChoiceView>>();
  ctor.RegisterArray<Rml::Vector<Rml::String>>();
  ctor.Bind("page", &s.page);
  ctor.Bind("title", &s.title);
  ctor.Bind("what", &s.what);
  ctor.Bind("facts", &s.facts);
  ctor.Bind("problem", &s.problem);
  ctor.Bind("folder", &s.folder);
  ctor.Bind("selected", &s.selected);
  ctor.Bind("selected_about", &s.selected_about);
  ctor.Bind("note", &s.note);
  ctor.Bind("label", &s.label);
  ctor.Bind("converted", &s.converted);
  ctor.Bind("labelled", &s.labelled);
  ctor.Bind("can_convert", &s.can_convert);
  ctor.Bind("busy", &s.busy);
  ctor.Bind("can_change", &s.can_change);
  ctor.Bind("changed", &s.changed);
  ctor.Bind("naming", &s.naming);
  ctor.Bind("files", &s.files);
  ctor.Bind("volumes", &s.volumes);
  ctor.Bind("formats", &s.formats);
  ctor.Bind("blanks", &s.blanks);
  ctor.Bind("preview", &s.preview);
  ctor.Bind("losses", &s.losses);
  ctor.BindEventCallback("act", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& args) {
    if (s.callbacks.act && !args.empty()) {
      s.callbacks.act(args[0].Get<Rml::String>(), args.size() > 1 ? args[1].Get<int>() : 0);
    }
  });
  ctor.BindEventCallback("close", [this](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&) { close(); });
  s.model = ctor.GetModelHandle();
  const auto path = (ui_dir / "mediatool.rml").string();
  s.document = context->LoadDocument(path);
  if (s.document == nullptr) {
    throw std::runtime_error("could not load UI document " + path);
  }
}

MediaTool::~MediaTool() = default;

void MediaTool::show(const View& v) {
  auto& s = *impl_;
  s.page = v.page == Page::Files ? "files" : v.page == Page::Convert ? "convert" : "create";
  s.title = v.title;
  s.what = v.what;
  s.facts = v.facts;
  s.problem = v.problem;
  s.folder = v.folder;
  s.selected = v.selected;
  s.selected_about = v.selected_about;
  s.note = v.note;
  s.converted = v.converted;
  s.labelled = v.labelled;
  s.can_convert = v.can_convert;
  s.busy = v.busy;
  s.can_change = v.can_change;
  s.changed = v.changed;
  s.naming = v.naming;
  if (v.name) {
    s.label = *v.name;
  }
  s.files.clear();
  for (const auto& r : v.files) {
    s.files.push_back({static_cast<int>(s.files.size()), r.name, r.size, r.about, r.folder, r.selected});
  }
  const auto choices = [](Rml::Vector<ChoiceView>& to, const std::vector<Choice>& from) {
    to.clear();
    for (const auto& c : from) {
      to.push_back({static_cast<int>(to.size()), c.label, c.note, c.selected});
    }
  };
  choices(s.volumes, v.volumes);
  choices(s.formats, v.formats);
  choices(s.blanks, v.blanks);
  s.preview.assign(v.preview.begin(), v.preview.end());
  s.losses.assign(v.losses.begin(), v.losses.end());
  s.model.DirtyAllVariables();
  if (!s.document->IsVisible()) {
    s.document->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
  }
  s.document->PullToFront();
}

void MediaTool::close() {
  auto& s = *impl_;
  if (s.document->IsVisible()) {
    s.document->Hide();
    if (s.callbacks.close) {
      s.callbacks.close();
    }
  }
}

void MediaTool::raise() { impl_->document->PullToFront(); }

bool MediaTool::is_open() const { return impl_->document->IsVisible(); }

std::string MediaTool::label() const { return impl_->label; }

} // namespace vitrine::frontend
