#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>

// The document model uses UTF-16 (std::wstring); the JSON and SVG files are
// UTF-8, so conversions are needed at those boundaries.
std::string Utf8Encode(std::wstring_view text);
std::wstring Utf8Decode(std::string_view text);

// A path is UTF-16 on Windows and bytes elsewhere - UTF-8 by convention - so
// it meets the model's UTF-16 and libdesktop's UTF-8 through these, never
// through path::wstring, which is UTF-32 outside Windows.
std::string PathToUtf8(const std::filesystem::path& path);
std::wstring PathToUtf16(const std::filesystem::path& path);
std::filesystem::path PathFromUtf8(std::string_view text);

// Caret positions in UTF-16 text step over whole code points, so editing never
// splits a surrogate pair (an emoji, say) into two unpaired halves.
std::size_t PreviousCaretStop(std::wstring_view text, std::size_t index);
std::size_t NextCaretStop(std::wstring_view text, std::size_t index);
bool IsCaretStop(std::wstring_view text, std::size_t index);
