#pragma once
#include "protospid/context.h"
#include "protospid/functions.h"

namespace protospid
{
	/// What a declaration's header, the part before `=`, can be.
	namespace header
	{
		/// The word `Name`.
		template <fixed_string Name>
		struct keyword
		{
			using value_type = std::monostate;
			static constexpr std::string_view name = Name.view();
		};

		/// `Name(arguments)`.
		template <fixed_string Name>
		struct call
		{
			using value_type = std::vector<argument>;
			static constexpr std::string_view name = Name.view();
		};

		/// Whatever `Read` accepts: `std::optional<R> Read(std::span<const parser::token>)`, empty if the header is not its own.
		template <auto Read>
		struct custom
		{
			using value_type = typename std::invoke_result_t<decltype(Read), std::span<const parser::token>>::value_type;
		};
	}

	/// What a declaration's body, the part after `=`, can be.
	namespace body
	{
		/// A single term.
		struct value
		{
			using value_type = term;
		};

		/// Terms separated by `,`.
		struct list
		{
			using value_type = std::vector<term>;
		};

		/// A condition made of the calls of `Functions`, numbers and, if allowed, plain terms.
		template <class Functions, terms Terms = terms::forbidden>
		struct expression
		{
			using value_type = protospid::syntax_tree;
		};

		/// Whatever `Read` makes of the tokens: `R Read(std::span<const parser::token>, location end)`, which throws a `diagnostic` for what it can't read.
		template <auto Read>
		struct custom
		{
			using value_type = std::invoke_result_t<decltype(Read), std::span<const parser::token>, location>;
		};
	}

	/// A kind of declaration a mod has. `Key` is the mod's value for it.
	template <auto Key, class Header, class Body, bool Repeatable = false>
	struct declaration
	{
		using header_type = Header;
		using body_type = Body;
		static constexpr auto key = Key;
		static constexpr bool repeats = Repeatable;

		/// The same declaration, which an expansion in the header may write several of.
		using repeatable = declaration<Key, Header, Body, true>;
	};

	/// An entry that is an annotation: its item has the tokens.
	struct annotation
	{};

	/// An entry that has an error, already reported.
	struct rejected
	{};

	/// An entry that is a declaration of kind `D`.
	template <class D>
	struct declared
	{
		static constexpr auto key = D::key;

		typename D::header_type::value_type header{};
		typename D::body_type::value_type   body{};
	};

	namespace detail
	{
		template <class Header>
		struct header_traits
		{
			static constexpr int              form = 0;
			static constexpr std::string_view name{};
		};

		template <fixed_string Name>
		struct header_traits<header::keyword<Name>>
		{
			static constexpr int              form = 1;
			static constexpr std::string_view name = header::keyword<Name>::name;
		};

		template <fixed_string Name>
		struct header_traits<header::call<Name>>
		{
			static constexpr int              form = 2;
			static constexpr std::string_view name = header::call<Name>::name;
		};

		template <class Body>
		struct body_reader;

		template <>
		struct body_reader<body::value>
		{
			static term read(std::span<const parser::token> tokens, location end, std::span<const modifier_info> modifiers, std::vector<diagnostic>&) { return read_value(tokens, end, modifiers); }
		};

		template <>
		struct body_reader<body::list>
		{
			static std::vector<term> read(std::span<const parser::token> tokens, location end, std::span<const modifier_info> modifiers, std::vector<diagnostic>&) { return read_list(tokens, end, modifiers); }
		};

		template <class Functions, terms Terms>
		struct body_reader<body::expression<Functions, Terms>>
		{
			static protospid::syntax_tree read(std::span<const parser::token> tokens, location end, std::span<const modifier_info> modifiers, std::vector<diagnostic>& warnings)
			{
				return read_expression(tokens, end, Functions::table, modifiers, Terms, warnings);
			}
		};

		template <auto Read>
		struct body_reader<body::custom<Read>>
		{
			static auto read(std::span<const parser::token> tokens, location end, std::span<const modifier_info>, std::vector<diagnostic>&) { return Read(tokens, end); }
		};

		/// The two sides of a declaration.
		struct sides
		{
			std::span<const parser::token> header{};
			std::span<const parser::token> body{};

			/// Where something missing at the end of the body is.
			location end{};
		};

		sides split(const parser::item& declaration);

		/// Whether the header is the single word `name`.
		bool is_keyword(std::span<const parser::token> header, std::string_view name);

		/// Whether the header is a call of `name`.
		bool is_call(std::span<const parser::token> header, std::string_view name);

		/// The arguments of a header that is `name(...)`.
		std::optional<std::vector<argument>> call_arguments(std::span<const parser::token> header, std::string_view name, std::span<const modifier_info> modifiers);

		/// Throws what is wrong with a header that no declaration took. `keywords` and `calls` are the names that are declared in that form.
		[[noreturn]] void reject_header(std::span<const parser::token> header, std::span<const std::string_view> keywords, std::span<const std::string_view> calls);
	}

	/// The pipeline stage that reads the parser's items with a mod's declarations. Keywords are matched first, then the rest in the declared order.
	/// A header with expansions that no custom header takes gives an entry for each header it stands for, all with the same item.
	template <class Modifiers, class... Declarations>
	struct syntax_stage
	{
		struct entry
		{
			/// Of `output::items`.
			std::size_t item{};

			std::variant<annotation, rejected, declared<Declarations>...> content{};
		};

		struct output
		{
			std::vector<parser::item>     items{};
			std::vector<entry>            entries{};
			std::vector<std::string_view> lines{};
		};

		output operator()(parser::output parsed, file_context& context) const
		{
			output result{ std::move(parsed.items), {}, std::move(parsed.lines) };
			result.entries.reserve(result.items.size());

			std::vector<diagnostic> warnings;
			for (std::size_t i = 0; i < result.items.size(); ++i) {
				const auto& item = result.items[i];
				if (item.malformed) {
					result.entries.push_back({ i, rejected{} });
				} else if (item.is_annotation()) {
					result.entries.push_back({ i, annotation{} });
				} else {
					const auto first = result.entries.size();
					try {
						declare(i, item, result.entries, warnings);
					} catch (const diagnostic& error) {
						context.report(error);
						result.entries.resize(first);
						result.entries.push_back({ i, rejected{} });
					}
				}
				report_once(warnings, context);
			}
			return result;
		}

	private:
		/// A body read for several headers warns the same each time.
		static void report_once(std::vector<diagnostic>& warnings, file_context& context)
		{
			for (auto it = warnings.begin(); it != warnings.end(); ++it) {
				const bool repeated = std::any_of(warnings.begin(), it, [&](const diagnostic& earlier) {
					return earlier.code_ == it->code_ && earlier.location.pos() == it->location.pos() && earlier.message == it->message;
				});
				if (!repeated)
					context.report(*it);
			}
			warnings.clear();
		}

		static void declare(std::size_t index, const parser::item& item, std::vector<entry>& entries, std::vector<diagnostic>& warnings)
		{
			const auto sides = detail::split(item);
			entry      read{ index, rejected{} };

			// Custom headers get an expansion as it is written.
			if ((match_custom<Declarations>(sides, read, warnings) || ...)) {
				entries.push_back(std::move(read));
				return;
			}

			if (const auto choices = detail::expand_header(sides.header, Modifiers::table)) {
				for (const auto& choice : *choices) {
					if (!(match_choice<Declarations>(choice, sides, read, warnings) || ...))
						reject({ &choice.name, 1 });
					entries.push_back(read);
				}
				return;
			}

			const bool taken = (match<Declarations, true>(sides, read, warnings) || ...) || (match<Declarations, false>(sides, read, warnings) || ...);
			if (!taken)
				reject(sides.header);
			entries.push_back(std::move(read));
		}

		[[noreturn]] static void reject(std::span<const parser::token> header)
		{
			std::vector<std::string_view> keywords;
			std::vector<std::string_view> calls;
			(add_name<Declarations>(keywords, calls), ...);
			detail::reject_header(header, keywords, calls);
		}

		template <class D>
		static bool match_custom(const detail::sides& sides, entry& read, std::vector<diagnostic>& warnings)
		{
			using header_type = typename D::header_type;
			if constexpr (detail::header_traits<header_type>::form != 0) {
				return false;
			} else {
				if (!std::ranges::any_of(sides.header, [](const parser::token& t) { return has_expansion(t); }))
					return false;
				auto header = read_custom(header_type{}, sides.header);
				if (!header)
					return false;
				fill<D>(std::move(*header), sides, read, warnings);
				return true;
			}
		}

		static bool has_expansion(const parser::token& t)
		{
			const auto* function = t.as<parser::token::function>();
			return t.expands() || (function && (function->name->expands() || std::ranges::any_of(function->args, &parser::token::expands)));
		}

		/// Takes one of the headers an expansion stands for.
		template <class D>
		static bool match_choice(const detail::header_choice& choice, const detail::sides& sides, entry& read, std::vector<diagnostic>& warnings)
		{
			using header_type = typename D::header_type;
			using traits = detail::header_traits<header_type>;
			if constexpr (traits::form == 0) {
				return false;
			} else {
				const std::span<const parser::token> header{ &choice.name, 1 };
				if constexpr (traits::form == 1) {
					if (choice.arguments || !detail::is_keyword(header, traits::name))
						return false;
				} else {
					if (!choice.arguments || !detail::is_call(header, traits::name))
						return false;
				}

				if constexpr (!D::repeats) {
					throw diagnostic::syntax_not_repeatable(traits::name, choice.name.loc());
				} else {
					if constexpr (traits::form == 1)
						fill<D>({}, sides, read, warnings);
					else
						fill<D>(*choice.arguments, sides, read, warnings);
					return true;
				}
			}
		}

		template <class D>
		static void fill(typename D::header_type::value_type header, const detail::sides& sides, entry& read, std::vector<diagnostic>& warnings)
		{
			read.content = declared<D>{ std::move(header), detail::body_reader<typename D::body_type>::read(sides.body, sides.end, Modifiers::table, warnings) };
		}

		template <class D>
		static void add_name(std::vector<std::string_view>& keywords, std::vector<std::string_view>& calls)
		{
			using traits = detail::header_traits<typename D::header_type>;
			if constexpr (traits::form == 1)
				keywords.push_back(traits::name);
			else if constexpr (traits::form == 2)
				calls.push_back(traits::name);
		}

		/// Reads the declaration if `D` takes its header. The first pass takes only keywords.
		template <class D, bool Keywords>
		static bool match(const detail::sides& sides, entry& read, std::vector<diagnostic>& warnings)
		{
			using header_type = typename D::header_type;
			using traits = detail::header_traits<header_type>;
			if constexpr ((traits::form == 1) != Keywords) {
				return false;
			} else {
				std::optional<typename header_type::value_type> header;
				if constexpr (traits::form == 1) {
					if (detail::is_keyword(sides.header, traits::name))
						header.emplace();
				} else if constexpr (traits::form == 2) {
					header = detail::call_arguments(sides.header, traits::name, Modifiers::table);
				} else {
					header = read_custom(header_type{}, sides.header);
				}

				if (!header)
					return false;
				fill<D>(std::move(*header), sides, read, warnings);
				return true;
			}
		}

		template <auto Read>
		static auto read_custom(header::custom<Read>, std::span<const parser::token> tokens)
		{
			return Read(tokens);
		}

		static constexpr bool unique_headers()
		{
			constexpr std::array<int, sizeof...(Declarations)>              forms{ detail::header_traits<typename Declarations::header_type>::form... };
			constexpr std::array<std::string_view, sizeof...(Declarations)> names{ detail::header_traits<typename Declarations::header_type>::name... };
			for (std::size_t i = 0; i < forms.size(); ++i) {
				for (std::size_t j = i + 1; j < forms.size(); ++j) {
					if (forms[i] != 0 && forms[i] == forms[j] && utils::iequals(names[i], names[j]))
						return false;
				}
			}
			return true;
		}

		static_assert(unique_headers(), "two declarations have the same header");
	};

	/// The stage of a mod's declarations: `syntax<...>` without modifiers, `syntax<...>::with<modifiers<...>>` with them.
	template <class... Declarations>
	struct syntax : syntax_stage<modifiers<>, Declarations...>
	{
		template <class Modifiers>
		using with = syntax_stage<Modifiers, Declarations...>;
	};
}
