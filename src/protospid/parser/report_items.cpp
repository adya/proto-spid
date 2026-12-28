#include "protospid/parser/types.h"

namespace protospid::parser_detail
{
	std::vector<reported_item> report_items::operator()(std::vector<checked_item> items, file_context& context) const
	{
		std::vector<reported_item> out;
		out.reserve(items.size());
		for (auto& parsed : items) {
			reported_item item{ std::move(static_cast<content_item&>(parsed)), !parsed.errors.empty() };

			if (item.malformed) {
				item.contents.clear();
				std::ranges::stable_sort(parsed.errors, [](const diagnostic& a, const diagnostic& b) { return a.location.pos() < b.location.pos(); });
				for (auto& error : parsed.errors)
					context.report(std::move(error));
			}
			out.push_back(std::move(item));
		}

		return out;
	}
}
