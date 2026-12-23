// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "window/media_tool.h"

#include "window/key_names.h"

#include <RmlUi/Core.h>

#include <stdexcept>
#include <utility>

namespace vitrine::frontend {

namespace {

using View = host::MediaDesk::View;

struct RowView {
  int index = 0;
  Rml::String name, size, about, date;
  bool folder = false, selected = false, cursor = false, wrong = false;
};
struct ChoiceView {
  int index = 0;
  Rml::String label, note;
  bool selected = false;
};
struct TabView {
  int index = 0;
  Rml::String label, path;
  bool selected = false, other = false, changed = false;
};
struct PaneView {
  int index = 0;
  bool active = false, empty = false, can_change = false, tape = false, blocks = false;
  Rml::String title, what, facts, problem, folder, status;
  int more = 0;
  Rml::Vector<ChoiceView> volumes;
  Rml::Vector<RowView> rows;
};
struct CopyView {
  Rml::String name, becomes, lost;
  bool refused = false;
};

void choices(Rml::Vector<ChoiceView>& to, const std::vector<host::MediaDesk::Choice>& from) {
  to.clear();
  for (const auto& c : from) {
    to.push_back({static_cast<int>(to.size()), c.label, c.note, c.selected});
  }
}

} // namespace

struct MediaTool::Impl {
  explicit Impl(host::MediaDesk& to_show) : desk(to_show) {}

  host::MediaDesk& desk;
  Rml::Context* context = nullptr;
  Rml::ElementDocument* document = nullptr;
  Rml::DataModelHandle model;
  bool skip_click = false;
  int follow = 0; // loops until the row with the cursor is scrolled into view: it has to be laid out first

  Rml::String page, selected, selected_about, note, label, undo, redo, naming, copy_title, question;
  bool alone = false, split = false, converted = false, labelled = false, can_convert = false, busy = false;
  bool changed = false, can_copy = false;
  // of the pane that has the keyboard
  bool can_change = false, tape = false, blocks = false, folders = false, any_rows = false;
  int picked = 0;
  Rml::Vector<TabView> tabs;
  Rml::Vector<PaneView> panes;
  Rml::Vector<ChoiceView> formats, blanks, recent, answers, settings;
  Rml::String run, pass;
  bool has_settings = false;
  Rml::Vector<CopyView> copy;
  Rml::Vector<Rml::String> preview, losses;

  void register_types(Rml::DataModelConstructor& ctor);
  void bind(Rml::DataModelConstructor& ctor);
  void show(const View& v);
};

void MediaTool::Impl::register_types(Rml::DataModelConstructor& ctor) {
  if (auto r = ctor.RegisterStruct<RowView>()) {
    r.RegisterMember("index", &RowView::index);
    r.RegisterMember("name", &RowView::name);
    r.RegisterMember("size", &RowView::size);
    r.RegisterMember("about", &RowView::about);
    r.RegisterMember("date", &RowView::date);
    r.RegisterMember("folder", &RowView::folder);
    r.RegisterMember("selected", &RowView::selected);
    r.RegisterMember("cursor", &RowView::cursor);
    r.RegisterMember("wrong", &RowView::wrong);
  }
  ctor.RegisterArray<Rml::Vector<RowView>>();
  if (auto c = ctor.RegisterStruct<ChoiceView>()) {
    c.RegisterMember("index", &ChoiceView::index);
    c.RegisterMember("label", &ChoiceView::label);
    c.RegisterMember("note", &ChoiceView::note);
    c.RegisterMember("selected", &ChoiceView::selected);
  }
  ctor.RegisterArray<Rml::Vector<ChoiceView>>();
  if (auto t = ctor.RegisterStruct<TabView>()) {
    t.RegisterMember("index", &TabView::index);
    t.RegisterMember("label", &TabView::label);
    t.RegisterMember("path", &TabView::path);
    t.RegisterMember("selected", &TabView::selected);
    t.RegisterMember("other", &TabView::other);
    t.RegisterMember("changed", &TabView::changed);
  }
  ctor.RegisterArray<Rml::Vector<TabView>>();
  if (auto p = ctor.RegisterStruct<PaneView>()) {
    p.RegisterMember("index", &PaneView::index);
    p.RegisterMember("active", &PaneView::active);
    p.RegisterMember("empty", &PaneView::empty);
    p.RegisterMember("can_change", &PaneView::can_change);
    p.RegisterMember("tape", &PaneView::tape);
    p.RegisterMember("blocks", &PaneView::blocks);
    p.RegisterMember("title", &PaneView::title);
    p.RegisterMember("what", &PaneView::what);
    p.RegisterMember("facts", &PaneView::facts);
    p.RegisterMember("problem", &PaneView::problem);
    p.RegisterMember("folder", &PaneView::folder);
    p.RegisterMember("status", &PaneView::status);
    p.RegisterMember("more", &PaneView::more);
    p.RegisterMember("volumes", &PaneView::volumes);
    p.RegisterMember("rows", &PaneView::rows);
  }
  ctor.RegisterArray<Rml::Vector<PaneView>>();
  if (auto c = ctor.RegisterStruct<CopyView>()) {
    c.RegisterMember("name", &CopyView::name);
    c.RegisterMember("becomes", &CopyView::becomes);
    c.RegisterMember("lost", &CopyView::lost);
    c.RegisterMember("refused", &CopyView::refused);
  }
  ctor.RegisterArray<Rml::Vector<CopyView>>();
  ctor.RegisterArray<Rml::Vector<Rml::String>>();
}

void MediaTool::Impl::bind(Rml::DataModelConstructor& ctor) {
  ctor.Bind("page", &page);
  ctor.Bind("alone", &alone);
  ctor.Bind("split", &split);
  ctor.Bind("tabs", &tabs);
  ctor.Bind("panes", &panes);
  ctor.Bind("recent", &recent);
  ctor.Bind("selected", &selected);
  ctor.Bind("selected_about", &selected_about);
  ctor.Bind("preview", &preview);
  ctor.Bind("formats", &formats);
  ctor.Bind("losses", &losses);
  ctor.Bind("converted", &converted);
  ctor.Bind("blanks", &blanks);
  ctor.Bind("labelled", &labelled);
  ctor.Bind("settings", &settings);
  ctor.Bind("has_settings", &has_settings);
  ctor.Bind("run", &run);
  ctor.Bind("pass", &pass);
  ctor.Bind("label", &label);
  ctor.Bind("note", &note);
  ctor.Bind("can_convert", &can_convert);
  ctor.Bind("busy", &busy);
  ctor.Bind("changed", &changed);
  ctor.Bind("undo", &undo);
  ctor.Bind("redo", &redo);
  ctor.Bind("naming", &naming);
  ctor.Bind("copy_title", &copy_title);
  ctor.Bind("copy", &copy);
  ctor.Bind("can_copy", &can_copy);
  ctor.Bind("question", &question);
  ctor.Bind("answers", &answers);
  ctor.Bind("can_change", &can_change);
  ctor.Bind("tape", &tape);
  ctor.Bind("blocks", &blocks);
  ctor.Bind("folders", &folders);
  ctor.Bind("any_rows", &any_rows);
  ctor.Bind("picked", &picked);
}

MediaTool::MediaTool(Rml::Context* context, const std::filesystem::path& ui_dir, host::MediaDesk& desk, Place place)
    : impl_(std::make_unique<Impl>(desk)) {
  auto& s = *impl_;
  s.context = context;
  s.alone = place == Place::Alone;
  auto ctor = context->CreateDataModel("mediatool");
  if (!ctor) {
    throw std::runtime_error("could not create the media tool's data model");
  }
  s.register_types(ctor);
  s.bind(ctor);
  const auto number = [](const Rml::VariantList& args, std::size_t n, int otherwise) {
    return args.size() > n ? args[n].Get<int>() : otherwise;
  };
  // act(action, which, pane)
  ctor.BindEventCallback("act", [&s, number](Rml::DataModelHandle, Rml::Event& event, const Rml::VariantList& args) {
    if (args.empty()) {
      return;
    }
    const auto kind = event.GetId();
    if (kind == Rml::EventId::Mousedown || kind == Rml::EventId::Dblclick) {
      s.skip_click = kind == Rml::EventId::Dblclick;
    }
    s.desk.set_typed(s.label);
    s.desk.act(args[0].Get<Rml::String>(), number(args, 1, 0), number(args, 2, -1));
    if (kind != Rml::EventId::Mousedown) { // that has to go on, or nothing could be dragged
      event.StopPropagation();             // a row is in a pane, which has a use for it too
    }
  });
  // a row clicked: with Ctrl one more, with Shift all from the last one
  ctor.BindEventCallback("pick", [&s, number](Rml::DataModelHandle, Rml::Event& event, const Rml::VariantList& args) {
    event.StopPropagation();
    if (std::exchange(s.skip_click, false)) {
      return; // it ends a double click, and the row under it is another by now
    }
    const bool more = event.GetParameter<int>("ctrl_key", 0) != 0 || event.GetParameter<int>("meta_key", 0) != 0;
    const bool to = event.GetParameter<int>("shift_key", 0) != 0;
    s.desk.act(more ? "row_add" : to ? "row_to" : "row", number(args, 0, 0), number(args, 1, -1));
  });
  // something dragged comes over a row or a tab, or goes on
  ctor.BindEventCallback("over", [](Rml::DataModelHandle, Rml::Event& event, const Rml::VariantList& args) {
    if (!args.empty() && event.GetTargetElement() == event.GetCurrentElement()) { // not of what is in it
      event.GetCurrentElement()->SetClass("drop", args[0].Get<bool>());
    }
  });
  ctor.BindEventCallback("close", [this](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&) {
    if (!impl_->alone) {
      close();
    }
  });
  s.model = ctor.GetModelHandle();
  const auto path = (ui_dir / "mediatool.rml").string();
  s.document = context->LoadDocument(path);
  if (s.document == nullptr) {
    throw std::runtime_error("could not load UI document " + path);
  }
  s.document->SetClass("alone", s.alone);
}

MediaTool::~MediaTool() = default;

void MediaTool::Impl::show(const View& v) {
  using Page = host::MediaDesk::Page;
  page = v.page == Page::Files     ? "files"
         : v.page == Page::Convert ? "convert"
         : v.page == Page::Create  ? "create"
                                   : "settings";
  selected = v.selected;
  selected_about = v.selected_about;
  note = v.note;
  converted = v.converted;
  labelled = v.labelled;
  can_convert = v.can_convert;
  busy = v.busy;
  changed = v.changed;
  undo = v.undo;
  redo = v.redo;
  naming = v.naming;
  copy_title = v.copy_title;
  can_copy = v.can_copy;
  question = v.question;
  split = v.panes.size() > 1;
  if (v.typed) {
    label = *v.typed;
  }
  tabs.clear();
  for (const auto& t : v.tabs) {
    tabs.push_back({static_cast<int>(tabs.size()), t.label, t.path, t.selected, t.other, t.changed});
  }
  panes.clear();
  for (const auto& p : v.panes) {
    PaneView out;
    out.index = static_cast<int>(panes.size());
    out.active = p.active;
    out.empty = p.empty;
    out.can_change = p.can_change;
    out.tape = p.tape;
    out.blocks = p.blocks;
    out.title = p.title;
    out.what = p.what;
    out.facts = p.facts;
    out.problem = p.problem;
    out.folder = p.folder;
    out.status = p.status;
    out.more = p.more;
    choices(out.volumes, p.volumes);
    for (const auto& r : p.rows) {
      out.rows.push_back({static_cast<int>(out.rows.size()), r.name, r.size, r.about, r.date, r.folder, r.selected,
                          r.cursor, r.wrong});
    }
    if (p.active) {
      can_change = p.can_change;
      tape = p.tape;
      blocks = p.blocks;
      folders = p.folders;
      any_rows = !p.rows.empty();
      picked = p.picked;
    }
    panes.push_back(std::move(out));
  }
  choices(recent, v.recent);
  choices(formats, v.formats);
  choices(blanks, v.blanks);
  choices(settings, v.settings);
  has_settings = v.has_settings;
  run = v.run;
  pass = v.pass;
  answers.clear();
  for (const auto& a : v.answers) {
    answers.push_back({static_cast<int>(answers.size()), a, "", answers.empty()});
  }
  copy.clear();
  for (const auto& c : v.copy) {
    copy.push_back({c.name, c.becomes, c.lost, c.refused});
  }
  preview.assign(v.preview.begin(), v.preview.end());
  losses.assign(v.losses.begin(), v.losses.end());
  model.DirtyAllVariables();
}

void MediaTool::open() {
  auto& s = *impl_;
  if (!s.document->IsVisible()) {
    s.document->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
  }
  s.document->PullToFront();
  s.desk.show_again();
}

void MediaTool::close() {
  if (impl_->document->IsVisible()) {
    impl_->document->Hide();
  }
}

void MediaTool::raise() { impl_->document->PullToFront(); }

bool MediaTool::is_open() const { return impl_->document->IsVisible(); }

void MediaTool::update() {
  auto& s = *impl_;
  if (s.desk.update() && is_open()) {
    const bool asked = !s.naming.empty();
    s.show(s.desk.view());
    if (!s.naming.empty() && !asked) {
      s.follow = 2; // the name's field takes the keyboard once it shows
    }
  }
  if (s.follow > 0 && --s.follow == 0) {
    if (!s.naming.empty()) {
      if (auto* field = s.document->GetElementById("name-field")) {
        field->Focus();
      }
    } else if (auto* row = s.document->QuerySelector(".mt-pane.active .mt-row.cursor")) {
      row->ScrollIntoView(Rml::ScrollIntoViewOptions(Rml::ScrollAlignment::Nearest));
    }
  }
}

bool MediaTool::key(const SDL_KeyboardEvent& key) {
  auto& s = *impl_;
  const auto name = key_name(key);
  const auto* focus = s.context->GetFocusElement();
  const bool typing = focus != nullptr && focus->GetTagName() == "input" && focus->IsVisible(true);
  if (typing && name != "Return" && name != "Escape") {
    return false;
  }
  s.desk.set_typed(s.label);
  const bool known = s.desk.key(name);
  if (known) {
    s.follow = 2;
  }
  return known;
}

} // namespace vitrine::frontend
