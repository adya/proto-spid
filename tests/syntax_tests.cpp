#include "helpers.h"

#include "protospid/syntax.h"

#include <testing/testing.h>

using namespace protospid;
using namespace protospid::tests;
using code = diagnostic::code;
using codes = std::vector<code>;

namespace
{
	constexpr auto moduleName = "protospid.syntax";

	// Only their signatures matter here: nothing calls them.
	struct context;
	struct form;
	struct skill;
	struct quest;

	bool             has(const context&, form*);
	int              has_count(const context&, form*);
	int              level(const context&);
	float            skill_level(const context&, const skill&);
	std::vector<int> stages(const context&, quest*);
	bool             pair(const context&, form*, const skill&);

	bool roll(const context&, float, marks);
	int  charge(const context&, marks);

	enum class mark
	{
		wildcard,
		chance,
		finality
	};

	using test_modifiers = modifiers<
		modifier<mark::wildcard, lexer::token::asterisk, side::either, on::word>,
		modifier<mark::chance, lexer::token::percent, side::after, on::number>,
		modifier<mark::finality, lexer::token::exclamation, side::after, on::word | on::number | on::form_ref | on::call>>;

	static_assert(function<"Roll", roll>::info.parameters == 1);
	static_assert(function<"Roll", roll>::info.takes_marks);

	using test_functions = functions<
		function<"Has", has>,
		function<"Has", has_count>,
		function<"Level", level>,
		function<"Level", skill_level>,
		function<"Stage", stages>,
		function<"Pair", pair>,
		function<"Roll", roll>,
		function<"Charge", charge>>;

	static_assert(std::same_as<function<"Pair", pair>::parameter_types, type_list<form*, skill>>);

	enum class key
	{
		condition,
		terms,
		value,
		items,
		on,
		on_call,
		numbered,
		raw,
		many,
		many_call
	};

	/// A header `%<number>`.
	std::optional<std::int64_t> numbered_header(std::span<const parser::token> tokens)
	{
		if (tokens.size() != 2 || !tokens[0].is_symbol(lexer::token::percent))
			return std::nullopt;
		const auto* n = tokens[1].as<parser::token::number>();
		return n ? std::optional{ std::get<std::int64_t>(n->value) } : std::nullopt;
	}

	std::size_t count_tokens(std::span<const parser::token> tokens, location)
	{
		return tokens.size();
	}

	using test_syntax = syntax<
		declaration<key::condition, header::keyword<"If">, body::expression<test_functions>>,
		declaration<key::terms, header::keyword<"Terms">, body::expression<test_functions, terms::allowed>>,
		declaration<key::value, header::keyword<"Value">, body::value>,
		declaration<key::items, header::keyword<"Items">, body::list>,
		declaration<key::on, header::keyword<"On">, body::value>,
		declaration<key::on_call, header::call<"On">, body::list>,
		declaration<key::numbered, header::custom<numbered_header>, body::value>,
		declaration<key::raw, header::keyword<"Raw">, body::custom<count_tokens>>,
		declaration<key::many, header::keyword<"Many">, body::list>::repeatable,
		declaration<key::many_call, header::call<"Many">, body::list>::repeatable>::with<test_modifiers>;

	struct read
	{
		std::shared_ptr<const std::string> source;
		std::vector<diagnostic>            diagnostics;
		test_syntax::output                out;
	};

	read parse(std::string text)
	{
		auto         source = std::make_shared<const std::string>(std::move(text));
		file_report  report;
		file_context context{ report };
		auto         out = test_syntax{}(protospid::parser{}(lex(*source), context), context);
		return { source, std::move(report.diagnostics), std::move(out) };
	}

	codes codes_of(const read& r)
	{
		codes result;
		for (const auto& d : r.diagnostics)
			result.push_back(d.code_);
		return result;
	}

	/// The first entry, which has to be a declaration of kind `K` without errors.
	template <key K>
	auto first_of(const read& r)
	{
		// The content lists an annotation, a rejected entry, then the declarations in the order of `key`.
		using kind = std::variant_alternative_t<static_cast<std::size_t>(K) + 2, decltype(test_syntax::entry::content)>;

		REQUIRE(codes_of(r) == codes{});
		REQUIRE(!r.out.entries.empty());
		const auto* found = std::get_if<kind>(&r.out.entries[0].content);
		REQUIRE(found != nullptr);
		return *found;
	}

	/// The first condition of a text without errors.
	syntax_tree condition_of(const read& r)
	{
		REQUIRE(codes_of(r) == codes{});
		REQUIRE(!r.out.entries.empty());
		if (const auto* found = std::get_if<declared<declaration<key::condition, header::keyword<"If">, body::expression<test_functions>>>>(&r.out.entries[0].content))
			return found->body;
		return first_of<key::terms>(r).body;
	}

	term value_of(std::string_view text)
	{
		return first_of<key::value>(parse(std::string{ text })).body;
	}

	std::string text_of(const term& t)
	{
		const auto written = [](const auto& value, mark m, char c) {
			return std::pair{ test_modifiers::before(value, m) ? std::string{ c } : "", test_modifiers::after(value, m) ? std::string{ c } : "" };
		};
		const auto  wildcard = written(t, mark::wildcard, '*');
		const auto  chance = written(t, mark::chance, '%');
		const auto  finality = written(t, mark::finality, '!');
		const auto* hole = t.as<slot>();
		return wildcard.first + (hole ? std::format("${}", hole->index) : t.text) + wildcard.second + chance.second + finality.second;
	}

	std::string dump(const syntax_tree& e)
	{
		using op = expression_op;
		if (e.kind == op::leaf) {
			if (const auto* number = e.as<double>())
				return std::format("{}", *number);
			if (const auto* value = e.as<term>())
				return text_of(*value);
			const auto* c = e.as<call_node>();

			constexpr std::string_view results[] = { "?", "#", "=" };

			std::string out = std::format("{}{}(", test_functions::table[c->function].name, results[static_cast<std::size_t>(c->result_)]);
			for (std::size_t i = 0; i < c->arguments.size(); ++i) {
				if (i > 0)
					out += ' ';
				for (std::size_t j = 0; j < c->arguments[i].size(); ++j)
					out += (j > 0 ? ":" : "") + text_of(c->arguments[i][j]);
			}
			return out + ")" + (test_modifiers::after(*c, mark::finality) ? "!" : "");
		}

		constexpr std::string_view names[] = { "", "any", "all", "not", "add", "sub", "mul", "div", "eq", "lt", "gt", "le", "ge", "each" };

		std::string out = std::format("{}[", names[static_cast<std::size_t>(e.kind)]);
		for (std::size_t i = 0; i < e.children.size(); ++i)
			out += (i > 0 ? " " : "") + dump(e.children[i]);
		return out + "]";
	}

	/// The tree of `If = source`.
	std::string tree(std::string_view source)
	{
		return dump(first_of<key::condition>(parse("If = " + std::string{ source })).body);
	}

	codes errors(std::string_view source)
	{
		return codes_of(parse(std::string{ source }));
	}

	codes condition_errors(std::string_view source)
	{
		return errors("If = " + std::string{ source });
	}
}

// ------------------------------------------------------------- expressions

TEST(a_comma_is_looser_than_and)
{
	REQUIRE(tree("Has(A), Has(B) & Has(C)") == "any[Has?(A) all[Has?(B) Has?(C)]]");
	REQUIRE(tree("(Has(A), Has(B)) & Has(C)") == "all[any[Has?(A) Has?(B)] Has?(C)]");
}

TEST(not_is_looser_than_a_comparison)
{
	REQUIRE(tree("-(Stage(Q) == 1)") == "not[eq[Stage=(Q) 1]]");
	REQUIRE(tree("-(Has(A), Has(B))") == "not[any[Has?(A) Has?(B)]]");
	REQUIRE(tree("Has(A) & -Has(B)") == "all[Has?(A) not[Has?(B)]]");
}

TEST(a_not_of_a_comparison_without_brackets_is_warned_about)
{
	for (const auto* text : { "If = -(Charge()!) > 5", "If = -Stage(Q) == 1" }) {
		INFO("text: {}", text);
		const auto r = parse(text);
		CHECK(codes_of(r) == codes{ code::syntax_unbracketed_not });
		const auto* found = std::get_if<declared<declaration<key::condition, header::keyword<"If">, body::expression<test_functions>>>>(&r.out.entries[0].content);
		REQUIRE(found != nullptr);
		CHECK(found->body.kind == expression_op::negate);
	}
	for (const auto* text : { "If = -(Level() > 5)", "If = -Has(A)", "If = -(Has(A)) & Level() > 5", "If = -(Level()) > 5" }) {
		INFO("text: {}", text);
		CHECK(codes_of(parse(text)) == codes{});
	}
}

TEST(brackets_around_one_thing_change_nothing)
{
	REQUIRE(tree("-(5) < Level()") == tree("-5 < Level()"));
	REQUIRE(tree("(-Has(A)) > 5") == "gt[sub[0 Has#(A)] 5]");
	REQUIRE(tree("((-Has(A))) > 5") == "gt[sub[0 Has#(A)] 5]");
	REQUIRE(tree("5 < (-Has(A))") == "lt[5 sub[0 Has#(A)]]");
	REQUIRE(tree("{-Has(A), 2} < Level()") == "each[any[sub[0 Has#(A)] 2] lt[$0 Level#()]]");
	REQUIRE(tree("Level() > {-Has(A), 2}") == "each[any[sub[0 Has#(A)] 2] gt[Level#() $0]]");
	REQUIRE(tree("(-Has(A)) & Level() > 5") == "all[not[Has?(A)] gt[Level#() 5]]");
}

TEST(multiplication_and_division_bind_before_addition)
{
	REQUIRE(tree("Level() * 2 + 1 > 3") == "gt[add[mul[Level#() 2] 1] 3]");
	REQUIRE(tree("Level() > 1 + 4 / 2 * 3") == "gt[Level#() add[1 mul[div[4 2] 3]]]");
	REQUIRE(tree("(Level() + 1) * 2 > 3") == "gt[mul[add[Level#() 1] 2] 3]");
	REQUIRE(tree("-Level() * -2 > 3") == "gt[mul[sub[0 Level#()] -2] 3]");
	REQUIRE(tree("-(2 + 3) * 4 < Level()") == "lt[mul[sub[0 add[2 3]] 4] Level#()]");
	REQUIRE(tree("-Has(A) / 2 > 0") == "gt[div[sub[0 Has#(A)] 2] 0]");
}

TEST(a_star_is_a_modifier_unless_a_value_follows_it)
{
	// Touching what follows or not.
	for (const auto* text : { "If = Level()*2 > 1", "If = Level() *2 > 1", "If = Level()* 2 > 1", "If = 5*Level() > 1" }) {
		INFO("text: {}", text);
		CHECK(codes_of(parse(text)) == codes{});
	}
	REQUIRE(tree("Level() > 5*2") == "gt[Level#() mul[5 2]]");
	REQUIRE(dump(condition_of(parse("Terms = Guard* & *Guard"))) == "all[Guard* *Guard]");
	// A number with a modifier that only words take is a word: any word ending with "5".
	REQUIRE(dump(condition_of(parse("Terms = -*5"))) == "not[*5]");
	REQUIRE(value_of("Value = *5").as<parser::token::word>() != nullptr);
	REQUIRE(value_of("Value = 5*").as<parser::token::word>() != nullptr);
}

TEST(math_is_done_before_comparing)
{
	REQUIRE(tree("Level(Sneak) >= Level() + 5 - 1") == "ge[Level#(Sneak) sub[add[Level#() 5] 1]]");
	REQUIRE(tree("(Level() + 1) <= 2.5") == "le[add[Level#() 1] 2.5]");
}

TEST(a_minus_after_an_operator_is_a_negative_number)
{
	REQUIRE(tree("Level() > -5") == "gt[Level#() -5]");
	REQUIRE(tree("Level() < 5 - -3") == "lt[Level#() sub[5 -3]]");
}

TEST(a_minus_in_front_of_a_number_is_its_sign)
{
	REQUIRE(tree("-5 < Level()") == "lt[-5 Level#()]");
	REQUIRE(tree("Level() > 1 & -2 < Level()") == "all[gt[Level#() 1] lt[-2 Level#()]]");
	REQUIRE(tree("Level() > {-1, -2}") == "each[any[-1 -2] gt[Level#() $0]]");
}

TEST(a_minus_in_front_of_arithmetic_negates_the_value)
{
	REQUIRE(tree("-(5 + 3) < Level()") == "lt[sub[0 add[5 3]] Level#()]");
	REQUIRE(tree("Level() > -(5 + 3)") == "gt[Level#() sub[0 add[5 3]]]");
	REQUIRE(tree("Level() > -(Level() - 1) + 2") == "gt[Level#() add[sub[0 sub[Level#() 1]] 2]]");
	REQUIRE(tree("-(-(5)) < Level()") == "lt[5 Level#()]");
}

TEST(a_minus_in_front_of_a_number_function_negates_its_value)
{
	REQUIRE(tree("-Level() > 5") == "gt[sub[0 Level#()] 5]");
	REQUIRE(tree("-(Level()) > 5") == "gt[sub[0 Level#()] 5]");
	REQUIRE(tree("Level() > -Level(Sneak)") == "gt[Level#() sub[0 Level#(Sneak)]]");
	// `Has` answers yes or no too: it is a number only where it is compared.
	REQUIRE(tree("-Has(A) > 5") == "gt[sub[0 Has#(A)] 5]");
	REQUIRE(tree("-Has(A)") == "not[Has?(A)]");
	REQUIRE(tree("-Charge()! > 5") == "gt[sub[0 Charge#()!] 5]");
	REQUIRE(tree("Level() > -Charge()!") == "gt[Level#() sub[0 Charge#()!]]");
}

TEST(a_minus_in_front_of_anything_else_is_not)
{
	// Modifiers don't change what a sign means, brackets make it "not".
	REQUIRE(value_of("Value = -23%").text == "-23");
	REQUIRE(dump(condition_of(parse("Terms = -(23%) & -*A"))) == "all[not[23%] not[*A]]");
	REQUIRE(tree("-(Charge()! > 5)") == "not[gt[Charge#()! 5]]");
	REQUIRE(tree("-Has(A)") == "not[Has?(A)]");
	REQUIRE(tree("-(Level() > 5)") == "not[gt[Level#() 5]]");
	REQUIRE(tree("-(Has(A)) & Has(B)") == "all[not[Has?(A)] Has?(B)]");
}

TEST(how_a_call_is_used_picks_its_version)
{
	REQUIRE(tree("Has(A)") == "Has?(A)");
	REQUIRE(tree("Has(A) > 5") == "gt[Has#(A) 5]");
	REQUIRE(tree("Stage(Q) == 20") == "eq[Stage=(Q) 20]");
	REQUIRE(tree("20 == Stage(Q)") == "eq[20 Stage=(Q)]");
}

TEST(function_names_are_case_insensitive)
{
	REQUIRE(tree("LEVEL() == 1") == "eq[Level#() 1]");
}

TEST(an_argument_may_be_qualified)
{
	REQUIRE(tree("Level(group:skill) > 1") == "gt[Level#(group:skill) 1]");
	REQUIRE(tree(R"(Level("My Group":"My Skill") > 1)") == R"(gt[Level#("My Group":"My Skill") 1])");
	REQUIRE(tree("Pair(0x1~Mod.esp, B)") == "Pair?(0x1~Mod.esp B)");
}

TEST(a_call_knows_its_function_and_where_it_is)
{
	const auto  r = parse("If = Pair(A, B)");
	const auto  found = first_of<key::condition>(r);
	const auto* c = found.body.as<call_node>();
	REQUIRE(c != nullptr);
	REQUIRE(test_functions::table[c->function].parameters == 2);
	REQUIRE(c->loc.col() == 6);
}

TEST(a_tree_outlives_its_source)
{
	auto found = first_of<key::condition>(parse("If = Has(Armsman)"));
	REQUIRE(dump(found.body) == "Has?(Armsman)");
}

TEST(plain_terms_are_conditions_only_where_allowed)
{
	REQUIRE(dump(first_of<key::terms>(parse("Terms = *Guard* & -0x800 & 'Level'")).body) == "all[*Guard* not[0x800] 'Level']");
	REQUIRE(condition_errors("Guard") == codes{ code::syntax_not_a_condition });
	REQUIRE(condition_errors("Level") == codes{ code::syntax_bare_function });
}

TEST(a_plain_term_that_names_a_function_is_warned_about)
{
	const auto r = parse("Terms = Level");
	REQUIRE(codes_of(r) == codes{ code::syntax_ambiguous_term });
	REQUIRE(std::holds_alternative<declared<declaration<key::terms, header::keyword<"Terms">, body::expression<test_functions, terms::allowed>>>>(r.out.entries[0].content));
}

TEST(expression_errors)
{
	REQUIRE(condition_errors("") == codes{ code::syntax_missing_operand });
	REQUIRE(condition_errors("Has(A) &") == codes{ code::syntax_missing_operand });
	REQUIRE(condition_errors("Has(A),, Has(B)") == codes{ code::syntax_missing_operand });
	REQUIRE(condition_errors("()") == codes{ code::syntax_missing_operand });
	REQUIRE(condition_errors("Has(A) Has(B)") == codes{ code::syntax_unexpected });
	REQUIRE(condition_errors("Has(A) | Has(B)") == codes{ code::syntax_unexpected });
	REQUIRE(condition_errors("Level() > 1..5") == codes{ code::syntax_unexpected });
	REQUIRE(condition_errors("Nope(A)") == codes{ code::syntax_unknown_function });
	REQUIRE(condition_errors("Has(A, B)") == codes{ code::syntax_argument_count });
	REQUIRE(condition_errors("Has()") == codes{ code::syntax_argument_count });
	REQUIRE(condition_errors("Has(A,)") == codes{ code::syntax_empty_item });
	REQUIRE(condition_errors("Has(A B)") == codes{ code::syntax_unexpected });
	REQUIRE(condition_errors("1 < Level() < 5") == codes{ code::syntax_chained_comparison });
	REQUIRE(condition_errors("Stage(Q) > 5") == codes{ code::syntax_not_comparable });
	REQUIRE(condition_errors("Stage(Q) == Stage(P)") == codes{ code::syntax_not_comparable });
	REQUIRE(condition_errors("Pair(A, B) == 1") == codes{ code::syntax_not_comparable });
	REQUIRE(condition_errors("Level()") == codes{ code::syntax_needs_comparison });
	REQUIRE(condition_errors("Stage(Q)") == codes{ code::syntax_needs_comparison });
	REQUIRE(condition_errors("Level() + 1") == codes{ code::syntax_unused_math });
	REQUIRE(condition_errors("5") == codes{ code::syntax_unused_math });
	REQUIRE(condition_errors("(Has(A), Has(B)) + 1 > 0") == codes{ code::syntax_logic_in_math });
	REQUIRE(condition_errors("(Level() > 1) == 2") == codes{ code::syntax_logic_in_math });
}

TEST(a_declaration_reports_its_first_error_and_the_next_ones_are_read)
{
	const auto r = parse("If = Nope(A) & Other(B)\nValue = X");
	REQUIRE(codes_of(r) == codes{ code::syntax_unknown_function });
	REQUIRE(r.out.entries.size() == 2);
	REQUIRE(std::holds_alternative<rejected>(r.out.entries[0].content));
	REQUIRE_FALSE(std::holds_alternative<rejected>(r.out.entries[1].content));
}

TEST(a_missing_operand_at_the_end_is_located_after_the_body)
{
	const auto r = parse("If = Has(A) &");
	REQUIRE(r.diagnostics.size() == 1);
	REQUIRE(r.diagnostics[0].location.col() == 14);
}

// ------------------------------------------------------------- declarations

TEST(annotations_and_malformed_items_keep_their_place)
{
	const auto r = parse("[a]\nValue = ^\nValue = 1");
	REQUIRE(r.out.entries.size() == 3);
	REQUIRE(std::holds_alternative<annotation>(r.out.entries[0].content));
	REQUIRE(std::holds_alternative<rejected>(r.out.entries[1].content));
	REQUIRE(r.out.entries[2].item == 2);
}

TEST(values_and_lists)
{
	REQUIRE(first_of<key::value>(parse("value = 0x1~Mod.esp")).body.text == "0x1~Mod.esp");

	const auto items = first_of<key::items>(parse("Items = A, *B*, 3")).body;
	REQUIRE(items.size() == 3);
	REQUIRE(test_modifiers::before(items[1], mark::wildcard));
	REQUIRE(test_modifiers::after(items[1], mark::wildcard));

	REQUIRE(errors("Value =") == codes{ code::syntax_missing_operand });
	REQUIRE(errors("Value = A, B") == codes{ code::syntax_unexpected });
	REQUIRE(errors("Value = >A") == codes{ code::syntax_unexpected });
	REQUIRE(errors("Items = A,") == codes{ code::syntax_empty_item });
	REQUIRE(errors("Items = A,,B") == codes{ code::syntax_empty_item });
	REQUIRE(errors("Items = A B") == codes{ code::syntax_unexpected });
}

TEST(a_name_can_be_both_a_keyword_and_a_call)
{
	REQUIRE(first_of<key::on>(parse("On = A")).body.text == "A");

	const auto found = first_of<key::on_call>(parse("On(x, g:y) = A, B"));
	REQUIRE(found.header.size() == 2);
	REQUIRE(found.header[1].size() == 2);
	REQUIRE(found.body.size() == 2);
}

TEST(custom_headers_and_bodies)
{
	REQUIRE(first_of<key::numbered>(parse("%5 = A")).header == 5);
	REQUIRE(first_of<key::raw>(parse("Raw = a, b & c")).body == 5);
}

TEST(header_errors)
{
	REQUIRE(errors("Nope = 1") == codes{ code::syntax_unknown_declaration });
	REQUIRE(errors("Nope(x) = 1") == codes{ code::syntax_unknown_declaration });
	REQUIRE(errors("Value(x) = 1") == codes{ code::syntax_wrong_header });
	REQUIRE(errors("Value x = 1") == codes{ code::syntax_unexpected });
	REQUIRE(errors("\"Value\" = 1") == codes{ code::syntax_unexpected });
	REQUIRE(errors(", = 1") == codes{ code::syntax_unexpected });
}

// ------------------------------------------------------------- expansions

TEST(an_expansion_repeats_the_smallest_condition_around_it)
{
	REQUIRE(tree("Has({A, B})") == "each[any[A B] Has?($0)]");
	REQUIRE(tree("-Has({A, B}) & Has(C)") == "all[not[each[any[A B] Has?($0)]] Has?(C)]");
	REQUIRE(tree("Has({A, B & -C}) > {1, 5}") == "each[any[A all[B not[C]]] each[any[1 5] gt[Has#($0) $1]]]");
	REQUIRE(tree("(Level({a, b}) + 1) > 2") == "each[any[a b] gt[add[Level#($0) 1] 2]]");
	REQUIRE(tree("Level() > {Level(a) & 3}") == "each[all[Level#(a) 3] gt[Level#() $0]]");
	REQUIRE(tree("Stage(Q) == {10, 20}") == "each[any[10 20] eq[Stage=(Q) $0]]");
	REQUIRE(tree("Pair({A, B}, {C, D})") == "each[any[A B] each[any[C D] Pair?($0 $1)]]");
}

TEST(an_expansion_in_a_name_builds_names)
{
	REQUIRE(tree("Has(Arms{20, -40})") == "each[any[Arms20 not[Arms40]] Has?($0)]");
	REQUIRE(tree("Has(A{1 & 2}_{x, y})") == "each[all[any[A1_x A1_y] any[A2_x A2_y]] Has?($0)]");
	REQUIRE(tree("Has({B{1, 2}, C})") == "each[any[any[B1 B2] C] Has?($0)]");
	REQUIRE(tree("Level({g, h}:skill) > 1") == "each[any[g h] gt[Level#($0:skill) 1]]");
}

TEST(expansions_of_plain_terms)
{
	REQUIRE(dump(first_of<key::terms>(parse("Terms = {A, B} & C")).body) == "all[each[any[A B] $0] C]");
}

TEST(expansions_are_written_out_in_lists)
{
	const auto items = first_of<key::items>(parse("Items = {A, B}, T{1, 2}, {800, 0x801}~My.esp")).body;
	REQUIRE(items.size() == 6);
	REQUIRE(items[3].text == "T2");
	const auto* form = items[4].as<parser::token::form_ref>();
	REQUIRE(form != nullptr);
	REQUIRE(form->id == 0x800);
	REQUIRE(form->owner.has_value());
}

TEST(a_plugin_knows_where_it_is)
{
	for (const auto* source : { "Value = 0x800~My.esp", "Items = {800}~My.esp", "Value = My.esp" }) {
		const auto r = parse(source);
		REQUIRE(codes_of(r) == codes{});
		const auto& contents = r.out.items[0].contents;
		const auto& last = contents.back();

		const parser::token::plugin* found = last.as<parser::token::plugin>();
		if (const auto* form = last.as<parser::token::form_ref>())
			found = &*form->owner;
		else if (const auto* shared = last.as<parser::token::expanding_form_ref>())
			found = &shared->owner;
		REQUIRE(found != nullptr);
		REQUIRE(found->loc.col() == std::string_view{ source }.find("My.esp") + 1);
	}
}

TEST(a_header_expansion_writes_several_declarations)
{
	const auto r = parse("{Many, Many} = A\nMa{ny}({x, y}) = B");
	REQUIRE(codes_of(r) == codes{});
	REQUIRE(r.out.entries.size() == 4);
	REQUIRE(r.out.entries[0].item == r.out.entries[1].item);
	REQUIRE(r.out.entries[2].item == 1);
	REQUIRE(r.out.entries[3].item == 1);
}

TEST(expansion_errors)
{
	REQUIRE(condition_errors("Has({})") == codes{ code::syntax_empty_expansion });
	REQUIRE(condition_errors("Has(A{,2})") == codes{ code::syntax_empty_item });
	REQUIRE(condition_errors("{Has(A), Has(B)}") == codes{ code::syntax_expansion_not_allowed });
	REQUIRE(condition_errors("{A, B}") == codes{ code::syntax_expansion_not_allowed });
	REQUIRE(condition_errors("{Has, Level}(x)") == codes{ code::syntax_expansion_not_allowed });
	REQUIRE(condition_errors("Has(^{A, B})") == codes{ code::parser_unknown_character });
	REQUIRE(condition_errors("Has({{A}})") == codes{ code::syntax_expansion_nesting });
	REQUIRE(condition_errors("Level() > {Level(T{1})}") == codes{ code::syntax_expansion_nesting });
	REQUIRE(condition_errors("Has({A + B})") == codes{ code::syntax_expansion_content });
	REQUIRE(condition_errors("Has(0x80{1, 2})") == codes{ code::syntax_expansion_content });
	REQUIRE(condition_errors("Has({Sword}~My.esp)") == codes{ code::syntax_expansion_content });
	REQUIRE(condition_errors("Level() > {A}") == codes{ code::syntax_not_comparable });
	REQUIRE(condition_errors("Level() > {Has}") == codes{ code::syntax_bare_function });
	REQUIRE(errors("Value = T{1, 2}") == codes{ code::syntax_expansion_not_allowed });
	REQUIRE(errors("Items = {A & B}") == codes{ code::syntax_expansion_content });
	REQUIRE(errors("{Value} = 1") == codes{ code::syntax_not_repeatable });
	REQUIRE(errors("{Many, Nope} = A") == codes{ code::syntax_unknown_declaration });
}

TEST(a_declaration_with_a_bad_copy_is_rejected_whole)
{
	const auto r = parse("{Many, Value} = A");
	REQUIRE(r.out.entries.size() == 1);
	REQUIRE(std::holds_alternative<rejected>(r.out.entries[0].content));
}

// ------------------------------------------------------------- modifiers

TEST(modifiers_are_recorded_on_terms)
{
	const auto items = first_of<key::items>(parse("Items = *A, 'B C'*, 23%!")).body;
	REQUIRE(items.size() == 3);
	REQUIRE(text_of(items[0]) == "*A");
	REQUIRE(text_of(items[1]) == "'B C'*");
	REQUIRE(text_of(items[2]) == "23%!");
	REQUIRE(dump(first_of<key::terms>(parse("Terms = -23% & *A!")).body) == "all[-23% *A!]");
	REQUIRE(tree("Has(*A)") == "Has?(*A)");
}

TEST(modifiers_go_on_calls_that_take_marks)
{
	REQUIRE(tree("Roll(50)!") == "Roll?(50)!");
	REQUIRE(tree("-Roll(50)! & Roll(5)") == "all[not[Roll?(50)!] Roll?(5)]");
}

TEST(modifiers_on_an_expansion_go_on_every_value)
{
	REQUIRE(tree("Has(*{A, B}!)") == "each[any[*A! *B!] Has?($0)]");
	REQUIRE(tree("Has(*Arm{1, 2})") == "each[any[*Arm1 *Arm2] Has?($0)]");
	REQUIRE(dump(first_of<key::terms>(parse("Terms = {10, 20}%")).body) == "each[any[10% 20%] $0]");

	const auto items = first_of<key::items>(parse("Items = *{A, B*}, {800}~My.esp!")).body;
	REQUIRE(items.size() == 3);
	REQUIRE(text_of(items[1]) == "*B*");
	REQUIRE(test_modifiers::after(items[2], mark::finality));
}

TEST(modifier_errors)
{
	const codes wrong{ code::syntax_wrong_modifier };
	REQUIRE(errors("Value = %5") == wrong);
	REQUIRE(errors("Value = A!!") == wrong);
	REQUIRE(errors("Value = A%") == wrong);
	REQUIRE(errors("Items = *{*A}") == wrong);
	REQUIRE(condition_errors("Has(A)!") == wrong);
	REQUIRE(condition_errors("*Roll(1)") == wrong);
	REQUIRE(condition_errors("Has(A{*B})") == codes{ code::syntax_expansion_content });
	REQUIRE(condition_errors("Level() > 5%") == codes{ code::syntax_not_comparable });
	REQUIRE(condition_errors("(Has(A))!") == codes{ code::syntax_unexpected });
	REQUIRE(errors("Value = A !") == codes{ code::syntax_unexpected });
}
