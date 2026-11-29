#include "json_io.h"

#include <rapidjson/error/en.h>

#include <algorithm>
#include <cmath>
#include <limits>

core::json::json_doc ParseJson(std::string_view text)
{
	if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);

	core::json::json_doc document;
	document.Parse<rapidjson::kParseIterativeFlag>(text.data(), text.size());
	if (document.HasParseError())
	{
		std::string message = rapidjson::GetParseError_En(document.GetParseError());
		if (message.ends_with('.')) message.pop_back();
		throw JsonError(message + " at offset " + std::to_string(document.GetErrorOffset()));
	}
	return document;
}

void WriteJsonString(JsonWriter& out, const std::string_view text)
{
	out.String(text.data(), static_cast<rapidjson::SizeType>(text.size()));
}

const JsonValue& JsonMember(const JsonValue& object, const char* name)
{
	static const JsonValue null;
	if (!object.IsObject()) return null;
	const auto found = object.FindMember(name);
	return found != object.MemberEnd() ? found->value : null;
}

bool JsonBool(const JsonValue& object, const char* name, const bool fallback)
{
	const JsonValue& value = JsonMember(object, name);
	return value.IsBool() ? value.GetBool() : fallback;
}

int JsonInt(const JsonValue& object, const char* name, const int fallback)
{
	const JsonValue& value = JsonMember(object, name);
	if (value.IsInt()) return value.GetInt();
	if (!value.IsNumber()) return fallback;

	constexpr double lowest = std::numeric_limits<int>::min();
	constexpr double highest = std::numeric_limits<int>::max();
	return static_cast<int>((std::clamp)(std::round(value.GetDouble()), lowest, highest));
}
