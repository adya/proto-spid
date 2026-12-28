#include "helpers.h"

#include <testing/testing.h>

using namespace protospid;
using namespace protospid::tests;
using code = diagnostic::code;
using codes = std::vector<code>;

namespace
{
	constexpr auto moduleName = "protospid.plugins";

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

	std::string dump(const parser::token& t)
	{
		using namespace protospid;
		if (const auto* v = t.as<word>())
			return std::format("{}:{}", v->quoted ? "q" : "w", v->text);
		if (const auto* v = t.as<plugin>())
			return std::format("{}:{}", v->quoted ? "pq" : "p", v->name);
		if (const auto* v = t.as<form_ref>())
			return v->owner ? std::format("f:{:#x}~{}", v->id, v->owner->name) : std::format("f:{:#x}", v->id);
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
		if (const auto* v = t.as<number>())
			return std::visit([](auto n) { return std::format("n:{}", n); }, v->value);
		return "!";
	}

	/// The body of `K = source`, or "!" when the declaration is malformed.
	std::string d(std::string_view source, const protospid::parser::options& options = {})
	{
		const std::string text = "K = " + std::string{ source };
		const auto        parsed = protospid_parse(text, options);
		const auto* declared = parsed.out.items.empty() ? nullptr : &parsed.out.items.front();
		return declared && declared->is_declaration() && !declared->malformed ? dump(body_of(*declared)) : "!";
	}

	codes errors(std::string_view source, const protospid::parser::options& options = {})
	{
		const std::string text = "K = " + std::string{ source };
		codes             result;
		for (const auto& e : protospid_parse(text, options).errors)
			result.push_back(e.code_);
		return result;
	}
}

TEST(bare_names)
{
	REQUIRE(d("Mod.esp") == "p:Mod.esp");
	REQUIRE(d("Mod.ESP") == "p:Mod.ESP");
	REQUIRE(d("Mod.Esm") == "p:Mod.Esm");
	REQUIRE(d("Mod.esl") == "p:Mod.esl");
	REQUIRE(d("Mod.v2.esp") == "p:Mod.v2.esp");
	REQUIRE(d("Mod_1.esp") == "p:Mod_1.esp");
	REQUIRE(d("2nd.esp") == "p:2nd.esp");
	REQUIRE(d("1234.esp") == "p:1234.esp");
	REQUIRE(d("1.esp") == "p:1.esp");
	REQUIRE(d("Update.esm") == "p:Update.esm");
}

TEST(a_plugin_has_an_extension)
{
	const auto  parsed = protospid_parse("K = Mod.v2.ESP");
	const auto* p = body_of(parsed.out.items.at(0)).front().as<parser::token::plugin>();
	REQUIRE(p);
	REQUIRE(p->extension() == ".ESP");
	REQUIRE_FALSE(p->quoted);
}

TEST(a_name_runs_to_the_last_extension)
{
	REQUIRE(d("a.esp.esp") == "p:a.esp.esp");
	REQUIRE(d("Mod.especially.esp") == "p:Mod.especially.esp");
	REQUIRE(d("Mod.esp.esm") == "p:Mod.esp.esm");
}

TEST(what_follows_the_last_extension_is_left_alone)
{
	REQUIRE(d("Mod.esp.bak") == "p:Mod.esp '.' w:bak");
	REQUIRE(d("Mod.esp.") == "p:Mod.esp '.'");
}

TEST(an_extension_is_a_whole_token)
{
	REQUIRE(d("Mod.esp2") == "w:Mod '.' w:esp2");
	REQUIRE(d("Mod.espx") == "w:Mod '.' w:espx");
	REQUIRE(d("Mod.xesp") == "w:Mod '.' w:xesp");
	REQUIRE(d("Modesp") == "w:Modesp");
}

TEST(a_name_needs_a_stem)
{
	REQUIRE(d(".esp") == "'.' w:esp");
	REQUIRE(d("Mod.") == "w:Mod '.'");
	REQUIRE(d("Mod") == "w:Mod");
	REQUIRE(d(R"(".esp")") == "q:.esp");
}

TEST(a_quoted_name)
{
	REQUIRE(d(R"("my plugin.esp")") == "pq:my plugin.esp");
	REQUIRE(d("'my plugin.esp'") == "pq:my plugin.esp");
	REQUIRE(d(R"("Bob's Mod.esp")") == "pq:Bob's Mod.esp");
	REQUIRE(d(R"("a\"b.esp")") == R"(pq:a"b.esp)");
	REQUIRE(d(R"("My-Mod.esp")") == "pq:My-Mod.esp");
	REQUIRE(d(R"("My Mod.ESM")") == "pq:My Mod.ESM");
}

TEST(a_quoted_word_without_an_extension_is_a_word)
{
	REQUIRE(d(R"("mod")") == "q:mod");
	REQUIRE(d(R"("")") == "q:");
	REQUIRE(d(R"("mod.esp.bak")") == "q:mod.esp.bak");
}

TEST(a_name_can_be_partly_quoted)
{
	REQUIRE(d("'my plugin'.esp") == "pq:my plugin.esp");
	REQUIRE(d(R"("my plugin".esp)") == "pq:my plugin.esp");
	REQUIRE(d(R"(Foo."bar".esp)") == "pq:Foo.bar.esp");
	REQUIRE(d(R"("a.esp".bak)") == "pq:a.esp '.' w:bak");
}

TEST(a_hyphen_ends_a_bare_name)
{
	REQUIRE(d("My-Mod.esp") == "w:My '-' p:Mod.esp");
	REQUIRE(d("Mod.esp-Child") == "p:Mod.esp '-' w:Child");
	REQUIRE(d("Mod.esp+X") == "p:Mod.esp '+' w:X");
	REQUIRE(d("Mod.esp,Other.esp") == "p:Mod.esp ',' p:Other.esp");
	REQUIRE(d("A.esp|B") == "p:A.esp '|' w:B");
}

TEST(a_space_ends_a_bare_name)
{
	REQUIRE(d("my plugin.esp") == "w:my p:plugin.esp");
}

TEST(a_name_stops_at_brackets)
{
	REQUIRE(d("(Mod.esp)") == "(p:Mod.esp)");
	REQUIRE(d("{Mod.esp}") == "{p:Mod.esp}");
}

TEST(a_name_stops_at_a_range)
{
	REQUIRE(errors("A.esp..B") == codes{ code::parser_invalid_range });
	REQUIRE(errors("B..A.esp") == codes{ code::parser_invalid_range });
	REQUIRE(d("A.esp..B.esp") == "!");
	REQUIRE(errors("A.esp..") == codes{ code::parser_invalid_range });
	REQUIRE(errors("..A.esp.esp") == codes{ code::parser_invalid_range });
}

TEST(extensions_are_configurable)
{
	protospid::parser::options only_esp;
	only_esp.plugin_extensions = { ".esp" };
	REQUIRE(d("Mod.esp", only_esp) == "p:Mod.esp");
	REQUIRE(d("Mod.esm", only_esp) == "w:Mod '.' w:esm");

	protospid::parser::options other;
	other.plugin_extensions = { ".ini", ".other" };
	REQUIRE(d("Extra.ini", other) == "p:Extra.ini");
	REQUIRE(d("Extra.other", other) == "p:Extra.other");
	REQUIRE(d("Mod.esp", other) == "w:Mod '.' w:esp");
}

TEST(a_name_in_a_form_ref)
{
	REQUIRE(d("ABC~Mod.v2.esp") == "f:0xabc~Mod.v2.esp");
	REQUIRE(d("0x1~a.esp.esp") == "f:0x1~a.esp.esp");
	REQUIRE(d("0x1~2nd.esp") == "f:0x1~2nd.esp");
	REQUIRE(d(R"(0x1~"my plugin.esp")") == "f:0x1~my plugin.esp");
	REQUIRE(d("0x1~'my plugin'.esp") == "f:0x1~my plugin.esp");
	REQUIRE(d("0x1~Mod.esp-Child") == "f:0x1~Mod.esp '-' w:Child");
	REQUIRE(d("0x1~Mod.esp-0x2~Other.esp") == "f:0x1~Mod.esp '-' f:0x2~Other.esp");
	REQUIRE(d("0x1~Mod.esp.bak") == "f:0x1~Mod.esp '.' w:bak");
}

TEST(a_name_in_a_form_ref_needs_an_extension_or_quotes)
{
	REQUIRE(errors("0x1~My-Mod.esp") == codes{ code::parser_invalid_form_ref });
	REQUIRE(errors("0x1~My Mod.esp") == codes{ code::parser_invalid_form_ref });
	REQUIRE(errors("0x1~Mod.txt") == codes{ code::parser_invalid_form_ref });
	REQUIRE(errors("0x1~.esp") == codes{ code::parser_invalid_form_ref });
	REQUIRE(errors("0x1~Bob's.esp").size() >= 1);
}

TEST(a_name_with_non_ascii_characters)
{
	REQUIRE(d("Möd.esp") == "p:Möd.esp");
	REQUIRE(d("\"Möd mod.esp\"") == "pq:Möd mod.esp");
}
