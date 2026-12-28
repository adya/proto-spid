#include "protospid/parser/types.h"

namespace protospid::parser_detail
{
	namespace
	{
		source_offset position(const diagnostic& d)
		{
			return d.location.pos();
		}

		std::vector<diagnostic> take_errors(std::vector<diagnostic>& found, std::span<const entry> entries, std::size_t first, std::size_t last)
		{
			const auto begin = std::ranges::lower_bound(found, entries[first].tok->loc.pos(), {}, position);
			const auto end = std::ranges::upper_bound(found, entries[last].tok->loc.pos(), {}, position);
			return { std::move_iterator(begin), std::move_iterator(end) };
		}
	}

	std::vector<checked_item> check_items::operator()(std::vector<unchecked_item> items, file_context& context) const
	{
		const std::span<const entry> entries = context.get<entry_list>().list;
		const auto&                  match = context.get<bracket_table>().match;

		auto found = context.get<parser_errors>().list;
		std::ranges::stable_sort(found, {}, position);

		std::vector<checked_item> out;
		out.reserve(items.size());
		for (auto& unchecked : items) {
			checked_item item{ { std::move(static_cast<located_item&>(unchecked)) } };

			switch (item.kind_) {
			case item::kind::annotation:
				break;
			case item::kind::declaration:
				item.errors = take_errors(found, entries, item.first, item.last);
				if (unchecked.equal == none) {
					if (item.errors.empty())
						item.errors.push_back(diagnostic::parser_unexpected_content(*entries[item.first].tok));
					break;
				}
				for (const auto index : unchecked.extra_equals)
					item.errors.push_back(diagnostic::parser_extra_equal(*entries[index].tok));
				if (unchecked.bad_start != none)
					item.errors.push_back(diagnostic::parser_declaration_start(*entries[std::min(unchecked.bad_start, unchecked.equal)].tok));
				else if (item.first == unchecked.equal)
					item.errors.push_back(diagnostic::parser_unexpected_content(*entries[unchecked.equal].tok));
				break;
			}

			// An annotation's own brackets are not part of what it holds. A `[` with no partner is already reported.
			const bool annotation = item.kind_ == item::kind::annotation;
			for (auto i = item.first + (annotation ? 1 : 0); i <= item.last; ++i) {
				if (entries[i].type() == lex::l_bracket && match[i] != none)
					item.errors.push_back(diagnostic::parser_misplaced_annotation(*entries[i].tok));
			}
			out.push_back(std::move(item));
		}

		return out;
	}
}
