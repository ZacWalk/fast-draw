// Documents and the clipboard are JSON, read and written through libdesktop's RapidJSON
// (libdesktop/core/json.h); these are the few helpers it does not have.
//
// Writing streams through a writer, so members are written in the order the code writes them and a saved document
// keeps a stable, readable field order. Reading checks each value's type, as core::json::safe_string and
// safe_object do, and falls back where a value is missing or of another type, so a hand-edited, truncated or older
// document still loads.

#pragma once

#include "libdesktop/core/json.h"

#include <rapidjson/prettywriter.h>
#include <rapidjson/stringbuffer.h>

#include <stdexcept>
#include <string>
#include <string_view>

class JsonError : public std::runtime_error
{
public:
	using std::runtime_error::runtime_error;
};

using JsonValue = rapidjson::GenericValue<rapidjson::UTF8<char>>;
using JsonWriter = rapidjson::PrettyWriter<rapidjson::StringBuffer>;

// Parses text, which may start with a UTF-8 byte order mark. Throws JsonError on malformed input. The parse is
// iterative, so however deeply hostile input nests it cannot exhaust the stack.
core::json::json_doc ParseJson(std::string_view text);

// The text of what `write` writes to the writer it is handed: indented by two spaces, with a newline at the end.
template <typename Write> std::string WriteJson(Write&& write)
{
	rapidjson::StringBuffer buffer;
	JsonWriter writer(buffer);
	writer.SetIndent(' ', 2);
	write(writer);
	std::string text(buffer.GetString(), buffer.GetSize());
	text += '\n';
	return text;
}

void WriteJsonString(JsonWriter& out, std::string_view text);

// Null when `object` is not an object or has no member called `name`.
const JsonValue& JsonMember(const JsonValue& object, const char* name);
bool JsonBool(const JsonValue& object, const char* name, bool fallback);
// Any number is rounded to the nearest whole one and held within int's range.
int JsonInt(const JsonValue& object, const char* name, int fallback);
