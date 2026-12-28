#include "helpers.h"

#include "protospid/alphabetical_order.h"
#include "protospid/collect.h"
#include "protospid/parser.h"
#include "protospid/pipeline/pipeline.h"

#include <testing/testing.h>

#include <limits>
#include <mutex>

using namespace protospid;
using namespace protospid::tests;
using code = diagnostic::code;

namespace
{
	constexpr auto moduleName = "pipeline";

	/// A list stage of a mod: drops every file whose name starts with '_'.
	struct without_underscored
	{
		std::vector<config_file> operator()(std::vector<config_file> files, run_context&) const
		{
			std::erase_if(files, [](const config_file& file) { return file.id.starts_with('_'); });
			return files;
		}
	};

	auto start(std::map<std::string, std::string> contents, log_sink sink = {})
	{
		const fake_files files{ std::move(contents) };
		return test_pipeline(files, {}, std::move(sink)).then(alphabetical_order{}).then(reading{ files }).then(lexer{}).then(preprocessor{}).then(parser{});
	}

	std::string dump(const parser::token& t)
	{
		if (const auto* v = t.as<word>())
			return v->text;
		return "?";
	}

	/// What a stage of a mod builds from its item for the merge scope.
	struct counted
	{
		std::string id{};
		std::size_t file_index{ 0 };
		std::size_t value{ 0 };
	};

	/// text -> the words of it, which a stage of a mod could be.
	struct word_count
	{
		counted operator()(parser::output doc, item_context<config_file>& context) const
		{
			std::size_t count = 0;
			for (const auto& i : doc.items) {
				if (i.is_declaration()) {
					for (const auto& t : i.contents)
						count += t.is<word>();
				}
			}
			if (count == 0)
				context.note("no words");
			return { context.item().id, context.index(), count };
		}
	};

	struct word_list
	{
		std::vector<std::string> words{};
	};

	/// text -> the words themselves.
	struct words_of
	{
		word_list operator()(parser::output doc, file_context&) const
		{
			word_list list;
			for (const auto& i : doc.items) {
				if (!i.is_declaration())
					continue;
				for (const auto& t : i.contents) {
					if (const auto* w = t.as<word>())
						list.words.push_back(w->text);
				}
			}
			return list;
		}
	};

	struct failing
	{
		counted operator()(counted, file_context&) const { throw std::runtime_error("boom"); }
	};

	struct total
	{
		std::size_t operator()(std::vector<counted> files, run_context& context) const
		{
			std::size_t sum = 0;
			for (const auto& f : files)
				sum += f.value;
			context.summary(std::format("{} words", sum));
			return sum;
		}
	};

	struct failing_all
	{
		std::size_t operator()(std::size_t, run_context&) const { throw std::runtime_error("no good"); }
	};

	struct doubled
	{
		std::size_t operator()(std::size_t n, run_context&) const { return n * 2; }
	};

	struct chatty
	{
		std::size_t operator()(parser::output doc, file_context& context) const
		{
			context.debug("hello {}", 42);
			return doc.items.size();
		}
	};

	struct report_noop
	{
		template <class T>
		T operator()(T input, report_context& context) const
		{
			context.trace("report");
			return input;
		}
	};

	struct marker
	{
		int value{ 0 };
	};

	template <class Pipeline>
	concept erases_marker = requires(Pipeline pipeline) { std::move(pipeline).template context_erase<marker>(); };

	const fake_files a_file{ std::map<std::string, std::string>{ { "a.ini", "A = 1" } } };

	/// The list scope of a pipeline over one file.
	auto one_file()
	{
		return test_pipeline(a_file);
	}

	/// Collects what a traced pipeline logs, as "<level>:<line>".
	struct trace_log
	{
		static constexpr auto npos = std::numeric_limits<std::size_t>::max();

		std::vector<std::string> lines{};

		log_sink sink()
		{
			return [this](log_level level, std::string_view text) { lines.push_back(std::format("{}:{}", static_cast<int>(level), text)); };
		}

		/// The first line from `from` on that ends with `suffix`.
		std::size_t find(std::string_view suffix, std::size_t from = 0) const
		{
			for (std::size_t i = from; i < lines.size(); ++i) {
				if (lines[i].ends_with(suffix))
					return i;
			}
			return npos;
		}
	};
}

TEST(a_pipeline_returns_each_files_output_in_load_order)
{
	const auto result = start({ { "b.ini", "B = C" }, { "a.ini", "A = 1" } }).then(word_count{}).run();

	REQUIRE(result.size() == 2);
	REQUIRE(result[0].id == "a.ini");
	REQUIRE(result[0].value == 1);
	REQUIRE(result[1].id == "b.ini");
	REQUIRE(result[1].value == 2);
}

TEST(a_file_stage_knows_its_item_and_its_place_in_the_list)
{
	struct where
	{
		std::string operator()(parser::output, item_context<config_file>& context) const { return std::format("{}:{}", context.item().id, context.index()); }
	};

	const auto result = start({ { "b.ini", "B = C" }, { "a.ini", "A = 1" } }).then(where{}).run();

	REQUIRE(result.size() == 2);
	REQUIRE(result[0] == "a.ini:0");
	REQUIRE(result[1] == "b.ini:1");
}

TEST(a_context_sees_the_values_of_the_one_it_inherits)
{
	load_report report;
	list_context list{ report };
	list.set<marker>({ 1 });

	file_report file;
	file_context context{ file };
	REQUIRE(context.find<marker>() == nullptr);

	context.inherit(list);
	REQUIRE(context.get<marker>().value == 1);

	context.set_default<marker>([] { return marker{ 2 }; });
	REQUIRE(context.get<marker>().value == 1);

	context.edit<marker>([](marker& m) { m.value = 4; });
	REQUIRE(context.get<marker>().value == 4);
	REQUIRE(list.get<marker>().value == 1);
}

TEST(a_value_set_in_the_list_scope_reaches_every_later_scope)
{
	struct in_file
	{
		int operator()(std::string_view, file_context& context) const { return context.get<marker>().value; }
	};
	struct in_merge
	{
		int operator()(std::vector<int> files, merged_context& context) const { return files.front() * 100 + context.get<marker>().value; }
	};
	struct in_report
	{
		int operator()(int input, report_context& context) const { return input * 100 + context.get<marker>().value; }
	};

	REQUIRE(one_file().context<marker>({ 7 }).then(reading{ a_file }).then(in_file{}).then(in_merge{}).then(in_report{}).run() == 70707);
}

TEST(a_value_set_in_the_merge_scope_reaches_the_report_scope)
{
	struct in_file
	{
		int operator()(std::string_view, file_context&) const { return 1; }
	};
	struct set_in_merge
	{
		int operator()(std::vector<int> files, merged_context& context) const
		{
			context.set<marker>({ 8 });
			return files.front();
		}
	};
	struct in_report
	{
		int operator()(int, report_context& context) const { return context.get<marker>().value; }
	};

	REQUIRE(one_file().then(reading{ a_file }).then(in_file{}).then(set_in_merge{}).then(in_report{}).run() == 8);
}

TEST(a_value_set_in_the_file_scope_stays_with_its_file)
{
	struct set_in_file
	{
		int operator()(std::string_view, file_context& context) const
		{
			context.set<marker>({ 5 });
			return context.get<marker>().value;
		}
	};
	struct in_merge
	{
		int operator()(std::vector<int> files, merged_context& context) const { return files.front() * 10 + (context.find<marker>() == nullptr); }
	};

	REQUIRE(one_file().then(reading{ a_file }).then(set_in_file{}).then(in_merge{}).run() == 51);
}

TEST(a_file_can_replace_a_value_of_the_list_scope_for_itself)
{
	struct replace_in_a
	{
		int operator()(std::string_view, item_context<config_file>& context) const
		{
			if (context.item().id == "a.ini")
				context.set<marker>({ 9 });
			return context.get<marker>().value;
		}
	};
	struct in_merge
	{
		int operator()(std::vector<int> files, merged_context& context) const { return (files[0] * 100 + files[1]) * 100 + context.get<marker>().value; }
	};

	const auto contents = std::map<std::string, std::string>{ { "a.ini", "A = 1" }, { "b.ini", "B = 1" } };
	const fake_files files{ contents };
	REQUIRE(test_pipeline(files).context<marker>({ 7 }).then(reading{ files }).then(replace_in_a{}).then(in_merge{}).run() == 90707);
}

TEST(a_context_value_can_be_edited_in_place_or_made_from_nothing)
{
	struct in_file
	{
		int operator()(std::string_view, file_context& context) const { return context.get<marker>().value; }
	};

	const auto edited = one_file().context<marker>({ 1 }).context<marker>([](marker& m) { m.value += 10; }).then(reading{ a_file }).then(in_file{}).run();
	REQUIRE(edited.front() == 11);

	const auto made = one_file().context<marker>([](marker& m) { m.value = 3; }).then(reading{ a_file }).then(in_file{}).run();
	REQUIRE(made.front() == 3);
}

TEST(a_context_value_can_be_filled_from_what_the_stage_before_returned)
{
	struct in_file
	{
		std::size_t operator()(std::string_view text, file_context& context) const { return context.get<marker>().value + text.size(); }
	};

	const auto result = one_file().then(reading{ a_file }).context<marker>([](marker& m, std::string_view text) { m.value = static_cast<int>(text.size()); }).then(in_file{}).run();
	const auto size = one_file().then(reading{ a_file }).context<marker>({}).then(in_file{}).run();
	REQUIRE(result.front() == size.front() * 2);
}

TEST(a_scope_can_erase_a_value_it_set)
{
	struct is_gone
	{
		int operator()(std::string_view, file_context& context) const { return context.find<marker>() == nullptr; }
	};
	struct needs_marker
	{
		using needs = type_list<marker>;

		int operator()(std::string_view, file_context&) const { return 0; }
	};

	const auto result = one_file().then(reading{ a_file }).context<marker>({ 1 }).context_erase<marker>().then(is_gone{}).run();
	REQUIRE(result.front() == 1);

	using with_marker = decltype(test_pipeline(fake_files{}).then(reading{}).context<marker>({}));
	using without_marker = decltype(std::declval<with_marker>().context_erase<marker>());
	using from_list = decltype(test_pipeline(fake_files{}).context<marker>({}));

	static_assert(with_marker::accepts<needs_marker>);
	static_assert(!without_marker::accepts<needs_marker>, "a stage can't need a value that was erased before it");
	static_assert(erases_marker<with_marker>);
	static_assert(!erases_marker<without_marker>, "there is nothing left to erase");
	static_assert(!erases_marker<from_list>, "the list scope's value reaches the file scopes, so erasing it in the list scope would still show in the others");
}

TEST(erasing_in_a_scope_does_not_remove_the_value_it_inherits)
{
	load_report report;
	list_context list{ report };

	file_report  file;
	file_context context{ file };
	context.inherit(list);

	list.set<marker>({ 1 });
	context.erase<marker>();
	REQUIRE(context.get<marker>().value == 1);

	context.set<marker>({ 2 });
	context.erase<marker>();
	REQUIRE(context.get<marker>().value == 1);
}

TEST(a_stage_that_reads_a_value_nobody_set_fails_its_file)
{
	struct in_file
	{
		int operator()(std::string_view, file_context& context) const { return context.get<marker>().value; }
	};

	const auto result = run_reported(one_file().then(reading{ a_file }).then(in_file{}));
	REQUIRE(result.output.empty());
	REQUIRE(result.report.files[0].skipped);
	REQUIRE(result.report.files[0].diagnostics[0].code_ == code::pipeline_stage_failed);
}

TEST(skipped_files_are_left_out_but_keep_their_index)
{
	const auto result = run_reported(start({ { "a.ini", "#if active(A.esp)\n" }, { "b.ini", "B = 1" } }).then(word_count{}));

	REQUIRE(result.output.size() == 1);
	REQUIRE(result.output[0].file_index == 1);
	REQUIRE(result.output[0].id == "b.ini");
	REQUIRE(result.report.files.size() == 2);
	REQUIRE(result.report.files[0].skipped);
	REQUIRE(result.report.files[0].diagnostics.size() == 1);
}

TEST(a_stage_that_throws_skips_its_file_and_keeps_the_others)
{
	const auto result = run_reported(start({ { "a.ini", "A = 1" }, { "b.ini", "B = 1" } }).then(word_count{}).then(failing{}));

	REQUIRE(result.output.empty());
	REQUIRE(result.report.skipped() == 2);
	REQUIRE(result.report.errors() == 2);
	REQUIRE(result.report.files[0].diagnostics[0].code_ == code::loader_file_unreadable);
}

TEST(notes_are_kept_with_their_file)
{
	const auto result = run_reported(start({ { "a.ini", "1 = 1" }, { "b.ini", "B = 1" } }).then(word_count{}));

	REQUIRE(result.report.files[0].notes == std::vector<std::string>{ "no words" });
	REQUIRE(result.report.files[1].notes.empty());
}

TEST(the_first_stage_over_all_files_gathers_them)
{
	const auto result = run_reported(start({ { "a.ini", "A = B" }, { "b.ini", "C = 1" } }).then(word_count{}).then(total{}));

	REQUIRE(result.output == 3);
	REQUIRE(result.report.summary == std::vector<std::string>{ "3 words" });
}

TEST(stages_over_all_files_run_in_order)
{
	const auto result = start({ { "a.ini", "A = B" }, { "b.ini", "C = 1" } }).then(word_count{}).then(total{}).then(doubled{}).run();

	REQUIRE(result == 6);
}

TEST(per_file_stages_alone_return_the_files)
{
	const auto result = start({ { "a.ini", "A = 1" } }).then(word_count{}).run();

	REQUIRE(result.size() == 1);
	REQUIRE(result[0].value == 1);
}

TEST(a_failing_stage_over_all_files_is_reported_and_the_output_is_empty)
{
	const auto result = run_reported(start({ { "a.ini", "A = 1" } }).then(word_count{}).then(total{}).then(failing_all{}));

	REQUIRE(result.output == 0);
	REQUIRE(result.report.general.size() == 1);
	REQUIRE(result.report.general[0].code_ == code::pipeline_stage_failed);
	REQUIRE(result.report.files.size() == 1);
}

TEST(parallel_gives_the_same_result_as_serial)
{
	std::map<std::string, std::string> contents;
	for (int i = 0; i < 40; ++i)
		contents.emplace(std::format("f{:02}.ini", i), i % 7 == 0 ? "#if active(A.esp)\nFoo^bar\n" : std::format("A = B{}\nFoo^bar = 1", i));

	const auto serial = run_reported(start(contents).then(word_count{}), executor::serial{});
	const auto parallel = run_reported(start(contents).then(word_count{}), executor::parallel{});

	REQUIRE(serial.output.size() == parallel.output.size());
	REQUIRE(serial.report.files.size() == parallel.report.files.size());
	for (std::size_t i = 0; i < serial.output.size(); ++i) {
		REQUIRE(serial.output[i].id == parallel.output[i].id);
		REQUIRE(serial.output[i].value == parallel.output[i].value);
	}
	for (std::size_t i = 0; i < serial.report.files.size(); ++i) {
		REQUIRE(serial.report.files[i].skipped == parallel.report.files[i].skipped);
		REQUIRE(serial.report.files[i].diagnostics.size() == parallel.report.files[i].diagnostics.size());
	}
}

TEST(the_preprocessor_can_be_left_out)
{
	const fake_files files{ { { "a.ini", "A = B" } } };
	const auto       result = test_pipeline(files).then(reading{ files }).then(lexer{}).then(parser{}).then(word_count{}).run();

	REQUIRE(result.size() == 1);
	REQUIRE(result[0].value == 2);
}

TEST(an_unreadable_folder_leaves_the_stages_over_all_files_an_empty_list)
{
	const fake_files files{ {}, {}, "denied" };
	const auto       result = run_reported(test_pipeline(files).then(reading{ files }).then(lexer{}).then(parser{}).then(word_count{}).then(total{}));

	REQUIRE(result.output == 0);
	REQUIRE(result.report.general.size() == 1);
	REQUIRE(result.report.general[0].code_ == code::loader_folder_unreadable);
}

TEST(list_stages_decide_which_files_are_read_and_active)
{
	const fake_files files{ { { "_off.ini", "X" }, { "a.ini", "#if active(_off.ini)\nHidden = 1\n#endif\nA = 1\n#if active(a.ini)\nB = 1\n#endif\n" } } };

	const auto result = pipeline()
	                        .then(files)
	                        .context<config_sources>({ test_sources })
	                        .context<data_folder>({})
	                        .context<active_plugins>({})
	                        .context<active_skse_plugins>({})
	                        .then(without_underscored{})
	                        .then(files_indexer{})
	                        .then(alphabetical_order{})
	                        .then(reading{ files })
	                        .then(lexer{})
	                        .then(preprocessor{})
	                        .then(parser{})
	                        .then(word_count{})
	                        .run();

	REQUIRE(result.size() == 1);
	REQUIRE(result[0].value == 2);
}

TEST(collect_gathers_the_outputs_in_load_order)
{
	const auto result = start({ { "a.ini", "A = B" }, { "b.ini", "C = 1" } }).then(word_count{}).then(collect{}).run();

	REQUIRE(result.size() == 2);
	REQUIRE(result[0].value == 2);
	REQUIRE(result[1].value == 1);
}

TEST(collect_with_a_projection_flattens_the_range_it_picks)
{
	const auto result = start({ { "a.ini", "A = B" }, { "b.ini", "C = 1" } }).then(words_of{}).then(collect{ &word_list::words }).run();

	REQUIRE(result == std::vector<std::string>{ "A", "B", "C" });
}

TEST(a_traced_pipeline_logs_each_stage_of_a_file_in_order)
{
	trace_log log;
	start({ { "a.ini", "A = 1" } }, log.sink()).then(word_count{}).run();

	std::size_t at = 0;
	for (const auto* line : { "reading begin", "reading end", "lexer begin", "lexer end", "preprocessor begin", "preprocessor end", "parser begin", "parser end", "word_count begin", "word_count end" }) {
		const auto found = log.find(line, at);
		REQUIRE(found != trace_log::npos);
		at = found + 1;
	}
}

TEST(trace_lines_of_a_file_carry_its_id)
{
	trace_log log;
	start({ { "a.ini", "A = 1" } }, log.sink()).then(word_count{}).run();

	const auto begin = log.find("word_count begin");
	REQUIRE(begin != trace_log::npos);
	REQUIRE(log.lines[begin].starts_with(std::format("{}:a.ini: ", static_cast<int>(log_level::trace))));
}

TEST(where_traced_is_called_does_not_matter)
{
	const fake_files files{ { { "a.ini", "A = 1" } } };
	trace_log        first, middle, last;

	test_pipeline(files, {}, first.sink()).then(reading{ files }).then(lexer{}).then(parser{}).then(word_count{}).run();
	test_pipeline(files).then(reading{ files }).then(lexer{}).traced(middle.sink()).then(parser{}).then(word_count{}).run();
	test_pipeline(files).then(reading{ files }).then(lexer{}).then(parser{}).then(word_count{}).traced(last.sink()).run();

	REQUIRE(!first.lines.empty());
	REQUIRE(first.lines == middle.lines);
	REQUIRE(first.lines == last.lines);
}

TEST(the_last_traced_wins_and_an_empty_one_turns_tracing_off)
{
	const fake_files files{ { { "a.ini", "A = 1" } } };
	trace_log        first, second, off;

	test_pipeline(files, {}, first.sink()).traced(second.sink()).then(reading{ files }).then(lexer{}).then(parser{}).then(word_count{}).run();
	test_pipeline(files, {}, off.sink()).traced(log_sink{}).then(reading{ files }).then(lexer{}).then(parser{}).then(word_count{}).run();

	REQUIRE(first.lines.empty());
	REQUIRE(!second.lines.empty());
	REQUIRE(off.lines.empty());
}

TEST(a_traced_pipeline_logs_the_size_of_the_listing)
{
	trace_log log;
	const fake_files files{ { { "a.ini", "A = 1" } } };
	test_pipeline(files, {}, log.sink()).then(reading{ files }).then(lexer{}).then(parser{}).then(word_count{}).run();

	const auto listing = log.find("1 item(s) listed");
	REQUIRE(listing != trace_log::npos);
	REQUIRE(log.find(" begin") != trace_log::npos);
}

TEST(stages_can_trace_and_debug_through_their_context)
{
	trace_log log;
	start({ { "a.ini", "A = 1" } }, log.sink()).then(chatty{}).run();

	const auto hello = log.find("a.ini: hello 42");
	REQUIRE(hello != trace_log::npos);
	REQUIRE(log.lines[hello].starts_with(std::format("{}:", static_cast<int>(log_level::debug))));
	REQUIRE(hello > log.find("chatty begin"));
	REQUIRE(hello < log.find("chatty end"));
}

TEST(stages_over_all_files_and_post_process_stages_are_traced)
{
	trace_log log;
	start({ { "a.ini", "A = 1" } }, log.sink()).then(word_count{}).then(total{}).then(report_noop{}).run();

	std::size_t at = 0;
	for (const auto* line : { "total begin", "total end", "report_noop begin", "0:report", "report_noop end" }) {
		const auto found = log.find(line, at);
		REQUIRE(found != trace_log::npos);
		at = found + 1;
	}
}

TEST(a_stage_that_throws_leaves_its_begin_without_an_end)
{
	trace_log log;
	start({ { "a.ini", "A = 1" } }, log.sink()).then(word_count{}).then(failing{}).run();

	REQUIRE(log.find("failing begin") != trace_log::npos);
	REQUIRE(log.find("failing end") == trace_log::npos);
}

TEST(tracing_a_parallel_run_logs_every_file)
{
	std::map<std::string, std::string> contents;
	for (int i = 0; i < 20; ++i)
		contents.emplace(std::format("f{:02}.ini", i), "A = B");

	std::mutex  mutex;
	std::size_t count = 0;
	start(contents, [&](log_level, std::string_view text) {
		if (text.ends_with("word_count end")) {
			std::scoped_lock lock{ mutex };
			++count;
		}
	}).then(word_count{})
		.run(executor::parallel{});

	REQUIRE(count == 20);
}

namespace
{
	/// `#if` of the one file that a pipeline over `text` answers with `with_handler`'s function.
	const fake_files listed_file{ { { "a.ini", "#if listed(a.ini)\nA = 1\n#endif\n" } } };

	std::size_t words_after(auto&& pipeline_so_far, const preprocessor& pre)
	{
		const auto result = std::move(pipeline_so_far).then(reading{ listed_file }).then(lexer{}).then(pre).then(parser{}).then(word_count{}).run();
		return result.at(0).value;
	}
}

TEST(a_context_value_set_before_a_loader_stage_is_kept_by_it)
{
	const fake_files files{ { { "a.ini", "#if active(A.esp)\nA = 1\n#endif\n#if active(B.dll)\nB = 1\n#endif\n#if active(C.esp)\nC = 1\n#endif\n" } } };

	const auto result = pipeline()
	                        .then(files)
	                        .context<active_plugins>(active_plugins{ name_set{ "A.esp" } })
	                        .context<active_skse_plugins>(active_skse_plugins{ name_set{ "B.dll" } })
	                        .context<config_sources>({ test_sources })
	                        .context<data_folder>({})
	                        .then(plugins_txt_loader{})
	                        .then(files_indexer{})
	                        .then(reading{ files })
	                        .then(lexer{})
	                        .then(preprocessor{})
	                        .then(parser{})
	                        .then(word_count{})
	                        .run();

	REQUIRE(result.size() == 1);
	REQUIRE(result[0].value == 2);
}

TEST(a_context_value_set_after_a_loader_stage_replaces_its_value)
{
	const fake_files files{ { { "a.ini", "#if active(A.esp)\nA = 1\n#endif\n#if active(Other.esp)\nB = 1\n#endif\n" } } };

	const auto result = pipeline()
	                        .then(files)
	                        .context<config_sources>({ test_sources })
	                        .context<data_folder>({})
	                        .context<active_skse_plugins>({})
	                        .then(plugins_txt_loader{})
	                        .context<active_plugins>(active_plugins{ name_set{ "A.esp" } })
	                        .then(files_indexer{})
	                        .then(reading{ files })
	                        .then(lexer{})
	                        .then(preprocessor{})
	                        .then(parser{})
	                        .then(word_count{})
	                        .run();

	REQUIRE(result.size() == 1);
	REQUIRE(result[0].value == 1);
}

TEST(a_data_folder_value_replaces_the_default_data_folder)
{
	REQUIRE(words_after(test_pipeline(listed_file).context<data_folder>({ "elsewhere" }),
				preprocessor{}.with_handler("listed", [](function_context& context, std::string_view) { return context.get<data_folder>().path == "elsewhere"; }))
		== 1);
}

TEST(a_files_value_replaces_the_default_index)
{
	REQUIRE(words_after(test_pipeline(listed_file).context<config_files>(index_files(std::vector<config_file>{ { "R", "a.ini" } })),
				preprocessor{}.with_handler("listed", [](function_context& context, std::string_view argument) { return context.get<config_files>().files.contains(argument); }))
		== 1);
}

TEST(a_function_added_to_the_preprocessor_is_called_by_the_pipeline)
{
	REQUIRE(words_after(test_pipeline(listed_file),
				preprocessor{}.with_handler("listed", [](function_context& context, std::string_view argument) { return context.get<config_files>().files.contains(argument); }))
		== 1);
}

TEST(a_function_can_leave_a_note_in_the_report_of_its_file)
{
	const fake_files files{ { { "a.ini", "#if noted(a)\n#endif\n" } } };
	const auto       result = run_reported(test_pipeline(files)
			.then(reading{ files })
			.then(lexer{})
			.then(preprocessor{}.with_handler("noted", [](function_context& context, std::string_view argument) {
				context.note(std::format("looked at {}", argument));
				return true;
			}))
			.then(parser{})
			.then(word_count{}));

	REQUIRE(result.report.files[0].notes == std::vector<std::string>{ "looked at a", "no words" });
}

namespace
{
	struct plus_one
	{
		std::size_t operator()(std::size_t n, file_context&) const { return n + 1; }
	};

	struct times_two
	{
		std::size_t operator()(std::size_t n, file_context&) const { return n * 2; }
	};

	/// A stage made of stages of its own: the number of items, plus one, times two.
	struct in_steps
	{
		std::size_t operator()(parser::output doc, file_context& context) const
		{
			return pipeline(context).then(just{ doc.items.size() }).then(plus_one{}).then(times_two{}).run();
		}
	};

	struct failing_in_steps
	{
		counted operator()(parser::output, file_context& context) const
		{
			return pipeline(context).then(just{ counted{} }).then(failing{}).run();
		}
	};

	/// An all-files stage made of stages of its own.
	struct all_in_steps
	{
		std::size_t operator()(std::vector<counted> files, merged_context& context) const
		{
			return pipeline(context).then(just{ std::move(files) }).then(total{}).run();
		}
	};

	using after_a_file_stage = decltype(test_pipeline(fake_files{}).then(reading{}).then(lexer{}));
	using after_listing = decltype(pipeline().then(fake_files{}));
	using after_data_folder = decltype(pipeline().then(fake_files{}).context<data_folder>({}));
	using lexed_without_environment = decltype(pipeline().then(fake_files{}).then(reading{}).then(lexer{}));
	using inside_a_file_stage = decltype(pipeline(std::declval<file_context&>()));

	static_assert(after_a_file_stage::accepts<parser>);
	static_assert(!after_a_file_stage::accepts<total>, "an all-files stage needs the output of the file stages, not a lexer's");
	static_assert(!after_a_file_stage::accepts<without_underscored>, "a list stage can't follow a file stage");
	static_assert(after_a_file_stage::accepts<preprocessor>);
	static_assert(!lexed_without_environment::accepts<preprocessor>, "the preprocessor needs the environment pieces that no stage before it put in the context");
	static_assert(!after_listing::accepts<skse_folder_loader>, "it needs the data folder in the context");
	static_assert(after_data_folder::accepts<skse_folder_loader>);
	static_assert(after_listing::accepts<data_folder_loader>);
	static_assert(!inside_a_file_stage::accepts<plus_one>, "the first stage of an embedded pipeline has no input to give it");
	static_assert(inside_a_file_stage::accepts<just<int>>);
	static_assert(!inside_a_file_stage::accepts<total>, "an embedded pipeline stays in its scope");
	static_assert(!inside_a_file_stage::accepts<without_underscored>, "an embedded pipeline stays in its scope");
}

TEST(a_stage_can_be_made_of_steps_of_its_own)
{
	const auto result = start({ { "a.ini", "A = 1" } }).then(in_steps{}).run();

	REQUIRE(result.size() == 1);
	REQUIRE(result[0] == 4);
}

TEST(the_steps_of_a_stage_are_traced_between_its_own_begin_and_end)
{
	trace_log log;
	start({ { "a.ini", "A = 1" } }, log.sink()).then(in_steps{}).run();

	std::size_t at = 0;
	for (const auto* line : { "in_steps begin", "plus_one begin", "plus_one end", "times_two begin", "times_two end", "in_steps end" }) {
		const auto found = log.find(line, at);
		REQUIRE(found != trace_log::npos);
		at = found + 1;
	}
}

TEST(a_named_stage_is_traced_by_its_name)
{
	trace_log  log;
	const auto pass = [](const auto& result, auto&) { return result; };
	start({ { "a.ini", "A = 1" } }, log.sink()).then(in_steps{}).then("passed_on", pass).run();

	REQUIRE(log.find("passed_on begin") != trace_log::npos);
	REQUIRE(log.find("passed_on end") != trace_log::npos);
	REQUIRE(log.find("lambda") == trace_log::npos);
}

TEST(a_step_that_throws_skips_the_file_of_its_stage)
{
	const auto result = run_reported(start({ { "a.ini", "A = 1" }, { "b.ini", "B = 1" } }).then(failing_in_steps{}));

	REQUIRE(result.output.empty());
	REQUIRE(result.report.skipped() == 2);
	REQUIRE(result.report.files[0].diagnostics[0].code_ == code::loader_file_unreadable);
}

TEST(an_all_files_stage_can_be_made_of_steps_of_its_own)
{
	const auto result = run_reported(start({ { "a.ini", "A = B" }, { "b.ini", "C = 1" } }).then(word_count{}).then(all_in_steps{}));

	REQUIRE(result.output == 3);
	REQUIRE(result.report.summary == std::vector<std::string>{ "3 words" });
}
