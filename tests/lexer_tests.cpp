#include "helpers.h"

#include <testing/testing.h>

using protospid::lexer;
using options = protospid::lexer::options;
using token = protospid::lexer::token;
using enum protospid::lexer::options;
using protospid::tests::lex;

namespace
{
	constexpr auto moduleName = "lexer";

	// Token types of a line, without the whitespace between them.
	std::vector<token::type> types(std::string_view source, options opts = default_)
	{
		const auto               out = lex(source, opts);
		std::vector<token::type> result;
		for (const auto& t : out.tokens) {
			if (t != token::space)
				result.push_back(t.type_);
		}
		return result;
	}
}

TEST(key_with_an_argument)
{
	REQUIRE(types("HasPerk(Armsman40) = yes") == std::vector{ token::word, token::l_paren, token::word, token::r_paren, token::assign, token::word });
}

TEST(numbers_are_classified)
{
	const auto integer = lex("20");
	REQUIRE(integer.tokens.size() == 1);
	REQUIRE(integer.tokens[0] == token::number);
	REQUIRE(integer.tokens[0].integer());

	const auto hex = lex("0x1F");
	REQUIRE(hex.tokens[0] == token::number);
	REQUIRE(hex.tokens[0].hex());

	const auto decimal = lex("1.5");
	REQUIRE(decimal.tokens[0] == token::number);
	REQUIRE(decimal.tokens[0].decimal());
}

TEST(list_and_range_punctuation)
{
	REQUIRE(types("A,B") == std::vector{ token::word, token::comma, token::word });
	REQUIRE(types("20+30-40") == std::vector{ token::number, token::plus, token::number, token::hyphen, token::number });
	REQUIRE(types("0x12~Mod.esp") == std::vector{ token::number, token::tilde, token::word, token::dot, token::word });
}

TEST(comparison_signs)
{
	REQUIRE(types(">20") == std::vector{ token::greater, token::number });
	REQUIRE(types("<20") == std::vector{ token::less, token::number });
	REQUIRE(types("Level = >20") == std::vector{ token::word, token::assign, token::greater, token::number });
	REQUIRE(types("A<B>C") == std::vector{ token::word, token::less, token::word, token::greater, token::word });
}

TEST(two_dots_stay_dots_and_do_not_start_a_decimal)
{
	REQUIRE(types("..0x805") == std::vector{ token::dot, token::dot, token::number });
	REQUIRE(types("A..5") == std::vector{ token::word, token::dot, token::dot, token::number });
	REQUIRE(types(".5") == std::vector{ token::number });
	REQUIRE(types("1..5") == std::vector{ token::number, token::dot, token::dot, token::number });
	REQUIRE(types("1.5..2.5") == std::vector{ token::number, token::dot, token::dot, token::number });
	REQUIRE(types("0x10..0x20") == std::vector{ token::number, token::dot, token::dot, token::number });
	REQUIRE(types("5..") == std::vector{ token::number, token::dot, token::dot });
}

TEST(a_quoted_word_is_one_word_with_its_escapes_resolved)
{
	const auto out = lex(R"("My Mod.esp")");
	REQUIRE(out.tokens.size() == 1);
	REQUIRE(out.tokens[0] == token::word);
	REQUIRE(out.tokens[0].quoted());
	REQUIRE(out.tokens[0].unescaped_value() == "My Mod.esp");

	REQUIRE(lex(R"("a\"b")").tokens[0].unescaped_value() == "a\"b");
}

TEST(an_unclosed_quote_is_a_quote_token)
{
	REQUIRE(types("\"abc").front() == token::quote);
}

TEST(quoted_words_are_not_recognised_when_the_option_is_off)
{
	REQUIRE(types("\"abc\"", none).front() == token::quote);
}

TEST(comments)
{
	const auto out = lex("Level = 5 ; at least");
	REQUIRE(out.tokens.back() == token::comment);
}

TEST(a_directive_at_the_start_of_a_line)
{
	REQUIRE(types("#if active(Mod.esp)").front() == token::directive);
}

TEST(a_directive_elsewhere_is_a_comment)
{
	REQUIRE(types("Level = 5 # if").back() == token::comment);
}

TEST(directives_are_not_recognised_when_the_option_is_off)
{
	REQUIRE(types("#if x", none).front() == token::comment);
}

TEST(locations_and_lines)
{
	const auto out = lex("[A]\nLevel = 5\n");
	REQUIRE(out.lines.size() >= 2);
	REQUIRE(out.lines[0] == "[A]");
	REQUIRE(out.lines[1] == "Level = 5");

	const auto level = std::ranges::find_if(out.tokens, [](const token& t) { return t.value == "Level"; });
	REQUIRE(level != out.tokens.end());
	REQUIRE(level->loc.line() == 2);
	REQUIRE(level->loc.col() == 1);
}

TEST(a_colon_is_its_own_token)
{
	REQUIRE(types("{a}") == std::vector{ token::l_brace, token::word, token::r_brace });
	REQUIRE(types("[group:skill]") == std::vector{ token::l_bracket, token::word, token::colon, token::word, token::r_bracket });
}

TEST(a_plain_integer_followed_by_word_characters_is_one_word)
{
	REQUIRE(types("3rdPerson") == std::vector{ token::word });
	REQUIRE(types("1A2B") == std::vector{ token::word });
	REQUIRE(types("1e5") == std::vector{ token::word });
	REQUIRE(types("0xzz") == std::vector{ token::word });
	REQUIRE(types("Dead") == std::vector{ token::word });
	REQUIRE(lex("3rdPerson").tokens[0].value == "3rdPerson");
}

TEST(a_hex_number_or_a_decimal_followed_by_word_characters_is_split)
{
	REQUIRE(types("0x1fz") == std::vector{ token::number, token::word });
	REQUIRE(types("1.5x") == std::vector{ token::number, token::word });
	REQUIRE(types("12.5abc") == std::vector{ token::number, token::word });
}

TEST(non_ascii_characters_are_part_of_a_word)
{
	const auto out = lex("Über_Tree = Trée 1Ü");

	std::vector<std::string_view> words;
	for (const auto& token : out.tokens) {
		if (token == token::word)
			words.push_back(token.value);
	}
	REQUIRE(words == std::vector<std::string_view>{ "Über_Tree", "Trée", "1Ü" });

	const auto single = lex("Möd");
	REQUIRE(single.tokens.size() == 1);
	REQUIRE(single.tokens[0] == token::word);
	REQUIRE(single.tokens[0].is(token::flags::special_chars));
}

TEST(a_bom_does_not_hide_a_directive_on_the_first_line)
{
	const auto out = lex("\xEF\xBB\xBF#if x\n#endif\n");

	REQUIRE(out.tokens.front() == token::directive);
	REQUIRE(out.lines.front() == "#if x");
}

TEST(two_character_operators)
{
	REQUIRE(types("A==B<=C>=D&E") == std::vector{ token::word, token::equals, token::word, token::less_equal, token::word, token::greater_equal, token::word, token::and_, token::word });
	REQUIRE(types("===") == std::vector{ token::equals, token::assign });
	REQUIRE(types("< =") == std::vector{ token::less, token::assign });
}
