#include "shape_palette.h"

#include "shapes.h"

#include "libdesktop/core/strings.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace
{

	constexpr int kHeaderHeight = 24;
	constexpr int kCell = 44;
	// A short sidebar gives the tools smaller cells, more to a row, down to this.
	constexpr int kMinCell = 28;
	constexpr int kPadding = 8;
	constexpr int kDragThreshold = 5;

	struct Entry
	{
		Tool tool;
		const wchar_t* label;
	};

	std::array<Entry, kShapeKindCount + 2> BuildEntries()
	{
		std::array<Entry, kShapeKindCount + 2> entries{};
		entries[0] = {Tool{Tool::Kind::Select, ShapeKind::Rectangle}, L"Select"};
		entries[1] = {Tool{Tool::Kind::Text, ShapeKind::Rectangle}, L"Text"};
		for (int i = 0; i < kShapeKindCount; ++i)
		{
			const auto kind = static_cast<ShapeKind>(i);
			entries[static_cast<std::size_t>(i) + 2] = {Tool{Tool::Kind::Shape, kind}, ShapeKindLabel(kind)};
		}
		return entries;
	}

	const std::array<Entry, kShapeKindCount + 2>& Entries()
	{
		static const auto entries = BuildEntries();
		return entries;
	}

	constexpr int kEntryCount = kShapeKindCount + 2;

	bool Contains(const Rect& rect, const Point point)
	{
		return point.x >= rect.left && point.x < rect.right && point.y >= rect.top && point.y < rect.bottom;
	}

	int RowsOf(const int width, const int cell, const double dpiScale)
	{
		const int columns = (std::max)(1, (width - ui::Scale(dpiScale, kPadding) * 2) / (std::max)(1, cell));
		return (kEntryCount + columns - 1) / columns;
	}

	// The largest cell, from kCell down to kMinCell, whose rows all fit the palette's height.
	int FitCell(const Size extent, const double dpiScale)
	{
		const int height = extent.cy - ui::Scale(dpiScale, kPadding) * 2 - ui::Scale(dpiScale, kHeaderHeight);
		const int smallest = ui::Scale(dpiScale, kMinCell);
		for (int cell = ui::Scale(dpiScale, kCell); cell > smallest; --cell)
			if (RowsOf(extent.cx, cell, dpiScale) * cell <= height) return cell;
		return smallest;
	}

	void DrawPointer(render::draw_context& dc, const RectF& box, const Color colour)
	{
		const float w = box.Width();
		const float h = box.Height();
		const Vec2 points[] = {{box.left + w * 0.28f, box.top + h * 0.12f}, {box.left + w * 0.28f, box.top + h * 0.86f},
		                       {box.left + w * 0.46f, box.top + h * 0.66f}, {box.left + w * 0.58f, box.top + h * 0.92f},
		                       {box.left + w * 0.70f, box.top + h * 0.84f}, {box.left + w * 0.58f, box.top + h * 0.60f},
		                       {box.left + w * 0.78f, box.top + h * 0.56f}};

		dc.draw_polygon(ui::Points(points), {.fill = ui::ToCoreColor(colour), .border = {}});
	}

} // namespace

void ShapePalette::SetExtent(const Size extent, const double dpiScale)
{
	extent_ = extent;
	dpiScale_ = dpiScale;
	cell_ = FitCell(extent, dpiScale);
}

int ShapePalette::MinimumHeight(const int width, const double dpiScale)
{
	const int cell = ui::Scale(dpiScale, kMinCell);
	return ui::Scale(dpiScale, kPadding) * 2 + ui::Scale(dpiScale, kHeaderHeight) +
	       RowsOf(width, cell, dpiScale) * cell;
}

int ShapePalette::Count()
{
	return kEntryCount;
}

std::string ShapePalette::Describe(const int index)
{
	if (index < 0 || index >= kEntryCount) return {};
	return core::utf16_to_utf8(Entries()[static_cast<std::size_t>(index)].label);
}

bool ShapePalette::IsActive(const int index) const
{
	return index >= 0 && index < kEntryCount && Entries()[static_cast<std::size_t>(index)].tool == active_;
}

void ShapePalette::Invalidate()
{
	if (onInvalidate) onInvalidate();
}

void ShapePalette::SetActive(const Tool tool)
{
	if (active_ == tool) return;
	active_ = tool;
	Invalidate();
}

int ShapePalette::Columns() const
{
	const int usable = extent_.cx - ui::Scale(dpiScale_, kPadding) * 2;
	return (std::max)(1, usable / (std::max)(1, cell_));
}

Rect ShapePalette::CellBounds(const int index) const
{
	const int padding = ui::Scale(dpiScale_, kPadding);
	const int columns = Columns();

	const int x = padding + (index % columns) * cell_;
	const int y = padding + ui::Scale(dpiScale_, kHeaderHeight) + (index / columns) * cell_;
	return Rect{x, y, x + cell_, y + cell_};
}

int ShapePalette::HitTest(const Point point) const
{
	for (int i = 0; i < kEntryCount; ++i)
		if (Contains(CellBounds(i), point)) return i;
	return -1;
}

void ShapePalette::Render(render::draw_context& dc)
{
	dc.draw_rect({0, 0, extent_.cx, extent_.cy}, ui::ToCoreColor(ui::kChrome));

	const int padding = ui::Scale(dpiScale_, kPadding);
	Rect header{padding, padding / 2, extent_.cx - padding, padding / 2 + ui::Scale(dpiScale_, kHeaderHeight)};
	ui::Text(dc, header, L"Shapes", ui::kTextDim, ui::TextAlign::left, ui::Font(dpiScale_, true));

	// The cell's insets and corners keep their proportions as a short sidebar shrinks the cells.
	const float unit = static_cast<float>(cell_) / static_cast<float>(kCell);
	const float radius = 6.0f * unit;

	for (int i = 0; i < kEntryCount; ++i)
	{
		const Rect cell = CellBounds(i);
		if (cell.top > extent_.cy) break;

		const Entry& entry = Entries()[static_cast<std::size_t>(i)];
		const bool active = entry.tool == active_;
		const RectF bounds = RectF::FromRect(cell).Inflated(-3.0f * unit);

		if (active) ui::FillRoundRect(dc, bounds, radius, ui::kAccentSoft);
		else if (i == hot_) ui::FillRoundRect(dc, bounds, radius, ui::kHover);

		if (active) ui::FrameRoundRect(dc, bounds.Inflated(-0.5f), radius, ui::kAccent, 1.4f);

		const RectF box = bounds.Inflated(-9.0f * unit);
		const Color ink = active ? ui::kAccent : ui::kText;

		if (entry.tool.kind == Tool::Kind::Select)
		{
			DrawPointer(dc, box, ink);
			continue;
		}

		if (entry.tool.kind == Tool::Kind::Text)
		{
			// A letter as tall as the other tools' drawings, its capitals about seven tenths of a point size.
			const int points = (std::max)(6, static_cast<int>(std::lround(box.Height() / dpiScale_ * 0.7)));
			ui::Text(dc, box.ToRect(), L"A", ink, ui::TextAlign::center, ui::Font(dpiScale_, true, points));
			continue;
		}

		Path path;
		BuildShapePath(entry.tool.shape, box, path);
		render::polygon_style preview;
		if (!IsLinear(entry.tool.shape))
			preview.fill = ui::ToCoreColor(active ? Rgb(0xD5, 0xE6, 0xF8) : Rgb(0xE9, 0xEC, 0xF2));
		preview.border = ui::ToCoreColor(ink);
		preview.border_width = ui::ScaleF(dpiScale_, 1.4f);
		ui::DrawPath(dc, path, preview);

		if (entry.tool.shape == ShapeKind::Arrow)
		{
			Path head;
			BuildArrowHead({box.right, box.top}, {box.left, box.bottom}, 9.0f * unit, head);
			ui::DrawPath(dc, head, {.fill = ui::ToCoreColor(ink), .border = {}});
		}
	}

	ui::Line(dc, {static_cast<float>(extent_.cx) - 0.5f, 0.0f},
	         {static_cast<float>(extent_.cx) - 0.5f, static_cast<float>(extent_.cy)}, ui::kBorder, 1.0f);
}

void ShapePalette::OnMouseMove(const Point point)
{
	if (pressed_ >= 0 && !dragging_)
	{
		const int threshold = ui::Scale(dpiScale_, kDragThreshold);
		if (std::abs(point.x - dragStart_.x) > threshold || std::abs(point.y - dragStart_.y) > threshold)
		{
			dragging_ = Entries()[static_cast<std::size_t>(pressed_)].tool.kind == Tool::Kind::Shape;
		}
	}

	if (dragging_)
	{
		if (onDragCursor) onDragCursor();
		return;
	}

	const int hot = HitTest(point);
	if (hot != hot_)
	{
		hot_ = hot;
		Invalidate();
	}
}

void ShapePalette::OnMouseLeave()
{
	tracking_ = false;
	if (hot_ == -1) return;
	hot_ = -1;
	Invalidate();
}

void ShapePalette::OnLeftDown(const Point point)
{
	pressed_ = HitTest(point);
	dragStart_ = point;
	dragging_ = false;
	if (pressed_ >= 0 && onCapture) onCapture(true);
}

void ShapePalette::OnLeftUp(const Point point)
{
	const int pressed = pressed_;
	const bool dragged = dragging_;
	pressed_ = -1;
	dragging_ = false;

	if (onCapture) onCapture(false);
	if (pressed < 0) return;

	const Entry& entry = Entries()[static_cast<std::size_t>(pressed)];
	if (dragged)
	{
		if (onDrop) onDrop(entry.tool.shape, point);
		return;
	}

	const Rect cell = CellBounds(pressed);
	if (Contains(cell, point) && onSelect) onSelect(entry.tool);
}
