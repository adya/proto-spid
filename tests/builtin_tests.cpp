#include "helpers.h"

#include "protospid/builtins.h"

#include <testing/testing.h>

using namespace protospid;
using namespace protospid::tests;
using status = preprocessor::status;
using code = diagnostic::code;
using codes = std::vector<code>;

namespace
{
	constexpr auto moduleName = ".builtin";

	/// What a function did: its answer, what it threw, and what it reported.
	struct outcome
	{
		std::optional<status>     result{};
		std::optional<diagnostic> thrown{};
		std::vector<diagnostic>   reported{};

		codes reported_codes() const
		{
			codes found;
			for (const auto& d : reported)
				found.push_back(d.code_);
			return found;
		}
	};

	outcome call(preprocessor::handler fn, const environment& env, std::string_view argument)
	{
		const lexer::token function{ lexer::token::word, "fn", lexer::token::flags::none, {} };
		const lexer::token argument_token{ lexer::token::word, argument, lexer::token::flags::none, {} };

		const environment_values values{ env };
		function_context context{ values, function, argument_token };
		outcome          out;
		try {
			out.result = fn(context, argument);
		} catch (const diagnostic& d) {
			out.thrown = d;
		}
		out.reported.assign(context.reported().begin(), context.reported().end());
		return out;
	}

	outcome active(const environment& env, std::string_view argument) { return call(&builtin::active, env, argument); }
	outcome exists(const environment& env, std::string_view argument) { return call(&builtin::exists, env, argument); }

	bool is(const outcome& out, status expected)
	{
		return out.result == expected && !out.thrown && out.reported.empty();
	}

	bool threw(const outcome& out, code expected)
	{
		return !out.result && out.thrown && out.thrown->code_ == expected;
	}

	test_env routing_env()
	{
		return make_env(fake_data{}.with_skse_plugins({ "Here.dll" }).with_plugins({ "Here.esp", "Here.esm", "Here.esl" }));
	}

	test_env config_files_env()
	{
		return make_env(fake_data{}.with_config_files({ "root.ini", "a/deep.ini", "a/b/deeper.ini", "a/dup.ini", "b/dup.ini", "readme.txt" }));
	}

	test_env exists_env()
	{
		return make_env(fake_data{}.with_files({ "meshes/a.nif", "Skyrim.ini", "notes" }));
	}
}

TEST(active_routes_plugins)
{
	const auto env = routing_env();
	REQUIRE(is(active(env, "Here.esp"), status::active));
	REQUIRE(is(active(env, "Here.esm"), status::active));
	REQUIRE(is(active(env, "Here.esl"), status::active));
	REQUIRE(is(active(env, "Gone.esp"), status::inactive));
}

TEST(active_looks_up_skse_plugins)
{
	const auto env = routing_env();
	REQUIRE(is(active(env, "Here.dll"), status::active));
	REQUIRE(is(active(env, "Gone.dll"), status::inactive));
}

TEST(plugin_and_skse_plugin_names_ignore_case)
{
	const auto env = routing_env();
	REQUIRE(is(active(env, "HERE.ESP"), status::active));
	REQUIRE(is(active(env, "here.esm"), status::active));
	REQUIRE(is(active(env, "hErE.dLl"), status::active));
	REQUIRE(is(active(env, "GONE.ESP"), status::inactive));
}

TEST(active_refuses_other_kinds)
{
	const auto env = routing_env();
	REQUIRE(threw(active(env, "Here.txt"), code::preprocessor_invalid_active_argument));
	REQUIRE(threw(active(env, "Here"), code::preprocessor_invalid_active_argument));
	REQUIRE(threw(active(env, "Here.other"), code::preprocessor_invalid_active_argument));
}

TEST(plugins_and_skse_plugins_must_be_bare_names)
{
	const auto env = routing_env();
	REQUIRE(threw(active(env, "sub/Here.esp"), code::preprocessor_path_not_allowed));
	REQUIRE(threw(active(env, "sub\\Here.dll"), code::preprocessor_path_not_allowed));
}

TEST(unreadable_plugins_txt_makes_plugins_unknown_and_says_so)
{
	const auto env = make_env(fake_data{}.with_skse_plugins({ "Here.dll" }).without_plugins());

	const auto unknown = active(env, "Any.esp");
	REQUIRE(unknown.result == status::unknown);
	REQUIRE(unknown.reported_codes() == codes{ code::preprocessor_plugins_txt_unavailable });

	REQUIRE(is(active(env, "Here.dll"), status::active));
}

TEST(config_file_by_bare_name)
{
	const auto env = config_files_env();
	REQUIRE(is(active(env, "root.ini"), status::active));
	REQUIRE(is(active(env, "deep.ini"), status::active));
	REQUIRE(is(active(env, "missing.ini"), status::inactive));
}

TEST(config_file_root_form)
{
	const auto env = config_files_env();
	REQUIRE(is(active(env, "./root.ini"), status::active));
	REQUIRE(is(active(env, "./deep.ini"), status::inactive));
}

TEST(config_file_relative_path)
{
	const auto env = config_files_env();
	REQUIRE(is(active(env, "a/deep.ini"), status::active));
	REQUIRE(is(active(env, "b/deep.ini"), status::inactive));
	REQUIRE(is(active(env, "a/b/deeper.ini"), status::active));
}

TEST(config_file_wildcard_form)
{
	const auto env = config_files_env();
	REQUIRE(is(active(env, "*/dup.ini"), status::active));
	REQUIRE(is(active(env, "*/none.ini"), status::inactive));
}

TEST(an_ambiguous_bare_name_resolves_to_the_first_match_and_reports_the_alternatives)
{
	const auto out = active(config_files_env(), "dup.ini");
	REQUIRE(out.result == status::active);
	REQUIRE(!out.thrown);
	REQUIRE(out.reported_codes() == codes{ code::preprocessor_ambiguous_config });
	REQUIRE(out.reported[0].message.starts_with("Ambiguous config file: 'a/dup.ini'"));
	REQUIRE(out.reported[0].message.contains("a/dup.ini, b/dup.ini"));
	REQUIRE(out.reported[0].message.contains("'*/dup.ini'"));
}

TEST(the_match_closest_to_the_root_wins)
{
	const auto closer = make_env(fake_data{}.with_config_files({ "a/b/x.ini", "x.ini" }));
	const auto out = active(closer, "x.ini");
	REQUIRE(out.reported_codes() == codes{ code::preprocessor_ambiguous_config });
	REQUIRE(out.reported[0].message.starts_with("Ambiguous config file: './x.ini'"));
}

TEST(files_of_equal_depth_are_ordered_alphabetically_ignoring_case)
{
	const auto env = make_env(fake_data{}.with_config_files({ "c/x.ini", "b/x.ini", "A/x.ini" }));
	const auto out = active(env, "x.ini");
	REQUIRE(out.reported[0].message.starts_with("Ambiguous config file: 'A/x.ini'"));
	REQUIRE(out.reported[0].message.contains("A/x.ini, b/x.ini, c/x.ini"));
}

TEST(the_files_indexer_groups_ids_by_bare_name_closest_to_the_root_first)
{
	const auto files = index_files(std::vector<config_file>{ { "R", "a/b/x.ini" }, { "R", "X.ini" }, { "R", "c/x.ini" }, { "R", "c/x.ini" }, { "R", "y.ini" } });
	REQUIRE(files.files.size() == 2);
	REQUIRE(files.files.at("x.ini") == std::vector<config_file_id>{ "X.ini", "c/x.ini", "a/b/x.ini" });
	REQUIRE(files.files.at("Y.INI") == std::vector<config_file_id>{ "y.ini" });
}

TEST(a_bare_config_name_is_matched_ignoring_case)
{
	const auto env = config_files_env();
	REQUIRE(is(active(env, "*/DUP.ini"), status::active));
	REQUIRE(is(active(env, "DUP.INI"), status::active));
}

TEST(config_file_traversal_is_refused)
{
	const auto env = config_files_env();
	REQUIRE(threw(active(env, "../root.ini"), code::preprocessor_path_traversal_not_allowed));
	REQUIRE(threw(active(env, "/root.ini"), code::preprocessor_absolute_path_not_allowed));
}

TEST(backslashes_in_the_config_file_list_are_accepted)
{
	const auto windows = make_env(fake_data{}.with_config_files({ "a\\x.ini" }));
	REQUIRE(is(active(windows, "a/x.ini"), status::active));
}

TEST(an_error_names_what_active_accepts)
{
	REQUIRE(active(config_files_env(), "a.txt").thrown->message == "active() expects a plugin (.esp/.esm/.esl), config file (.ini), or SKSE plugin (.dll), got 'a.txt'");

	auto env = make_env(fake_data{});
	env.value.sources.list = {};
	REQUIRE(active(env, "a.ini").thrown->message == "active() expects a plugin (.esp/.esm/.esl) or SKSE plugin (.dll), got 'a.ini'");
}

TEST(exists_accepts_any_file_kind_by_default)
{
	const auto env = exists_env();
	REQUIRE(is(exists(env, "meshes/a.nif"), status::active));
	REQUIRE(is(exists(env, "Skyrim.ini"), status::active));
	REQUIRE(is(exists(env, "notes"), status::active));
	REQUIRE(is(exists(env, "meshes/b.nif"), status::inactive));
}

TEST(exists_looks_in_the_data_folder)
{
	const auto other = make_env(fake_data{}.with_files({ "other.txt" }));
	REQUIRE(is(exists(other, "other.txt"), status::active));
	REQUIRE(is(exists(exists_env(), "other.txt"), status::inactive));
}

TEST(exists_paths_must_stay_inside_data)
{
	const auto env = exists_env();
	REQUIRE(threw(exists(env, "/meshes/a.nif"), code::preprocessor_absolute_path_not_allowed));
	REQUIRE(threw(exists(env, "C:/meshes/a.nif"), code::preprocessor_absolute_path_not_allowed));
	REQUIRE(threw(exists(env, "meshes/../a.nif"), code::preprocessor_path_traversal_not_allowed));
}
