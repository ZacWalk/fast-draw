#include "style.h"

#include <algorithm>
#include <cstdio>

namespace
{

	constexpr std::string_view kGradientNames[] = {"down", "right"};
	static_assert(std::size(kGradientNames) == kGradientDirectionCount);

	template <typename Enum, std::size_t N> std::string_view EnumName(Enum value, const std::string_view (&names)[N])
	{
		const auto index = static_cast<std::size_t>(value);
		return index < N ? names[index] : names[0];
	}

	template <typename Enum, std::size_t N>
	Enum EnumValue(const std::string_view text, const std::string_view (&names)[N], Enum fallback)
	{
		for (std::size_t i = 0; i < N; ++i)
		{
			if (names[i] == text) return static_cast<Enum>(i);
		}
		return fallback;
	}

} // namespace

std::string ColourToHex(const Color colour)
{
	char buffer[8];
	std::snprintf(buffer, sizeof(buffer), "#%02x%02x%02x", colour >> 16 & 0xffu, colour >> 8 & 0xffu, colour & 0xffu);
	return buffer;
}

Color ColourFromHex(const std::string_view text, const Color fallback)
{
	if (text.size() != 7 || text.front() != '#') return fallback;

	unsigned components[3]{};
	for (std::size_t i = 0; i < 3; ++i)
	{
		for (std::size_t digit = 0; digit < 2; ++digit)
		{
			const char c = text[1 + i * 2 + digit];
			components[i] <<= 4;
			if (c >= '0' && c <= '9') components[i] |= static_cast<unsigned>(c - '0');
			else if (c >= 'a' && c <= 'f') components[i] |= static_cast<unsigned>(c - 'a' + 10);
			else if (c >= 'A' && c <= 'F') components[i] |= static_cast<unsigned>(c - 'A' + 10);
			else return fallback;
		}
	}

	return Rgb(components[0], components[1], components[2]);
}

void StyleToJson(const Style& style, JsonWriter& out)
{
	out.StartObject();

	out.Key("fill");
	out.StartObject();
	out.Key("visible");
	out.Bool(style.hasFill);
	out.Key("colour");
	out.String(ColourToHex(style.fill));
	out.Key("gradient");
	out.Bool(style.gradient);
	out.Key("endColour");
	out.String(ColourToHex(style.fillEnd));
	out.Key("direction");
	WriteJsonString(out, EnumName(style.gradientDirection, kGradientNames));
	out.EndObject();

	out.Key("line");
	out.StartObject();
	out.Key("visible");
	out.Bool(style.hasLine);
	out.Key("colour");
	out.String(ColourToHex(style.line));
	out.Key("width");
	out.Int(style.lineWidth);
	out.Key("startArrow");
	out.Bool(style.startArrow);
	out.Key("endArrow");
	out.Bool(style.endArrow);
	out.EndObject();

	out.Key("text");
	out.StartObject();
	out.Key("colour");
	out.String(ColourToHex(style.textColour));
	out.Key("size");
	out.Int(style.fontSize);
	out.EndObject();

	out.EndObject();
}

Style StyleFromJson(const JsonValue& json, const Style& fallback)
{
	Style style = fallback;

	const JsonValue& fill = core::json::safe_object(json, "fill");
	style.hasFill = JsonBool(fill, "visible", style.hasFill);
	style.fill = ColourFromHex(core::json::safe_string(fill, "colour"), style.fill);
	style.gradient = JsonBool(fill, "gradient", style.gradient);
	style.fillEnd = ColourFromHex(core::json::safe_string(fill, "endColour"), style.fillEnd);
	style.gradientDirection = EnumValue(core::json::safe_string(fill, "direction"), kGradientNames,
	                                    style.gradientDirection);

	const JsonValue& line = core::json::safe_object(json, "line");
	style.hasLine = JsonBool(line, "visible", style.hasLine);
	style.line = ColourFromHex(core::json::safe_string(line, "colour"), style.line);
	style.lineWidth = (std::clamp)(JsonInt(line, "width", style.lineWidth), 0, 48);
	style.startArrow = JsonBool(line, "startArrow", style.startArrow);
	style.endArrow = JsonBool(line, "endArrow", style.endArrow);

	const JsonValue& text = core::json::safe_object(json, "text");
	style.textColour = ColourFromHex(core::json::safe_string(text, "colour"), style.textColour);
	style.fontSize = (std::clamp)(JsonInt(text, "size", style.fontSize), 4, 200);

	return style;
}

void ApplyStyleDelta(const Style& before, const Style& after, Style& target)
{
	const auto take = [](const auto& from, const auto& to, auto& field)
	{
		if (from != to) field = to;
	};

	take(before.hasFill, after.hasFill, target.hasFill);
	take(before.fill, after.fill, target.fill);
	take(before.gradient, after.gradient, target.gradient);
	take(before.fillEnd, after.fillEnd, target.fillEnd);
	take(before.gradientDirection, after.gradientDirection, target.gradientDirection);

	take(before.hasLine, after.hasLine, target.hasLine);
	take(before.line, after.line, target.line);
	take(before.lineWidth, after.lineWidth, target.lineWidth);
	take(before.startArrow, after.startArrow, target.startArrow);
	take(before.endArrow, after.endArrow, target.endArrow);

	take(before.textColour, after.textColour, target.textColour);
	take(before.fontSize, after.fontSize, target.fontSize);
}
