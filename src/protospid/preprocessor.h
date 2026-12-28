#pragma once
#include "protospid/config.h"
#include "protospid/context_values.h"
#include "protospid/diagnostic.h"
#include "protospid/environment.h"
#include "protospid/lexer.h"
#include "protospid/type_list.h"

namespace protospid
{
	class file_context;

	struct function_name : string_literal
	{
		consteval function_name(const char* text) :
			string_literal(text)
		{
			if (!is_valid(value))
				throw "a function name has to read as one word: letters, digits, '_' and non-ASCII characters, not only digits and not a hex number";
		}

		/// Must match what `lexer::tokenize` reads as a single `word`.
		static constexpr bool is_valid(std::string_view name) noexcept
		{
			const auto is_digit = [](char c) { return c >= '0' && c <= '9'; };
			const auto is_hex = [&](char c) { return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); };
			const auto is_word_char = [&](char c) { return is_digit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || static_cast<unsigned char>(c) >= 0x80; };

			if (name.empty() || !std::ranges::all_of(name, is_word_char))
				return false;

			if (!is_digit(name.front()))
				return true;

			if (name.size() >= 3 && name[0] == '0' && (name[1] == 'x' || name[1] == 'X') && is_hex(name[2]))  // a hex number
				return false;

			return !std::ranges::all_of(name, is_digit);  // a plain number
		}
	};

	/// What a function of `#if` gets besides its argument, and the only way it reports anything.
	class function_context
	{
	public:
		function_context(const context_values& values, const lexer::token& function, const lexer::token& argument) noexcept :
			values(&values), function_token(&function), argument_token(&argument) {}

		/// The value of type `T` that the file's context has, such as `active_plugins`. Throws if it has none, which fails the directive.
		template <class T>
		const T& get() const
		{
			return values->get<T>();
		}

		/// The name of the function as written. A diagnostic that is about the call as a whole belongs here.
		const lexer::token& function() const noexcept { return *function_token; }

		/// The argument's first token. A diagnostic that is about the argument belongs here.
		const lexer::token& argument() const noexcept { return *argument_token; }

		/// A diagnostic for the directive. Reporting one of `error` severity fails the directive as if it was thrown.
		void report(diagnostic d) { reports.push_back(std::move(d)); }

		/// A line for the file's report.
		void note(std::string line) { lines.push_back(std::move(line)); }

		std::span<const diagnostic>  reported() const noexcept { return reports; }
		std::span<const std::string> notes() const noexcept { return lines; }

	private:
		const context_values*    values;
		const lexer::token*      function_token;
		const lexer::token*      argument_token;
		std::vector<diagnostic>  reports{};
		std::vector<std::string> lines{};
	};

	namespace detail
	{
		template <class F, class Status>
		concept handler_for = std::invocable<std::decay_t<F>&, function_context&, std::string_view> &&
		                      (std::same_as<std::invoke_result_t<std::decay_t<F>&, function_context&, std::string_view>, bool> ||
								  std::same_as<std::invoke_result_t<std::decay_t<F>&, function_context&, std::string_view>, Status>);
	}

	/// Evaluates the preprocessor directives of a file's tokens, setting the `disabled` flag in-place on every directive line and on tokens inside inactive branches.
	/// An instance, holding its functions, is a pipeline stage: it forwards the lexer's output on.
	///
	///
	/// ## Directives
	///
	/// A preprocessor directive is a `token::directive` ('#') immediately followed by a
	/// `token::word` keyword. The lexer only emits `token::directive` when the '#' is the
	/// first meaningful character on its line and is directly followed by a Word; in every
	/// other position the '#' becomes a `token::comment`. So by the time the preprocessor
	/// runs, a `token::directive` is always a directive lead, and a non-directive '#' has
	/// already been folded into a comment - the preprocessor never has to recognize it.
	///
	/// Supported directives:
	///
	/// - `#if <condition>`     : defines a conditional branch that enables or disables the tokens that appear between #if and a matching closing directive.
	/// - `#else`               : defines an alternative branch when the linked #if's <condition> evaluates to `false`.
	/// - `#elseif <condition>` : defines an alternative branch that has its own condition, behaves as a regular #if.
	/// - `#endif`              : closes the matching #if branching.
	///
	///
	/// ## Nesting
	///
	/// Multiple `#if`s can appear inside existing branches.
	/// Each branching started with `#if` must have a matching `#endif`.
	/// If `#if`/`#endif` are unbalanced the stage throws a `diagnostic`.
	///
	///
	/// ## Conditions
	///
	/// They are evaluated on the go. The entire directive line should be well-formed and valid.
	///
	/// Supported grammar:
	///
	/// - ,: combines adjacent expressions using OR logic.
	/// - +: combines adjacent expressions using AND logic.
	/// - -: inverts the result of the expressions immediately to the right.
	/// - (): groups contained expressions, allowing to use such group as a single expression (e.g. combine it further with other expressions).
	///
	///
	/// ## Functions
	///
	/// Each condition can contain one or more functions.
	/// The functions may receive either a quoted or an unquoted argument.
	///
	/// Built-in functions:
	///
	/// - exists(<path>): passes when a file at <data folder>/<path> exists.
	/// - active(<name>): passes when a plugin (.esp, .esl, .esm) <name> is active in plugins.txt
	///                   or an skse plugin (.dll) <name> exists at Data/SKSE/Plugins/
	///                   or a config file <name> exists in one of the config sources
	///
	/// A mod can add functions of its own and replace these (see `with_handler`).
	///
	/// When plugins.txt is unavailable all active(<name>) checks that reference plugins (.esp/.esm/.esl) evaluate to `status::unknown`,
	/// which is treated in such a way that it will have no impact on the branch
	/// each such check also raises a `preprocessor_plugins_txt_unavailable` warning to notify the author that the resolution may be inaccurate.
	///
	/// When active(<name>) targets a config file it can also provide a path relative to the configs folder,
	/// to target a specific file with known subfolders.
	///
	/// In cases when only the name of a config file is provided and there are multiple config files with identical names appearing in the tree a warning will be emitted,
	/// notifying that the file closest to the root will be used as reference.
	///
	/// In order to disambiguate which config file should be used, one should either specify a unique path or explicitly mark wildcard match using */config.ini.
	/// File in the root directory can be disambiguated using ./config.ini path.
	///
	/// Any malformed or unrecognized preprocessor directives throw the `diagnostic`.
	/// Recoverable issues are reported to the file's report as warnings.
	struct preprocessor
	{
		/// What the built-in functions read from the context, which `loader` provides.
		using needs = type_list<config_sources, data_folder, active_plugins, active_skse_plugins, config_files>;

		/// Status for the `active()` / `exists()` check.
		enum class status : std::uint8_t
		{
			/// The target is inactive or missing in the current environment.
			inactive,

			/// The target is active / present in the current environment.
			active,

			/// The target's activeness could not be determined.
			///
			/// Only plugin (.esp/.esm/.esl) checks produce this when plugins.txt can't be read.
			/// The function that answers it reports the matching warning, such as `preprocessor_plugins_txt_unavailable`.
			unknown
		};

		/// A function of `#if`: gets the context and the argument as written (unquoted).
		using handler = std::function<status(function_context&, std::string_view)>;

		preprocessor();

		/// Adds the function `name(<argument>)`, or replaces the function that has this name, `active` and `exists` included.
		///
		/// `fn` takes a `function_context&` and a `std::string_view` and returns `status`, or `bool` for active / inactive.
		/// It fails the directive by throwing or by reporting an error to the context.
		/// Files can be preprocessed at the same time (`executor::parallel`), so a function that changes anything but its context has to guard it.
		template <class F>
			requires detail::handler_for<F, status>
		preprocessor& with_handler(function_name name, F&& fn) &
		{
			handlers.insert_or_assign(std::string(name.value), adapt(std::forward<F>(fn)));
			return *this;
		}

		template <class F>
			requires detail::handler_for<F, status>
		preprocessor with_handler(function_name name, F&& fn) &&
		{
			with_handler(name, std::forward<F>(fn));
			return std::move(*this);
		}

		/// Warnings and notes go to `context`; a malformed directive throws.
		lexer::output operator()(lexer::output lexed, file_context& context) const;

	private:
		template <class F>
		static handler adapt(F&& fn)
		{
			using result = std::invoke_result_t<std::decay_t<F>&, function_context&, std::string_view>;
			if constexpr (std::same_as<result, bool>) {
				return [fn = std::forward<F>(fn)](function_context& context, std::string_view argument) mutable {
					return fn(context, argument) ? status::active : status::inactive;
				};
			} else {
				return handler(std::forward<F>(fn));
			}
		}

		std::map<std::string, handler, std::less<>> handlers{};
	};
}

// Kleene three-valued logic: `unknown` propagates unless a determinate operand settles
// the result (active dominates OR, inactive dominates AND).
// See: https://en.wikipedia.org/wiki/Three-valued_logic#Kleene_and_Priest_logics
namespace protospid
{
	inline preprocessor::status operator!(preprocessor::status s)
	{
		using status = preprocessor::status;
		switch (s) {
		case status::active:
			return status::inactive;
		case status::inactive:
			return status::active;
		case status::unknown:
			return status::unknown;
		}
		return status::unknown;
	}

	inline preprocessor::status operator||(preprocessor::status a, preprocessor::status b)
	{
		using status = preprocessor::status;
		if (a == status::active || b == status::active)
			return status::active;
		else if (a == status::inactive && b == status::inactive)
			return status::inactive;
		else
			return status::unknown;
	}

	inline preprocessor::status operator&&(preprocessor::status a, preprocessor::status b)
	{
		using status = preprocessor::status;
		if (a == status::inactive || b == status::inactive)
			return status::inactive;
		else if (a == status::active && b == status::active)
			return status::active;
		else
			return status::unknown;
	}
}
