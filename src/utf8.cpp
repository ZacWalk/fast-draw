#include "utf8.h"

#include "libdesktop/core.h"

#include <algorithm>
#include <type_traits>

namespace
{

	// A path's own characters are UTF-16 where std::filesystem::path holds wide characters, Windows', and bytes taken
	// as UTF-8 elsewhere; each converts as leniently as core does, so no file name makes them throw.
	template <typename Native>
	constexpr bool kWideNative = std::is_same_v<typename Native::value_type, wchar_t>;

	template <typename Native>
	std::string NativeToUtf8(const Native& text)
	{
		if constexpr (kWideNative<Native>) return core::utf16_to_utf8(text);
		else return text;
	}

	template <typename Native>
	std::wstring NativeToUtf16(const Native& text)
	{
		if constexpr (kWideNative<Native>) return text;
		else return core::utf8_to_utf16(text);
	}

	template <typename Native>
	Native NativeFromUtf8(const std::string_view text)
	{
		if constexpr (kWideNative<Native>) return core::utf8_to_utf16(text);
		else return Native(text);
	}

} // namespace

std::string Utf8Encode(std::wstring_view text)
{
	return core::utf16_to_utf8(text);
}

std::wstring Utf8Decode(std::string_view text)
{
	return core::utf8_to_utf16(text);
}

std::string PathToUtf8(const std::filesystem::path& path)
{
	return NativeToUtf8(path.native());
}

std::wstring PathToUtf16(const std::filesystem::path& path)
{
	return NativeToUtf16(path.native());
}

std::filesystem::path PathFromUtf8(const std::string_view text)
{
	return std::filesystem::path(NativeFromUtf8<std::filesystem::path::string_type>(text));
}

namespace
{

	bool IsHighSurrogate(wchar_t c)
	{
		return c >= 0xD800 && c <= 0xDBFF;
	}
	bool IsLowSurrogate(wchar_t c)
	{
		return c >= 0xDC00 && c <= 0xDFFF;
	}

} // namespace

bool IsCaretStop(std::wstring_view text, std::size_t index)
{
	if (index == 0 || index >= text.size()) return index <= text.size();
	return !(IsHighSurrogate(text[index - 1]) && IsLowSurrogate(text[index]));
}

std::size_t PreviousCaretStop(std::wstring_view text, std::size_t index)
{
	index = (std::min)(index, text.size());
	if (index == 0) return 0;
	--index;
	return IsCaretStop(text, index) ? index : index - 1;
}

std::size_t NextCaretStop(std::wstring_view text, std::size_t index)
{
	if (index >= text.size()) return text.size();
	++index;
	return IsCaretStop(text, index) ? index : index + 1;
}
