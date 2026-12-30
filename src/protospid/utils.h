#pragma once

namespace protospid::utils
{
	/// "a or b", "a, b, or c".
	std::string one_of(const std::vector<std::string>& items);

	std::string tolower(std::string_view text);

	constexpr char to_lower(char c)
	{
		return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
	}

	/// Whether two texts differ only in case.
	constexpr bool iequals(std::string_view a, std::string_view b)
	{
		return std::ranges::equal(a, b, {}, to_lower, to_lower);
	}

	bool iends_with(std::string_view text, std::string_view suffix);

	std::string_view extension_of(std::string_view name);
}
