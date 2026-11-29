#include "tab_bar.h"

namespace
{

	constexpr int kBarHeight = 34;
	constexpr int kTabMaxWidth = 240;
	constexpr int kCornerRadius = 7;

	core::color32 ToColor32(const Color colour)
	{
		return core::rgb((colour >> 16) & 0xffu, (colour >> 8) & 0xffu, colour & 0xffu);
	}

} // namespace

ui::tab_styles DocumentTabStyles(const double dpiScale)
{
	ui::tab_styles styles;
	styles.look = ui::tab_look::page;
	styles.closable = true;
	styles.add_button = true;
	styles.takes_keyboard = false;
	styles.max_tab_width = kTabMaxWidth;
	styles.height = kBarHeight;
	styles.corner_radius = kCornerRadius;
	styles.font = ui::Font(dpiScale);
	styles.selected_font = ui::Font(dpiScale, true);
	styles.page = ToColor32(ui::kPanel);
	styles.accent = ToColor32(ui::kAccent);
	styles.text = ToColor32(ui::kText);
	styles.dim_text = ToColor32(ui::kTextDim);
	styles.hover = ToColor32(ui::kHover);
	return styles;
}

ui::tab_strip_ptr MakeDocumentTabs(const double dpiScale, std::function<void(int)> onSelect,
                                   std::function<void(int)> onClose, std::function<void()> onNewTab)
{
	ui::tab_events events;
	events.selected = std::move(onSelect);
	events.close = std::move(onClose);
	events.add = std::move(onNewTab);
	return ui::make_tab_strip({}, -1, std::move(events), DocumentTabStyles(dpiScale));
}
