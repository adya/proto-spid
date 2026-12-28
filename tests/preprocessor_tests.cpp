#include "helpers.h"

#include <testing/testing.h>

using namespace protospid;
using namespace protospid::tests;
using code = diagnostic::code;
using words = std::vector<std::string>;

namespace
{
	constexpr auto moduleName = "preprocessor";

	test_env env()
	{
		return make_env(fake_data{}.with_files({ "Data.txt" }).with_plugins({ "Here.esp" }));
	}

	code error_of(std::string_view source)
	{
		try {
			run(source, env());
		} catch (const diagnostic& d) {
			return d.code_;
		}
		FAIL("expected the preprocessor to throw");
		return {};
	}

	using position = std::pair<line_number, column_number>;

	position position_of(std::string_view source)
	{
		try {
			run(source, env());
		} catch (const diagnostic& d) {
			return { d.location.line(), d.location.col() };
		}
		FAIL("expected the preprocessor to throw");
		return {};
	}

	bool taken(std::string_view condition)
	{
		const auto source = std::format("#if {}\nYes\n#endif\n", condition);
		return !run(source, env()).words.empty();
	}
}

TEST(elseif)
{
	constexpr auto source = "#if active(A.esp)\nFirst\n#elseif active(Here.esp)\nSecond\n#elseif active(Here.esp)\nThird\n#else\nFourth\n#endif\n";
	REQUIRE(run(source, env()).words == words{ "Second" });
}

TEST(nesting_inner_branch_of_a_taken_branch)
{
	constexpr auto source = "#if active(Here.esp)\nA\n#if active(Gone.esp)\nB\n#else\nC\n#endif\nD\n#endif\n";
	REQUIRE(run(source, env()).words == words{ "A", "C", "D" });
}

TEST(nesting_a_dead_branch_hides_everything_inside_including_an_else)
{
	constexpr auto source = "#if active(Gone.esp)\n#if active(Here.esp)\nA\n#else\nB\n#endif\n#endif\n";
	REQUIRE(run(source, env()).words.empty());
}

TEST(nesting_a_dead_branch_does_not_validate_its_conditions)
{
	constexpr auto source = "#if active(Gone.esp)\n#if nonsense(x)\nA\n#endif\n#endif\nB\n";
	REQUIRE(run(source, env()).words == words{ "B" });
}

TEST(condition_operators)
{
	REQUIRE(taken("active(Here.esp)"));
	REQUIRE_FALSE(taken("active(Gone.esp)"));
	REQUIRE(taken("active(Gone.esp), active(Here.esp)"));
	REQUIRE_FALSE(taken("active(Gone.esp), active(Gone2.esp)"));
	REQUIRE(taken("active(Here.esp) + exists(Data.txt)"));
	REQUIRE_FALSE(taken("active(Here.esp) + active(Gone.esp)"));
	REQUIRE(taken("-active(Gone.esp)"));
	REQUIRE_FALSE(taken("-active(Here.esp)"));
	REQUIRE(taken("-(active(Gone.esp), active(Gone2.esp))"));
	REQUIRE(taken("(active(Gone.esp), active(Here.esp)) + exists(Data.txt)"));
	REQUIRE(taken("active(\"Here.esp\")"));
	REQUIRE(taken("exists(Data.txt)"));
	REQUIRE_FALSE(taken("exists(Nope.txt)"));
}

TEST(unknown_plugins_txt_keeps_the_branch_and_raises_a_warning)
{
	const auto env = make_env(fake_data{}.with_files({ "X" }).without_plugins());
	const auto result = run("#if active(A.esp)\nYes\n#endif\n", env);
	REQUIRE(result.words == words{ "Yes" });
	REQUIRE(result.warnings == std::vector{ code::preprocessor_plugins_txt_unavailable });
}

TEST(unknown_with_an_active_operand_is_active)
{
	const auto env = make_env(fake_data{}.with_files({ "X" }).without_plugins());
	REQUIRE(run("#if active(A.esp), exists(X)\nYes\n#endif\n", env).words == words{ "Yes" });
	REQUIRE(run("#if -(active(A.esp), exists(X))\nYes\n#endif\n", env).words.empty());
}

TEST(unknown_with_an_inactive_operand_under_or_stays_unknown_and_is_kept)
{
	const auto env = make_env(fake_data{}.with_files({ "X" }).without_plugins());
	REQUIRE(run("#if active(A.esp), exists(Nope)\nYes\n#endif\n", env).words == words{ "Yes" });
	REQUIRE(run("#if -(active(A.esp), exists(Nope))\nYes\n#endif\n", env).words == words{ "Yes" });
}

TEST(unknown_with_an_inactive_operand_under_and_is_inactive)
{
	const auto env = make_env(fake_data{}.with_files({ "X" }).without_plugins());
	REQUIRE(run("#if active(A.esp) + exists(Nope)\nYes\n#endif\n", env).words.empty());
}

TEST(unknown_with_an_active_operand_under_and_stays_unknown_and_is_kept)
{
	const auto env = make_env(fake_data{}.with_files({ "X" }).without_plugins());
	REQUIRE(run("#if active(A.esp) + exists(X)\nYes\n#endif\n", env).words == words{ "Yes" });
	REQUIRE(run("#if -(active(A.esp) + exists(X))\nYes\n#endif\n", env).words == words{ "Yes" });
}

TEST(the_inverse_of_unknown_is_unknown)
{
	const auto env = make_env(fake_data{}.with_files({ "X" }).without_plugins());
	REQUIRE(run("#if -active(A.esp)\nYes\n#endif\n", env).words == words{ "Yes" });
}

TEST(an_ambiguous_config_file_raises_a_warning_and_still_resolves)
{
	const auto env = make_env(fake_data{}.with_config_files({ "a/x.ini", "b/x.ini" }));
	const auto result = run("#if active(x.ini)\nYes\n#endif\n", env);

	REQUIRE(result.words == words{ "Yes" });
	REQUIRE(result.warnings == std::vector{ code::preprocessor_ambiguous_config });
}

TEST(malformed_input_throws)
{
	REQUIRE(error_of("#if active(Here.esp)\nA\n") == code::preprocessor_unterminated_if);
	REQUIRE(error_of("#endif\n") == code::preprocessor_unexpected_endif);
	REQUIRE(error_of("#else\n") == code::preprocessor_unexpected_else);
	REQUIRE(error_of("#if active(Here.esp)\n#else\n#else\n#endif\n") == code::preprocessor_unexpected_else);
	REQUIRE(error_of("#bogus\n") == code::preprocessor_unknown_directive);
	REQUIRE(error_of("#if\n#endif\n") == code::preprocessor_expected_condition);
	REQUIRE(error_of("#if nonsense(x)\n#endif\n") == code::preprocessor_unknown_function);
	REQUIRE(error_of("#if active\n#endif\n") == code::preprocessor_expected_argument);
	REQUIRE(error_of("#if active()\n#endif\n") == code::preprocessor_expected_argument);
	REQUIRE(error_of("#if active(Here.esp\n#endif\n") == code::preprocessor_unclosed_function);
	REQUIRE(error_of("#if (active(Here.esp)\n#endif\n") == code::preprocessor_unbalanced_paren);
	REQUIRE(error_of("#if active(Here.esp))\n#endif\n") == code::preprocessor_unbalanced_paren);
	REQUIRE(error_of("#if active(Here.esp) +\n#endif\n") == code::preprocessor_expected_condition);
}

TEST(bad_arguments_report_their_own_error)
{
	REQUIRE(error_of("#if exists(/abs)\n#endif\n") == code::preprocessor_absolute_path_not_allowed);
	REQUIRE(error_of("#if exists(../up)\n#endif\n") == code::preprocessor_path_traversal_not_allowed);
	REQUIRE(error_of("#if active(sub/Mod.esp)\n#endif\n") == code::preprocessor_path_not_allowed);
	REQUIRE(error_of("#if active(Mod.txt)\n#endif\n") == code::preprocessor_invalid_active_argument);
}

TEST(a_bad_argument_is_located_at_the_argument)
{
	REQUIRE(position_of("#if exists(C:/Windows/notepad.exe)\n#endif\n") == position{ 1, 12 });
	REQUIRE(position_of("#if exists(../Skyrim.ini)\n#endif\n") == position{ 1, 12 });
	REQUIRE(position_of("#if active(sub/SkyUI_SE.esp)\n#endif\n") == position{ 1, 12 });
	REQUIRE(position_of("#if active(notes.txt)\n#endif\n") == position{ 1, 12 });
	REQUIRE(position_of("#if active(\"notes.txt\")\n#endif\n") == position{ 1, 13 });  // inside the quotes
}

TEST(a_missing_parenthesis_is_located_just_past_the_last_token)
{
	REQUIRE(position_of("#if active\n#endif\n") == position{ 1, 11 });
	REQUIRE(position_of("#if active(SkyUI_SE.esp\n#endif\n") == position{ 1, 24 });
}

TEST(an_empty_argument_is_located_at_the_closing_parenthesis)
{
	REQUIRE(position_of("#if active()\n#endif\n") == position{ 1, 12 });
}

TEST(an_unclosed_group_is_located_at_its_opening_parenthesis)
{
	REQUIRE(position_of("#if (active(SkyUI_SE.esp)\n#endif\n") == position{ 1, 5 });
}

TEST(an_extra_closing_parenthesis_is_located_at_itself)
{
	REQUIRE(position_of("#if active(SkyUI_SE.esp))\n#endif\n") == position{ 1, 25 });
}

TEST(a_dangling_operator_is_located_at_the_operator)
{
	REQUIRE(position_of("#if active(SkyUI_SE.esp) +\n#endif\n") == position{ 1, 26 });
}

TEST(an_unknown_function_is_located_at_its_name)
{
	REQUIRE(position_of("#if has_perk(X)\n#endif\n") == position{ 1, 5 });
}

TEST(directive_lines_are_always_disabled)
{
	constexpr auto source = "#if active(Mod.esp)\nKept\n#else\nHidden\n#endif\nShown\n";
	auto           lexed = lex(source);
	preprocess(lexed, make_env(fake_data{}.with_plugins({ "Mod.esp" })));

	std::vector<std::string> visible;
	for (const auto& t : lexed.tokens) {
		if (!t.disabled() && t != lexer::token::space && t != lexer::token::newline)
			visible.emplace_back(t.value);
	}
	REQUIRE(visible == std::vector<std::string>{ "Kept", "Shown" });
}

TEST(text_after_else_and_endif_is_ignored_with_a_warning)
{
	const auto typo = run("#if exists(a)\n#else if exists(b)\nA\n#endif\n", make_env(fake_data{}));
	REQUIRE(typo.words == std::vector<std::string>{ "A" });
	REQUIRE(typo.warnings == std::vector{ code::preprocessor_trailing_text });
	REQUIRE(run("#if exists(a)\n#endif x\nB\n", make_env(fake_data{})).warnings == std::vector{ code::preprocessor_trailing_text });
	REQUIRE(run("#if exists(a)\n#else ; why\n#endif # done\n", make_env(fake_data{})).warnings.empty());

	// A mistyped "#else if" gets a hint; other trailing text does not.
	const auto warning = [](std::string_view source) {
		auto       lexed = lex(source);
		const auto env = make_env(fake_data{});
		const auto report = preprocess(lexed, env);
		REQUIRE(report.diagnostics.size() == 1);
		return report.diagnostics[0].message;
	};

	REQUIRE(warning("#if exists(a)\n#else if exists(b)\n#endif\n").ends_with("Did you mean '#elseif'?"));
	REQUIRE(!warning("#if exists(a)\n#else b\n#endif\n").contains("#elseif"));
	REQUIRE(!warning("#if exists(a)\n#endif if\n").contains("#elseif"));
}

TEST(a_config_file_path_may_use_backslashes)
{
	const auto env = make_env(fake_data{}.with_config_files({ "sub/x.ini", "y.ini" }));

	REQUIRE(run("#if active(sub\\x.ini)\nA\n#endif\n#if active(.\\y.ini)\nB\n#endif\n", env).words == std::vector<std::string>{ "A", "B" });
}
