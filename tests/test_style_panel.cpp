#include "test_framework.h"

#include "colour_picker.h"
#include "libdesktop/ui/test_support.h"
#include "shape_palette.h"
#include "style_panel.h"

#include <string>

namespace
{

	class Panel
	{
	public:
		Panel()
		{
			panel_.SetExtent({236, 600}, 1.0);
			panel_.onChange = [this](const Style&)
			{
				++changes;
			};
		}

		void Down(const Point point) { panel_.OnLeftDown(point); }
		void Up(const Point point) { panel_.OnLeftUp(point); }

		bool FindButton(Point& found)
		{
			for (int y = 0; y < 600; y += 2)
			{
				const int before = changes;
				Down({142, y});
				Up({142, y});
				if (changes != before)
				{
					found = {142, y};
					return true;
				}
			}
			return false;
		}

		int changes = 0;

	private:
		StylePanel panel_;
	};

} // namespace

TEST(AStyleButtonActsOnlyOnAClickThatStartedOnIt)
{
	Panel panel;

	Point button{};
	CHECK(panel.FindButton(button));
	panel.changes = 0;

	panel.Up(button);
	CHECK_EQ(panel.changes, 0);

	panel.Down(button);
	panel.Up({button.x, 0});
	CHECK_EQ(panel.changes, 0);

	panel.Down(button);
	panel.Up(button);
	CHECK_EQ(panel.changes, 1);
}

TEST(TheStylePanelOffersDownAndRightGradientsAndNoRemovedControls)
{
	StylePanel panel;
	panel.SetExtent({236, 600}, 1.0);
	Style published;
	int changes = 0;
	panel.onChange = [&](const Style& style)
	{
		published = style;
		++changes;
	};

	ui::test::fake_draw_context dc({0, 0, 236, 600});
	panel.Render(dc);

	const std::string down = "\xE2\x86\x93";
	const std::string right = "\xE2\x86\x92";
	const ui::test::fake_draw_context::text_draw* rightChip = nullptr;
	for (const auto& drawn : dc.texts)
	{
		if (drawn.text == right) rightChip = &drawn;
		CHECK(drawn.text != "Round");
		CHECK(drawn.text != "B");
		CHECK(drawn.text != "I");
		CHECK(drawn.text != "\xE2\x86\x98");
		CHECK(drawn.text != "\xE2\x86\x97");
	}
	CHECK(dc.drawn_text().find(down) != std::string::npos);
	CHECK(rightChip != nullptr);
	if (!rightChip) return;

	const Point centre{(rightChip->clip.left + rightChip->clip.right) / 2,
	                   (rightChip->clip.top + rightChip->clip.bottom) / 2};
	panel.OnLeftDown(centre);
	panel.OnLeftUp(centre);
	CHECK_EQ(changes, 1);
	CHECK(published.gradient);
	CHECK(published.gradientDirection == GradientDirection::Right);
}

TEST(AColourSwatchAsksForAColourBesideItAndPublishesOnlyTheOnePicked)
{
	StylePanel panel;
	panel.SetExtent({236, 600}, 1.0);
	int changes = 0;
	Style published;
	panel.onChange = [&](const Style& style)
	{
		published = style;
		++changes;
	};
	Rect anchor{};
	std::function<void(Color)> apply;
	panel.onPickColour = [&](Color, const Rect at, std::function<void(Color)> picked)
	{
		anchor = at;
		apply = std::move(picked);
	};

	// The fill's swatch is the panel's first control.
	const Rect swatch = panel.ItemBounds(0);
	const Point centre{(swatch.left + swatch.right) / 2, (swatch.top + swatch.bottom) / 2};
	panel.OnLeftDown(centre);
	panel.OnLeftUp(centre);
	CHECK(anchor == swatch);
	CHECK_EQ(changes, 0);
	CHECK(static_cast<bool>(apply));
	if (!apply) return;

	apply(RGB(0x1B, 0x7A, 0xD1));
	CHECK_EQ(changes, 1);
	CHECK_EQ(published.fill, RGB(0x1B, 0x7A, 0xD1));
	CHECK(published.hasFill);
}

TEST(TheColourPickerOpensBesideItsAnchorAndPicksByClickOrKeys)
{
	ColourPicker picker;
	int picks = 0;
	Color picked = 0;
	const auto pick = [&](const Color colour)
	{
		picked = colour;
		++picks;
	};
	const auto colours = ColourPicker::Colours();
	const Rect area{0, 0, 800, 600};

	// Too near the right edge for the grid's right, so it opens to the swatch's left, inside the area.
	const Rect swatch{700, 560, 734, 584};
	picker.Open(swatch, area, colours[3], 1.0, pick);
	const Rect bounds = picker.Bounds();
	CHECK(picker.IsOpen());
	CHECK(bounds.left >= area.left && bounds.right <= area.right && bounds.top >= area.top &&
	      bounds.bottom <= area.bottom);
	CHECK(bounds.right <= swatch.left);
	CHECK_EQ(picker.Hot(), 3);

	CHECK(picker.OnKey(platform::keys::ESCAPE));
	CHECK(!picker.IsOpen());
	CHECK_EQ(picks, 0);

	picker.Open(swatch, area, colours[3], 1.0, pick);
	const Rect cell = picker.CellBounds(12);
	const Point centre{(cell.left + cell.right) / 2, (cell.top + cell.bottom) / 2};
	picker.OnLeftDown(centre);
	picker.OnLeftUp(centre);
	CHECK(!picker.IsOpen());
	CHECK_EQ(picks, 1);
	CHECK_EQ(picked, colours[12]);

	// From the current colour, one along and one row down.
	picker.Open(swatch, area, colours[3], 1.0, pick);
	CHECK(picker.OnKey(platform::keys::RIGHT));
	CHECK(picker.OnKey(platform::keys::DOWN));
	CHECK(picker.OnKey(platform::keys::RETURN));
	CHECK_EQ(picks, 2);
	CHECK_EQ(picked, colours[14]);
}

TEST(AShortPaletteShrinksItsCellsToShowEveryTool)
{
	// The sidebar at 125%, as short as the palette may be: every tool still in it.
	const int height = ShapePalette::MinimumHeight(295, 1.25);
	ShapePalette palette;
	palette.SetExtent({295, height}, 1.25);
	CHECK(palette.ItemBounds(ShapePalette::Count() - 1).bottom <= height);

	palette.SetExtent({295, 1000}, 1.25);
	CHECK_EQ(palette.ItemBounds(0).right - palette.ItemBounds(0).left, 55);
}