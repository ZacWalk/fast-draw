// The colours a fill, a line, text or the paper can take: a grid of swatches the
// window draws over its content beside what asked for one. A click or Enter
// picks one; Escape or a press anywhere else closes it with nothing picked.

#pragma once

#include "ui.h"

#include <functional>
#include <span>
#include <string>

class ColourPicker
{
public:
	// The colours offered, row by row: greys, then each hue from deep to pale.
	static std::span<const Color> Colours();
	// "#RRGGBB".
	static std::string HexName(Color colour);

	// Opens beside anchor and within area, both in the coordinates its owner draws
	// it in, with initial marked; onPick hears the colour picked, if one is.
	void Open(Rect anchor, Rect area, Color initial, double dpiScale, std::function<void(Color)> onPick);
	void Close();
	bool IsOpen() const { return open_; }
	Rect Bounds() const { return bounds_; }
	Rect CellBounds(int index) const;
	// The cell under the pointer or the keys, or -1.
	int Hot() const { return hot_; }

	void Render(render::draw_context& dc) const;
	void OnMouseMove(Point point);
	void OnLeftDown(Point point);
	void OnLeftUp(Point point);
	// The arrows move between the colours, Enter or Space picks one and Escape
	// closes the grid: true for a key it used.
	bool OnKey(platform::key key);
	// Picks the colour at index, as a click on it does.
	void Pick(int index);

	std::function<void()> onInvalidate;

private:
	Size Extent() const;
	int HitTest(Point point) const;
	void SetHot(int index);
	void Invalidate() const;

	bool open_ = false;
	Rect bounds_{};
	double dpiScale_ = 1.0;
	Color initial_ = 0;
	int hot_ = -1;
	int pressed_ = -1;
	std::function<void(Color)> onPick_;
};
