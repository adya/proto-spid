#include "helpers.h"

#include "protospid/resolver/resolver.h"

#include <testing/testing.h>

using namespace protospid;
using namespace protospid::tests;
using code = diagnostic::code;
using codes = std::vector<code>;

namespace record_tests
{
	/// A form of the fake world: `Ale`, `Bread` and `Cheese` are items, `Flames` is a spell.
	struct item_form
	{
		std::string_view name;
	};

	struct spell_form
	{
		std::string_view name;
	};

	inline item_form  ale{ "Ale" };
	inline item_form  bread{ "Bread" };
	inline item_form  cheese{ "Cheese" };
	inline spell_form flames{ "Flames" };
}

namespace protospid
{
	template <>
	struct parameter<record_tests::item_form*>
	{
		static std::expected<record_tests::item_form*, std::string> resolve(const argument& value)
		{
			const auto name = detail::written(value);
			for (auto* form : { &record_tests::ale, &record_tests::bread, &record_tests::cheese }) {
				if (utils::iequals(form->name, name))
					return form;
			}
			return std::unexpected("Unknown form '" + name + "'");
		}
	};

	template <>
	struct parameter<record_tests::spell_form*>
	{
		static std::expected<record_tests::spell_form*, std::string> resolve(const argument& value)
		{
			const auto name = detail::written(value);
			if (utils::iequals(record_tests::flames.name, name))
				return &record_tests::flames;
			return std::unexpected("Unknown form '" + name + "'");
		}
	};
}

namespace
{
	namespace proto = ::protospid;
	using namespace record_tests;

	constexpr auto moduleName = "protospid.records";

	struct context;

	bool has(const context&, item_form*);
	int  level(const context&);

	using conditions = functions<function<"Has", has>, function<"Level", level>>;

	struct shop
	{
		std::string                name;
		std::uint32_t              from{}, to{};
		std::vector<std::string>   days;
		std::vector<item_form*>    sells;
		std::optional<condition>   when;
		std::optional<std::string> owner;
		bool                       rare{};
	};

	using shop_record = record<shop,
		annotation<&shop::name>::primary,
		annotation<"Rare", field<&shop::rare>.otherwise<false>>,
		annotation<proto::call("Owner", &shop::owner)>,
		declaration<proto::call("Open", &shop::from, field<&shop::to>.otherwise<20>), &shop::days>,
		declaration<"Sells", field<&shop::sells>.otherwise<>>::repeatable,
		declaration<"When", field<&shop::when, expression<conditions>>>::repeatable>;

	enum class hint
	{
		any,
		item
	};

	constexpr hint to_hint(std::string_view name)
	{
		return name == "Item" ? hint::item : hint::any;
	}

	std::expected<std::uint32_t, std::string> positive(std::uint32_t value)
	{
		if (value == 0)
			return std::unexpected("Expected at least 1");
		return value;
	}

	struct drop
	{
		bool                     rare{};
		located<hint>            written;
		std::vector<item_form*>  items;
		std::uint32_t            count{};
		std::optional<condition> filter;
	};

	using drop_record = record<drop,
		annotation<"Rare", field<&drop::rare>.otherwise<false>>,
		declaration<field<&drop::written, proto::one_of<to_hint>("Loot", "Item")>,
			fields<lexer::token::pipe>(
				&drop::items,
				field<&drop::count, positive>.otherwise<1>,
				variadic(field<&drop::filter, expression<conditions>>))>::primary>;

	struct gold_cost
	{
		std::uint32_t amount{};
	};

	struct barter_cost
	{
		std::vector<item_form*> items;
	};

	struct stall
	{
		std::string                          name;
		std::variant<gold_cost, barter_cost> cost;
	};

	using stall_record = record<stall,
		annotation<&stall::name>::primary,
		declaration<"Gold", field<&stall::cost>.into<&gold_cost::amount>>,
		declaration<"Barter", field<&stall::cost>.into<&barter_cost::items>>>;

	struct trade
	{
		item_form*                               give{};
		item_form*                               take{};
		std::optional<std::vector<std::string>>  notes;
		std::optional<std::variant<item_form*, spell_form*>> bonus;
	};

	using trade_record = record<trade,
		declaration<"Give", &trade::give>::primary,
		declaration<"Take", &trade::take>::primary,
		declaration<proto::one_of("Bonus", "Extra"), &trade::bonus>,
		declaration<"Note", &trade::notes>::repeatable>;

	struct plain
	{
		std::string name;
		std::string value;
	};

	using plain_record = record<plain,
		declaration<&plain::name, &plain::value>::primary>;

	template <class Value>
	struct result
	{
		std::shared_ptr<const std::string> source;
		std::vector<diagnostic>            diagnostics;
		resolved<Value>                    out;
	};

	template <class Syntax>
	auto parse(std::string text)
	{
		auto         source = std::make_shared<const std::string>(std::move(text));
		file_report  report;
		file_context context{ report };
		auto         out = resolver{ Syntax{} }(protospid::parser{}(lex(*source), context), context);
		using value_type = typename decltype(out.records)::value_type;
		return result<value_type>{ source, std::move(report.diagnostics), std::move(out) };
	}

	template <class Result>
	codes codes_of(const Result& r)
	{
		codes found;
		for (const auto& d : r.diagnostics)
			found.push_back(d.code_);
		return found;
	}

	template <class Result>
	auto only(const Result& r)
	{
		for (const auto& d : r.diagnostics)
			INFO("diagnostic: {}", d.message);
		REQUIRE(codes_of(r) == codes{});
		REQUIRE(r.out.records.size() == 1);
		return r.out.records[0];
	}

	template <class Syntax>
	void expect_skipped(std::string_view text, code expected)
	{
		INFO("text: {}", text);
		const auto r = parse<Syntax>(std::string{ text });
		CHECK(codes_of(r) == codes{ expected });
		CHECK(r.out.records.empty());
		CHECK(r.out.skipped == 1);
	}
}

TEST(a_section_fills_one_struct)
{
	const auto found = only(parse<shop_record>(
		"[Riverside]\n"
		"Open(8, 22) = Monday, Friday\n"
		"Sells = Bread, Ale\n"
		"sells = Cheese\n"
		"When = Level() > 10\n"
		"When = Has(Ale)\n"));

	REQUIRE(found.name == "Riverside");
	REQUIRE(found.from == 8);
	REQUIRE(found.to == 22);
	REQUIRE(found.days == std::vector<std::string>{ "Monday", "Friday" });
	REQUIRE(found.sells == std::vector<item_form*>{ &bread, &ale, &cheese });
	REQUIRE_FALSE(found.rare);
	REQUIRE_FALSE(found.owner.has_value());
	REQUIRE(found.when.has_value());
	REQUIRE(found.when->kind == expression_op::all);
	REQUIRE(found.when->children.size() == 2);

	const auto* second = found.when->children[1].as<bound_call>();
	REQUIRE(second != nullptr);
	REQUIRE(std::any_cast<item_form*>(second->arguments[0]) == &ale);
}

TEST(defaults_and_annotations)
{
	const auto found = only(parse<shop_record>("[A]\n[Rare]\n[Owner(Lucan)]\nOpen(8) = Monday\n"));
	REQUIRE(found.to == 20);
	REQUIRE(found.rare);
	REQUIRE(found.owner == "Lucan");
	REQUIRE(found.sells.empty());
}

TEST(each_primary_line_starts_a_record)
{
	const auto r = parse<shop_record>("[A]\nOpen(1) = X\n[B]\nOpen(2) = Y\n");
	REQUIRE(codes_of(r) == codes{});
	REQUIRE(r.out.records.size() == 2);
	REQUIRE(r.out.records[1].name == "B");
	REQUIRE(r.out.records[1].from == 2);
}

TEST(record_errors)
{
	expect_skipped<shop_record>("[A]\n", code::record_missing_value);
	expect_skipped<shop_record>("[A]\nOpen(1) = X\nOpen(2) = Y\n", code::record_duplicate_line);
	expect_skipped<shop_record>("[A]\nOpen(1, 2, 3) = X\n", code::syntax_argument_count);
	expect_skipped<shop_record>("[A]\nOpen() = X\n", code::syntax_argument_count);
	expect_skipped<shop_record>("[A]\nOpen(x) = X\n", code::record_invalid_value);
	expect_skipped<shop_record>("[A]\nOpen(1) = X\nSells = Wine\n", code::record_invalid_value);
	expect_skipped<shop_record>("[A]\nOpen(1) = X\nWhen = Has(Wine)\n", code::record_invalid_value);
	expect_skipped<shop_record>("[A]\nOpen(1) = X\nNope = 1\n", code::syntax_unknown_declaration);
	expect_skipped<shop_record>("[a, b]\nOpen(1) = X\n", code::syntax_unexpected);
}

TEST(a_line_needs_its_record)
{
	const auto r = parse<shop_record>("Sells = Ale\n[A]\nOpen(1) = X\n");
	REQUIRE(codes_of(r) == codes{ code::record_expected_primary });
	REQUIRE(r.out.records.size() == 1);
}

TEST(every_bad_name_of_a_record_is_reported)
{
	const auto r = parse<shop_record>("[A]\nOpen(1) = X\nSells = Wine, Ale, Mead\n");
	REQUIRE(codes_of(r) == codes{ code::record_invalid_value, code::record_invalid_value });
	REQUIRE(r.out.records.empty());
}

TEST(expansions_in_a_condition_look_every_name_up)
{
	const auto found = only(parse<shop_record>("[A]\nOpen(1) = X\nWhen = Has({Ale, Bread})\n"));
	REQUIRE(found.when->kind == expression_op::each);
	const auto& choices = found.when->children[0];
	REQUIRE(choices.children.size() == 2);
	REQUIRE(std::any_cast<item_form*>(*choices.children[1].as<std::any>()) == &bread);

	expect_skipped<shop_record>("[A]\nOpen(1) = X\nWhen = Has({Ale, Wine})\n", code::record_invalid_value);
}

TEST(a_line_split_into_fields)
{
	const auto r = parse<drop_record>(
		"[Rare]\n"
		"Loot = Bread, Ale | 3 | Level() > 10 | Has(Ale)\n"
		"Item = Cheese\n"
		"Item = Cheese || Level() > 1\n");

	REQUIRE(codes_of(r) == codes{});
	REQUIRE(r.out.records.size() == 3);

	const auto& first = r.out.records[0];
	REQUIRE(first.rare);
	REQUIRE(first.written.value == hint::any);
	REQUIRE(first.written.loc.line() == 2);
	REQUIRE(first.items.size() == 2);
	REQUIRE(first.count == 3);
	REQUIRE(first.filter->kind == expression_op::all);

	REQUIRE_FALSE(r.out.records[1].rare);
	REQUIRE(r.out.records[1].written.value == hint::item);
	REQUIRE(r.out.records[1].count == 1);
	REQUIRE_FALSE(r.out.records[1].filter.has_value());
	REQUIRE(r.out.records[2].filter.has_value());
}

TEST(field_errors)
{
	expect_skipped<drop_record>("Loot = Ale | 0", code::record_invalid_value);
	expect_skipped<drop_record>("Loot = | 2", code::record_missing_value);

	// A line nothing declares makes no record to skip.
	const auto r = parse<drop_record>("Loto = Ale");
	CHECK(codes_of(r) == codes{ code::syntax_unknown_declaration });
	CHECK(r.out.records.empty());
}

TEST(lines_of_different_alternatives_exclude_each_other)
{
	const auto r = parse<stall_record>("[A]\nGold = 50\n[B]\nBarter = Ale, Bread\n");
	REQUIRE(codes_of(r) == codes{});
	REQUIRE(r.out.records.size() == 2);
	REQUIRE(std::get<gold_cost>(r.out.records[0].cost).amount == 50);
	REQUIRE(std::get<barter_cost>(r.out.records[1].cost).items.size() == 2);

	expect_skipped<stall_record>("[A]\nGold = 50\nBarter = Ale\n", code::record_exclusive_line);
	expect_skipped<stall_record>("[A]\n", code::record_missing_value);
}

TEST(any_of_several_primaries_starts_a_record)
{
	const auto r = parse<trade_record>(
		"Give = Ale\nTake = Bread\nExtra = Flames\nNote = a\nNote = b\n"
		"Take = Cheese\nGive = Ale\nBonus = Bread\n");

	REQUIRE(codes_of(r) == codes{});
	REQUIRE(r.out.records.size() == 2);
	REQUIRE(std::get<spell_form*>(*r.out.records[0].bonus) == &flames);
	REQUIRE(r.out.records[0].notes->size() == 2);
	REQUIRE(r.out.records[1].take == &cheese);
	REQUIRE(std::get<item_form*>(*r.out.records[1].bonus) == &bread);
}

TEST(an_expansion_in_a_header_writes_several_lines)
{
	const auto r = parse<trade_record>("Give = Ale\nTake = Bread\nBonus = Ale\nNo{te, te} = x\n");
	REQUIRE(codes_of(r) == codes{});
	REQUIRE(only(r).notes->size() == 2);

	expect_skipped<trade_record>("Give = Ale\n{Take} = Bread\n", code::syntax_not_repeatable);
}

TEST(a_header_can_be_a_value)
{
	const auto r = parse<plain_record>("A = B\nC = D\n");
	REQUIRE(codes_of(r) == codes{});
	REQUIRE(r.out.records.size() == 2);
	REQUIRE(r.out.records[1].name == "C");
	REQUIRE(r.out.records[1].value == "D");
}

TEST(a_syntax_with_several_kinds_of_record)
{
	const auto r = parse<proto::syntax<stall_record, trade_record>>("[A]\nGold = 1\nGive = Ale\nTake = Ale\n");
	REQUIRE(codes_of(r) == codes{});
	REQUIRE(r.out.records.size() == 2);
	REQUIRE(std::holds_alternative<stall>(r.out.records[0]));
	REQUIRE(std::holds_alternative<trade>(r.out.records[1]));
}
