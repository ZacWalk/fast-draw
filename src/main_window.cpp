#include "main_window.h"

#include "document.h"
#include "print_backend.h"
#include "resource.h"
#include "utf8.h"

#include "libdesktop/core/strings.h"
#include "libdesktop/platform/dialogs.h"
#include "libdesktop/platform/shell.h"

#include <algorithm>
#include <array>
#include <format>
#include <string>

namespace
{

	constexpr int kSidebarWidth = 236;

	bool Contains(const Rect& rect, const Point point)
	{
		return point.x >= rect.left && point.x < rect.right && point.y >= rect.top && point.y < rect.bottom;
	}

	std::wstring ErrorMessage(std::wstring_view action, const std::filesystem::path& path, std::string_view detail)
	{
		std::wstring result = L"Could not " + std::wstring(action) + L" " + PathToUtf16(path.filename()) + L".\n\n";
		result += core::utf8_to_utf16(detail);
		return result;
	}

	std::filesystem::path NativePath(const core::file_path& path)
	{
		return PathFromUtf8(path.str());
	}

	ui::shell_options WindowOptions()
	{
		ui::shell_options options;
		options.title = "fast-draw";
		options.client_size = {1280, 800};
		return options;
	}

} // namespace

class MainWindow::Pointer final : public ui::controller
{
	MainWindow& owner_;

public:
	Pointer(ui::element_host_ptr host, const core::recti bounds, MainWindow& owner) :
		controller(std::move(host), bounds), owner_(owner)
	{
	}

	platform::cursor cursor() const override { return owner_.cursor_; }

	void on_pointer_move(const platform::pointer_event& e) override { owner_.OnMouseMove(e.loc); }

	void on_pointer_down(const platform::pointer_event& e) override
	{
		if (e.button != platform::pointer_button::left) return;
		controller::on_pointer_down(e);
		owner_.OnLeftDown(e.loc, e.keys);
	}

	void on_pointer_up(const platform::pointer_event& e) override
	{
		if (e.button != platform::pointer_button::left) return;
		owner_.OnLeftUp(e.loc, e.keys);
	}

	void on_double_click(const platform::pointer_event& e) override
	{
		if (e.button != platform::pointer_button::left) return;
		owner_.OnDoubleClick(e.loc, e.keys);
	}
};

class MainWindow::Content final : public ui::element
{
	MainWindow& owner_;

public:
	explicit Content(MainWindow& owner) :
		element(ui::element_options(ui::flex_item::grow | ui::flex_item::stretch)), owner_(owner)
	{
		padding = {};
		margin = {};
	}

	void layout(render::measure_context& mc, const core::recti bounds_in) override
	{
		bounds = bounds_in;
		owner_.LayoutContent(mc, bounds);
	}

	void render(render::draw_context& dc, const core::pointi element_offset) const override
	{
		owner_.PaintContent(dc, bounds.offset(element_offset));
		render_children(dc, element_offset);
	}

	void visit_children(const std::function<void(const ui::element_ptr&)>& visit) const override
	{
		if (owner_.tabs_) visit(owner_.tabs_);
	}

	ui::controller_ptr controller_from_location(const ui::element_host_ptr& host, const core::pointi loc,
	                                            const core::pointi element_offset, ui::hit_test_context&) override
	{
		const core::recti area = bounds.offset(element_offset);
		if (!area.contains(loc)) return nullptr;
		return std::make_shared<Pointer>(host, area, owner_);
	}
};

bool SaveDocument(View& view, const bool forceSaveAs, const ui::frame_ptr& frame)
{
	view.FinishEditing();
	Document& document = view.Doc();

	const std::string existing = PathToUtf8(document.Path());
	core::file_path selected(existing);
	if (forceSaveAs || selected.is_empty())
	{
		const std::vector<platform::file_dialog_filter> filters = {{"fast-draw drawings (*.fdr)", "*.fdr"},
		                                                           {"All files (*.*)", "*.*"}};
		if (!platform::prompt_for_save_path(selected, filters)) return false;
	}

	const std::filesystem::path path = NativePath(selected);
	const Document::ErrorHandler report =
		[frame](std::wstring_view action, const std::filesystem::path& failed, std::string_view detail)
	{
		const std::wstring message = ErrorMessage(action, failed, detail);
		platform::message_box(nullptr, core::utf16_to_utf8(message), "fast-draw",
		                      {platform::message_box_buttons::ok, platform::message_box_icon::warning});
	};
	return document.Save(path, report);
}

bool PromptToSave(View& view, const ui::frame_ptr& frame)
{
	view.FinishEditing();
	if (!view.Doc().IsModified()) return true;

	const std::wstring wideTitle = view.Doc().Title();
	const std::string title = "Save changes to " + core::utf16_to_utf8(wideTitle) + "?";
	const auto answer = platform::message_box(nullptr, title, "fast-draw",
	                                          {platform::message_box_buttons::yes_no_cancel,
	                                           platform::message_box_icon::warning});
	if (answer == platform::message_box_result::no) return true;
	// A box nobody answered - an agent session shows none - saves nothing and keeps the document.
	if (answer != platform::message_box_result::yes) return false;
	return SaveDocument(view, false, frame);
}

MainWindow::MainWindow(std::vector<core::file_path> startupPaths) :
	shell(WindowOptions()), startupPaths_(std::move(startupPaths))
{
	ConfigureControls();
}

MainWindow::~MainWindow() = default;

View* MainWindow::ActiveView() const
{
	if (activeIndex_ < 0 || activeIndex_ >= static_cast<int>(views_.size())) return nullptr;
	return views_[static_cast<std::size_t>(activeIndex_)].get();
}

ui::element_ptr MainWindow::make_content()
{
	return std::make_shared<Content>(*this);
}

void MainWindow::Invalidate(const core::recti part)
{
	frame()->invalidate(part.is_empty() ? contentBounds_ : part.offset(contentBounds_.left, contentBounds_.top));
}

void MainWindow::SetCursor(const platform::cursor cursor)
{
	cursor_ = cursor;
	frame()->set_cursor(cursor);
}

// The frame holds the pointer from a press to its release; this only says which
// part the moves and the release belong to meanwhile.
void MainWindow::Capture(const CaptureTarget target, const bool capture)
{
	captured_ = capture;
	captureTarget_ = capture ? target : CaptureTarget::none;
}

void MainWindow::ConfigureControls()
{
	const auto onSelect = [this](const int index)
	{
		ActivateTab(index);
	};
	const auto onClose = [this](const int index)
	{
		CloseTab(index);
	};
	const auto onNewTab = [this]
	{
		NewDocument();
	};
	tabs_ = MakeDocumentTabs(dpiScale_, onSelect, onClose, onNewTab);

	stylePanel_.onInvalidate = [this]
	{
		Invalidate(styleBounds_);
	};
	stylePanel_.onCapture = [this](const bool capture)
	{
		Capture(CaptureTarget::style, capture);
	};
	stylePanel_.onChange = [this](const Style& style)
	{
		if (View* view = ActiveView()) view->ApplyStyle(style);
	};
	stylePanel_.onPickColour = [this](const Color initial, const Rect anchor, std::function<void(Color)> apply)
	{
		Rect within = anchor;
		within.Offset(styleBounds_.left, styleBounds_.top);
		PickColour(initial, within, std::move(apply));
	};
	picker_.onInvalidate = [this]
	{
		Invalidate();
	};

	palette_.onInvalidate = [this]
	{
		Invalidate(paletteBounds_);
	};
	palette_.onCapture = [this](const bool capture)
	{
		Capture(CaptureTarget::palette, capture);
	};
	palette_.onDragCursor = [this]
	{
		SetCursor(platform::cursor::link);
	};
	palette_.onSelect = [this](const Tool tool)
	{
		if (View* view = ActiveView()) view->SetTool(tool);
		palette_.SetActive(tool);
		RefreshChrome();
		Invalidate();
	};
	palette_.onDrop = [this](const ShapeKind kind, const Point point)
	{
		if (View* view = ActiveView())
		{
			const Point root{paletteBounds_.left + point.x, paletteBounds_.top + point.y};
			view->CreateAt(kind, {root.x - viewBounds_.left, root.y - viewBounds_.top});
		}
	};
}

View* MainWindow::NewDocument()
{
	auto view = std::make_unique<View>(std::make_unique<Document>(), frame());
	view->onChanged = [this]
	{
		RefreshChrome();
		Invalidate(viewBounds_);
	};
	view->onInvalidate = [this]
	{
		Invalidate(viewBounds_);
	};
	view->onCapture = [this](const bool capture)
	{
		Capture(CaptureTarget::view, capture);
	};
	view->onCursor = [this](const platform::cursor cursor)
	{
		SetCursor(cursor);
	};
	// The paper's colours open at the top left of the page's area, under the menu that asked for them.
	view->onPickColour = [this](const Color initial, std::function<void(Color)> apply)
	{
		const int inset = ui::Scale(dpiScale_, 8);
		const Rect anchor{viewBounds_.left + inset, viewBounds_.top + inset, viewBounds_.left + inset,
		                  viewBounds_.top + inset};
		PickColour(initial, anchor, std::move(apply));
	};
	view->onContextMenuRequested = [] {};
	view->SetViewport({viewBounds_.width(), viewBounds_.height()}, dpiScale_);

	View* result = view.get();
	views_.push_back(std::move(view));
	ActivateTab(static_cast<int>(views_.size()) - 1);
	return result;
}

void MainWindow::ActivateTab(const int index)
{
	if (index < 0 || index >= static_cast<int>(views_.size())) return;
	// A colour asked for in one tab is not given to another.
	picker_.Close();
	activeIndex_ = index;
	frame()->focus();
	RefreshChrome();
	Invalidate();
}

void MainWindow::CloseTab(const int index)
{
	if (index < 0 || index >= static_cast<int>(views_.size())) return;
	View* view = views_[static_cast<std::size_t>(index)].get();
	if (!PromptToSave(*view, frame())) return;

	const int active = activeIndex_;
	views_.erase(views_.begin() + index);
	if (views_.empty())
	{
		activeIndex_ = -1;
		NewDocument();
		return;
	}
	if (index != active && active >= 0)
	{
		ActivateTab(active > index ? active - 1 : active);
	}
	else
	{
		ActivateTab((std::min)(index, static_cast<int>(views_.size()) - 1));
	}
}

void MainWindow::StepTab(const int delta)
{
	if (views_.size() < 2) return;
	const int count = static_cast<int>(views_.size());
	ActivateTab(((activeIndex_ + delta) % count + count) % count);
}

void MainWindow::RefreshChrome()
{
	std::vector<std::string> titles;
	titles.reserve(views_.size());
	for (const auto& view : views_)
	{
		std::string title = core::utf16_to_utf8(view->Doc().Title());
		if (view->Doc().IsModified()) title += " \xE2\x80\xA2";
		titles.push_back(std::move(title));
	}
	tabs_->tabs(std::move(titles), activeIndex_);

	if (View* view = ActiveView())
	{
		stylePanel_.SetStyle(view->EffectiveStyle(), !view->Selection().empty());
		palette_.SetActive(view->CurrentTool());
		const std::wstring wideTitle = view->Doc().Title();
		window()->title(core::utf16_to_utf8(wideTitle) + " - fast-draw");
	}
	else
	{
		window()->title("fast-draw");
	}
}

// The strip is laid out with the parts, at fonts made for the window's scale.
void MainWindow::LayoutContent(render::measure_context& mc, const core::recti bounds)
{
	// The colour picker stands beside what opened it, which a new size moves.
	if (bounds != contentBounds_) picker_.Close();
	contentBounds_ = bounds;
	dpiScale_ = mc.scale_factor;
	LayoutParts();
	tabs_->styles(DocumentTabStyles(dpiScale_));
	tabs_->layout(mc, tabBounds_.offset(contentBounds_.left, contentBounds_.top));
}

void MainWindow::LayoutParts()
{
	const int sidebar = sidebarVisible_ ? ui::Scale(dpiScale_, kSidebarWidth) : 0;
	const int tabHeight = ui::Scale(dpiScale_, 34);
	const int width = (std::max)(0, contentBounds_.width());
	const int height = (std::max)(0, contentBounds_.height());

	tabBounds_ = {sidebar, 0, width, tabHeight};
	viewBounds_ = {sidebar, tabHeight, width, height};

	// The style panel takes the height its controls need, and the palette the rest: a short sidebar shrinks the
	// palette's cells, down to the least it can show them all in, before the panel gives up any of its rows.
	const int paletteFloor = ShapePalette::MinimumHeight(sidebar, dpiScale_);
	const int styleHeight = sidebarVisible_ ? (std::min)(stylePanel_.PreferredHeight(dpiScale_),
	                                                     (std::max)(0, height - paletteFloor))
	                                        : 0;
	const int paletteHeight = sidebarVisible_ ? (std::max)(0, height - styleHeight) : 0;
	paletteBounds_ = {0, 0, sidebar, paletteHeight};
	styleBounds_ = {0, paletteHeight, sidebar, height};

	palette_.SetExtent({(std::max)(0, paletteBounds_.right - paletteBounds_.left),
	                    (std::max)(0, paletteBounds_.bottom - paletteBounds_.top)},
	                   dpiScale_);
	stylePanel_.SetExtent({(std::max)(0, styleBounds_.right - styleBounds_.left),
	                       (std::max)(0, styleBounds_.bottom - styleBounds_.top)},
	                      dpiScale_);

	for (const auto& view : views_)
		view->SetViewport({(std::max)(0, viewBounds_.right - viewBounds_.left),
		                   (std::max)(0, viewBounds_.bottom - viewBounds_.top)},
		                  dpiScale_);
	Invalidate();
}

// Each part draws in its own coordinates, moved to where it sits and clipped to
// it; the tab strip draws itself over the ground drawn for it here.
void MainWindow::PaintContent(render::draw_context& dc, const core::recti area)
{
	dc.draw_rect(area, ui::ToCoreColor(ui::kChrome));

	const auto paint = [&dc, area](const core::recti part, const auto& draw)
	{
		const core::recti bounds = part.offset(area.left, area.top);
		if (bounds.is_empty()) return;
		render::scoped_clip clip(dc, bounds);
		ui::offset_draw_context local(dc, bounds.top_left());
		draw(local);
	};

	if (const core::recti tabs = tabBounds_.offset(area.left, area.top); !tabs.is_empty())
		dc.draw_rect(tabs, ui::ToCoreColor(ui::kChromeDeep));
	if (sidebarVisible_)
	{
		paint(paletteBounds_, [this](render::draw_context& local) { palette_.Render(local); });
		paint(styleBounds_, [this](render::draw_context& local) { stylePanel_.Render(local); });
	}
	if (const View* view = ActiveView())
		paint(viewBounds_, [view](render::draw_context& local) { view->Render(local); });
	if (picker_.IsOpen())
	{
		render::scoped_clip clip(dc, area);
		ui::offset_draw_context local(dc, area.top_left());
		picker_.Render(local);
	}
}

void MainWindow::OpenDocument()
{
	std::vector<core::file_path> selected;
	const std::vector<platform::file_dialog_filter> filters = {{"fast-draw drawings (*.fdr)", "*.fdr"},
	                                                           {"All files (*.*)", "*.*"}};
	if (!platform::prompt_for_open_paths(selected, filters, true)) return;

	const Document::ErrorHandler report =
		[this](std::wstring_view action, const std::filesystem::path& failed, std::string_view detail)
	{
		ReportDocumentError(action, failed, detail);
	};
	for (const core::file_path& file : selected) OpenPath(file, report);
}

bool MainWindow::OpenPath(const core::file_path& file, const Document::ErrorHandler& report)
{
	View* view = NewDocument();
	const bool opened = view->Doc().Load(NativePath(file), report);
	if (!opened)
	{
		views_.pop_back();
		activeIndex_ = views_.empty() ? -1 : static_cast<int>(views_.size()) - 1;
		if (views_.empty()) NewDocument();
	}
	// The tab was named before the drawing was read.
	RefreshChrome();
	Invalidate();
	return opened;
}

void MainWindow::OnCommand(const int id)
{
	View* view = ActiveView();
	switch (id)
	{
	case ID_FILE_NEW: NewDocument(); return;
	case ID_FILE_OPEN: OpenDocument(); return;
	case ID_FILE_CLOSE: CloseTab(activeIndex_); return;
	case ID_FILE_SAVE:
		if (view) SaveDocument(*view, false, frame());
		return;
	case ID_FILE_SAVE_AS:
		if (view) SaveDocument(*view, true, frame());
		return;
	case ID_FILE_PRINT:
		if (view) PrintDocument(*view);
		return;
	case ID_FILE_EXPORT_PNG:
	{
		if (!view) return;
		const std::wstring wideTitle = view->Doc().Title();
		core::file_path selected(core::utf16_to_utf8(wideTitle));
		const std::vector<platform::file_dialog_filter> filters = {{"PNG images (*.png)", "*.png"},
		                                                           {"All files (*.*)", "*.*"}};
		if (!platform::prompt_for_save_path(selected, filters)) return;
		if (!view->ExportPng(NativePath(selected)))
			platform::message_box(nullptr, "Could not write the image.", "fast-draw",
			                      {platform::message_box_buttons::ok, platform::message_box_icon::warning});
		return;
	}
	case ID_APP_EXIT: window()->close(); return;
	case ID_APP_ABOUT:
		platform::message_box(nullptr, "fast-draw 2.0\n\nA small vector drawing program.", "About fast-draw",
		                      {platform::message_box_buttons::ok, platform::message_box_icon::info});
		return;
	case ID_WINDOW_NEXT_TAB: StepTab(1); return;
	case ID_WINDOW_PREV_TAB: StepTab(-1); return;
	case ID_VIEW_SIDEBAR:
		picker_.Close();
		sidebarVisible_ = !sidebarVisible_;
		frame()->layout();
		return;
	default: break;
	}
	if (view && view->OnCommand(id))
	{
		RefreshChrome();
		Invalidate();
	}
}

std::vector<ui::command_ptr> MainWindow::make_menus()
{
	const auto accelerator = [](const char32_t key, const uint32_t state)
	{
		return std::vector<platform::keyboard_accelerator_t>{{key, state}};
	};
	// A command's id names it to agents and tests: the path of menu rows that leads to it.
	const auto leaf = [this](std::string id, std::string text, const int number,
	                         std::vector<platform::keyboard_accelerator_t> accelerators = {})
	{
		commandNumbers_[id] = number;
		auto command = std::make_shared<ui::command>();
		command->id = std::move(id);
		command->text = std::move(text);
		command->accelerators = std::move(accelerators);
		command->invoke = [this, number]
		{
			OnCommand(number);
		};
		// Its state is asked for as a menu shows it, a key runs it or an agent reads it, never on every change:
		// Paste's reads the clipboard.
		command->update = [this, number](ui::command& self)
		{
			UpdateCommand(self, number);
		};
		return command;
	};
	// The drawn menu draws a null entry as a separator.
	const auto separator = []
	{
		return ui::command_ptr{};
	};
	const auto submenu = [](std::string text, std::vector<ui::command_ptr> children)
	{
		auto command = std::make_shared<ui::command>();
		command->text = std::move(text);
		command->menu = [children = std::move(children)]
		{
			return children;
		};
		return command;
	};

	const uint32_t ctrl = platform::keyboard_accelerator_t::control;
	const uint32_t shift = platform::keyboard_accelerator_t::shift;
	const auto ctrlKey = [&](const char32_t key)
	{
		return accelerator(key, ctrl);
	};
	const auto ctrlShiftKey = [&](const char32_t key)
	{
		return accelerator(key, ctrl | shift);
	};

	// Printing is Windows' printer dialog: where the platform cannot print, Print and Ctrl+P are left out.
	auto print = leaf("file_print", "&Print...", ID_FILE_PRINT, ctrlKey(U'P'));
	print->visible = platform::can_print();

	std::vector<ui::command_ptr> file{
		leaf("file_new", "&New", ID_FILE_NEW, ctrlKey(U'N')),
		leaf("file_open", "&Open...", ID_FILE_OPEN, ctrlKey(U'O')),
		leaf("file_close", "&Close", ID_FILE_CLOSE, ctrlKey(U'W')),
		leaf("file_save", "&Save", ID_FILE_SAVE, ctrlKey(U'S')),
		leaf("file_save_as", "Save &As...", ID_FILE_SAVE_AS),
		leaf("file_export_as_png", "&Export as PNG...", ID_FILE_EXPORT_PNG),
		separator(),
		std::move(print),
		separator(),
		leaf("file_exit", "E&xit", ID_APP_EXIT),
	};

	std::vector<ui::command_ptr> edit{
		leaf("edit_undo", "&Undo", ID_EDIT_UNDO, ctrlKey(U'Z')),
		leaf("edit_redo", "&Redo", ID_EDIT_REDO, {{U'Y', ctrl}, {U'Z', ctrl | shift}}),
		separator(),
		leaf("edit_cut", "Cu&t", ID_EDIT_CUT, ctrlKey(U'X')),
		leaf("edit_copy", "&Copy", ID_EDIT_COPY, ctrlKey(U'C')),
		leaf("edit_paste", "&Paste", ID_EDIT_PASTE, ctrlKey(U'V')),
		leaf("edit_delete", "&Delete", ID_EDIT_CLEAR, accelerator(platform::keys::DEL, 0)),
		separator(),
		leaf("edit_duplicate", "Dupl&icate", ID_EDIT_DUPLICATE, ctrlKey(U'D')),
		leaf("edit_select_all", "Select &All", ID_EDIT_SELECT_ALL, ctrlKey(U'A')),
		leaf("edit_edit_label", "Edit &Label", ID_EDIT_TEXT, accelerator(platform::keys::F2, 0)),
	};

	std::vector<ui::command_ptr> pages{
		// clang-format off
		leaf("view_page_size_letter_landscape", "&Letter Landscape", ID_PAGE_LETTER_LANDSCAPE),
		leaf("view_page_size_letter_portrait", "Letter &Portrait", ID_PAGE_LETTER_PORTRAIT),
		leaf("view_page_size_a4_landscape", "&A4 Landscape", ID_PAGE_A4_LANDSCAPE),
		leaf("view_page_size_a4_portrait", "A&4 Portrait", ID_PAGE_A4_PORTRAIT),
		leaf("view_page_size_a3_landscape", "A&3 Landscape", ID_PAGE_A3_LANDSCAPE),
		// clang-format on
	};
	std::vector<ui::command_ptr> view{
		leaf("view_zoom_in", "Zoom &In", ID_VIEW_ZOOM_IN,
	         {{platform::keys::OEM_PLUS, ctrl}, {platform::keys::ADD, ctrl}}),
		leaf("view_zoom_out", "Zoom &Out", ID_VIEW_ZOOM_OUT,
	         {{platform::keys::OEM_MINUS, ctrl}, {platform::keys::SUBTRACT, ctrl}}),
		leaf("view_actual_size", "&Actual Size", ID_VIEW_ZOOM_ACTUAL, ctrlKey(U'0')),
		leaf("view_fit_page", "&Fit Page", ID_VIEW_ZOOM_FIT, ctrlKey(U'9')),
		separator(),
		leaf("view_grid", "&Grid", ID_VIEW_GRID),
		leaf("view_snap_to_grid", "S&nap to Grid", ID_VIEW_SNAP),
		leaf("view_paper_colour", "&Paper Colour...", ID_VIEW_PAPER_COLOUR),
		submenu("Page Si&ze", std::move(pages)),
		separator(),
		leaf("view_sidebar", "&Sidebar", ID_VIEW_SIDEBAR),
	};

	std::vector<ui::command_ptr> arrange{
		leaf("arrange_bring_to_front", "Bring to &Front", ID_OBJECT_FRONT),
		leaf("arrange_send_to_back", "Send to &Back", ID_OBJECT_BACK),
		leaf("arrange_bring_forward", "Bring F&orward", ID_OBJECT_FORWARD),
		leaf("arrange_send_backward", "Send Back&ward", ID_OBJECT_BACKWARD),
		separator(),
		leaf("arrange_align_left", "Align &Left", ID_OBJECT_ALIGN_LEFT),
		leaf("arrange_align_centre", "Align &Centre", ID_OBJECT_ALIGN_CENTRE),
		leaf("arrange_align_right", "Align &Right", ID_OBJECT_ALIGN_RIGHT),
		leaf("arrange_align_top", "Align &Top", ID_OBJECT_ALIGN_TOP),
		leaf("arrange_align_middle", "Align &Middle", ID_OBJECT_ALIGN_MIDDLE),
		leaf("arrange_align_bottom", "Align Botto&m", ID_OBJECT_ALIGN_BOTTOM),
	};
	// File > Close closes the tab, so the Window menu only moves between them.
	std::vector<ui::command_ptr> window{
		leaf("window_next_tab", "&Next Tab", ID_WINDOW_NEXT_TAB, ctrlKey(platform::keys::TAB)),
		leaf("window_previous_tab", "&Previous Tab", ID_WINDOW_PREV_TAB, ctrlShiftKey(platform::keys::TAB)),
	};
	std::vector<ui::command_ptr> help{leaf("help_about_fast_draw", "&About fast-draw...", ID_APP_ABOUT)};

	return {
		submenu("&File", std::move(file)),     submenu("&Edit", std::move(edit)),
		submenu("&View", std::move(view)),     submenu("&Arrange", std::move(arrange)),
		submenu("&Window", std::move(window)), submenu("&Help", std::move(help)),
	};
}

void MainWindow::UpdateCommand(ui::command& command, const int id) const
{
	bool enabled = true;
	bool checked = false;
	switch (id)
	{
	case ID_FILE_NEW:
	case ID_APP_EXIT:
	case ID_APP_ABOUT:
	case ID_VIEW_SIDEBAR:
	case ID_WINDOW_NEXT_TAB:
	case ID_WINDOW_PREV_TAB: break;
	default:
		enabled = false;
		if (const View* view = ActiveView()) view->QueryCommandState(id, enabled, checked);
		break;
	}
	if (id == ID_VIEW_SIDEBAR) checked = sidebarVisible_;
	command.enable = enabled;
	command.checked = checked;
}

void MainWindow::PickColour(const Color initial, const Rect anchor, std::function<void(Color)> apply)
{
	// Below the tab strip, which draws over the content.
	const Rect area{0, tabBounds_.bottom, contentBounds_.width(), contentBounds_.height()};
	HideTip();
	picker_.Open(anchor, area, initial, dpiScale_, std::move(apply));
}

std::vector<ui::command_ptr> MainWindow::BuildContextMenu() const
{
	std::vector<ui::command_ptr> items;
	const uint32_t ctrl = platform::keyboard_accelerator_t::control;
	const auto add = [this, &items](std::string text, const int id, const platform::keyboard_accelerator_t key = {})
	{
		auto command = std::make_shared<ui::command>();
		command->text = std::move(text);
		// The keys the menu bar's command takes: shown here, not bound twice.
		if (key.key != 0) command->accelerator_text = platform::format_keyboard_accelerator({key});
		command->invoke = [this, id]
		{
			const_cast<MainWindow*>(this)->OnCommand(id);
		};
		UpdateCommand(*command, id);
		items.push_back(std::move(command));
	};
	add("Cu&t", ID_EDIT_CUT, {U'X', ctrl});
	add("&Copy", ID_EDIT_COPY, {U'C', ctrl});
	add("&Paste", ID_EDIT_PASTE, {U'V', ctrl});
	items.emplace_back();
	add("Dupl&icate", ID_EDIT_DUPLICATE, {U'D', ctrl});
	add("&Delete", ID_EDIT_CLEAR, {platform::keys::DEL, 0});
	add("Edit &Label", ID_EDIT_TEXT, {platform::keys::F2, 0});
	items.emplace_back();
	add("Bring to &Front", ID_OBJECT_FRONT);
	add("Send to &Back", ID_OBJECT_BACK);
	return items;
}

void MainWindow::ShowContextMenu(const Point point)
{
	const core::recti anchor{point.x, point.y, point.x + 1, point.y + 1};
	frame()->track_menu(anchor, BuildContextMenu());
}

bool MainWindow::OnClose()
{
	for (const auto& view : views_)
		if (!PromptToSave(*view, frame())) return false;
	return true;
}

void MainWindow::ReportDocumentError(const std::wstring_view action, const std::filesystem::path& path,
                                     const std::string_view detail) const
{
	const std::wstring message = ErrorMessage(action, path, detail);
	platform::message_box(nullptr, core::utf16_to_utf8(message), "fast-draw",
	                      {platform::message_box_buttons::ok, platform::message_box_icon::warning});
}

namespace
{

	// Where a point on the screen falls in the frame's client area.
	std::optional<core::pointi> ScreenToClient(const ui::frame_ptr& frame, const core::pointi screen)
	{
		if (!frame) return std::nullopt;
		return frame->screen_to_client(screen);
	}

} // namespace

bool MainWindow::start(const std::string_view)
{
	if (views_.empty())
	{
		if (startupPaths_.empty())
		{
			NewDocument();
		}
		else
		{
			const auto paths = std::move(startupPaths_);
			for (const core::file_path& file : paths)
			{
				View* view = NewDocument();
				const std::filesystem::path path = NativePath(file);
				const Document::ErrorHandler report =
					[this](std::wstring_view action, const std::filesystem::path& failed, std::string_view detail)
				{
					ReportDocumentError(action, failed, detail);
				};
				view->Doc().Load(path, report);
			}
		}
	}

	platform::set_frame_delay(std::chrono::milliseconds(500));
	RefreshChrome();
	frame()->focus();
	return true;
}

bool MainWindow::parse_command_line(const std::string_view command_line)
{
	const bool console = serve_agent(command_line);
	if (agent()) AddAgentTools();
	return console;
}

void MainWindow::AddAgentTools()
{
	core::mcp::tool tool;
	tool.name = "open";
	tool.title = "Open a drawing";
	tool.description = "Opens a fast-draw drawing (.fdr) by its full path in a new tab, as File > Open does, and "
					   "answers with the drawing the window then shows: its shapes, their labels and the selection.";
	tool.input_schema =
		R"({"type":"object","properties":{"path":{"type":"string","description":"The drawing's full path"}},"required":["path"],"additionalProperties":false})";
	tool.handler = [this](const core::mcp::call_ptr& call)
	{
		const auto path = call->text("path");
		if (path.empty())
		{
			call->finish(core::mcp::tool_result::error("Say which drawing to open: its full path"));
			return;
		}
		if (agent()->refused_while_modal(call)) return;

		std::string why;
		const Document::ErrorHandler report =
			[&why](std::wstring_view, const std::filesystem::path&, const std::string_view detail)
		{
			why = detail;
		};
		if (!OpenPath(core::file_path(path), report))
		{
			call->finish(core::mcp::tool_result::error(std::format("Could not open {}: {}", path, why)));
			return;
		}

		core::json::writer json;
		json.object();
		auto text = agent_view(json, 20);
		json.end_object();
		call->finish(core::mcp::structured_result(std::move(text), json.str()));
	};
	agent()->add(std::move(tool), ui::agent_tier::read, true);
}

std::vector<ui::agent_command> MainWindow::agent_commands()
{
	auto commands = shell::agent_commands();

	for (auto& c : commands)
	{
		const auto number = commandNumbers_.find(c.command->id);
		if (number == commandNumbers_.end()) continue;

		switch (number->second)
		{
		case ID_APP_EXIT:
			// Exit stays the watching user's way to close the window.
			c.need = ui::agent_tier::refused;
			c.why = "ends the session: close the session's input instead";
			c.user_may_run = true;
			break;
		case ID_FILE_SAVE:
		case ID_FILE_SAVE_AS:
		case ID_FILE_EXPORT_PNG:
			c.need = ui::agent_tier::write;
			c.why = "writes a file";
			break;
		case ID_FILE_PRINT:
			c.need = ui::agent_tier::write;
			c.why = "prints on the user's printer";
			break;
		case ID_EDIT_CUT:
		case ID_EDIT_COPY:
			c.need = ui::agent_tier::write;
			c.why = "changes the clipboard";
			break;
		default: break;
		}
	}

	return commands;
}

// The window's own controls, then the sidebar's tools and style controls and the colour picker's swatches - drawn by
// the app, so named here - each a button pressed where it is drawn, then the content as a whole, last.
void MainWindow::agent_targets(ui::agent_walk& walk)
{
	const ui::agent_region region{.scope = "window", .frame = frame()};
	walk.host(region, *this);

	const auto add = [&](std::string label, Rect bounds, const core::recti& part, const bool enabled,
	                     const std::optional<bool> checked)
	{
		bounds.Offset(contentBounds_.left + part.left, contentBounds_.top + part.top);
		ui::agent_target target;
		target.kind = "button";
		target.label = std::move(label);
		target.enabled = enabled;
		target.checked = checked;
		target.bounds = {bounds.left, bounds.top, bounds.right, bounds.bottom};
		walk.target(region, std::move(target));
	};
	if (picker_.IsOpen())
	{
		const auto colours = ColourPicker::Colours();
		for (int i = 0; i < static_cast<int>(colours.size()); ++i)
			add(ColourPicker::HexName(colours[static_cast<std::size_t>(i)]), picker_.CellBounds(i), core::recti{}, true,
			    std::nullopt);
	}
	if (sidebarVisible_)
	{
		const bool drawing = ActiveView() != nullptr;
		for (int i = 0; i < ShapePalette::Count(); ++i)
		{
			const Rect bounds = palette_.ItemBounds(i);
			if (bounds.bottom > paletteBounds_.height()) break;
			add(ShapePalette::Describe(i), bounds, paletteBounds_, drawing, palette_.IsActive(i));
		}
		for (int i = 0; i < StylePanel::ItemCount(); ++i)
		{
			const Rect bounds = stylePanel_.ItemBounds(i);
			if (bounds.bottom > styleBounds_.height()) continue;
			add(StylePanel::Describe(i), bounds, styleBounds_, true, stylePanel_.Checked(i));
		}
	}

	if (const auto shown = content(); !shown || !shown->is_visible()) return;
	ui::agent_target whole;
	whole.kind = "content";
	whole.label = "content";
	whole.bounds = content_bounds();
	walk.target(region, std::move(whole));
}

std::string MainWindow::agent_view(core::json::writer& json, const size_t listed)
{
	json.integer("tabs", static_cast<int64_t>(views_.size()));
	json.boolean("sidebar", sidebarVisible_);
	json.boolean("colour_picker", picker_.IsOpen());
	const View* view = ActiveView();
	if (!view) return "No drawing is open";

	const Document& document = view->Doc();
	const auto& objects = document.Objects();
	const std::string title = core::utf16_to_utf8(document.Title());
	json.text("drawing", title);
	if (document.HasPath()) json.text("path", PathToUtf8(document.Path()));
	json.boolean("modified", document.IsModified());
	json.integer("shape_count", static_cast<int64_t>(objects.size()));
	json.integer("selected", static_cast<int64_t>(view->Selection().size()));

	std::string text = std::format("{}{}, tab {} of {}: {} shapes, {} selected", title,
	                               document.IsModified() ? " (modified)" : "", activeIndex_ + 1, views_.size(),
	                               objects.size(), view->Selection().size());
	if (picker_.IsOpen()) text += "; the colour picker is open: press a swatch, or Escape";
	json.key("shapes").array();
	for (std::size_t i = 0; i < objects.size() && i < listed; ++i)
	{
		const DrawObj& object = objects[i];
		const std::string label = Utf8Encode(object.text);
		json.object().text("shape", ShapeKindName(object.kind));
		if (!label.empty()) json.text("text", label);
		json.end_object();
		text += std::format("\n  {}{}", ShapeKindName(object.kind), label.empty() ? "" : " \"" + label + "\"");
	}
	json.end_array();
	return text;
}

void MainWindow::frame_tick()
{
	if (View* view = ActiveView()) view->OnTimer(1);
	tips_.tick();
}

void MainWindow::UpdateTip()
{
	// Nothing is explained while a press is held: a drag out of the palette carries its tool along.
	if (captured_)
	{
		HideTip();
		return;
	}
	const auto show = [this](const std::string& text, Rect bounds, const core::recti& part)
	{
		bounds.Offset(part.left, part.top);
		ShowTip(text, bounds);
	};
	// The palette's tools and the style panel's controls say what they are in a bubble; the colour picker names the
	// swatch under the pointer in its own header.
	if (palette_.Hot() >= 0)
		show(ShapePalette::Describe(palette_.Hot()), palette_.ItemBounds(palette_.Hot()), paletteBounds_);
	else if (stylePanel_.Hot() >= 0)
		show(StylePanel::Describe(stylePanel_.Hot()), stylePanel_.ItemBounds(stylePanel_.Hot()), styleBounds_);
	else HideTip();
}

void MainWindow::ShowTip(const std::string& text, const Rect bounds)
{
	auto& command = tipCommands_[text];
	if (!command)
	{
		command = std::make_shared<ui::command>();
		command->text = ui::escape_mnemonic(text);
	}
	const auto origin = frame()->client_to_screen({contentBounds_.left + bounds.left, contentBounds_.top + bounds.top});
	tips_.hover(frame(), command, {origin.x, origin.y, origin.x + bounds.Width(), origin.y + bounds.Height()});
}

void MainWindow::HideTip()
{
	tips_.hover(frame(), nullptr, {});
}

bool MainWindow::can_exit()
{
	return OnClose() && shell::can_exit();
}

void MainWindow::final_exit()
{
	platform::set_frame_delay(std::chrono::milliseconds(0));
	shell::final_exit();
}

void MainWindow::on_window_destroy()
{
	shell::on_window_destroy();
	captured_ = false;
	captureTarget_ = CaptureTarget::none;
}

MainWindow::CaptureTarget MainWindow::Route(const core::pointi point) const
{
	if (captured_) return captureTarget_;
	const Point local{point.x - contentBounds_.left, point.y - contentBounds_.top};
	if (!Contains(Rect{0, 0, contentBounds_.width(), contentBounds_.height()}, local)) return CaptureTarget::none;
	if (picker_.IsOpen() && Contains(picker_.Bounds(), local)) return CaptureTarget::picker;
	const Rect palette{paletteBounds_.left, paletteBounds_.top, paletteBounds_.right, paletteBounds_.bottom};
	const Rect style{styleBounds_.left, styleBounds_.top, styleBounds_.right, styleBounds_.bottom};
	const Rect view{viewBounds_.left, viewBounds_.top, viewBounds_.right, viewBounds_.bottom};
	if (Contains(view, local)) return CaptureTarget::view;
	if (Contains(palette, local)) return CaptureTarget::palette;
	if (Contains(style, local)) return CaptureTarget::style;
	return CaptureTarget::none;
}

Point MainWindow::LocalPoint(const CaptureTarget target, const core::pointi point) const
{
	const Point local{point.x - contentBounds_.left, point.y - contentBounds_.top};
	switch (target)
	{
	case CaptureTarget::view: return {local.x - viewBounds_.left, local.y - viewBounds_.top};
	case CaptureTarget::palette: return {local.x - paletteBounds_.left, local.y - paletteBounds_.top};
	case CaptureTarget::style: return {local.x - styleBounds_.left, local.y - styleBounds_.top};
	case CaptureTarget::picker:
	case CaptureTarget::none: return local;
	}
	return local;
}

void MainWindow::OnMouseMove(const core::pointi loc)
{
	const auto route = Route(loc);
	const auto keys = platform::current_key_state();
	const bool alt = keys.alt;
	// Only the view chooses a pointer; a palette drag sets its own as it moves.
	if (route != CaptureTarget::view) cursor_ = platform::cursor::normal;
	// What the pointer has left loses its highlight.
	if (route != CaptureTarget::palette) palette_.OnMouseLeave();
	if (route != CaptureTarget::style) stylePanel_.OnMouseLeave();
	if (route == CaptureTarget::view)
	{
		if (View* view = ActiveView()) view->OnMouseMove(LocalPoint(route, loc), keys.shift, keys.control, alt);
	}
	else if (route == CaptureTarget::palette)
	{
		palette_.OnMouseMove(LocalPoint(route, loc));
	}
	else if (route == CaptureTarget::style)
	{
		stylePanel_.OnMouseMove(LocalPoint(route, loc));
	}
	else if (route == CaptureTarget::picker)
	{
		picker_.OnMouseMove(LocalPoint(route, loc));
	}
	UpdateTip();
}

void MainWindow::on_pointer_leave(const platform::pointer_event& e)
{
	shell::on_pointer_leave(e);
	palette_.OnMouseLeave();
	stylePanel_.OnMouseLeave();
	HideTip();
}

void MainWindow::OnLeftDown(const core::pointi loc, const platform::key_state keys)
{
	HideTip();
	const auto route = Route(loc);
	// A press anywhere but on the colour picker closes it, and does nothing else.
	if (picker_.IsOpen() && route != CaptureTarget::picker)
	{
		picker_.Close();
		return;
	}
	if (route == CaptureTarget::view)
	{
		if (View* view = ActiveView()) view->OnLeftDown(LocalPoint(route, loc), keys.shift, keys.control, keys.alt);
	}
	else if (route == CaptureTarget::palette)
	{
		palette_.OnLeftDown(LocalPoint(route, loc));
	}
	else if (route == CaptureTarget::style)
	{
		stylePanel_.OnLeftDown(LocalPoint(route, loc));
	}
	else if (route == CaptureTarget::picker)
	{
		picker_.OnLeftDown(LocalPoint(route, loc));
	}
}

void MainWindow::OnLeftUp(const core::pointi loc, const platform::key_state keys)
{
	const auto route = captured_ ? captureTarget_ : Route(loc);
	if (route == CaptureTarget::view)
	{
		if (View* view = ActiveView()) view->OnLeftUp(LocalPoint(route, loc), keys.shift, keys.control, keys.alt);
	}
	else if (route == CaptureTarget::palette)
	{
		palette_.OnLeftUp(LocalPoint(route, loc));
	}
	else if (route == CaptureTarget::style)
	{
		stylePanel_.OnLeftUp(LocalPoint(route, loc));
	}
	else if (route == CaptureTarget::picker)
	{
		picker_.OnLeftUp(LocalPoint(route, loc));
	}
}

void MainWindow::OnDoubleClick(const core::pointi loc, const platform::key_state keys)
{
	if (Route(loc) == CaptureTarget::view)
		if (View* view = ActiveView())
			view->OnDoubleClick(LocalPoint(CaptureTarget::view, loc), keys.shift, keys.control, keys.alt);
}

bool MainWindow::on_wheel(const platform::wheel_event& e)
{
	if (e.axis != platform::wheel_axis::vertical || Route(e.loc) != CaptureTarget::view) return false;
	View* view = ActiveView();
	if (!view) return false;
	view->OnMouseWheel(LocalPoint(CaptureTarget::view, e.loc), e.delta, e.keys.control, e.keys.shift);
	return true;
}

bool MainWindow::key(const char32_t key, const platform::key_state keys)
{
	// The colour picker open takes its keys first; any other key closes it.
	if (picker_.IsOpen())
	{
		if (picker_.OnKey(key)) return true;
		picker_.Close();
	}
	// Alt and system keys belong to Windows so close and system-menu commands survive.
	if (keys.alt || key == platform::keys::F10) return false;
	if (View* view = ActiveView()) return view->OnKeyDown(key, keys.shift);
	return false;
}

bool MainWindow::text_input(const std::string_view text)
{
	View* view = ActiveView();
	if (!view || !view->IsEditing()) return false;
	auto it = text.begin();
	while (it != text.end()) view->OnChar(static_cast<char32_t>(core::pop_utf8_char(it, text.end())));
	return true;
}

ui::focus_mode MainWindow::focus_mode() const
{
	if (const View* view = ActiveView()) return view->IsEditing() ? ui::focus_mode::text_edit : ui::focus_mode::view;
	return ui::focus_mode::none;
}

std::vector<ui::command_ptr> MainWindow::menu(const core::pointi screen)
{
	picker_.Close();
	HideTip();
	if (const auto client = ScreenToClient(frame(), screen))
	{
		const auto route = Route(*client);
		if (route != CaptureTarget::view) return {};
		if (View* view = ActiveView())
		{
			view->OnContextMenu(LocalPoint(route, *client));
			return BuildContextMenu();
		}
	}
	return {};
}
