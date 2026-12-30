#include "helpers.h"

#include <testing/testing.h>

using namespace protospid;
using protospid::tests::lex;

namespace
{
	constexpr auto moduleName = "diagnostic";

	using lines = std::vector<std::string>;

	lines texts(const std::vector<rendered_line>& rendered)
	{
		lines result;
		for (const auto& line : rendered)
			result.push_back(line.text);
		return result;
	}

	source_lines on_line_1(std::string_view text)
	{
		return { { 1, std::string(text) } };
	}

	// The diagnostic the preprocessor throws for `source`, which must outlive the call.
	diagnostic thrown_by(std::string_view source)
	{
		auto lexed = lex(source);
		try {
			tests::preprocess(lexed, tests::make_env(tests::fake_data{}));
		} catch (const diagnostic& d) {
			return d;
		}
		FAIL("expected the preprocessor to throw");
		return {};
	}
}

TEST(render_indents_every_line)
{
	REQUIRE(texts(render(thrown_by("#bogus"), on_line_1("#bogus"), "\t\t")) == lines{ "\t\t#bogus", "\t\t^", "\t\tUnknown preprocessor directive '#bogus'" });
}

TEST(the_padding_keeps_the_tabs_of_the_source_line)
{
	const auto rendered = texts(render(thrown_by("\t#bogus"), on_line_1("\t#bogus"), ">"));
	REQUIRE(rendered.size() == 3);
	REQUIRE(rendered[0] == ">\t#bogus");
	REQUIRE(rendered[1] == ">\t^");
}

TEST(render_without_a_source_line_is_a_single_line)
{
	const auto rendered = render(diagnostic::loader_file_unreadable("x.ini", "gone"), {}, "\t");
	REQUIRE(rendered.size() == 1);
	REQUIRE(rendered[0].text == "\tCould not read 'x.ini': gone");
	REQUIRE(rendered[0].severity == diagnostic::severity::error);
}

TEST(every_line_of_a_warning_is_a_warning)
{
	const auto out = lex("#if active(A.esp)");
	const auto rendered = render(diagnostic::preprocessor_plugins_txt_unavailable(out.tokens.front()), on_line_1(out.lines.front()));

	REQUIRE(rendered.size() == 3);
	for (const auto& line : rendered)
		CHECK(line.severity == diagnostic::severity::warning);
}

TEST(children_are_rendered_after_their_parent_and_reuse_its_source_line)
{
	auto parent = diagnostic::loader_file_unreadable("x.ini", "parent");
	parent.location = lexer::location(0, 1, 3);
	auto child = diagnostic::loader_file_unreadable("y.ini", "child");
	child.location = lexer::location{ 0, 0, 0 };
	parent.children.push_back(child);

	REQUIRE(texts(render(parent, on_line_1("line"))) == lines{ "line", "  ^", "  Could not read 'x.ini': parent", "line", "^", "Could not read 'y.ini': child" });
}

TEST(mod_code_reads_back_only_from_a_mod_diagnostic)
{
	enum class mod_diagnostic : std::uint16_t
	{
		first,
		second
	};

	diagnostic d{ diagnostic::mod_code(mod_diagnostic::second) };
	CHECK(d.mod_code_as<mod_diagnostic>() == mod_diagnostic::second);

	d.code_ = diagnostic::code::pipeline_stage_failed;
	CHECK_FALSE(d.mod_code_as<mod_diagnostic>().has_value());
}
