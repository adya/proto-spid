#include "protospid/utils.h"

namespace protospid::utils
{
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
