// The hand-drawn shape palette.  It is an app-owned control model; the
// libdesktop UI frame supplies the containing window and input dispatch.

#pragma once

#include "ui.h"
#include "view.h"

#include <functional>
#include <string>

class ShapePalette
{
public:
	ShapePalette() = default;

	void SetExtent(Size extent, double dpiScale);
	void SetActive(Tool tool);
	// The least height the palette's tools fit in, at their smallest, in a sidebar width pixels wide.
	static int MinimumHeight(int width, double dpiScale);

	// Draws the palette in its own coordinates.
	void Render(render::draw_context& dc);
	void OnMouseMove(Point point);
	void OnMouseLeave();
	void OnLeftDown(Point point);
	void OnLeftUp(Point point);

	// The tools, for their tooltips and an agent: how many, the one under the pointer or -1, where each is in the
	// palette's coordinates, what it is called and whether it is the tool in use.
	static int Count();
	int Hot() const { return hot_; }
	Rect ItemBounds(int index) const { return CellBounds(index); }
	static std::string Describe(int index);
	bool IsActive(int index) const;

	std::function<void(Tool)> onSelect;
	// The point is local to the palette surface.
	std::function<void(ShapeKind, Point)> onDrop;
	std::function<void()> onInvalidate;
	std::function<void(bool)> onCapture;
	std::function<void()> onDragCursor;

private:
	Rect CellBounds(int index) const;
	int HitTest(Point point) const;
	int Columns() const;
	void Invalidate();

	Size extent_{};
	double dpiScale_ = 1.0;
	// A tool's square, in pixels: as large as the height lets every row be.
	int cell_ = 0;
	Tool active_;
	int hot_ = -1;
	int pressed_ = -1;
	bool dragging_ = false;
	Point dragStart_{};
	bool tracking_ = false;
};
