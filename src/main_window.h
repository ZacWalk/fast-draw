// The application window: a ui::shell whose content, below the menu bar, is the
// tab strip, the sidebar and the active document. libdesktop provides the native
// frame, input, drawn menus, dialogs, DPI, placement and presentation; the
// document model and the views stay app-owned in src/ and draw with the
// window's draw context.

#pragma once

#include "colour_picker.h"
#include "libdesktop/ui.h"
#include "libdesktop/ui/app_bars.h"
#include "libdesktop/ui/elements.h"
#include "libdesktop/ui/menu_bar.h"
#include "libdesktop/ui/shell.h"
#include "shape_palette.h"
#include "style_panel.h"
#include "tab_bar.h"
#include "view.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

class MainWindow final : public ui::shell
{
public:
	explicit MainWindow(std::vector<core::file_path> startupPaths = {});
	~MainWindow() override;

	MainWindow(const MainWindow&) = delete;
	MainWindow& operator=(const MainWindow&) = delete;

	View* ActiveView() const;
	View* NewDocument();

	// ui::shell: the menus, the content below them, the documents opened once
	// the window is made, and the keys its accelerators leave.
	std::vector<ui::command_ptr> make_menus() override;
	ui::element_ptr make_content() override;
	bool start(std::string_view command_line) override;
	bool key(char32_t key, platform::key_state keys) override;

	// The agent mode (libdesktop's docs/agent.md): a tool that opens a drawing by
	// its path, as no session can answer File > Open's picker, what each command
	// needs of the session, the sidebar's tools and controls and the colour
	// picker's swatches by name, and the drawing the window shows.
	bool parse_command_line(std::string_view command_line) override;
	std::vector<ui::agent_command> agent_commands() override;
	void agent_targets(ui::agent_walk& walk) override;
	std::string agent_view(core::json::writer& json, size_t listed) override;

	// ui::app lifecycle and text routing.
	bool text_input(std::string_view text) override;
	ui::focus_mode focus_mode() const override;
	void frame_tick() override;
	bool can_exit() override;
	void final_exit() override;

	// ui::frame_host input that the content's controller does not receive.
	void on_window_destroy() override;
	void on_pointer_leave(const platform::pointer_event& /*e*/) override;
	bool on_wheel(const platform::wheel_event& /*e*/) override;
	std::vector<ui::command_ptr> menu(core::pointi loc) override;

private:
	enum class CaptureTarget
	{
		none,
		view,
		palette,
		style,
		picker
	};

	// The element below the menu bar, and the controller that hands its pointer
	// input to whichever part lies under it. The tab strip is a control the
	// element holds, which its frame gives the pointer over it.
	class Content;
	class Pointer;

	void Invalidate(core::recti part = {});
	void LayoutContent(render::measure_context& mc, core::recti bounds);
	void LayoutParts();
	void PaintContent(render::draw_context& dc, core::recti area);
	void ConfigureControls();
	// Brings a menu command's enabled and checked state up to date, as it is shown, run or read: id is its ID_.
	void UpdateCommand(ui::command& command, int id) const;
	void RefreshChrome();
	void ActivateTab(int index);
	void CloseTab(int index);
	void StepTab(int delta);
	void OpenDocument();
	// Opens a drawing in a new tab, which it makes active; one that cannot be
	// read leaves no tab of its own, and report says why.
	bool OpenPath(const core::file_path& file, const Document::ErrorHandler& report);
	void AddAgentTools();
	void OnCommand(int id);
	bool OnClose();
	void ShowContextMenu(Point point);
	std::vector<ui::command_ptr> BuildContextMenu() const;
	// Opens the colour picker beside anchor, in the content's coordinates; apply hears the colour picked.
	void PickColour(Color initial, Rect anchor, std::function<void(Color)> apply);
	// The tooltip for what the pointer is over in the sidebar or the colour picker, in the content's coordinates.
	void UpdateTip();
	void ShowTip(const std::string& text, Rect bounds);
	void HideTip();
	void ReportDocumentError(std::wstring_view action, const std::filesystem::path& path,
	                         std::string_view detail) const;
	void SetCursor(platform::cursor cursor);
	void Capture(CaptureTarget target, bool capture);
	CaptureTarget Route(core::pointi point) const;
	Point LocalPoint(CaptureTarget target, core::pointi point) const;

	void OnMouseMove(core::pointi loc);
	void OnLeftDown(core::pointi loc, platform::key_state keys);
	void OnLeftUp(core::pointi loc, platform::key_state keys);
	void OnDoubleClick(core::pointi loc, platform::key_state keys);

	std::vector<core::file_path> startupPaths_;
	std::vector<std::unique_ptr<View>> views_;
	// The menus' commands by their ids: the ID_ of resource.h that OnCommand and the view know each by.
	std::unordered_map<std::string, int> commandNumbers_;
	int activeIndex_ = -1;
	bool sidebarVisible_ = true;
	bool captured_ = false;
	double dpiScale_ = 1.0;
	platform::cursor cursor_ = platform::cursor::normal;

	// The content in the window's client area, and its parts within it.
	core::recti contentBounds_{};
	core::recti tabBounds_{};
	core::recti paletteBounds_{};
	core::recti styleBounds_{};
	core::recti viewBounds_{};

	ui::tab_strip_ptr tabs_;
	ShapePalette palette_;
	StylePanel stylePanel_;
	ColourPicker picker_;
	CaptureTarget captureTarget_ = CaptureTarget::none;
	// The bubble the pointer resting on a tool, a control or a swatch shows, and the command each shows, by its text.
	ui::command_tooltips tips_;
	std::unordered_map<std::string, ui::command_ptr> tipCommands_;
};

// Document actions are kept as small app-level policies around platform dialogs.
bool SaveDocument(View& view, bool forceSaveAs, const ui::frame_ptr& frame);
bool PromptToSave(View& view, const ui::frame_ptr& frame);
