// One test per form of a declared syntax: what a line, a pattern, a reader and a default may be.
#include "helpers.h"

#include "protospid/resolver/resolver.h"

#include <testing/testing.h>

using namespace protospid;
using namespace protospid::tests;
using code = diagnostic::code;
using codes = std::vector<code>;

namespace
{
	namespace proto = ::protospid;

	constexpr auto moduleName = "protospid.record_forms";

	template <class Syntax>
	auto parse(std::string text)
	{
		auto         source = std::make_shared<const std::string>(std::move(text));
		file_report  report;
		file_context context{ report };
		auto         out = resolver{ Syntax{} }(protospid::parser{}(lex(*source), context), context);
		return std::tuple{ source, std::move(report.diagnostics), std::move(out) };
	}

	template <class Syntax>
	auto records_of(std::string_view text)
	{
		auto [source, diagnostics, out] = parse<Syntax>(std::string{ text });
		INFO("text: {}", text);
		for (const auto& d : diagnostics)
			INFO("diagnostic: {}", d.message);
		CHECK(diagnostics.empty());
		return std::pair{ source, std::move(out.records) };
	}

	template <class Syntax>
	void expect_error(std::string_view text, code expected)
	{
		auto [source, diagnostics, out] = parse<Syntax>(std::string{ text });
		INFO("text: {}", text);
		codes found;
		for (const auto& d : diagnostics) {
			INFO("diagnostic: {}", d.message);
			found.push_back(d.code_);
		}
		CHECK(found == codes{ expected });
		CHECK(out.records.empty());
	}

	using names = std::vector<std::string>;

	// ------------------------------------------------- built-in types and defaults

	enum class colour
	{
		red,
		green
	};

	constexpr colour to_colour(std::string_view name) { return name == "Red" ? colour::red : colour::green; }

	struct values
	{
		std::string                  name;
		std::int32_t                 number{};
		float                        ratio{};
		bool                         flag{};
		colour                       paint{};
		std::string                  title;
		std::string                  note;
		std::vector<std::string>     tags;
		std::vector<int>             counts;
		std::optional<std::uint32_t> limit;
	};

	using values_record = record<values,
		annotation<&values::name>::primary,
		declaration<"Number", field<&values::number>.otherwise<-5>>,
		declaration<"Ratio", field<&values::ratio>.otherwise<1.5f>>,
		declaration<"Flag", field<&values::flag>.otherwise<true>>,
		declaration<"Paint", field<&values::paint, proto::one_of<to_colour>("Red", "Green")>.otherwise<colour::green>>,
		declaration<"Title", field<&values::title>.otherwise<"none">>,
		declaration<"Note", field<&values::note>.otherwise<>>,
		declaration<"Tags", field<&values::tags>.otherwise<"a", "b">>,
		declaration<"Counts", field<&values::counts>.otherwise<1, 2>>,
		declaration<"Limit", &values::limit>>;

	// ------------------------------------------------- readers

	std::uint32_t total(std::vector<std::uint32_t> all)
	{
		std::uint32_t sum = 0;
		for (const auto value : all)
			sum += value;
		return sum;
	}

	std::string twice(std::string_view text) { return std::string{ text } + std::string{ text }; }

	std::optional<std::uint32_t> even(std::uint32_t value)
	{
		return value % 2 == 0 ? std::optional{ value } : std::nullopt;
	}

	std::size_t size_of(std::span<const protospid::parser::token> tokens) { return tokens.size(); }

	std::size_t size_until(std::span<const protospid::parser::token> tokens, location) { return tokens.size(); }

	struct read
	{
		std::uint32_t total{};
		std::string   twice;
		std::uint32_t even{};
		std::size_t   size{};
		std::size_t   until{};
	};

	using read_record = record<read,
		declaration<"Total", field<&read::total, total>>::primary,
		declaration<"Twice", field<&read::twice, twice>.otherwise<>>,
		declaration<"Even", field<&read::even, even>.otherwise<0>>,
		declaration<"Size", field<&read::size, size_of>.otherwise<0>>,
		declaration<"Until", field<&read::until, size_until>.otherwise<0>>>;

	// ------------------------------------------------- readers of a header

	std::optional<std::size_t> dollars(std::span<const protospid::parser::token> tokens)
	{
		const auto* word = tokens.size() == 1 ? tokens.front().as<protospid::parser::token::word>() : nullptr;
		return word && word->text.starts_with("Gold") ? std::optional{ word->text.size() } : std::nullopt;
	}

	std::optional<std::size_t> silver(std::span<const protospid::parser::token> tokens, location)
	{
		const auto* word = tokens.size() == 1 ? tokens.front().as<protospid::parser::token::word>() : nullptr;
		return word && word->text.starts_with("Silver") ? std::optional{ word->text.size() } : std::nullopt;
	}

	struct coin
	{
		std::optional<std::size_t> gold;
		std::optional<std::size_t> silver;
		std::string                value, other;
	};

	using coin_record = record<coin,
		declaration<field<&coin::gold, dollars>, &coin::value>::primary,
		declaration<field<&coin::silver, silver>, &coin::other>::primary>;

	// ------------------------------------------------- patterns

	std::optional<std::size_t> fragile(std::span<const protospid::parser::token> tokens)
	{
		throw diagnostic::syntax_unexpected(tokens.front().text, tokens.front().loc());
	}

	struct signs
	{
		std::optional<std::size_t> gold, broken;
	};

	using gold_record = record<signs, annotation<field<&signs::gold, dollars>>::primary>;
	using fragile_record = record<signs, annotation<field<&signs::broken, fragile>>::primary>;

	struct patterns
	{
		std::string                name;
		std::optional<std::string> priced;
		std::uint32_t              gold{};
		std::optional<std::string> from, to;
		std::optional<std::string> where;
		std::optional<std::string> left;
		std::uint32_t              count{};
		std::optional<std::string> written;
	};

	using patterns_record = record<patterns,
		annotation<&patterns::name>::primary,
		declaration<proto::call("Price", &patterns::priced), &patterns::gold>,
		declaration<"Route", proto::call("Way", &patterns::from, &patterns::to)>,
		declaration<"At", proto::call("Place", "Home", &patterns::where)>,
		declaration<"Pack", proto::fields<lexer::token::pipe>("Box", proto::call("Of", &patterns::left), &patterns::count)>,
		declaration<"Plain", proto::field<&patterns::written>>>;

	struct entry
	{
		std::string                name;
		std::optional<std::string> key, value, special;
	};

	using entry_record = record<entry,
		annotation<&entry::name>::primary,
		declaration<&entry::key, &entry::value>,
		declaration<"Special", &entry::special>>;

	struct basket
	{
		std::vector<std::string> items;
		std::uint32_t            count{};
	};

	using basket_record = record<basket, declaration<&basket::items, &basket::count>::primary>;

	struct marker
	{
		std::vector<std::string>   tags;
		std::optional<std::string> left, right;
		std::vector<std::string>   seen;
	};

	using tags_record = record<marker, annotation<&marker::tags>::primary, declaration<"Seen", field<&marker::seen>.otherwise<>>::repeatable>;
	using split_record = record<marker, annotation<proto::fields<lexer::token::pipe>(&marker::left, &marker::right)>::primary>;
	using start_record = record<marker,
		annotation<"Start">::primary,
		annotation<proto::call("Tag", &marker::seen)>::repeatable,
		declaration<"Left", &marker::left>>;

	struct near_far
	{
		std::optional<std::vector<std::string>> near, far;
		std::vector<std::string>                what;
	};

	using near_record = record<near_far,
		annotation<"Start">::primary,
		declaration<proto::one_of(proto::call("Near", &near_far::near), proto::call("Far", &near_far::far)), &near_far::what>::repeatable>;

	// ------------------------------------------------- variants

	struct by_gold
	{
		std::uint32_t amount{};
	};

	struct by_barter
	{
		std::vector<std::string> items;
	};

	struct paid
	{
		std::string                                   name;
		std::optional<std::variant<by_gold, by_barter>> cost;
	};

	using paid_record = record<paid,
		annotation<&paid::name>::primary,
		declaration<"Gold", field<&paid::cost>.otherwise<10>.into<&by_gold::amount>>,
		declaration<"Barter", field<&paid::cost>.into<&by_barter::items>>>;

	// ------------------------------------------------- conditions with plain terms, and modifiers

	struct context;

	int level(const context&);

	using calls = functions<function<"Level", level>>;

	struct open
	{
		std::optional<condition> when;
		std::optional<std::string> marked;
	};

	using open_record = record<open, declaration<"When", field<&open::when, expression<calls, terms::allowed>>>::primary>;

	enum class mark
	{
		star
	};

	using marks_used = proto::modifiers<proto::modifier<mark::star, lexer::token::asterisk, proto::side::before, proto::on::word>>;
}

TEST(built_in_types_are_read)
{
	const auto [source, found] = records_of<values_record>(
		"[A]\nNumber = 7\nRatio = 2.5\nFlag = FALSE\nPaint = red\nTitle = Lord\nNote = x\nTags = c\nCounts = 3, 4, 5\nLimit = 9\n");
	REQUIRE(found.size() == 1);
	const auto& v = found[0];
	CHECK(v.number == 7);
	CHECK(v.ratio == 2.5f);
	CHECK_FALSE(v.flag);
	CHECK(v.paint == colour::red);
	CHECK(v.title == "Lord");
	CHECK(v.note == "x");
	CHECK(v.tags == names{ "c" });
	CHECK(v.counts == std::vector<int>{ 3, 4, 5 });
	CHECK(v.limit == 9u);
}

TEST(every_kind_of_default)
{
	const auto [source, found] = records_of<values_record>("[A]\n");
	REQUIRE(found.size() == 1);
	const auto& v = found[0];
	CHECK(v.number == -5);
	CHECK(v.ratio == 1.5f);
	CHECK(v.flag);
	CHECK(v.paint == colour::green);
	CHECK(v.title == "none");
	CHECK(v.note.empty());
	CHECK(v.tags == names{ "a", "b" });
	CHECK(v.counts == std::vector<int>{ 1, 2 });
	CHECK_FALSE(v.limit.has_value());
}

TEST(a_value_of_the_wrong_type)
{
	for (const auto* line : { "Number = x", "Number = 1.5", "Ratio = x", "Flag = 1", "Paint = Blue" })
		expect_error<values_record>(std::string{ "[A]\n" } + line, code::record_invalid_value);
}

TEST(negative_numbers)
{
	const auto [source, found] = records_of<values_record>("[A]\nNumber = -7\nRatio = -2.5\nCounts = -1, 2, {-3, 4}\n");
	REQUIRE(found.size() == 1);
	CHECK(found[0].number == -7);
	CHECK(found[0].ratio == -2.5f);
	CHECK(found[0].counts == std::vector<int>{ -1, 2, -3, 4 });

	expect_error<values_record>("[A]\nLimit = -1", code::record_invalid_value);
	// The sign touches its number, and only a number has one.
	expect_error<values_record>("[A]\nNumber = - 7", code::syntax_unexpected);
	expect_error<values_record>("[A]\nTitle = -Lord", code::syntax_unexpected);
}

TEST(functions_read_values_and_tokens)
{
	const auto [source, found] = records_of<read_record>("Total = 1, 2, 3\nTwice = ab\nEven = 4\nSize = a, b\nUntil = a, b, c\n");
	REQUIRE(found.size() == 1);
	CHECK(found[0].total == 6);
	CHECK(found[0].twice == "abab");
	CHECK(found[0].even == 4);
	CHECK(found[0].size == 3);
	CHECK(found[0].until == 5);

	expect_error<read_record>("Total = 1\nEven = 3", code::record_invalid_value);
}

TEST(a_token_reader_in_a_header_declines_what_is_not_its_own)
{
	const auto [source, found] = records_of<coin_record>("SilverOne = b\nGoldOne = a\n");
	REQUIRE(found.size() == 1);
	CHECK(found[0].gold == 7u);
	CHECK(found[0].silver == 9u);
	expect_error<coin_record>("Bronze = x", code::syntax_unknown_declaration);
}

TEST(calls_in_headers_bodies_and_fields)
{
	const auto [source, found] = records_of<patterns_record>(
		"[A]\nPrice(Ale) = 5\nRoute = Way(x, y)\nAt = Place(home, here)\nPack = box | Of(z) | 2\nPlain = w\n");
	REQUIRE(found.size() == 1);
	const auto& p = found[0];
	CHECK(p.priced == "Ale");
	CHECK(p.gold == 5);
	CHECK(p.from == "x");
	CHECK(p.to == "y");
	CHECK(p.where == "here");
	CHECK(p.left == "z");
	CHECK(p.count == 2);
	CHECK(p.written == "w");
}

TEST(a_pattern_takes_nothing_but_itself)
{
	const std::string before = "[A]\nPrice(Ale) = 5\n";
	for (const auto* line : { "Route = Way(x, y) z", "Route = Way", "Route = Other(x, y)", "At = Place(Away, here)", "Pack = Bag | Of(z) | 2" })
		expect_error<patterns_record>(before + line, code::record_invalid_value);
	expect_error<patterns_record>(before + "Pack = Box | Of(z) | 2 | 3", code::record_invalid_value);
	expect_error<patterns_record>("[A]\nPrice = 5", code::syntax_wrong_header);
	expect_error<patterns_record>(before + "Plain(x) = 5", code::syntax_wrong_header);
}

TEST(words_and_calls_are_tried_before_other_headers)
{
	const auto [source, found] = records_of<entry_record>("[A]\nSpecial = x\nAnything = y\n");
	REQUIRE(found.size() == 1);
	CHECK(found[0].special == "x");
	CHECK(found[0].key == "Anything");
	CHECK(found[0].value == "y");
}

TEST(a_header_can_be_a_list)
{
	const auto [source, found] = records_of<basket_record>("Ale, Bread = 5\n");
	REQUIRE(found.size() == 1);
	CHECK(found[0].items == names{ "Ale", "Bread" });
	CHECK(found[0].count == 5);
}

TEST(annotations_of_every_form)
{
	const auto [tags_source, tags] = records_of<tags_record>("[a, b]\n");
	REQUIRE(tags.size() == 1);
	CHECK(tags[0].tags == names{ "a", "b" });

	const auto [split_source, split] = records_of<split_record>("[a | b]\n[c]\n");
	REQUIRE(split.size() == 2);
	CHECK(split[0].right == "b");
	CHECK(split[1].left == "c");
	CHECK_FALSE(split[1].right.has_value());

	const auto [start_source, start] = records_of<start_record>("[start]\n[Tag(x)]\n[Tag(y)]\nLeft = z\n");
	REQUIRE(start.size() == 1);
	CHECK(start[0].seen == names{ "x", "y" });
}

TEST(an_annotation_with_nothing_under_it_joins_the_record_above)
{
	const auto [source, found] = records_of<start_record>("[Start]\nLeft = z\n[Tag(x)]\n");
	REQUIRE(found.size() == 1);
	CHECK(found[0].seen == names{ "x" });
}

TEST(an_unknown_annotation_skips_the_record_under_it)
{
	expect_error<start_record>("[Start]\n[Nope(1)]\nLeft = z\n", code::record_unknown_annotation);
}

TEST(one_of_calls_in_a_header)
{
	const auto [source, found] = records_of<near_record>("[Start]\nNear(a) = x\nFar(b) = y\nnear(c) = z\n");
	REQUIRE(found.size() == 1);
	CHECK(found[0].near == names{ "a", "c" });
	CHECK(found[0].far == names{ "b" });
	CHECK(found[0].what == names{ "x", "y", "z" });
}

TEST(an_expansion_in_a_call_of_a_header)
{
	const auto [source, found] = records_of<near_record>("[Start]\nNear({a, b}) = x\n");
	REQUIRE(found.size() == 1);
	CHECK(found[0].near == names{ "a", "b" });
	CHECK(found[0].what == names{ "x", "x" });
}

TEST(optional_variants_and_their_defaults)
{
	const auto [source, found] = records_of<paid_record>("[A]\n[B]\nGold = 5\n[C]\nBarter = Ale\n");
	REQUIRE(found.size() == 3);
	CHECK_FALSE(found[0].cost.has_value());
	CHECK(std::get<by_gold>(*found[1].cost).amount == 5);
	CHECK(std::get<by_barter>(*found[2].cost).items == names{ "Ale" });
}

TEST(a_condition_with_plain_terms)
{
	const auto [source, found] = records_of<open_record>("When = Something & Level() > 2\n");
	REQUIRE(found.size() == 1);
	CHECK(found[0].when->kind == expression_op::all);
}

TEST(a_syntax_with_modifiers)
{
	const auto [source, found] = records_of<open_record::with<marks_used>>("When = *Something\n");
	REQUIRE(found.size() == 1);
	const auto* value = found[0].when->as<term>();
	REQUIRE(value != nullptr);
	CHECK(marks_used::before(*value, mark::star));
}

TEST(a_line_of_another_kind_of_record)
{
	expect_error<proto::syntax<start_record, paid_record>>("[Start]\nBarter = Ale\n", code::record_foreign_line);
}

TEST(a_token_reader_of_an_annotation)
{
	const auto [source, found] = records_of<gold_record>("[Gold]\n");
	REQUIRE(found.size() == 1);
	CHECK(found[0].gold == 4u);
	expect_error<gold_record>("[Iron]", code::record_unknown_annotation);
	// What it throws is reported, not let out of the pipeline.
	expect_error<fragile_record>("[x]", code::syntax_unexpected);
}

TEST(an_expansion_in_a_list)
{
	const auto [source, found] = records_of<basket_record>("{Ale, Bread}, Cheese = 1\n");
	REQUIRE(found.size() == 1);
	CHECK(found[0].items == names{ "Ale", "Bread", "Cheese" });

	const auto [values_source, values_found] = records_of<values_record>("[A]\nTags = {x, y}, z\n");
	REQUIRE(values_found.size() == 1);
	CHECK(values_found[0].tags == names{ "x", "y", "z" });
}
