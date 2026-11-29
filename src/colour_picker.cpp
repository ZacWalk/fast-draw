#include "colour_picker.h"

#include "libdesktop/ui.h"

#include <algorithm>
#include <format>
#include <iterator>

namespace
{

	constexpr int kColumns = 10;
	constexpr int kCell = 22;
	constexpr int kGap = 4;
	constexpr int kPadding = 10;
	constexpr int kHeader = 22;
	// Between the grid and what it opened beside.
	constexpr int kOffset = 6;

	// clang-format off
	constexpr Color kColours[] = {
		RGB(0x00, 0x00, 0x00), RGB(0x1F, 0x1F, 0x24), RGB(0x3B, 0x3B, 0x42), RGB(0x5C, 0x5C, 0x68), RGB(0x80, 0x80, 0x8C),
		RGB(0xA6, 0xA7, 0xB2), RGB(0xC8, 0xC9, 0xD1), RGB(0xE3, 0xE4, 0xE9), RGB(0xF4, 0xF4, 0xF7), RGB(0xFF, 0xFF, 0xFF),
		RGB(0xB3, 0x1E, 0x24), RGB(0xC2, 0x4E, 0x1B), RGB(0xB5, 0x7E, 0x0B), RGB(0x6E, 0x8B, 0x12), RGB(0x1E, 0x7A, 0x46),
		RGB(0x11, 0x7A, 0x77), RGB(0x11, 0x5E, 0xA6), RGB(0x2B, 0x40, 0xA8), RGB(0x5B, 0x2C, 0xA0), RGB(0x9B, 0x1E, 0x6E),
		RGB(0xD9, 0x3B, 0x3B), RGB(0xE8, 0x70, 0x2A), RGB(0xE0, 0xA3, 0x0C), RGB(0x8F, 0xB0, 0x1E), RGB(0x2E, 0x9E, 0x5B),
		RGB(0x18, 0x9E, 0x99), RGB(0x1B, 0x7A, 0xD1), RGB(0x3A, 0x55, 0xD6), RGB(0x76, 0x3D, 0xCC), RGB(0xC4, 0x2E, 0x8E),
		RGB(0xEE, 0x6C, 0x6C), RGB(0xF3, 0x96, 0x5C), RGB(0xEE, 0xC0, 0x4C), RGB(0xB2, 0xCC, 0x56), RGB(0x63, 0xC1, 0x8B),
		RGB(0x51, 0xC2, 0xBE), RGB(0x55, 0xA3, 0xE4), RGB(0x71, 0x86, 0xE7), RGB(0x9F, 0x74, 0xE0), RGB(0xDC, 0x6A, 0xB4),
		RGB(0xF6, 0xA8, 0xA8), RGB(0xF9, 0xC4, 0x9C), RGB(0xF6, 0xDD, 0x92), RGB(0xD3, 0xE2, 0x99), RGB(0x9D, 0xDA, 0xB8),
		RGB(0x94, 0xDB, 0xD8), RGB(0x97, 0xC7, 0xF0), RGB(0xA9, 0xB7, 0xF1), RGB(0xC6, 0xAB, 0xEC), RGB(0xEC, 0xA5, 0xD3),
		RGB(0xFB, 0xDC, 0xDC), RGB(0xFD, 0xE8, 0xD6), RGB(0xFC, 0xF1, 0xD2), RGB(0xEC, 0xF2, 0xD4), RGB(0xD5, 0xEE, 0xE1),
		RGB(0xD1, 0xEF, 0xEE), RGB(0xD3, 0xE7, 0xF9), RGB(0xDC, 0xE3, 0xFA), RGB(0xE8, 0xDD, 0xF7), RGB(0xF8, 0xDC, 0xEE),
	};
	// clang-format on

	constexpr int kCount = static_cast<int>(std::size(kColours));

	bool Contains(const Rect& rect, const Point point)
	{
		return point.x >= rect.left && point.x < rect.right && point.y >= rect.top && point.y < rect.bottom;
	}

} // namespace

std::span<const Color> ColourPicker::Colours()
{
	return kColours;
}

std::string ColourPicker::HexName(const Color colour)
{
	return std::format("#{:06X}", colour & 0xFFFFFFu);
}

Size ColourPicker::Extent() const
{
	const int cell = ui::Scale(dpiScale_, kCell);
	const int gap = ui::Scale(dpiScale_, kGap);
	const int padding = ui::Scale(dpiScale_, kPadding);
	const int rows = (kCount + kColumns - 1) / kColumns;
	return {padding * 2 + kColumns * cell + (kColumns - 1) * gap,
	        padding * 2 + ui::Scale(dpiScale_, kHeader) + rows * cell + (rows - 1) * gap};
}

Rect ColourPicker::CellBounds(const int index) const
{
	const int cell = ui::Scale(dpiScale_, kCell);
	const int gap = ui::Scale(dpiScale_, kGap);
	const int padding = ui::Scale(dpiScale_, kPadding);
	const int x = bounds_.left + padding + (index % kColumns) * (cell + gap);
	const int y = bounds_.top + padding + ui::Scale(dpiScale_, kHeader) + (index / kColumns) * (cell + gap);
	return {x, y, x + cell, y + cell};
}

void ColourPicker::Open(const Rect anchor, const Rect area, const Color initial, const double dpiScale,
                        std::function<void(Color)> onPick)
{
	dpiScale_ = dpiScale;
	initial_ = initial;
	onPick_ = std::move(onPick);
	open_ = true;
	pressed_ = -1;
	const auto found = std::ranges::find(kColours, initial);
	hot_ = found == std::end(kColours) ? -1 : static_cast<int>(found - std::begin(kColours));

	// To the anchor's right, level with its top, or to its left where the area has no room; then moved back
	// inside the area where it would leave it.
	const Size size = Extent();
	const int offset = ui::Scale(dpiScale_, kOffset);
	int left = anchor.right + offset;
	if (left + size.cx > area.right) left = anchor.left - offset - size.cx;
	left = std::clamp(left, area.left, (std::max)(area.left, area.right - size.cx));
	const int top = std::clamp(anchor.top, area.top, (std::max)(area.top, area.bottom - size.cy));
	bounds_ = Rect(Point(left, top), size);
	Invalidate();
}

void ColourPicker::Close()
{
	if (!open_) return;
	open_ = false;
	onPick_ = {};
	hot_ = -1;
	pressed_ = -1;
	Invalidate();
}

void ColourPicker::Render(render::draw_context& dc) const
{
	if (!open_) return;

	const RectF box = RectF::FromRect(bounds_);
	const float radius = ui::ScaleF(dpiScale_, 6.0f);
	const float lift = ui::ScaleF(dpiScale_, 2.0f);
	ui::FillRoundRect(dc, {box.left, box.top + lift, box.right, box.bottom + lift}, radius, Rgb(0, 0, 0), 48);
	ui::FillRoundRect(dc, box, radius, ui::kPanel);
	ui::FrameRoundRect(dc, box.Inflated(-0.5f), radius, ui::kBorderStrong, 1.0f);

	// The colour under the pointer by name, as the palette names its shapes.
	const int padding = ui::Scale(dpiScale_, kPadding);
	const Rect header{bounds_.left + padding, bounds_.top + padding / 2, bounds_.right - padding,
	                  bounds_.top + padding / 2 + ui::Scale(dpiScale_, kHeader)};
	const std::string name = hot_ >= 0 ? HexName(kColours[hot_]) : std::string("Colours");
	ui::Text(dc, header, std::wstring(name.begin(), name.end()), hot_ >= 0 ? ui::kText : ui::kTextDim,
	         ui::TextAlign::left, ui::Font(dpiScale_, true));

	const float cellRadius = ui::ScaleF(dpiScale_, 3.0f);
	for (int i = 0; i < kCount; ++i)
	{
		const RectF cell = RectF::FromRect(CellBounds(i));
		ui::Swatch(dc, cell, kColours[i], false, i == hot_, cellRadius);
		if (kColours[i] == initial_)
		{
			const float ring = ui::ScaleF(dpiScale_, 2.5f);
			ui::FrameRoundRect(dc, cell.Inflated(ring), cellRadius + ring, ui::kAccent, ui::ScaleF(dpiScale_, 1.5f));
		}
	}
}

int ColourPicker::HitTest(const Point point) const
{
	for (int i = 0; i < kCount; ++i)
		if (Contains(CellBounds(i), point)) return i;
	return -1;
}

void ColourPicker::SetHot(const int index)
{
	if (index == hot_) return;
	hot_ = index;
	Invalidate();
}

void ColourPicker::OnMouseMove(const Point point)
{
	SetHot(HitTest(point));
}

void ColourPicker::OnLeftDown(const Point point)
{
	pressed_ = HitTest(point);
}

void ColourPicker::OnLeftUp(const Point point)
{
	const int pressed = pressed_;
	pressed_ = -1;
	const int index = HitTest(point);
	if (index >= 0 && index == pressed) Pick(index);
}

bool ColourPicker::OnKey(const char32_t key)
{
	if (!open_) return false;
	if (key == platform::keys::ESCAPE)
	{
		Close();
		return true;
	}
	if (key == platform::keys::RETURN || key == platform::keys::SPACE)
	{
		if (hot_ >= 0) Pick(hot_);
		return true;
	}

	int step = 0;
	if (key == platform::keys::LEFT) step = -1;
	else if (key == platform::keys::RIGHT) step = 1;
	else if (key == platform::keys::UP) step = -kColumns;
	else if (key == platform::keys::DOWN) step = kColumns;
	if (step == 0) return false;

	if (hot_ < 0) SetHot(0);
	else if (hot_ + step >= 0 && hot_ + step < kCount) SetHot(hot_ + step);
	return true;
}

void ColourPicker::Pick(const int index)
{
	if (!open_ || index < 0 || index >= kCount) return;
	// Closed first, so what hears the colour may open the grid again.
	const auto pick = std::move(onPick_);
	Close();
	if (pick) pick(kColours[index]);
}

void ColourPicker::Invalidate() const
{
	if (onInvalidate) onInvalidate();
}
