// The hand-drawn style inspector.  It draws with the window's draw context;
// libdesktop delivers the containing window's input and owns its lifetime.

#pragma once

#include "style.h"
#include "ui.h"

#include <array>
#include <functional>
#include <optional>
#include <string>

class StylePanel
{
public:
	StylePanel() = default;

	void SetExtent(Size extent, double dpiScale);
	void SetStyle(const Style& style, bool hasSelection);
	// The height the panel's controls need at a display scale.
	int PreferredHeight(double dpiScale) const;

	// Draws the panel in its own coordinates.
	void Render(render::draw_context& dc);
	void OnMouseMove(Point point);
	void OnMouseLeave();
	void OnLeftDown(Point point);
	void OnLeftUp(Point point);

	// The controls, for their tooltips and an agent: how many, the one under the pointer or -1, where each is in the
	// panel's coordinates, what it does, and whether it is on, for one that toggles.
	static int ItemCount();
	int Hot() const { return hot_; }
	Rect ItemBounds(int item) const;
	static std::string Describe(int item);
	std::optional<bool> Checked(int item) const;

	std::function<void(const Style&)> onChange;
	// Asks for a colour, starting from initial, beside anchor in the panel's coordinates; apply hears the one
	// picked, if one is.
	std::function<void(Color initial, Rect anchor, std::function<void(Color)> apply)> onPickColour;
	std::function<void()> onInvalidate;
	std::function<void(bool)> onCapture;

private:
	enum class Item : int
	{
		FillColour,
		FillToggle,
		GradientToggle,
		GradientColour,
		Direction0,
		Direction1,
		LineColour,
		LineToggle,
		WidthDown,
		WidthUp,
		ArrowStart,
		ArrowEnd,
		TextColour,
		SizeDown,
		SizeUp,
		Count,
	};

	Rect& Bounds(Item item) { return bounds_[static_cast<std::size_t>(item)]; }
	const Rect& Bounds(Item item) const { return bounds_[static_cast<std::size_t>(item)]; }

	void Layout();
	int HitTest(Point point) const;
	void Activate(Item item);
	// Opens the colour picker for a swatch; set stores the colour picked in the style before it is published.
	void PickColour(Item item, Color initial, void (*set)(Style&, Color));
	void Publish();
	void Invalidate();

	Size extent_{};
	double dpiScale_ = 1.0;
	Style style_;
	bool hasSelection_ = false;
	int hot_ = -1;
	int pressed_ = -1;
	bool tracking_ = false;

	std::array<Rect, static_cast<std::size_t>(Item::Count)> bounds_{};
	std::array<Rect, 3> headers_{};
	Rect widthValue_{};
	Rect sizeValue_{};
	int contentHeight_ = 0;
};
