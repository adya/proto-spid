#pragma once

namespace protospid::utils
{
	/// "a or b", "a, b, or c".
	std::string one_of(const std::vector<std::string>& items);

	std::string tolower(std::string_view text);

	bool iequals(std::string_view a, std::string_view b);

	bool iends_with(std::string_view text, std::string_view suffix);

	std::string_view extension_of(std::string_view name);
}
