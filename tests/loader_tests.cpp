#include "helpers.h"

#include "protospid/alphabetical_order.h"
#include "protospid/parser.h"
#include "protospid/logger.h"
#include "protospid/pipeline/pipeline.h"
#include "protospid/read_file.h"

#include <testing/testing.h>

using namespace protospid;
using namespace protospid::tests;
using code = diagnostic::code;

namespace
{
	constexpr auto moduleName = "loader";

	struct reported
	{
		std::string file;
		code        code_;
	};

	struct summary
	{
		std::size_t files{ 0 };
		std::size_t skipped{ 0 };
		std::size_t errors{ 0 };
		std::size_t warnings{ 0 };
	};

	std::pair<summary, std::vector<reported>> load(const fake_files& files, fake_data data = {}, const protospid::parser::options& options = {})
	{
		const auto result = run_reported(test_pipeline(files, data)
				.then(alphabetical_order{})
				.then(reading{ files })
				.then(lexer{})
				.then(preprocessor{})
				.then(parser{ options }));

		std::vector<reported> seen;
		for (const auto& d : result.report.general)
			seen.push_back({ "", d.code_ });
		for (const auto& file : result.report.files) {
			for (const auto& d : file.diagnostics)
				seen.push_back({ file.id, d.code_ });
		}

		const auto& report = result.report;
		return { { report.files.size(), report.skipped(), report.errors(), report.warnings() }, seen };
	}

	constexpr auto test_folder = "protospid_tests_files";

	// A fresh folder in the working directory, removed on both ends. It is relative so that a `config_source` can name it, which only takes literals.
	struct temp_root
	{
		std::filesystem::path path = test_folder;

		temp_root() { std::filesystem::remove_all(path); }
		~temp_root() { std::filesystem::remove_all(path); }
	};
}

TEST(alphabetical_order_sorts_by_the_relative_path_ignoring_case)
{
	load_report report;
	run_context context{ report };

	std::vector<std::string> paths;
	for (const auto& file : alphabetical_order{}({ { "R", "b.ini" }, { "R", "a/Z.ini" }, { "R", "C/y.ini" }, { "R", "A.INI" } }, context))
		paths.push_back(file.id);
	REQUIRE(paths == std::vector<std::string>{ "A.INI", "a/Z.ini", "b.ini", "C/y.ini" });
}

TEST(alphabetical_order_folds_the_case_of_non_ascii_letters)
{
	load_report report;
	run_context context{ report };

	std::vector<std::string> ids;
	for (const auto& file : alphabetical_order{}({ { "R", std::filesystem::path(u8"ä.ini") }, { "R", std::filesystem::path(u8"Ö.ini") }, { "R", std::filesystem::path(u8"Ä.ini") }, { "R", "z.ini" } }, context))
		ids.push_back(file.id);
	REQUIRE(ids == std::vector<std::string>{ "z.ini", "Ä.ini", "ä.ini", "Ö.ini" });
}

TEST(clean_files_produce_no_diagnostics)
{
	fake_files files;
	files.contents = { { "a.ini", "[OneHanded]\nLevel = 5\n" }, { "b.ini", "[Smithing]\n" } };

	const auto [summary, seen] = load(files);
	REQUIRE(summary.files == 2);
	REQUIRE(summary.skipped == 0);
	REQUIRE(summary.errors == 0);
	REQUIRE(summary.warnings == 0);
	REQUIRE(seen.empty());
}

TEST(files_are_read_in_order)
{
	fake_files files;
	files.contents = { { "C/y.ini", "" }, { "B.ini", "" }, { "A/x.ini", "" } };
	std::vector<std::string> read_order;
	files.read_order = &read_order;

	load(files);
	REQUIRE(read_order == std::vector<std::string>{ "A/x.ini", "B.ini", "C/y.ini" });
}

TEST(a_fatal_error_skips_that_file_only)
{
	fake_files files;
	files.contents = { { "a.ini", "#if active(A.esp)\n" }, { "b.ini", "#if active(A.esp)\nX\n#endif\n" } };

	const auto [summary, seen] = load(files);
	REQUIRE(summary.files == 2);
	REQUIRE(summary.skipped == 1);
	REQUIRE(summary.errors == 1);
	REQUIRE(seen.size() == 1);
	REQUIRE(seen[0].file == "a.ini");
	REQUIRE(seen[0].code_ == code::preprocessor_unterminated_if);
}

TEST(warnings_do_not_skip_a_file)
{
	fake_files files;
	files.contents = { { "a.ini", "#if active(A.esp)\nX = 1\n#endif\n" } };

	const auto [summary, seen] = load(files, fake_data{}.without_plugins());
	REQUIRE(summary.skipped == 0);
	REQUIRE(summary.errors == 0);
	REQUIRE(summary.warnings == 1);
	REQUIRE(seen.size() == 1);
	REQUIRE(seen[0].code_ == code::preprocessor_plugins_txt_unavailable);
}

TEST(an_unreadable_file_is_reported_and_skipped)
{
	fake_files files;
	files.contents = { { "a.ini", "" }, { "b.ini", "" } };
	files.unreadable = { "a.ini" };

	const auto [summary, seen] = load(files);
	REQUIRE(summary.skipped == 1);
	REQUIRE(summary.errors == 1);
	REQUIRE(seen.size() == 1);
	REQUIRE(seen[0].file == "a.ini");
	REQUIRE(seen[0].code_ == code::loader_file_unreadable);
}

TEST(an_unreadable_folder_is_reported_once)
{
	fake_files files;
	files.folder_error = "access denied";

	const auto [summary, seen] = load(files);
	REQUIRE(summary.files == 0);
	REQUIRE(summary.errors == 1);
	REQUIRE(seen.size() == 1);
	REQUIRE(seen[0].file.empty());
	REQUIRE(seen[0].code_ == code::loader_folder_unreadable);
}

TEST(no_files_is_not_an_error)
{
	const auto [summary, seen] = load(fake_files{});
	REQUIRE(summary.files == 0);
	REQUIRE(summary.errors == 0);
	REQUIRE(seen.empty());
}

TEST(list_files_a_missing_folder_is_an_empty_list)
{
	const temp_root root;

	const auto files = loader::list_files(root.path, true);
	REQUIRE(files.has_value());
	REQUIRE(files->empty());
}

TEST(list_files_searches_subfolders_only_when_recursive)
{
	const temp_root root;
	std::filesystem::create_directories(root.path / "sub");
	for (const auto* name : { "a.ini", "sub/c.ini" })
		std::ofstream(root.path / name) << "x";

	auto deep = loader::list_files(root.path, true);
	std::ranges::sort(*deep);
	REQUIRE(*deep == std::vector<std::filesystem::path>{ "a.ini", "sub/c.ini" });
	REQUIRE(*loader::list_files(root.path, false) == std::vector<std::filesystem::path>{ "a.ini" });
}

TEST(list_takes_the_files_of_every_source_once_ignoring_case)
{
	const temp_root root;
	std::filesystem::create_directories(root.path / "sub");
	for (const auto* name : { "A_DISTR.INI", "b_DIST.ini", "plain.ini", "Pre_c.lsf", "d.lsf", "sub/e_DISTR.ini", "sub/Pre_f.lsf" })
		std::ofstream(root.path / name) << "x";

	static constexpr std::array sources{
		config_source{ test_folder, false, "_DISTR.ini" },
		config_source{ test_folder, false, "_DIST.ini" },
		config_source{ test_folder, true, ".lsf", "pre_" },
		config_source{ test_folder, true, "f.lsf" },
	};
	struct id_of
	{
		std::string operator()(const config_file& file, file_context&) const { return file.id; }
	};

	const auto result = run_reported(pipeline().then(loader{ sources }).then(id_of{}));

	auto paths = result.output;
	std::ranges::sort(paths);
	REQUIRE(paths == std::vector<std::string>{ "A_DISTR.INI", "Pre_c.lsf", "b_DIST.ini", "sub/Pre_f.lsf" });
	REQUIRE(result.report.general.empty());
}

TEST(protospid_errors_are_reported_and_the_file_is_not_skipped)
{
	fake_files files;
	files.contents = { { "a.ini", "A = 1\nFoo^bar = 2\nB = 3\n" } };

	const auto [summary, seen] = load(files);
	REQUIRE(summary.skipped == 0);
	REQUIRE(summary.errors == 1);
	REQUIRE(seen.size() == 1);
	REQUIRE(seen[0].file == "a.ini");
	REQUIRE(seen[0].code_ == code::parser_unknown_character);
}

TEST(protospid_errors_follow_the_preprocessor_warnings)
{
	fake_files files;
	files.contents = { { "a.ini", "#if active(A.esp)\nFoo^bar = 1\n#endif\n" } };

	const auto [summary, seen] = load(files, fake_data{}.without_plugins());
	REQUIRE(seen.size() == 2);
	REQUIRE(seen[0].code_ == code::preprocessor_plugins_txt_unavailable);
	REQUIRE(seen[1].code_ == code::parser_unknown_character);
}

TEST(a_skipped_file_is_not_parsed)
{
	fake_files files;
	files.contents = { { "a.ini", "#if active(A.esp)\nFoo^bar\n" } };

	const auto [summary, seen] = load(files);
	REQUIRE(summary.skipped == 1);
	REQUIRE(seen.size() == 1);
	REQUIRE(seen[0].code_ == code::preprocessor_unterminated_if);
}

TEST(protospid_options_are_passed_on)
{
	fake_files files;
	files.contents = { { "a.ini", "A = 0x1~My Mod.esp\n" } };

	REQUIRE(load(files).first.errors == 1);

	protospid::parser::options lenient;
	lenient.lenient_plugins = true;
	REQUIRE(load(files, fake_data{}, lenient).first.errors == 0);
}

TEST(list_files_returns_utf8_names_that_open_again)
{
	const temp_root root;
	std::filesystem::create_directories(root.path);
	std::ofstream(root.path / std::filesystem::path(u8"Über_中.ini")) << "x";

	const auto files = loader::list_files(root.path, true);
	REQUIRE(files.has_value());
	REQUIRE(*files == std::vector<std::filesystem::path>{ std::filesystem::path(u8"Über_中.ini") });

	file_report  report;
	file_context context{ report };
	REQUIRE(read_file{}({ root.path, files->front() }, context) == "x");
	REQUIRE(config_file{ root.path, files->front() }.id == "Über_中.ini");
}

TEST(read_file_keeps_the_text_in_the_context_of_its_file)
{
	const temp_root root;
	std::filesystem::create_directories(root.path);
	std::ofstream(root.path / "a.ini", std::ios::binary) << "A = 1\r\nB = 2\n";

	file_report  report;
	file_context context{ report };
	const auto   text = read_file{}({ root.path, "a.ini" }, context);
	REQUIRE(text == "A = 1\r\nB = 2\n");
}

TEST(read_file_of_a_missing_file_throws_unreadable)
{
	const temp_root root;

	file_report  report;
	file_context context{ report };
	try {
		read_file{}({ root.path, "missing.ini" }, context);
		FAIL("expected read_file to throw");
	} catch (const diagnostic& d) {
		REQUIRE(d.code_ == code::loader_file_unreadable);
	}
}

TEST(a_file_report_reads_only_the_lines_its_diagnostics_point_at)
{
	const temp_root root;
	std::filesystem::create_directories(root.path);
	std::ofstream(root.path / "a.ini", std::ios::binary) << "A = 1\r\nFoo^bar = 2\r\nB = 3\r\nBaz^qux = 4\r\n";

	const std::string text{ "A = 1\r\nFoo^bar = 2\r\nB = 3\r\nBaz^qux = 4\r\n" };

	const auto result = run_reported(pipeline()
	                                     .then(fake_files{ { { "a.ini", text } } })
	                                     .then(reading{ fake_files{ { { "a.ini", text } } } })
	                                     .then(lexer{})
	                                     .then(parser{}));
	REQUIRE(result.report.files.size() == 1);
	REQUIRE(result.report.files[0].diagnostics.size() == 2);

	auto file = result.report.files[0];
	file.source = root.path / "a.ini";
	const auto lines = file.read_source_lines();
	REQUIRE(lines.size() == 2);
	REQUIRE(lines.at(2) == "Foo^bar = 2");
	REQUIRE(lines.at(4) == "Baz^qux = 4");

	file.source.clear();
	REQUIRE(file.read_source_lines().empty());
}

TEST(the_logger_shows_the_source_line_only_when_asked_to)
{
	const temp_root root;
	std::filesystem::create_directories(root.path);
	const std::string text{ "A = 1\nFoo^bar = 2\n" };
	std::ofstream(root.path / "a.ini", std::ios::binary) << text;

	const fake_files files{ { { "a.ini", text } } };
	auto             result = run_reported(test_pipeline(files).then(reading{ files }).then(lexer{}).then(parser{}));
	REQUIRE(result.report.files.size() == 1);
	result.report.files[0].source = root.path / "a.ini";

	const auto logged = [&](bool show_source) {
		std::string all;
		log(result.report, [&](log_level, std::string_view line) { all += line; all += '\n'; }, show_source);
		return all;
	};

	REQUIRE(logged(true).contains("Foo^bar = 2"));
	REQUIRE(!logged(false).contains("Foo^bar = 2"));
}
