#include "protospid/parser/types.h"

namespace protospid::parser_detail
{
	namespace
	{
		struct opener
		{
			std::size_t index;

			/// A mismatched closer already reported it.
			bool reported;
		};

		/// Reports the openers still on the stack as unclosed, except the ones already reported, and empties it.
		void flush(std::vector<opener>& open, std::span<const entry> entries, std::vector<diagnostic>& errors)
		{
			for (const auto& o : open) {
				if (!o.reported)
					errors.push_back(diagnostic::parser_unclosed_bracket(*entries[o.index].tok));
			}
			open.clear();
		}
	}

	std::span<const entry> pair_brackets::operator()(std::span<const entry> entries, file_context& context) const
	{
		bracket_table table;
		table.match.assign(entries.size(), none);

		std::vector<diagnostic> errors;
		std::vector<opener>     open;

		for (std::size_t i = 0; i < entries.size(); ++i) {
			const auto type = entries[i].type();
			if (is_opener(type)) {
				open.push_back({ i, false });
			} else if (is_closer(type)) {
				if (open.empty()) {
					errors.push_back(diagnostic::parser_stray_bracket(*entries[i].tok));
				} else if (pairs(entries[open.back().index].type(), type)) {
					table.match[open.back().index] = i;
					table.match[i] = open.back().index;
					open.pop_back();
				} else {
					errors.push_back(diagnostic::parser_mismatched_bracket(*entries[open.back().index].tok, *entries[i].tok));
					open.back().reported = true;
				}
			} else if (type == lex::assign) {
				flush(open, entries, errors);
			}
		}
		flush(open, entries, errors);

		context.edit<parser_errors>([&](parser_errors& found) { std::ranges::move(errors, std::back_inserter(found.list)); });
		context.set(std::move(table));
		return entries;
	}
}
