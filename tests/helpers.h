#pragma once
#include "protospid/pch.h"

#include "protospid/environment_loader.h"
#include "protospid/keep_report.h"
#include "protospid/loader.h"
#include "protospid/parser.h"
#include "protospid/pipeline/pipeline.h"
#include "protospid/preprocessor.h"

#include <atomic>
#include <chrono>

namespace protospid::tests
{
	using token = parser::token;
	using word = token::word;
	using number = token::number;
	using plugin = token::plugin;
	using form_ref = token::form_ref;
	using ref = token::ref;
	using range = token::range;
	using function = token::function;
	using group = token::group;
	using block = token::block;
	using symbol = token::symbol;

	/// The tokens of a declaration before its `=`: the header.
	inline std::span<const parser::token> header_of(const parser::item& i)
	{
		const auto equal = std::ranges::find_if(i.contents, [](const parser::token& t) { return t.is_symbol(lexer::token::equal); });
		return { i.contents.data(), static_cast<std::size_t>(equal - i.contents.begin()) };
	}

	/// The tokens of a declaration after its `=`: the body.
	inline std::span<const parser::token> body_of(const parser::item& i)
	{
		const auto header = header_of(i);
		return header.size() == i.contents.size() ? std::span<const parser::token>{} : std::span<const parser::token>{ i.contents }.subspan(header.size() + 1);
	}

	/// A folder in the system's temporary folder, with the files in it. It is gone with the object.
	class temp_folder
	{
	public:
		explicit temp_folder(const std::set<std::string>& files)
		{
			static std::atomic<unsigned> counter{ 0 };
			folder = std::filesystem::temp_directory_path() / std::format("protospid_tests_{}_{}", std::chrono::steady_clock::now().time_since_epoch().count(), counter++);

			for (const auto& file : files) {
				const auto path = folder / loader::to_path(file);
				std::filesystem::create_directories(path.parent_path());
				std::ofstream{ path } << "x";
			}
		}

		temp_folder(const temp_folder&) = delete;
		temp_folder& operator=(const temp_folder&) = delete;

		~temp_folder()
		{
			std::error_code ec;
			std::filesystem::remove_all(folder, ec);
		}

		const std::filesystem::path& path() const noexcept { return folder; }

	private:
		std::filesystem::path folder;
	};

	/// The world of a test: what is on disk, the plugins and the config files. Build one with the `with_*` members,
	/// e.g. `fake_data{}.with_files({ "a.nif" })`.
	struct fake_data
	{
		std::set<std::string>                   files{};                                // in the data folder
		std::vector<std::string>                skse_plugins{};                         // in Data/SKSE/Plugins
		std::optional<std::vector<std::string>> plugins{ std::vector<std::string>{} };  // nullopt: plugins.txt can't be read
		std::vector<std::string>                configs{};

		fake_data with_files(std::set<std::string> value) &&
		{
			files = std::move(value);
			return std::move(*this);
		}

		fake_data with_skse_plugins(std::vector<std::string> value) &&
		{
			skse_plugins = std::move(value);
			return std::move(*this);
		}

		fake_data with_plugins(std::vector<std::string> value) &&
		{
			plugins = std::move(value);
			return std::move(*this);
		}

		fake_data without_plugins() &&
		{
			plugins = std::nullopt;
			return std::move(*this);
		}

		fake_data with_config_files(std::vector<std::string> value) &&
		{
			configs = std::move(value);
			return std::move(*this);
		}

		active_plugins active() const
		{
			if (!plugins)
				return {};
			return { name_set(plugins->begin(), plugins->end()) };
		}

		active_skse_plugins active_skse() const { return { name_set(skse_plugins.begin(), skse_plugins.end()) }; }
	};

	/// ".ini" config files in "Configs".
	inline constexpr std::array test_sources{ config_source{ "Configs", true, ".ini" } };

	/// What `files_indexer` makes of `files`.
	inline config_files index_files(const std::vector<config_file>& files)
	{
		return files_indexer::index(files);
	}

	/// What the `#if` of a test answers from: the pieces `loader` keeps in the context.
	struct environment
	{
		config_sources      sources{};
		data_folder         data{};
		active_plugins      plugins{};
		active_skse_plugins skse_plugins{};
		config_files        files{};

		void apply(context_values& values) const
		{
			values.set(sources);
			values.set(data);
			values.set(plugins);
			values.set(skse_plugins);
			values.set(files);
		}
	};

	/// A context that has `env`.
	struct environment_values : context_values
	{
		explicit environment_values(const environment& env) { env.apply(*this); }
	};

	/// An environment for `data`, and the folder its files are in.
	struct test_env
	{
		std::shared_ptr<temp_folder> folder{};
		environment                  value{};

						   operator const environment&() const noexcept { return value; }
		const environment* operator->() const noexcept { return &value; }
	};

	inline test_env make_env(fake_data data)
	{
		test_env env;
		env.value.sources.list = test_sources;
		env.value.plugins = data.active();
		env.value.skse_plugins = data.active_skse();

		if (data.files.empty()) {
			env.value.data.path = "protospid_tests_no_such_folder";
		} else {
			env.folder = std::make_shared<temp_folder>(data.files);
			env.value.data.path = env.folder->path();
		}

		std::vector<config_file> found;
		for (const auto& path : data.configs)
			found.push_back({ "Configs", path });
		env.value.files = index_files(found);
		return env;
	}

	/// Files that are in memory: a list stage that lists them, and `reading` for the stage that reads them.
	struct fake_files
	{
		std::map<std::string, std::string> contents{};
		std::set<std::string>              unreadable{};
		std::optional<std::string>         folder_error{};
		std::vector<std::string>*          read_order{ nullptr };

		std::vector<config_file> operator()(no_input, list_context& context) const
		{
			std::vector<config_file> files;
			if (folder_error) {
				context.report(diagnostic::loader_folder_unreadable("Configs", *folder_error));
				return files;
			}
			for (const auto& [path, text] : contents)
				files.push_back({ "Configs", path });
			return files;
		}

		std::string_view read(const config_file& file, file_context& context) const
		{
			if (read_order)
				read_order->push_back(file.id);
			if (unreadable.contains(file.id))
				throw diagnostic::loader_file_unreadable(file.id, "the file could not be opened");
			return context.keep(contents.at(file.id));
		}
	};

	/// The stage that reads the files of `files`, in place of `read_file`.
	struct reading
	{
		fake_files files;

		std::string_view operator()(const config_file& file, file_context& context) const { return files.read(file, context); }
	};

	/// A pipeline that lists its items with `files`, with the plugins of `data` in place of those of the machine and traced to `sink`. It is in the list scope.
	inline auto test_pipeline(const fake_files& files, const fake_data& data = {}, log_sink sink = {})
	{
		return pipeline()
		    .then(files)
		    .traced(std::move(sink))
		    .template context<config_sources>({ test_sources })
		    .template context<data_folder>({})
		    .template context<active_plugins>(data.active())
		    .template context<active_skse_plugins>(data.active_skse())
		    .then(files_indexer{});
	}

	/// What a pipeline returned and the report it finished.
	template <class T>
	struct reported
	{
		T           output{};
		load_report report{};
	};

	/// A stage over all files that changes nothing, to get to the report scope from the file scope.
	struct unchanged
	{
		template <class T>
		std::vector<T> operator()(std::vector<T> files, merged_context&) const
		{
			return files;
		}
	};

	/// Runs `pipeline` with `keep_report` as its last stage, and returns what it returned with the report.
	template <class Pipeline, class... Args>
	auto run_reported(Pipeline pipeline, Args&&... args)
	{
		if constexpr (Pipeline::template accepts<keep_report>) {
			load_report report;
			auto        output = std::move(pipeline).then(keep_report{ &report }).run(std::forward<Args>(args)...);
			return reported<decltype(output)>{ std::move(output), std::move(report) };
		} else {
			return run_reported(std::move(pipeline).then(unchanged{}), std::forward<Args>(args)...);
		}
	}

	/// `lexer::tokenize` with the options the tests default to.
	inline lexer::output lex(std::string_view source, lexer::options opts = lexer::default_)
	{
		return lexer::tokenize(source, opts);
	}

	/// Runs the preprocessor over `lexed` in place and returns what it reported. A malformed directive throws.
	inline file_report preprocess(lexer::output& lexed, const environment& env, const preprocessor& pre = {})
	{
		file_report  report;
		file_context context{ report };
		env.apply(context);
		lexed = pre(std::move(lexed), context);
		return report;
	}

	struct processed
	{
		std::vector<std::string>      words;  // enabled words outside directive lines
		std::vector<diagnostic::code> warnings;
		std::vector<std::string>      notes;
	};

	/// Runs the lexer and the preprocessor. `source` must outlive the call (use a literal).
	inline processed run(std::string_view source, const environment& env, const preprocessor& pre = {})
	{
		auto lexed = lex(source);
		auto report = preprocess(lexed, env, pre);

		processed result;
		bool      directive_line = false;
		for (const auto& token : lexed.tokens) {
			if (token == lexer::token::newline)
				directive_line = false;
			else if (token == lexer::token::directive)
				directive_line = true;
			else if (token == lexer::token::word && !token.disabled() && !directive_line)
				result.words.emplace_back(token.value);
		}
		for (const auto& warning : report.diagnostics)
			result.warnings.push_back(warning.code_);
		result.notes = std::move(report.notes);
		return result;
	}

	struct protospid_parsed
	{
		protospid::parser::output out;
		std::vector<diagnostic>   errors;
	};

	/// Runs the lexer and ProtoSPID. `source` must outlive the result (use a literal).
	inline protospid_parsed protospid_parse(std::string_view source, const protospid::parser::options& options = {})
	{
		protospid_parsed result;
		file_report      report;
		file_context     context{ report };

		auto parsed = protospid::parser{ options }(lex(source), context);
		result.out = std::move(parsed);
		result.errors = std::move(report.diagnostics);
		return result;
	}
}
