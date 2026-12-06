#include "test_framework.h"

#include "tab_bar.h"

#include "libdesktop/ui/test_support.h"

#include <memory>
#include <string>
#include <vector>

namespace
{

	// The window's document strip alone in a window as wide as it, worked by the
	// pointer as a frame works it.
	class TabStrip
	{
	public:
		TabStrip(const int width, const int count, const int active)
		{
			const auto onSelect = [this](const int index)
			{
				selected = index;
			};
			const auto onClose = [this](const int index)
			{
				closed = index;
			};
			const auto onNewTab = [this]
			{
				++added;
			};
			tabs_ = MakeDocumentTabs(1.0, onSelect, onClose, onNewTab);
			window_ = std::make_unique<ui::test::fake_window>(*tabs_, core::sizei{width, 34});
			tabs_->tabs(std::vector<std::string>(static_cast<std::size_t>(count), "Untitled"), active);
		}

		void Click(const int x, const int y) { window_->click({x, y}); }
		void MiddleClick(const int x, const int y) { window_->middle_click({x, y}); }

		int selected = -1;
		int closed = -1;
		int added = 0;

	private:
		ui::tab_strip_ptr tabs_;
		std::unique_ptr<ui::test::fake_window> window_;
	};

	constexpr int kNewTab = 34;

} // namespace

TEST(ManyTabsShareTheStripInsteadOfRunningOffItsEnd)
{
	TabStrip strip(800, 40, 0);

	strip.Click(755, 17);
	CHECK_EQ(strip.selected, 39);
	CHECK_EQ(strip.closed, -1);

	strip.Click(760 + kNewTab / 2, 17);
	CHECK_EQ(strip.added, 1);

	strip.Click(19 * 5 + 17, 17);
	CHECK_EQ(strip.selected, 5);
	CHECK_EQ(strip.closed, -1);
}

TEST(TabsWithRoomKeepTheirCloseButtons)
{
	TabStrip strip(800, 3, 0);

	strip.Click(463, 17);
	CHECK_EQ(strip.closed, 1);

	strip.Click(300, 17);
	CHECK_EQ(strip.selected, 1);

	strip.Click(3 * 240 + kNewTab / 2, 17);
	CHECK_EQ(strip.added, 1);

	strip.MiddleClick(100, 17);
	CHECK_EQ(strip.closed, 0);
}
