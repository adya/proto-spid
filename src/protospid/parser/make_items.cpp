#include "protospid/parser/types.h"

namespace protospid::parser_detail
{
	std::vector<item> make_items::operator()(std::vector<reported_item> items, file_context& context) const
	{
		const std::span<const entry> entries = context.get<entry_list>().list;

		std::vector<item> out;
		out.reserve(items.size());
		for (auto& reported : items) {
			item result;
			result.kind_ = reported.kind_;
			result.malformed = reported.malformed;
			result.contents = std::move(reported.contents);
			result.start = *entries[reported.first].tok;
			result.text = span(begin_of(*entries[reported.first].tok), end_of(*entries[reported.last].tok));
			out.push_back(std::move(result));
		}
		return out;
	}
}
