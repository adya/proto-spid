#include "protospid/parser/span_parser/span_parser.h"
#include "protospid/parser/types.h"

namespace protospid::parser_detail
{
	std::vector<checked_item> parse_items::operator()(std::vector<checked_item> items, file_context& context) const
	{
		// The first token of a declaration has no space before it, wherever it ends up nested: a function's name or a range's left end.
		context.edit<entry_list>([&](entry_list& all) {
			for (const auto& item : items) {
				if (item.kind_ == item::kind::declaration)
					all.list[item.first].space_before = false;
			}
		});

		const std::span<const entry> entries = context.get<entry_list>().list;
		const auto&                  match = context.get<bracket_table>().match;

		for (auto& item : items) {
			if (item.errors.empty()) {
				span_parser parse{ entries, match, settings, item.errors };
				if (item.kind_ == item::kind::annotation) {
					item.contents = parse(item.first + 1, item.last);
				} else if (item.kind_ == item::kind::declaration) {
					item.contents = parse(item.first, item.last + 1);
				}
			}
		}

		return items;
	}
}
