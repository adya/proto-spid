#include "helpers.h"

#include <testing/testing.h>

using namespace protospid;
using namespace protospid::tests;
using status = preprocessor::status;
using code = diagnostic::code;
using words = std::vector<std::string>;

namespace
{
	constexpr auto moduleName = "preprocessor.handlers";

	enum class mod_diagnostic
	{
		wrong_version
	};

	std::optional<diagnostic> fatal(std::string_view source, const environment& env, const preprocessor& pre = {})
	{
		try {
			run(source, env, pre);
		} catch (const diagnostic& d) {
			return d;
		}
		return std::nullopt;
	}

	bool yes(function_context&, std::string_view)
	{
		return true;
	}

	test_env nothing()
	{
		return make_env(fake_data{});
	}

	static_assert(function_name::is_valid("is_x"));
	static_assert(function_name::is_valid("_x"));
	static_assert(function_name::is_valid("Version2"));
	static_assert(function_name::is_valid("7zip"));
	static_assert(function_name::is_valid("0xzz"));
	static_assert(!function_name::is_valid(""));
	static_assert(!function_name::is_valid("two words"));
	static_assert(!function_name::is_valid("a(b)"));
	static_assert(!function_name::is_valid("a-b"));
	static_assert(!function_name::is_valid("a.b"));
	static_assert(!function_name::is_valid("'quoted'"));
	static_assert(!function_name::is_valid("123"));
	static_assert(!function_name::is_valid("0x1f"));
	static_assert(!function_name::is_valid("0X1"));
}

TEST(a_function_decides_its_branch)
{
	std::vector<std::string> seen;
	const auto               pre = preprocessor{}.with_handler("is_x", [&](function_context&, std::string_view arg) {
		seen.emplace_back(arg);
		return arg == "x";
	});

	REQUIRE(run("#if is_x(x)\nA\n#endif\n#if is_x('y z')\nB\n#endif\n#if -is_x(y) + is_x(x)\nC\n#endif\n", nothing(), pre).words == words{ "A", "C" });
	REQUIRE(seen == std::vector<std::string>{ "x", "y z", "y", "x" });
}

TEST(a_function_may_answer_unknown)
{
	const auto pre = preprocessor{}.with_handler("maybe", [](function_context&, std::string_view) { return status::unknown; });

	REQUIRE(run("#if maybe(a)\nA\n#endif\n", nothing(), pre).words == words{ "A" });
	REQUIRE(run("#if maybe(a) + exists(none)\nB\n#endif\n", nothing(), pre).words.empty());
	REQUIRE(run("#if maybe(a), exists(none)\nC\n#endif\n", nothing(), pre).words == words{ "C" });
}

TEST(functions_can_be_chained_and_later_ones_replace_earlier_ones)
{
	const auto pre = preprocessor{}
	                     .with_handler("one", [](function_context&, std::string_view) { return false; })
	                     .with_handler("two", yes)
	                     .with_handler("one", yes);

	REQUIRE(run("#if one(a) + two(a)\nA\n#endif\n", nothing(), pre).words == words{ "A" });
}

TEST(a_function_can_replace_a_built_in_one)
{
	const auto pre = preprocessor{}.with_handler("exists", [](function_context&, std::string_view arg) { return arg == "pretend"; });

	REQUIRE(run("#if exists(pretend)\nA\n#endif\n#if exists(real)\nB\n#endif\n", nothing(), pre).words == words{ "A" });
}

TEST(a_function_is_not_called_in_an_inactive_branch)
{
	int        calls = 0;
	const auto pre = preprocessor{}.with_handler("count", [&](function_context&, std::string_view) {
		++calls;
		return true;
	});

	run("#if exists(none)\n#if count(a)\n#endif\n#endif\n", nothing(), pre);
	REQUIRE(calls == 0);
}

TEST(a_function_sees_its_name_its_argument_and_the_environment)
{
	std::string function, argument;
	std::size_t configs = 0;
	const auto  pre = preprocessor{}.with_handler("check", [&](function_context& context, std::string_view) {
		function = context.function().value;
		argument = context.argument().value;
		configs = context.get<config_files>().files.size();
		return true;
	});

	run("#if check(one)\n#endif\n", make_env(fake_data{}.with_config_files({ "a.ini", "b.ini" })), pre);
	REQUIRE(function == "check");
	REQUIRE(argument == "one");
	REQUIRE(configs == 2);
}

TEST(a_reported_error_is_fatal_and_points_at_the_argument_whatever_the_function_returns)
{
	const auto pre = preprocessor{}.with_handler("check", [](function_context& context, std::string_view) {
		context.report({ diagnostic::mod_code(mod_diagnostic::wrong_version), diagnostic::severity::error, "wrong version", context.argument().loc });
		return true;
	});

	const auto error = fatal("#if check(one)\n#endif\n", nothing(), pre);
	REQUIRE(error.has_value());
	REQUIRE(error->code_ == diagnostic::mod_code(mod_diagnostic::wrong_version));
	REQUIRE(error->message == "wrong version");
	REQUIRE(error->location.col() == 11);
}

TEST(the_first_reported_error_is_the_one_thrown)
{
	const auto pre = preprocessor{}.with_handler("check", [](function_context& context, std::string_view) {
		context.report({ diagnostic::mod_code(mod_diagnostic::wrong_version), diagnostic::severity::warning, "just a warning", context.argument().loc });
		context.report({ diagnostic::mod_code(mod_diagnostic::wrong_version), diagnostic::severity::error, "first", context.argument().loc });
		context.report({ diagnostic::mod_code(mod_diagnostic::wrong_version), diagnostic::severity::error, "second", context.argument().loc });
		return true;
	});

	REQUIRE(fatal("#if check(one)\n#endif\n", nothing(), pre)->message == "first");
}

TEST(a_thrown_diagnostic_passes_through_unchanged)
{
	const auto pre = preprocessor{}.with_handler("check", [](function_context& context, std::string_view) -> bool {
		throw diagnostic{ diagnostic::mod_code(mod_diagnostic::wrong_version), diagnostic::severity::error, "thrown", context.function().loc };
	});

	const auto error = fatal("#if check(one)\n#endif\n", nothing(), pre);
	REQUIRE(error.has_value());
	REQUIRE(error->code_ == diagnostic::mod_code(mod_diagnostic::wrong_version));
	REQUIRE(error->message == "thrown");
	REQUIRE(error->location.col() == 5);
}

TEST(a_reported_warning_keeps_the_file)
{
	const auto pre = preprocessor{}.with_handler("check", [](function_context& context, std::string_view) {
		context.report({ diagnostic::mod_code(mod_diagnostic::wrong_version), diagnostic::severity::warning, "not sure", context.argument().loc });
		return status::unknown;
	});

	const auto result = run("#if check(one)\nA\n#endif\n", nothing(), pre);
	REQUIRE(result.words == words{ "A" });
	REQUIRE(result.warnings == std::vector{ diagnostic::mod_code(mod_diagnostic::wrong_version) });
}

TEST(a_note_goes_to_the_output)
{
	const auto pre = preprocessor{}.with_handler("check", [](function_context& context, std::string_view arg) {
		context.note(std::format("checked {}", arg));
		return true;
	});

	REQUIRE(run("#if check(one)\n#endif\n#if check(two)\n#endif\n", nothing(), pre).notes == std::vector<std::string>{ "checked one", "checked two" });
}

TEST(an_exception_becomes_an_error_at_the_argument)
{
	const auto pre = preprocessor{}.with_handler("boom", [](function_context&, std::string_view) -> bool { throw std::runtime_error("kaboom"); });

	const auto error = fatal("#if boom(one)\n#endif\n", nothing(), pre);
	REQUIRE(error.has_value());
	REQUIRE(error->code_ == code::preprocessor_function_error);
	REQUIRE(error->message == "boom(): kaboom");
	REQUIRE(error->location.col() == 10);
}

TEST(an_unknown_function_lists_the_known_ones)
{
	const auto plain = fatal("#if nope(one)\n#endif\n", nothing());
	REQUIRE(plain->message == "Unknown preprocessor function 'nope'; expected 'active' or 'exists'");

	const auto extended = fatal("#if nope(one)\n#endif\n", nothing(), preprocessor{}.with_handler("check", yes));
	REQUIRE(extended->message == "Unknown preprocessor function 'nope'; expected 'active', 'exists', or 'check'");

	const auto sorted = fatal("#if nope(one)\n#endif\n", nothing(), preprocessor{}.with_handler("b_fn", yes).with_handler("a_fn", yes));
	REQUIRE(sorted->message == "Unknown preprocessor function 'nope'; expected 'active', 'exists', 'a_fn', or 'b_fn'");
}

TEST(config_files_use_the_sources_names_and_noun)
{
	environment env;
	static constexpr std::array sources{ config_source{ "Data", false, "_A.other" }, config_source{ "Data", false, "_B.toml" } };
	env.sources.list = sources;
	env.files = index_files(std::vector<config_file>{ { "Data", "a/x_A.other" }, { "Data", "b/x_A.other" } });

	auto       lexed = lex("#if active(x_A.other)\n#endif\n");
	const auto report = preprocess(lexed, env);
	REQUIRE(report.diagnostics.size() == 1);
	REQUIRE(report.diagnostics[0].message.starts_with("Ambiguous config file: 'a/x_A.other'"));

	const auto error = fatal("#if active(a.txt)\n#endif\n", env);
	REQUIRE(error->message == "active() expects a plugin (.esp/.esm/.esl), config file (_A.other/_B.toml), or SKSE plugin (.dll), got 'a.txt'");
}

TEST(active_takes_only_the_config_names_of_the_sources)
{
	environment env;
	static constexpr std::array sources{ config_source{ "Data", false, "_DIST.ini" }, config_source{ "Other", true, ".lsf", "Foo_" } };
	env.sources.list = sources;
	env.files = index_files(std::vector<config_file>{ { "Data", "a_DIST.ini" }, { "Other", "sub/Foo_b.lsf" } });

	REQUIRE(run("#if active(a_DIST.ini) + active(sub/Foo_b.lsf)\nA\n#endif\n#if active(gone_dist.INI)\nB\n#endif\n", env).words == words{ "A" });

	const auto other = fatal("#if active(a.ini)\n#endif\n", env);
	REQUIRE(other->message == "active() expects a plugin (.esp/.esm/.esl), config file (_DIST.ini/Foo_*.lsf), or SKSE plugin (.dll), got 'a.ini'");
	REQUIRE(fatal("#if active(b.lsf)\n#endif\n", env).has_value());
}

TEST(function_name_follows_what_the_lexer_reads_as_one_word)
{
	// Every string of up to four of these characters: the ones that start a number, make a hex number, end a word.
	const std::vector<std::string> alphabet{ "0", "1", "x", "X", "a", "g", "_", ".", "-", " ", "'", "#" };

	std::string mismatch;
	const auto  compare = [&](const std::string& name) {
		const auto lexed = lexer::tokenize(name, lexer::none);
		const bool one_word = lexed.tokens.size() == 1 && lexed.tokens[0] == lexer::token::word && lexed.tokens[0].value == name;
		if (one_word != function_name::is_valid(name) && mismatch.empty())
			mismatch = name;
	};

	std::vector<std::string> level{ "" };
	for (int length = 1; length <= 4; ++length) {
		std::vector<std::string> next;
		for (const auto& prefix : level) {
			for (const auto& c : alphabet) {
				next.push_back(prefix + c);
				compare(next.back());
			}
		}
		level = std::move(next);
	}

	REQUIRE(mismatch.empty());
}
