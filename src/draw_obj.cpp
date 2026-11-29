#include "draw_obj.h"

#include "ui.h"
#include "utf8.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace
{

	// Text is inset from the shape outline by this many document units.
	constexpr long kLabelInset = 6;

	void RectToJson(const Rect& rect, JsonWriter& out)
	{
		out.StartObject();
		out.Key("left");
		out.Int(rect.left);
		out.Key("top");
		out.Int(rect.top);
		out.Key("right");
		out.Int(rect.right);
		out.Key("bottom");
		out.Int(rect.bottom);
		out.EndObject();
	}

	// A document is untrusted input; keep coordinates far away from the range where
	// inflating a rectangle would overflow.
	constexpr int kCoordinateLimit = 1'000'000;

	int CoordinateFromJson(const JsonValue& rect, const char* name)
	{
		return (std::clamp)(JsonInt(rect, name, 0), -kCoordinateLimit, kCoordinateLimit);
	}

	Rect RectFromJson(const JsonValue& json)
	{
		return Rect(CoordinateFromJson(json, "left"), CoordinateFromJson(json, "top"),
		            CoordinateFromJson(json, "right"), CoordinateFromJson(json, "bottom"));
	}

	// Arrow heads scale with the line so they stay in proportion.
	long ArrowSize(const Style& style)
	{
		return 8 + style.lineWidth * 3;
	}

	// The transform used for geometry expressed in document units.
	constexpr Transform kDocTransform{1.0f, 0.0f, 0.0f};

	// A gradient runs across the object's bounds, from its fill colour at the top
	// or left edge to its end colour at the bottom or right.
	render::paint FillPaint(const Style& style, const RectF& bounds)
	{
		const core::color from = ui::ToCoreColor(style.fill);
		if (!style.gradient) return render::paint(from);

		const core::pointd start{bounds.left, bounds.top};
		const core::pointd end = style.gradientDirection == GradientDirection::Right
		                             ? core::pointd{bounds.right, bounds.top}
		                             : core::pointd{bounds.left, bounds.bottom};
		return render::paint::linear(start, from, end, ui::ToCoreColor(style.fillEnd));
	}

} // namespace

void DrawObj::ToJson(JsonWriter& out) const
{
	out.StartObject();
	out.Key("shape");
	WriteJsonString(out, ShapeKindName(kind));
	out.Key("position");
	RectToJson(position, out);
	out.Key("style");
	StyleToJson(style, out);
	if (!text.empty())
	{
		out.Key("text");
		out.String(Utf8Encode(text));
	}
	out.EndObject();
}

DrawObj DrawObj::FromJson(const JsonValue& json)
{
	DrawObj object;
	object.kind = ShapeKindFromName(core::json::safe_string(json, "shape"), ShapeKind::Rectangle);
	object.position = RectFromJson(core::json::safe_object(json, "position"));
	object.style = StyleFromJson(core::json::safe_object(json, "style"));
	object.text = Utf8Decode(core::json::safe_string(json, "text"));
	return object;
}

void DrawObj::BuildPath(const Transform& transform, Path& out) const
{
	if (IsLinear(kind))
	{
		BuildLinePath(transform.ToDevice(position.TopLeft()), transform.ToDevice(position.BottomRight()), out);
		return;
	}
	BuildShapePath(kind, transform.ToDevice(position), out);
}

void DrawObj::Draw(render::draw_context& dc, const Transform& transform) const
{
	Path path;
	BuildPath(transform, path);
	if (path.Empty()) return;

	render::polygon_style outline;
	if (style.hasFill && !IsLinear(kind)) outline.fill = FillPaint(style, transform.ToDevice(position));
	if (style.hasLine && style.lineWidth > 0)
	{
		outline.border = ui::ToCoreColor(style.line);
		outline.border_width = (std::max)(1.0f, transform.ToDevice(style.lineWidth));
	}
	ui::DrawPath(dc, path, outline);

	if (!IsLinear(kind) || (!style.startArrow && !style.endArrow)) return;

	const Vec2 start = transform.ToDevice(position.TopLeft());
	const Vec2 end = transform.ToDevice(position.BottomRight());
	const float size = (std::max)(5.0f, transform.ToDevice(ArrowSize(style)));

	Path heads;
	if (style.endArrow) BuildArrowHead(end, start, size, heads);
	if (style.startArrow) BuildArrowHead(start, end, size, heads);
	ui::DrawPath(dc, heads, {.fill = ui::ToCoreColor(style.line), .border = {}});
}

render::font_face CreateStyleFont(const Style& style, const float scale)
{
	render::font_desc definition;
	definition.family = "Segoe UI";
	definition.size = (std::max)(1, static_cast<int>(std::lround(style.fontSize * scale / 0.96f)));
	return render::make_font(definition);
}

Rect LabelRect(const DrawObj& object, const Transform& transform)
{
	Rect box = object.position.Normalized();

	if (IsLinear(object.kind))
	{
		// Sit the label just above the middle of the line.
		const auto cx = (box.left + box.right) / 2;
		const auto cy = (box.top + box.bottom) / 2;
		const auto halfWidth = (std::max)(std::int32_t{120}, box.Width() / 2);
		box = Rect(cx - halfWidth, cy + 58, cx + halfWidth, cy + 8);
	}
	else
	{
		box.Inflate(-kLabelInset, -kLabelInset);
	}

	const RectF device = RectF::Around(transform.ToDevice(Point(box.left, box.top)),
	                                   transform.ToDevice(Point(box.right, box.bottom)));
	return device.ToRect();
}

void DrawObj::DrawLabel(render::draw_context& dc, const Transform& transform, const bool fit) const
{
	if (text.empty()) return;

	const render::font_face font = CreateStyleFont(style, transform.scale);

	const Rect box = LabelRect(*this, transform);
	std::wstring display = text;
	if (fit)
	{
		const auto fits = [&]
		{
			return dc.measure_text(core::utf16_to_utf8(display), font, render::text_style::single_line, box.Width())
			           .cx <= box.Width();
		};
		std::wstring kept = text;
		while (!kept.empty() && !fits())
		{
			kept.resize(PreviousCaretStop(kept, kept.size()));
			display = kept.empty() ? kept : kept + L"\u2026";
		}
	}
	ui::Text(dc, box, display, style.textColour, ui::TextAlign::center, font);
}

Rect DrawObj::Bounds() const
{
	Rect bounds = position.Normalized();
	long margin = style.lineWidth + 2;
	if (IsLinear(kind) && (style.startArrow || style.endArrow)) margin += ArrowSize(style);
	bounds.Inflate(margin, margin);
	return bounds;
}

bool DrawObj::HitTest(Point docPoint, long tolerance) const
{
	const auto reach = (std::max<long>)(tolerance, style.lineWidth / 2 + 2);

	// Building the outline is not free and the view hit-tests on every mouse
	// move, so reject the common miss on the bounding box first.
	Rect box = Bounds();
	box.Inflate(reach, reach);
	if (docPoint.x < box.left || docPoint.x > box.right || docPoint.y < box.top || docPoint.y > box.bottom)
		return false;

	Path path;
	BuildPath(kDocTransform, path);
	if (path.Empty()) return false;

	const Vec2 point = kDocTransform.ToDevice(docPoint);
	if (PathContains(path, point)) return true;

	return PathNearEdge(path, point, static_cast<float>(reach));
}

bool DrawObj::IsWithin(const Rect& docRect) const
{
	const Rect fixed = position.Normalized();
	const Rect target = docRect.Normalized();
	// Compare the edges directly: ::UnionRect ignores an empty rectangle, which
	// would put every horizontal or vertical line inside any selection band.
	return fixed.left >= target.left && fixed.right <= target.right && fixed.top >= target.top &&
	       fixed.bottom <= target.bottom;
}

int DrawObj::HandleCount() const
{
	return IsLinear(kind) ? 2 : 8;
}

Point DrawObj::Handle(int index) const
{
	if (IsLinear(kind)) return index == 0 ? position.TopLeft() : position.BottomRight();

	const std::int32_t midX = (position.left + position.right) / 2;
	const std::int32_t midY = (position.top + position.bottom) / 2;

	switch (index)
	{
	case 0: return {position.left, position.top};
	case 1: return {midX, position.top};
	case 2: return {position.right, position.top};
	case 3: return {position.right, midY};
	case 4: return {position.right, position.bottom};
	case 5: return {midX, position.bottom};
	case 6: return {position.left, position.bottom};
	case 7: return {position.left, midY};
	default: return {position.left, position.top};
	}
}

void DrawObj::MoveHandle(int index, Point docPoint)
{
	if (IsLinear(kind))
	{
		if (index == 0)
		{
			position.left = docPoint.x;
			position.top = docPoint.y;
		}
		else
		{
			position.right = docPoint.x;
			position.bottom = docPoint.y;
		}
		return;
	}

	switch (index)
	{
	case 0:
		position.left = docPoint.x;
		position.top = docPoint.y;
		break;
	case 1: position.top = docPoint.y; break;
	case 2:
		position.right = docPoint.x;
		position.top = docPoint.y;
		break;
	case 3: position.right = docPoint.x; break;
	case 4:
		position.right = docPoint.x;
		position.bottom = docPoint.y;
		break;
	case 5: position.bottom = docPoint.y; break;
	case 6:
		position.left = docPoint.x;
		position.bottom = docPoint.y;
		break;
	case 7: position.left = docPoint.x; break;
	default: break;
	}
}

void DrawObj::Offset(Size delta)
{
	position.Offset(delta.cx, delta.cy);
}

Point SquareCornerTarget(const Rect& start, int handle, Point target)
{
	// Handles run clockwise from the top left, so a corner's opposite is four on.
	Point anchor;
	switch (handle)
	{
	case 0: anchor = Point(start.right, start.bottom); break;
	case 2: anchor = Point(start.left, start.bottom); break;
	case 4: anchor = Point(start.left, start.top); break;
	case 6: anchor = Point(start.right, start.top); break;
	default: return target;
	}

	const long size = (std::max)(std::labs(target.x - anchor.x), std::labs(target.y - anchor.y));
	return Point(anchor.x + (target.x < anchor.x ? -size : size), anchor.y + (target.y < anchor.y ? -size : size));
}
