#include "helpers.h"

#include <testing/testing.h>

using namespace protospid;
using namespace protospid::tests;
using code = diagnostic::code;
using codes = std::vector<code>;

namespace
{
	constexpr auto moduleName = "protospid";

	std::string dump(const parser::token& t);

	std::string dump(std::span<const parser::token> tokens)
	{
		std::string out;
		for (const auto& t : tokens) {
			if (!out.empty())
				out += ' ';
			out += dump(t);
		}
		return out;
	}

	std::string dump(const parser::token::plugin& p)
	{
		return std::format("{}:{}", p.quoted ? "pq" : "p", p.name);
	}

	std::string dump(const parser::token& t)
	{
		using namespace protospid;
		if (const auto* v = t.as<word>())
			return std::format("{}:{}", v->quoted ? "q" : "w", v->text);
		if (const auto* v = t.as<number>())
			return std::visit([](auto n) { return std::format("n:{}", n); }, v->value);
		if (const auto* v = t.as<plugin>())
			return dump(*v);
		if (const auto* v = t.as<form_ref>())
			return v->owner ? std::format("f:{:#x}~{}", v->id, v->owner->name) : std::format("f:{:#x}", v->id);
		if (const auto* v = t.as<ref>())
			return v->scope ? std::format("${}@{}", v->name.text, v->scope->text) : std::format("${}", v->name.text);
		if (const auto* v = t.as<range>())
			return std::format("<{}..{}>", v->from ? dump(*v->from) : "", v->to ? dump(*v->to) : "");
		if (const auto* v = t.as<function>())
			return std::format("{}({})", dump(*v->name), dump(v->args));
		if (const auto* v = t.as<group>())
			return std::format("({})", dump(v->contents));
		if (const auto* v = t.as<block>())
			return std::format("{{{}}}", dump(v->contents));
		if (t.is<symbol>())
			return std::format("'{}'", t.start.value);
		return "!";
	}

	std::string dump(const parser::item& i)
	{
		if (i.kind_ == parser::item::kind::unknown)
			return "?";
		if (i.is_annotation())
			return i.malformed ? "ann!" : std::format("ann({})", dump(i.contents));
		return i.malformed ? "decl!" : std::format("decl({} | {})", dump(header_of(i)), dump(body_of(i)));
	}

	std::string dump(const std::vector<parser::item>& items)
	{
		std::string out;
		for (const auto& i : items) {
			if (!out.empty())
				out += ' ';
			out += dump(i);
		}
		return out;
	}

	/// All the items of `source`.
	std::string d(std::string_view source, const protospid::parser::options& options = {})
	{
		return dump(protospid_parse(source, options).out.items);
	}

	/// The body of `K = source`, or "!" when its declaration is malformed.
	std::string body(std::string_view source, const protospid::parser::options& options = {})
	{
		const std::string text = "K = " + std::string{ source };
		const auto        parsed = protospid_parse(text, options);
		const auto* declared = parsed.out.items.empty() ? nullptr : &parsed.out.items.front();
		return declared && declared->is_declaration() && !declared->malformed ? dump(body_of(*declared)) : "!";
	}

	codes errors(std::string_view source, const protospid::parser::options& options = {})
	{
		codes result;
		for (const auto& e : protospid_parse(source, options).errors)
			result.push_back(e.code_);
		return result;
	}

	/// The errors of `K = source`.
	codes body_errors(std::string_view source, const protospid::parser::options& options = {})
	{
		return errors("K = " + std::string{ source }, options);
	}
}

// ------------------------------------------------------------------- atoms

TEST(words)
{
	REQUIRE(body("Foo") == "w:Foo");
	REQUIRE(body(R"("a b")") == "q:a b");
	REQUIRE(body(R"("x\"y")") == R"(q:x"y)");
	REQUIRE(body("'it''s'") == "q:it q:s");
}

TEST(words_get_a_hex_value_when_all_digits_are_hex)
{
	const auto get = [](std::string_view source) { return body_of(protospid_parse(source).out.items.at(0)).front().as<parser::token::word>()->hex_value; };
	REQUIRE(get("K = Dead") == 0xDEAD);
	REQUIRE(get("K = Face") == 0xFACE);
	REQUIRE(get("K = 1A2B") == 0x1A2B);
	REQUIRE(get("K = Dear") == std::nullopt);
	REQUIRE(get("K = DEADBEEF") == 0xDEADBEEF);
	REQUIRE(get("K = DEADBEEF1") == std::nullopt);
	REQUIRE(get("K = _a") == std::nullopt);
	REQUIRE(get(R"(K = "Dead")") == std::nullopt);
}

TEST(an_integer_glues_to_the_word_right_after_it)
{
	REQUIRE(body("3rdPerson") == "w:3rdPerson");
	REQUIRE(body("1A2B") == "w:1A2B");
	REQUIRE(body("1e5") == "w:1e5");
	REQUIRE(body("3 rdPerson") == "n:3 w:rdPerson");
	REQUIRE(body("1.5x") == "n:1.5 w:x");
}

TEST(numbers)
{
	REQUIRE(body("12") == "n:12");
	REQUIRE(body("007") == "n:7");
	REQUIRE(body("1.5") == "n:1.5");
	REQUIRE(body(".5") == "n:0.5");

	const auto parsed = protospid_parse("K = 12 1.5");
	const auto body_tokens = body_of(parsed.out.items.at(0));
	REQUIRE(body_tokens[0].as<parser::token::number>()->is_integer());
	REQUIRE_FALSE(body_tokens[1].as<parser::token::number>()->is_integer());
}

TEST(an_integer_that_does_not_fit_is_an_error)
{
	REQUIRE(body("99999999999999999999") == "!");
	REQUIRE(body_errors("99999999999999999999") == codes{ code::parser_invalid_number });
}

TEST(symbols)
{
	REQUIRE(body("A|B, C+D-E*F%!/<>:@") == "w:A '|' w:B ',' w:C '+' w:D '-' w:E '*' w:F '%' '!' '/' '<' '>' ':' '@'");
	REQUIRE(body("A.B") == "w:A '.' w:B");
	REQUIRE(body(". .") == "'.' '.'");
	REQUIRE(body("A\\B") == "w:A '\\' w:B");
}

TEST(a_stray_quote_is_a_symbol)
{
	const auto parsed = protospid_parse("K = Bob's");
	REQUIRE(parsed.errors.empty());
	const auto& body_tokens = body_of(parsed.out.items.at(0));
	REQUIRE(body_tokens.size() == 3);
	REQUIRE(body_tokens[1].is_symbol(lexer::token::quote));
}

TEST(an_unknown_character_is_an_error)
{
	REQUIRE(body("Foo^bar") == "!");
	REQUIRE(body_errors("Foo^bar") == codes{ code::parser_unknown_character });
	REQUIRE(body(R"("Foo^bar")") == "q:Foo^bar");
}

TEST(a_ref)
{
	REQUIRE(body("$x") == "$x");
	REQUIRE(body("$x@here") == "$x@here");
	REQUIRE(body(R"($"my ref"@"my scope")") == "$my ref@my scope");
	REQUIRE(body("$x @here") == "$x '@' w:here");
}

TEST(a_ref_needs_adjacent_words)
{
	REQUIRE(body_errors("$") == codes{ code::parser_invalid_ref });
	REQUIRE(body_errors("$ x") == codes{ code::parser_invalid_ref });
	REQUIRE(body_errors("$5") == codes{ code::parser_invalid_ref });
	REQUIRE(body_errors("$x@") == codes{ code::parser_invalid_ref });
	REQUIRE(body_errors("$x@5") == codes{ code::parser_invalid_ref });
	REQUIRE(body_errors("$x@ here") == codes{ code::parser_invalid_ref });
}

TEST(a_ref_cannot_name_a_function)
{
	REQUIRE(body_errors("$r(x)") == codes{ code::parser_invalid_ref });
	REQUIRE(body_errors("$r@s(x)") == codes{ code::parser_invalid_ref });
	REQUIRE(body_errors("$r (x)") == codes{});
}

TEST(a_form_ref)
{
	REQUIRE(body("0x1234") == "f:0x1234");
	REQUIRE(body("0X1F") == "f:0x1f");
	REQUIRE(body("0x1234~Mod.esp") == "f:0x1234~Mod.esp");
	REQUIRE(body("1234~Mod.esp") == "f:0x1234~Mod.esp");
	REQUIRE(body("ABC~Mod.esp") == "f:0xabc~Mod.esp");
	REQUIRE(body("Dead~Mod.esp") == "f:0xdead~Mod.esp");
	REQUIRE(body("1A2B~Mod.esp") == "f:0x1a2b~Mod.esp");
	REQUIRE(body(R"(0x1~"My Mod.esp")") == "f:0x1~My Mod.esp");
	REQUIRE(body("0x00000001~Mod.esp") == "f:0x1~Mod.esp");
}

TEST(a_form_ref_must_fit_32_bits)
{
	REQUIRE(body_errors("0x123456789") == codes{ code::parser_invalid_form_ref });
	REQUIRE(body_errors("123456789~Mod.esp") == codes{ code::parser_invalid_form_ref });
	REQUIRE(body_errors("0xFFFFFFFF") == codes{ code::parser_invalid_form_ref });
	REQUIRE(body("0xFFFFFFFE") == "f:0xfffffffe");
}

TEST(a_tilde_needs_a_hex_id_and_a_plugin)
{
	REQUIRE(body_errors("0x1~Mod") == codes{ code::parser_invalid_form_ref });
	REQUIRE(body_errors(R"(0x1~"foo")") == codes{ code::parser_invalid_form_ref });
	REQUIRE(body_errors("NordRace~Mod.esp") == codes{ code::parser_invalid_form_ref });
	REQUIRE(body_errors("~Mod.esp") == codes{ code::parser_invalid_form_ref });
	REQUIRE(body_errors("1.5~Mod.esp") == codes{ code::parser_invalid_form_ref });
	REQUIRE(body_errors("0x1 ~Mod.esp") == codes{ code::parser_invalid_form_ref });
	REQUIRE(body_errors("0x1~ Mod.esp") == codes{ code::parser_invalid_form_ref });
	REQUIRE(body_errors("0x1~") == codes{ code::parser_invalid_form_ref });
}

TEST(lenient_plugins_forward_the_tokens_after_the_tilde)
{
	protospid::parser::options lenient;
	lenient.lenient_plugins = true;

	REQUIRE(body("0x1~My Mod.esp", lenient) == "f:0x1 '~' w:My p:Mod.esp");
	REQUIRE(body_errors("0x1~My Mod.esp", lenient).empty());
	REQUIRE(body("0x1~Mod.esp", lenient) == "f:0x1~Mod.esp");
	REQUIRE(body("0x1~My-Mod.esp", lenient) == "f:0x1 '~' w:My '-' p:Mod.esp");
}

TEST(lenient_plugins_keep_the_other_tilde_errors)
{
	protospid::parser::options lenient;
	lenient.lenient_plugins = true;

	REQUIRE(body_errors("NordRace~Mod.esp", lenient) == codes{ code::parser_invalid_form_ref });
	REQUIRE(body_errors("0x1 ~Mod.esp", lenient) == codes{ code::parser_invalid_form_ref });
	REQUIRE(body_errors("~Mod.esp", lenient) == codes{ code::parser_invalid_form_ref });
	REQUIRE(body_errors("123456789~My Mod", lenient) == codes{ code::parser_invalid_form_ref });
}

// ------------------------------------------------------------------- ranges

TEST(a_range)
{
	REQUIRE(body("Armsman20..") == "<w:Armsman20..>");
	REQUIRE(body("..Armsman40") == "<..w:Armsman40>");
	REQUIRE(body("A..B") == "<w:A..w:B>");
	REQUIRE(body("0x10..0x20") == "<f:0x10..f:0x20>");
	REQUIRE(body("0x10..0x805") == "<f:0x10..f:0x805>");
	REQUIRE(body("A..0x20") == "<w:A..f:0x20>");
	REQUIRE(body("0x1~A.esp..0x9~B.esp") == "<f:0x1~A.esp..f:0x9~B.esp>");
	REQUIRE(body("Level(5)..Level(10)") == "<w:Level(n:5)..w:Level(n:10)>");
	REQUIRE(body("..Armsman40") == "<..w:Armsman40>");
}

TEST(a_range_does_not_take_numbers_or_groups)
{
	REQUIRE(body_errors("1..5") == codes{ code::parser_invalid_range });
	REQUIRE(body_errors("..5") == codes{ code::parser_invalid_range });
	REQUIRE(body_errors("5..") == codes{ code::parser_invalid_range });
	REQUIRE(body_errors("A..5") == codes{ code::parser_invalid_range });
	REQUIRE(body("(A)..(B)") == "!");
}

TEST(a_range_next_to_anything_but_a_value_or_a_space_is_an_error)
{
	for (const auto* source : { "1..B", "$a..B", "A..$b", "(x)..B", "A..(x)", "..(x)", "{x}..B", "A..{x}", "A..%", "-..B" })
		REQUIRE(body_errors(source) == codes{ code::parser_invalid_range });
}

TEST(a_range_may_touch_commas_and_brackets)
{
	REQUIRE(body("f(A..,..B)") == "w:f(<w:A..> ',' <..w:B>)");
	REQUIRE(body("{..B}") == "{<..w:B>}");
}

TEST(a_function_name_is_only_what_touches_the_bracket)
{
	REQUIRE(body_errors("f A..(x)") == codes{ code::parser_invalid_range });
	REQUIRE(body_errors("$r A..(x)") == codes{ code::parser_invalid_range });
}

TEST(a_declaration_cannot_start_after_a_group_that_spans_lines)
{
	for (const auto* source : { "A = f(\n x) B = 2", "A = f(x,\n y) >= 5" }) {
		const auto parsed = protospid_parse(source);
		REQUIRE(parsed.out.items.size() == 2);
		REQUIRE_FALSE(parsed.out.items[0].malformed);
		REQUIRE(parsed.out.items[1].malformed);
		REQUIRE(parsed.errors.size() == 1);
		REQUIRE(parsed.errors[0].code_ == code::parser_declaration_start);
	}
}

TEST(lenient_plugins_do_not_excuse_a_range)
{
	const auto parsed = protospid_parse("K = A..0x1~My Mod.esp", { .lenient_plugins = true });
	REQUIRE(parsed.out.items.at(0).malformed);
}

TEST(a_range_takes_only_the_values_next_to_it)
{
	REQUIRE(body("A ..B") == "w:A <..w:B>");
	REQUIRE(body("A.. B") == "<w:A..> w:B");
	REQUIRE(body("A,..B") == "w:A ',' <..w:B>");
}

TEST(a_range_that_does_not_parse_is_an_error)
{
	REQUIRE(body_errors("4 .. 5") == codes{ code::parser_invalid_range });
	REQUIRE(body_errors("..") == codes{ code::parser_invalid_range });
	REQUIRE(body_errors("A..B..C") == codes{ code::parser_invalid_range });
	REQUIRE(body_errors("A...B") == codes{ code::parser_invalid_range });
	REQUIRE(body_errors("A .. B") == codes{ code::parser_invalid_range });
	REQUIRE(body_errors("A..,") == codes{});
	REQUIRE(body("4 .. 5") == "!");
}

// ---------------------------------------------------------------- functions

TEST(a_function)
{
	REQUIRE(body("HasPerk(A)") == "w:HasPerk(w:A)");
	REQUIRE(body("HasPerk(A,B)") == "w:HasPerk(w:A ',' w:B)");
	REQUIRE(body("0x1234(3/5)") == "f:0x1234(n:3 '/' n:5)");
	REQUIRE(body("0x1~Mod.esp(3/5)") == "f:0x1~Mod.esp(n:3 '/' n:5)");
	REQUIRE(body("5(10/20)") == "n:5(n:10 '/' n:20)");
	REQUIRE(body(R"("x y"(1))") == "q:x y(n:1)");
	REQUIRE(body("Skill(Destruction, 50/)") == "w:Skill(w:Destruction ',' n:50 '/')");
	REQUIRE(body("Level(5/20)") == "w:Level(n:5 '/' n:20)");
	REQUIRE(body("OneHanded(w 2/3)") == "w:OneHanded(w:w n:2 '/' n:3)");
	REQUIRE(body("Empty()") == "w:Empty()");
}

TEST(a_function_has_a_name)
{
	const auto parsed = protospid_parse("K = Level(5)");
	const auto& f = body_of(parsed.out.items.at(0))[0].as<function>();
	REQUIRE(f);
	REQUIRE(f->name != nullptr);
	REQUIRE(f->name->is<word>());
}

TEST(a_group_has_no_name_and_can_nest)
{
	REQUIRE(body("(A,B)") == "(w:A ',' w:B)");
	REQUIRE(body("(A,(B+C))") == "(w:A ',' (w:B '+' w:C))");
	REQUIRE(body("T(Male)-T(Unique)") == "w:T(w:Male) '-' w:T(w:Unique)");
	REQUIRE(body("()") == "()");
}

TEST(a_function_name_must_touch_the_parenthesis)
{
	REQUIRE(body("A (B)") == "w:A (w:B)");
	REQUIRE(body("Mod.esp(1)") == "p:Mod.esp (n:1)");
	REQUIRE(body("A+(B)") == "w:A '+' (w:B)");
	REQUIRE(body("A(B)(C)") == "w:A(w:B) (w:C)");
	REQUIRE(body("5 (x)") == "n:5 (w:x)");
}

TEST(a_function_can_be_the_end_of_a_range)
{
	REQUIRE(body("A..f(1)") == "<w:A..w:f(n:1)>");
	REQUIRE(body("..f(1)") == "<..w:f(n:1)>");
	REQUIRE(body("f(1)..g(2)") == "<w:f(n:1)..w:g(n:2)>");
}

TEST(a_block_inside_a_declaration)
{
	REQUIRE(body("Foo{x}") == "w:Foo {w:x}");
	REQUIRE(body("{a{b}}") == "{w:a {w:b}}");
	REQUIRE(body("{}") == "{}");
	REQUIRE(body("A {b} C") == "w:A {w:b} w:C");
	REQUIRE(d("X{1} = 1") == "decl(w:X {n:1} | n:1)");
}

// ------------------------------------------------------------- declarations

TEST(a_declaration_has_two_sides)
{
	REQUIRE(d("A = 1") == "decl(w:A | n:1)");
	REQUIRE(d("f(x) = 1,2") == "decl(w:f(w:x) | n:1 ',' n:2)");
	REQUIRE(d("A =") == "decl(w:A | )");
	REQUIRE(d("A=1") == "decl(w:A | n:1)");
}

TEST(a_declaration_keeps_its_equal_sign)
{
	const auto parsed = protospid_parse("A  =  1");
	const auto& contents = parsed.out.items.at(0).contents;
	REQUIRE(contents.size() == 3);
	REQUIRE(contents[1].is_symbol(lexer::token::equal));
	REQUIRE(contents[1].loc().col() == 4);
}

TEST(declarations_end_where_the_next_one_starts)
{
	REQUIRE(d("A = 1\nB = 2\nC = 3") == "decl(w:A | n:1) decl(w:B | n:2) decl(w:C | n:3)");
	REQUIRE(d("\n\nA = 1\n\n; note\n\nB = 2\n\n") == "decl(w:A | n:1) decl(w:B | n:2)");
	REQUIRE(d("A = 1 ; comment\nB = 2\r\nC = 3\r\n") == "decl(w:A | n:1) decl(w:B | n:2) decl(w:C | n:3)");
	REQUIRE(d("") == "");
	REQUIRE(d("\n\n; only a comment\n") == "");
}

TEST(a_value_can_span_lines)
{
	REQUIRE(d("A = x |\n y") == "decl(w:A | w:x '|' w:y)");
	REQUIRE(d("A = f(\n  1,\n  2\n)") == "decl(w:A | w:f(n:1 ',' n:2))");
	REQUIRE(d("A = (x\n y)\nB = 2") == "decl(w:A | (w:x w:y)) decl(w:B | n:2)");
	REQUIRE(d("A = {x\n y}\nB = 2") == "decl(w:A | {w:x w:y}) decl(w:B | n:2)");
}

TEST(a_line_without_an_equal_sign_joins_the_declaration_before_it)
{
	REQUIRE(d("A = 1\nB 2") == "decl(w:A | n:1 w:B n:2)");
}

TEST(a_name_can_be_a_function_that_spans_lines)
{
	REQUIRE(d("f(\n x\n) = 2") == "decl(w:f(w:x) | n:2)");
	REQUIRE(d("f(\na,\nb) = 2") == "decl(w:f(w:a ',' w:b) | n:2)");
	REQUIRE(d("A = 1\nf(\n x\n) = 2") == "decl(w:A | n:1) decl(w:f(w:x) | n:2)");
	REQUIRE(d("A = g(\n 1\n)\nf(\n x\n) = 2") == "decl(w:A | w:g(n:1)) decl(w:f(w:x) | n:2)");
}

TEST(a_declaration_cannot_start_after_the_closing_bracket_of_another)
{
	const auto parsed = protospid_parse("A = f(\n x\n) B = 2");
	REQUIRE(dump(parsed.out.items) == "decl(w:A | w:f(w:x)) decl!");
	REQUIRE(parsed.errors.size() == 1);
	REQUIRE(parsed.errors[0].code_ == code::parser_declaration_start);
	REQUIRE(parsed.errors[0].location.line() == 3);
	REQUIRE(parsed.errors[0].location.col() == 3);
}

TEST(two_declarations_on_a_line_are_one_malformed_declaration)
{
	REQUIRE(d("A = 1 B = 2\nC = 3") == "decl! decl(w:C | n:3)");
	REQUIRE(errors("A = 1 B = 2") == codes{ code::parser_extra_equal });
	REQUIRE(d("A = B = 1\nC = 2") == "decl! decl(w:C | n:2)");
	REQUIRE(d("A = x >= 1\nC = 2") == "decl! decl(w:C | n:2)");
}

TEST(content_before_the_first_equal_sign_is_malformed)
{
	REQUIRE(d("foo bar\nA = 1") == "decl! decl(w:A | n:1)");
	REQUIRE(errors("foo bar\nA = 1") == codes{ code::parser_unexpected_content });
	REQUIRE(d("foo") == "decl!");
	REQUIRE(d("= 1") == "decl!");
	REQUIRE(errors("= 1") == codes{ code::parser_unexpected_content });
	REQUIRE(d("A = 1\n= 2") == "decl(w:A | n:1) decl!");
	REQUIRE(d("(a) [b]") == "decl!");
}

// -------------------------------------------------------------- annotations

TEST(an_annotation)
{
	REQUIRE(d("[a]") == "ann(w:a)");
	REQUIRE(d("[group:skill]") == "ann(w:group ':' w:skill)");
	REQUIRE(d("[]") == "ann()");
	REQUIRE(d("[a{b}]\nX = 1") == "ann(w:a {w:b}) decl(w:X | n:1)");
}

TEST(every_item_has_a_kind)
{
	const auto parsed = protospid_parse("[a]\nA = 1\nFoo^bar = 2\n[b\nC = 3\n= 4\n[c]");
	REQUIRE(parsed.out.items.size() > 3);
	for (const auto& i : parsed.out.items)
		REQUIRE(i.is_annotation() || i.is_declaration());
}

TEST(an_annotation_may_span_lines)
{
	REQUIRE(d("[a,\n b]\nX = 1") == "ann(w:a ',' w:b) decl(w:X | n:1)");
	REQUIRE(d("[\n a\n]\nX = 1") == "ann(w:a) decl(w:X | n:1)");
	REQUIRE(d("A = 1\n[a,\n b]\nB = 2") == "decl(w:A | n:1) ann(w:a ',' w:b) decl(w:B | n:2)");
	REQUIRE(d("A = 1\n[a,\n b] B = 2") == "decl(w:A | n:1) ann(w:a ',' w:b) decl(w:B | n:2)");
	REQUIRE(d("A = 1\n[a,\n b]") == "decl(w:A | n:1) ann(w:a ',' w:b)");
}

TEST(annotations_come_before_the_declaration_they_are_next_to)
{
	REQUIRE(d("[a] X = 1") == "ann(w:a) decl(w:X | n:1)");
	REQUIRE(d("[a]\nX = 1") == "ann(w:a) decl(w:X | n:1)");
	REQUIRE(d("[a][b]\nX = 1") == "ann(w:a) ann(w:b) decl(w:X | n:1)");
	REQUIRE(d("[a] [b]\nX = 1") == "ann(w:a) ann(w:b) decl(w:X | n:1)");
	REQUIRE(d("[a]\n[b]\nX = 1") == "ann(w:a) ann(w:b) decl(w:X | n:1)");
	REQUIRE(d("[a]\n\n; note\nX = 1") == "ann(w:a) decl(w:X | n:1)");
}

TEST(an_annotation_between_declarations)
{
	REQUIRE(d("A = 1\n[a]\nB = 2") == "decl(w:A | n:1) ann(w:a) decl(w:B | n:2)");
	REQUIRE(d("A = 1\n[a] B = 2") == "decl(w:A | n:1) ann(w:a) decl(w:B | n:2)");
	REQUIRE(d("[a]\nA = 1\n[b]\nB = 2") == "ann(w:a) decl(w:A | n:1) ann(w:b) decl(w:B | n:2)");
	REQUIRE(d("[a]\nf(\n x\n) = 1") == "ann(w:a) decl(w:f(w:x) | n:1)");
}

TEST(an_annotation_after_the_last_declaration)
{
	REQUIRE(d("A = 1\n[a]") == "decl(w:A | n:1) ann(w:a)");
	REQUIRE(d("A = 1\n[a]\n[b]") == "decl(w:A | n:1) ann(w:a) ann(w:b)");
}

TEST(several_annotation_lines_may_each_hold_several_annotations)
{
	REQUIRE(d("[a]\n[b] [c]\n[d]\nX = 1") == "ann(w:a) ann(w:b) ann(w:c) ann(w:d) decl(w:X | n:1)");
	REQUIRE(d("[a,\n b] [c,\n d]\nX = 1") == "ann(w:a ',' w:b) ann(w:c ',' w:d) decl(w:X | n:1)");
	REQUIRE(d("[a] [b,\n c] [d]\nX = 1") == "ann(w:a) ann(w:b ',' w:c) ann(w:d) decl(w:X | n:1)");
	REQUIRE(d("[a] ; note\n[b]\nX = 1") == "ann(w:a) ann(w:b) decl(w:X | n:1)");
}

TEST(annotations_on_the_line_of_x_follow_the_ones_above_it)
{
	REQUIRE(d("[a][b] X = 1") == "ann(w:a) ann(w:b) decl(w:X | n:1)");
	REQUIRE(d("[a]\n[b] [c] X = 1") == "ann(w:a) ann(w:b) ann(w:c) decl(w:X | n:1)");
	REQUIRE(d("A = 1\n[a]\n[b] B = 2") == "decl(w:A | n:1) ann(w:a) ann(w:b) decl(w:B | n:2)");
}

TEST(several_annotations_after_the_last_declaration)
{
	REQUIRE(d("A = 1\n[a] [b]") == "decl(w:A | n:1) ann(w:a) ann(w:b)");
	REQUIRE(d("A = 1\n[a,\n b] [c]\n\n[d]\n; note") == "decl(w:A | n:1) ann(w:a ',' w:b) ann(w:c) ann(w:d)");
}

TEST(annotations_stop_at_a_line_that_holds_something_else)
{
	REQUIRE(d("A = 1 [a]\n[b]\nB = 2") == "decl! ann(w:b) decl(w:B | n:2)");
	REQUIRE(d("A = 1\n(x) [a]\n[b]\nB = 2") == "decl! ann(w:b) decl(w:B | n:2)");
	REQUIRE(d("A = 1\n[a] x\n[b]") == "decl! ann(w:b)");
}

TEST(an_annotation_may_follow_a_declaration_with_nothing_after_its_equal_sign)
{
	REQUIRE(d("A =\n[a]\nB = 2") == "decl(w:A | ) ann(w:a) decl(w:B | n:2)");
	REQUIRE(d("A =\n[a]") == "decl(w:A | ) ann(w:a)");
}

TEST(a_square_bracket_inside_a_declaration_or_an_annotation_is_an_error)
{
	for (const auto* source : { "A = 1 [a]", "A = [a]", "A = f(\n[a]\n)", "X[1] = 1", "[a[b]]" })
		REQUIRE(errors(source) == codes{ code::parser_misplaced_annotation });
	REQUIRE(d("A = 1 [a]\nB = 2") == "decl! decl(w:B | n:2)");
}

TEST(an_annotation_may_come_before_other_content_only_before_the_first_declaration)
{
	REQUIRE(d("[a]\nfoo\nX = 1") == "ann(w:a) decl! decl(w:X | n:1)");
	REQUIRE(errors("[a]\nfoo\nX = 1") == codes{ code::parser_unexpected_content });
	REQUIRE(d("[a]\n[b]") == "ann(w:a) ann(w:b)");
}

TEST(an_annotation_with_a_bad_token_is_malformed)
{
	REQUIRE(d("[a$]\nX = 1") == "ann! decl(w:X | n:1)");
	REQUIRE(errors("[a$]\nX = 1") == codes{ code::parser_invalid_ref });
}

// ------------------------------------------------------------ bracket errors

TEST(an_unclosed_bracket_ends_at_the_next_declaration)
{
	REQUIRE(d("A = f(1\nB = 2") == "decl! decl(w:B | n:2)");
	REQUIRE(errors("A = f(1\nB = 2") == codes{ code::parser_unclosed_bracket });
	REQUIRE(d("A = [1\nB = 2\nC = 3") == "decl! decl(w:B | n:2) decl(w:C | n:3)");
	REQUIRE(d("A = 1\nB = f(\nC = 3") == "decl(w:A | n:1) decl! decl(w:C | n:3)");
	REQUIRE(d("A = f(1") == "decl!");
	REQUIRE(d("A = f(1\n2\n3\nB = 2") == "decl! decl(w:B | n:2)");
}

TEST(an_unclosed_bracket_in_a_name_spoils_that_declaration)
{
	REQUIRE(d("f(a = 1\nB = 2") == "decl! decl(w:B | n:2)");
	REQUIRE(errors("f(a = 1\nB = 2") == codes{ code::parser_unclosed_bracket });
	REQUIRE(d("A = 1\nf(a = 1\nB = 2") == "decl(w:A | n:1) decl! decl(w:B | n:2)");
}

TEST(an_unclosed_bracket_is_reported_at_the_opener)
{
	const auto parsed = protospid_parse("A = 1\nB = f(\n  x\nC = 3");
	REQUIRE(parsed.errors.size() == 1);
	REQUIRE(parsed.errors[0].location.line() == 2);
	REQUIRE(parsed.errors[0].location.col() == 6);
}

TEST(an_unclosed_bracket_keeps_the_annotation_of_the_next_declaration)
{
	REQUIRE(d("A = f(1\n[a]\nB = 2") == "decl! ann(w:a) decl(w:B | n:2)");
}

TEST(an_unclosed_annotation_on_the_line_of_x_spoils_that_declaration)
{
	REQUIRE(d("[a X = 1\nB = 2") == "decl! decl(w:B | n:2)");
	REQUIRE(errors("[a X = 1") == codes{ code::parser_unclosed_bracket });
	REQUIRE(d("[a] [b X = 1") == "ann(w:a) decl!");
}

TEST(a_stray_closing_bracket_spoils_only_its_declaration)
{
	REQUIRE(d("A = 1)\nB = 2") == "decl! decl(w:B | n:2)");
	REQUIRE(errors("A = 1)\nB = 2") == codes{ code::parser_stray_bracket });
	REQUIRE(d("A = 1]\nB = 2") == "decl! decl(w:B | n:2)");
	REQUIRE(d("A = 1\nB = 2)") == "decl(w:A | n:1) decl!");
}

TEST(brackets_of_different_kinds_do_not_close_each_other)
{
	REQUIRE(d("A = (1]\nB = 2") == "decl! decl(w:B | n:2)");
	REQUIRE(errors("A = (1]\nB = 2") == codes{ code::parser_mismatched_bracket });
	REQUIRE(d("A = [1)\nB = 2") == "decl! decl(w:B | n:2)");
	REQUIRE(errors("A = (a ] b)") == codes{ code::parser_mismatched_bracket });
}

TEST(a_bracket_problem_is_reported_once)
{
	REQUIRE(errors("A = f(\nB = 2\nC = g(") == codes{ code::parser_unclosed_bracket, code::parser_unclosed_bracket });
}

TEST(every_error_of_a_declaration_is_reported)
{
	const auto parsed = protospid_parse("A = .. ^ $");
	REQUIRE(parsed.out.items.size() == 1);

	auto reported = errors("A = .. ^ $");
	std::ranges::sort(reported);
	auto expected = codes{ code::parser_invalid_range, code::parser_unknown_character, code::parser_invalid_ref };
	std::ranges::sort(expected);
	REQUIRE(reported == expected);
}

// -------------------------------------------------------- malformed declarations

TEST(a_malformed_declaration_keeps_its_place_and_its_text)
{
	const auto  parsed = protospid_parse("A = 1\nFoo^bar = 2\nB = 3");
	const auto& items = parsed.out.items;
	REQUIRE(dump(items) == "decl(w:A | n:1) decl! decl(w:B | n:3)");

	REQUIRE(items[1].is_declaration());
	REQUIRE(items[1].malformed);
	REQUIRE(items[1].contents.empty());
	REQUIRE(items[1].text == "Foo^bar = 2");
	REQUIRE(items[1].loc().line() == 2);
	REQUIRE(items[1].loc().col() == 1);
}

TEST(a_malformed_declaration_of_several_lines_spans_them)
{
	const auto parsed = protospid_parse("A = f(\n  ^\n)\nB = 1");
	REQUIRE(dump(parsed.out.items) == "decl! decl(w:B | n:1)");
	REQUIRE(parsed.out.items[0].text == "A = f(\n  ^\n)");
}

TEST(errors_carry_their_location)
{
	const auto parsed = protospid_parse("A = 1\n  Foo^bar = 2");
	REQUIRE(parsed.errors.size() == 1);
	REQUIRE(parsed.errors[0].location.line() == 2);
	REQUIRE(parsed.errors[0].location.col() == 6);
}

// ------------------------------------------------------- tokens and items

TEST(tokens_carry_the_lexer_token_they_begin_at)
{
	using type = lexer::token::type;

	const auto  parsed = protospid_parse("K = A + B(x) 0x1~Mod.esp ..B $r@s {q} C..D");
	const auto& t = body_of(parsed.out.items.at(0));
	REQUIRE(t.size() == 8);
	REQUIRE(t[0].start.type_ == type::word);
	REQUIRE(t[1].is_symbol(type::plus));
	REQUIRE_FALSE(t[1].is_symbol(type::hyphen));
	REQUIRE(t[1].start.loc.col() == 7);
	REQUIRE(t[2].is<function>());
	REQUIRE(t[2].start.value == "B");
	REQUIRE(t[3].is<form_ref>());
	REQUIRE(t[3].start.value == "0x1");
	REQUIRE(t[4].is<range>());
	REQUIRE(t[4].start.type_ == type::dot);
	REQUIRE(t[5].is<ref>());
	REQUIRE(t[5].start.type_ == type::dollar);
	REQUIRE(t[6].is<block>());
	REQUIRE(t[6].start.type_ == type::l_brace);
	REQUIRE(t[7].is<range>());
	REQUIRE(t[7].start.value == "C");
}

TEST(a_group_and_a_block_start_at_their_bracket)
{
	using type = lexer::token::type;

	const auto  parsed = protospid_parse("K = (A) {B}");
	const auto& t = body_of(parsed.out.items.at(0));
	REQUIRE(t[0].is<group>());
	REQUIRE(t[0].start.type_ == type::l_paren);
	REQUIRE(t[1].is<block>());
	REQUIRE(t[1].start.type_ == type::l_brace);
}

TEST(tokens_remember_the_space_before_them)
{
	const auto  parsed = protospid_parse("X = A  B(C)D\n E");
	const auto& declared = parsed.out.items.at(0);
	REQUIRE(header_of(declared).size() == 1);
	REQUIRE_FALSE(header_of(declared)[0].space_before);

	const auto t = body_of(declared);
	REQUIRE(t.size() == 4);
	REQUIRE(t[0].space_before);
	REQUIRE(t[1].space_before);
	REQUIRE(t[1].is<function>());
	REQUIRE_FALSE(t[2].space_before);
	REQUIRE(t[3].space_before);
}

TEST(the_first_token_of_a_declaration_has_no_space_before_it)
{
	const auto parsed = protospid_parse("A = 1\n   B = 2\n[a] C = 3");
	REQUIRE_FALSE(header_of(parsed.out.items[1])[0].space_before);
	REQUIRE_FALSE(header_of(parsed.out.items[3])[0].space_before);
}

TEST(a_declaration_has_no_space_before_its_first_token_when_it_is_nested)
{
	const auto parsed = protospid_parse("A = 1\nf(x) = 2\n  B..C = 3");
	REQUIRE_FALSE(header_of(parsed.out.items.at(1))[0].as<function>()->name->space_before);
	REQUIRE_FALSE(header_of(parsed.out.items.at(2))[0].as<range>()->from->space_before);
}

TEST(the_first_token_in_a_bracket_remembers_the_space_after_it)
{
	const auto parsed = protospid_parse("K = f(a) g( b) h(\n c)");
	const auto& t = body_of(parsed.out.items.at(0));
	REQUIRE(t.size() == 3);
	REQUIRE_FALSE(t[0].as<function>()->args[0].space_before);
	REQUIRE(t[1].as<function>()->args[0].space_before);
	REQUIRE(t[2].as<function>()->args[0].space_before);
}

TEST(a_line_break_separates_tokens_that_would_touch)
{
	REQUIRE(body("A\nB") == "w:A w:B");
	REQUIRE(body("A..\nB") == "<w:A..> w:B");
	REQUIRE(body("x\n(a)") == "w:x (w:a)");
	REQUIRE(body("0x1\n~Mod.esp") == "!");
}

TEST(tokens_know_their_source_text)
{
	const auto  parsed = protospid_parse(R"(HasPerk(A) = "a b" $x@y 0x1~Mod.esp A..B)");
	const auto& declared = parsed.out.items.at(0);
	const auto  header = header_of(declared);
	const auto  body_tokens = body_of(declared);
	REQUIRE(header[0].text == "HasPerk(A)");
	REQUIRE(body_tokens[0].text == R"("a b")");
	REQUIRE(body_tokens[1].text == "$x@y");
	REQUIRE(body_tokens[2].text == "0x1~Mod.esp");
	REQUIRE(body_tokens[3].text == "A..B");
}

TEST(items_know_their_source_text_and_location)
{
	const auto  parsed = protospid_parse("[a]\nA = 1\n  HasPerk(X) =\n 2 ; note\n");
	const auto& items = parsed.out.items;
	REQUIRE(items.size() == 3);
	REQUIRE(items[0].text == "[a]");
	REQUIRE(items[0].loc().line() == 1);
	REQUIRE(items[1].text == "A = 1");
	REQUIRE(items[2].text == "HasPerk(X) =\n 2");
	REQUIRE(items[2].loc().line() == 3);
	REQUIRE(items[2].loc().col() == 3);
}

TEST(the_lines_are_passed_on)
{
	const auto parsed = protospid_parse("A = 1\nB = 2\n");
	REQUIRE(parsed.out.lines.size() == 2);
	REQUIRE(parsed.out.lines[1] == "B = 2");
}

TEST(tokens_in_inactive_branches_are_skipped)
{
	constexpr auto source = "#if active(Missing.esp)\nFoo^bar = 1\n#endif\nOK = 1\n#if active(Mod.esp)\nYes = 2\n#endif\n";

	const auto env = make_env(fake_data{}.with_plugins({ "Mod.esp" }));
	auto       lexed = lex(source);
	preprocess(lexed, env);

	file_report  report;
	file_context context{ report };
	const auto   out = protospid::parser{}(std::move(lexed), context);

	REQUIRE(report.diagnostics.empty());
	REQUIRE(dump(out.items) == "decl(w:OK | n:1) decl(w:Yes | n:2)");
}

TEST(a_disabled_branch_can_hold_half_a_declaration)
{
	constexpr auto source = "A = 1\n#if active(Missing.esp)\nB = f(\n#endif\nC = 2\n";

	const auto env = make_env(fake_data{});
	auto       lexed = lex(source);
	preprocess(lexed, env);

	file_report  report;
	file_context context{ report };
	const auto   out = protospid::parser{}(std::move(lexed), context);

	REQUIRE(report.diagnostics.empty());
	REQUIRE(dump(out.items) == "decl(w:A | n:1) decl(w:C | n:2)");
}
