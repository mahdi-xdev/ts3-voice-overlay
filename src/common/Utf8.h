#pragma once

#include <string>
#include <string_view>

namespace ts3vo::utf8 {

std::wstring ToWide(std::string_view input);
std::string  ToUtf8(std::wstring_view input);
std::string  ToLowerAscii(std::string_view input);
std::string  Trim(std::string_view input);
std::string  ExtractBasename(std::string_view path);

} // namespace ts3vo::utf8
