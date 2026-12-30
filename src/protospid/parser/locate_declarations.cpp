#include "protospid/parser/types.h"

namespace protospid::parser_detail
{
	namespace
	{
		std::size_t line_start(std::span<const entry> entries, std::size_t i)
		{
			while (!entries[i].line_first)
				--i;
			return i;
		}

		bool is_group_closer(std::span<const entry> entries, const std::vector<std::size_t>& match, std::size_t i)
		{
			return match[i] != none && is_closer(entries[i].type());
		}

		/// A `[...]` that starts its own line, or follows the closing bracket of one that does.
		bool starts_annotation(std::span<const entry> entries, const std::vector<std::size_t>& match, std::size_t i)
		{
			while (entries[i].type() == lex::l_bracket && match[i] != none) {
				if (entries[i].line_first)
					return true;
				if (i == 0 || !is_group_closer(entries, match, i - 1))
					return false;
				i = match[i - 1];
			}
			return false;
		}
	}

	std::vector<located_declaration> locate_declarations::operator()(std::span<const entry> entries, file_context& context) const
	{
		const auto& match = context.get<bracket_table>().match;

		std::vector<located_declaration> declarations;

		for (std::size_t k = 0; k < entries.size(); ++k) {
			if (entries[k].type() != lex::assign)
				continue;

			std::size_t cut;
			if (k > 0 && is_group_closer(entries, match, k - 1) && entries[match[k - 1]].line() < entries[k].line())
				cut = line_start(entries, match[k - 1]);
			else
				cut = line_start(entries, k);

			// A group that holds the cut: an annotation ends before the header, any other group is part of it.
			const auto bound = declarations.empty() ? std::size_t{ 0 } : declarations.back().last_equal + 1;
			for (auto j = cut; j-- > bound;) {
				if (j >= cut || !is_opener(entries[j].type()) || match[j] == none || match[j] < cut || match[j] >= k)
					continue;

				if (starts_annotation(entries, match, j))
					cut = match[j] + 1;
				else if (const auto start = line_start(entries, j); start >= bound)
					cut = start;
				else
					cut = match[j];  // the group belongs to the declaration before: the next one can't start inside it
			}

			std::size_t bad_start = none;
			if (is_group_closer(entries, match, cut) && match[cut] < cut) {
				const auto origin = cut;
				while (cut < k && is_group_closer(entries, match, cut) && match[cut] < origin)
					++cut;
				bad_start = cut;
			}

			if (!declarations.empty() && declarations.back().cut == cut) {
				declarations.back().extra_equals.push_back(k);
				declarations.back().last_equal = k;
				continue;
			}

			declarations.emplace_back(cut, k, k, bad_start);
		}

		// Entries before the first declaration may be junk, so they get a declaration without `=`.
		// This might be either a malformed declaration or an annotation of the first declaration, 
		// so it needs to be validated by the next stage.
		if (!entries.empty() && (declarations.empty() || declarations.front().cut > 0))
			declarations.insert(declarations.begin(), located_declaration{});

		return declarations;
	}
}
