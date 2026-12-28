#include "helpers.h"

#include "protospid/parser/types.h"

#include <testing/testing.h>

using namespace protospid;
using namespace protospid::parser_detail;

namespace
{
	constexpr auto moduleName = "locate_declarations";

	/// `significant`, `pair_brackets` and `locate_declarations` over `source`, which must outlive the call (use a literal).
	struct located
	{
		lexer::output                                 lexed;
		std::vector<entry>                            entries;
		std::vector<located_declaration> found;

		explicit located(std::string_view source) :
			lexed(protospid::tests::lex(source))
		{
			file_report  report;
			file_context context{ report };
			context.set(parser_errors{});

			entries = significant{}(lexed, context);
			pair_brackets{}(entries, context);
			found = locate_declarations{}(entries, context);
		}

		/// The tokens from the cut of `d` up to its first `=`, separated by spaces.
		std::string header_of(const located_declaration& d) const
		{
			std::string result;
			for (auto i = d.cut; i < d.equal; ++i) {
				if (!result.empty())
					result += ' ';
				result += entries[i].tok->value;
			}
			return result;
		}
	};
}

TEST(a_plain_declaration)
{
	const located l{ "X = Y" };
	REQUIRE(l.found.size() == 1);
	REQUIRE(l.header_of(l.found[0]) == "X");
	REQUIRE(l.found[0].bad_start == none);
}

TEST(two_declarations)
{
	const located l{ "A = 1\nB = 2" };
	REQUIRE(l.found.size() == 2);
	REQUIRE(l.header_of(l.found[0]) == "A");
	REQUIRE(l.header_of(l.found[1]) == "B");
}

TEST(what_precedes_the_first_cut_is_a_candidate_without_equal)
{
	const located l{ "foo\nX = Y" };
	REQUIRE(l.found.size() == 2);
	REQUIRE(l.found[0].cut == 0);
	REQUIRE(l.found[0].equal == none);
}

TEST(a_file_without_equal_signs_is_one_candidate)
{
	const located l{ "foo" };
	REQUIRE(l.found.size() == 1);
	REQUIRE(l.found[0].equal == none);
}

TEST(more_equal_signs_stay_with_the_declaration)
{
	const located l{ "a = b = c" };
	REQUIRE(l.found.size() == 1);
	REQUIRE(l.found[0].extra_equals.size() == 1);
	REQUIRE(l.found[0].last_equal == l.found[0].extra_equals[0]);
}

TEST(annotations_on_their_own_lines_are_not_in_the_header)
{
	const located l{ "[a]\n[b]\nX = Y" };
	REQUIRE(l.found.size() == 2);
	REQUIRE(l.header_of(l.found[1]) == "X");
	REQUIRE(l.found[1].bad_start == none);
}

TEST(annotations_on_the_line_of_the_header_are_left_to_the_next_stage)
{
	const located l{ "[a] [b] X = Y" };
	REQUIRE(l.found.size() == 1);
	REQUIRE(l.header_of(l.found[0]) == "[ a ] [ b ] X");
	REQUIRE(l.found[0].bad_start == none);
}

TEST(annotation_that_ends_on_the_line_of_the_header)
{
	const located l{ "[a,\n b] X = Y" };
	REQUIRE(l.found.size() == 2);
	REQUIRE(l.header_of(l.found[1]) == "X");
	REQUIRE(l.found[1].bad_start == none);
}

TEST(annotation_after_a_declaration_that_ends_on_the_line_of_the_header)
{
	const located l{ "A = 1\n[a,\n b] B = 2" };
	REQUIRE(l.found.size() == 2);
	REQUIRE(l.header_of(l.found[1]) == "B");
	REQUIRE(l.found[1].bad_start == none);
}

TEST(header_ending_in_a_group_that_opens_on_an_earlier_line)
{
	const located l{ "X(\n a,\n b\n) = Y" };
	REQUIRE(l.found.size() == 1);
	REQUIRE(l.header_of(l.found[0]) == "X ( a , b )");
	REQUIRE(l.found[0].bad_start == none);
}

TEST(nested_groups_on_several_lines)
{
	const located l{ "X(a(\n b)\n) = Y" };
	REQUIRE(l.found.size() == 1);
	REQUIRE(l.header_of(l.found[0]) == "X ( a ( b ) )");
	REQUIRE(l.found[0].bad_start == none);
}

TEST(header_with_several_tokens_on_several_lines_starts_at_the_last_line)
{
	// Not a bug, only what the stage does: the header starts at the start of the `=` line.
	const located l{ "foo\nbar = Y" };
	REQUIRE(l.found.size() == 2);
	REQUIRE(l.header_of(l.found[1]) == "bar");
}

// The ones below are the cases where the stage looks wrong. They state what it should do, so a failure confirms the suspicion.

TEST(two_annotations_that_each_cross_a_line)
{
	// `[c` is not the first on its line, so the loop skips it and the cut stays inside it.
	const located l{ "[a\n b] [c\n d] X = Y" };
	REQUIRE(l.found.size() == 2);
	REQUIRE(l.header_of(l.found[1]) == "X");
	REQUIRE(l.found[1].bad_start == none);
}

TEST(annotation_closed_by_a_bracket_that_starts_the_line_of_the_header)
{
	// `match[j] > cut` is false when the `]` is the cut, so this falls into the `bad_start` branch.
	const located l{ "[a,\n b\n] X = Y" };
	REQUIRE(l.found.size() == 2);
	REQUIRE(l.header_of(l.found[1]) == "X");
	REQUIRE(l.found[1].bad_start == none);
}

TEST(two_groups_in_a_row_where_the_last_opens_in_the_middle_of_a_line)
{
	// Only the group right before the `=` is looked at, so the cut lands inside the first group.
	const located l{ "X(a,\n b)(\n c) = Y" };
	REQUIRE(l.found.size() == 1);
	REQUIRE(l.header_of(l.found[0]) == "X ( a , b ) ( c )");
	REQUIRE(l.found[0].bad_start == none);
}
