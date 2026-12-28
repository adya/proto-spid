#include "protospid/utils.h"

namespace protospid::utils
{
	namespace
	{
		bool same_letter(char a, char b)
		{
			return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
		}
	}

	std::string one_of(const std::vector<std::string>& items)
	{
		std::string out;
		for (std::size_t i = 0; i < items.size(); ++i) {
			if (i > 0)
				out += i + 1 < items.size() ? ", " : items.size() > 2 ? ", or " : " or ";
			out += items[i];
		}
		return out;
	}

	std::string tolower(std::string_view text)
	{
		std::string out(text);
		std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return out;
	}

	bool iequals(std::string_view a, std::string_view b)
	{
		return std::ranges::equal(a, b, same_letter);
	}

	bool iends_with(std::string_view text, std::string_view suffix)
	{
		return text.size() >= suffix.size() && iequals(text.substr(text.size() - suffix.size()), suffix);
	}

	std::string_view extension_of(std::string_view name)
	{
		const auto dot = name.rfind('.');
		if (dot == std::string_view::npos || dot + 1 >= name.size())
			return {};
		return name.substr(dot + 1);
	}
}
