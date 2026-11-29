#include "test_framework.h"

#include "document.h"
#include "file_io.h"
#include "json_io.h"
#include "utf8.h"

#include <filesystem>
#include <limits>

TEST(ParsingSkipsAByteOrderMark)
{
	CHECK_EQ(JsonInt(ParseJson("\xEF\xBB\xBF{\"a\":1}"), "a", 0), 1);
}

TEST(MalformedJsonThrows)
{
	CHECK_THROWS(ParseJson(""), JsonError);
	CHECK_THROWS(ParseJson("[1,2"), JsonError);
	CHECK_THROWS(ParseJson("{\"a\" 1}"), JsonError);
	CHECK_THROWS(ParseJson("1 2"), JsonError);
}

TEST(DeepNestingCannotExhaustTheStack)
{
	// Hostile input nested this deep overflows the stack of a recursive parser.
	const std::string deep = std::string(100000, '[') + std::string(100000, ']');
	CHECK(ParseJson(deep).IsArray());
}

TEST(ReadersFallBackOnMissingOrMistypedMembers)
{
	const auto json = ParseJson(R"({"flag":true,"count":7,"text":"x","half":2.5,"huge":1e30})");

	CHECK_EQ(JsonBool(json, "flag", false), true);
	CHECK_EQ(JsonBool(json, "count", false), false);
	CHECK_EQ(JsonBool(json, "missing", true), true);
	CHECK_EQ(JsonInt(json, "count", 0), 7);
	CHECK_EQ(JsonInt(json, "text", 9), 9);
	CHECK_EQ(JsonInt(json, "half", 0), 3);
	CHECK_EQ(JsonInt(json, "huge", 0), (std::numeric_limits<int>::max)());
	CHECK(JsonMember(json, "missing").IsNull());
	CHECK(JsonMember(JsonMember(json, "count"), "nested").IsNull());
}

TEST(ASavedDocumentKeepsItsLayout)
{
	// The members in the order the format has always had them, indented by two spaces.
	// clang-format off
	const char* const lines[] = {
		R"({)",
		R"(  "format": "fast-draw",)",
		R"(  "version": 2,)",
		R"(  "units": "0.01in, origin at page centre, y up",)",
		R"(  "page": {)",
		R"(    "width": 1100,)",
		R"(    "height": 850)",
		R"(  },)",
		R"(  "paperColour": "#ffffff",)",
		R"(  "objects": [)",
		R"(    {)",
		R"(      "shape": "rectangle",)",
		R"(      "position": {)",
		R"(        "left": -50,)",
		R"(        "top": 25,)",
		R"(        "right": 50,)",
		R"(        "bottom": -25)",
		R"(      },)",
		R"(      "style": {)",
		R"(        "fill": {)",
		R"(          "visible": true,)",
		R"(          "colour": "#dce9fb",)",
		R"(          "gradient": false,)",
		R"(          "endColour": "#8fb8e8",)",
		R"(          "direction": "down")",
		R"(        },)",
		R"(        "line": {)",
		R"(          "visible": true,)",
		R"(          "colour": "#1f4b7a",)",
		R"(          "width": 2,)",
		R"(          "startArrow": false,)",
		R"(          "endArrow": false)",
		R"(        },)",
		R"(        "text": {)",
		R"(          "colour": "#1b1b1f",)",
		R"(          "size": 11)",
		R"(        })",
		R"(      },)",
		R"(      "text": "Box")",
		R"(    })",
		R"(  ])",
		R"(})",
	};
	// clang-format on
	std::string expected;
	for (const char* line : lines) expected.append(line).append("\n");

	const auto path = std::filesystem::temp_directory_path() / "fast-draw-test-layout.fdr";
	Document document;
	DrawObj object(ShapeKind::Rectangle, Rect(-50, 25, 50, -25), Style{});
	object.text = L"Box";
	document.Add(std::move(object));
	CHECK(document.Save(path));
	CHECK_EQ(ReadFileText(path), expected);

	std::filesystem::remove(path);
}

TEST(Utf8RoundTrip)
{
	const std::wstring original = L"plain ASCII";
	CHECK_EQ(Utf8Decode(Utf8Encode(original)), original);

	const std::wstring accented = L"caf\u00e9 na\u00efve";
	CHECK_EQ(Utf8Decode(Utf8Encode(accented)), accented);

	// U+1F600, stored as a surrogate pair in UTF-16.
	const std::wstring emoji = L"\xD83D\xDE00";
	CHECK_EQ(Utf8Encode(emoji), std::string("\xF0\x9F\x98\x80"));
	CHECK_EQ(Utf8Decode(Utf8Encode(emoji)), emoji);

	CHECK(Utf8Encode(L"").empty());
	CHECK(Utf8Decode("").empty());
}

TEST(CaretStopsNeverSplitASurrogatePair)
{
	// "a", U+1F600 as a surrogate pair, "b": four UTF-16 units, three characters.
	const std::wstring text = L"a\xD83D\xDE00"
							  L"b";

	CHECK(IsCaretStop(text, 0));
	CHECK(IsCaretStop(text, 1));
	CHECK(!IsCaretStop(text, 2));
	CHECK(IsCaretStop(text, 3));
	CHECK(IsCaretStop(text, 4));
	CHECK(!IsCaretStop(text, 5));

	// Backspace and Left from after the emoji land before it, not inside it.
	CHECK_EQ(PreviousCaretStop(text, 3), std::size_t(1));
	CHECK_EQ(PreviousCaretStop(text, 4), std::size_t(3));
	CHECK_EQ(PreviousCaretStop(text, 1), std::size_t(0));
	CHECK_EQ(PreviousCaretStop(text, 0), std::size_t(0));

	// Delete and Right from before it step over both halves.
	CHECK_EQ(NextCaretStop(text, 1), std::size_t(3));
	CHECK_EQ(NextCaretStop(text, 0), std::size_t(1));
	CHECK_EQ(NextCaretStop(text, 3), std::size_t(4));
	CHECK_EQ(NextCaretStop(text, 4), std::size_t(4));

	// An unpaired half is still a character of its own, so it can be removed.
	const std::wstring lone = L"x\xD83D";
	CHECK_EQ(PreviousCaretStop(lone, 2), std::size_t(1));
	CHECK_EQ(NextCaretStop(lone, 1), std::size_t(2));
}
