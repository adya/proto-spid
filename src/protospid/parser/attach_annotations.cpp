#include "protospid/parser/types.h"

namespace protospid::parser_detail
{
	namespace
	{
		/// Finds position of the first annotation preceding `before`.
		///
		/// If no annotation is found, returns `before`.
		std::size_t annotations_start(const std::span<const entry> entries, const std::vector<std::size_t>& match, std::size_t before)
		{
			auto start = before;
			for (auto i = before; i > 0 && entries[i - 1].type() == lex::r_bracket && match[i - 1] != none;) {
				i = match[i - 1];
				if (entries[i].line_first)
					start = i;
			}
			return start;
		}

		/// Takes the groups at the declaration's start as its annotations, up to `until`, and moves the start of its header past them.
		void take_annotations(annotated_declaration& declaration, const std::span<const entry> entries, const std::vector<std::size_t>& match, std::size_t until)
		{
			auto& begin = declaration.header_begin;
			while (begin < until && entries[begin].type() == lex::l_bracket && match[begin] < until) {
				declaration.annotations.emplace_back(begin, match[begin]);
				begin = match[begin] + 1;
			}
		}
	}

	std::vector<annotated_declaration> attach_annotations::operator()(std::vector<located_declaration> located, file_context& context) const
	{
		const std::span<const entry> entries = context.get<entry_list>().list;
		const auto&                  match = context.get<bracket_table>().match;

		std::vector<annotated_declaration> out;
		for (std::size_t i = 0; i < located.size(); ++i) {
			auto& found = located[i];

			annotated_declaration attached;
			attached.equal = found.equal;
			attached.extra_equals = std::move(found.extra_equals);
			attached.bad_start = found.bad_start;
			attached.header_begin = annotations_start(entries, match, found.cut);

			if (found.equal != none) {
				take_annotations(attached, entries, match, found.equal);
			} else {
				// Without `=`, it runs until the next declaration's annotations.
				const auto next = i + 1 < located.size() ? located[i + 1].cut : entries.size();
				const auto until = annotations_start(entries, match, next);
				take_annotations(attached, entries, match, until);
				if (attached.header_begin >= until)
					continue;
			}
			out.push_back(std::move(attached));
		}

		// Trailing declaration to catch any stray annotations and mark the end of content.
		annotated_declaration trailing;
		trailing.header_begin = annotations_start(entries, match, entries.size());
		trailing.trailing = true;
		take_annotations(trailing, entries, match, entries.size());
		out.push_back(std::move(trailing));

		return out;
	}
}
