#pragma once
#include "protospid/resolver/grouping.h"
#include "protospid/patterns.h"

/// How a mod declares what its configs look like: `record<T, lines...>` says which lines fill a `T`.
namespace protospid
{
	/// `header = body`.
	template <detail::pattern Header, detail::pattern Body, bool Primary, bool Repeatable>
	struct declaration_line
	{
		/// This line starts a record.
		using primary = declaration_line<Header, Body, true, Repeatable>;

		/// This line may be in a record more than once.
		using repeatable = declaration_line<Header, Body, Primary, true>;
	};

	/// `[content]`. `Flag` is a `bool` field that the line sets to `true`.
	template <detail::pattern Content, bool Primary, bool Repeatable, auto... Flag>
	struct annotation_line
	{
		using primary = annotation_line<Content, true, Repeatable, Flag...>;
		using repeatable = annotation_line<Content, Primary, true, Flag...>;
	};

	template <detail::pattern Header, detail::pattern Body>
	using declaration = declaration_line<Header, Body, false, false>;

	template <detail::pattern Content, auto... Flag>
	using annotation = annotation_line<Content, false, false, Flag...>;

	namespace detail
	{
		// -------------------------------------------------------------- fields

		template <class Field>
		struct field_traits;

		template <class Pointer>
		struct pointer_traits;

		template <class Class, class Value>
		struct pointer_traits<Value Class::*>
		{
			using class_type = Class;
			using value_type = Value;
		};

		/// What a member holds: itself without `std::optional` and `located`.
		template <class T>
		struct held
		{
			using type = T;
		};

		template <class T>
		struct held<std::optional<T>>
		{
			using type = typename held<T>::type;
		};

		template <class T>
		struct held<located<T>>
		{
			using type = typename held<T>::type;
		};

		template <class T>
		inline constexpr bool is_optional = false;

		template <class T>
		inline constexpr bool is_optional<std::optional<T>> = true;

		template <class T>
		inline constexpr bool is_located = false;

		template <class T>
		inline constexpr bool is_located<located<T>> = true;

		template <class T>
		inline constexpr bool is_vector = false;

		template <class T>
		inline constexpr bool is_vector<std::vector<T>> = true;

		template <auto Member, auto Reader, auto Into, bool Defaulted, constant... Default>
		struct field_traits<field_t<Member, Reader, Into, Defaulted, Default...>>
		{
			static constexpr auto member = Member;
			static constexpr auto into = Into;
			static constexpr bool has_into = !std::same_as<std::remove_cv_t<decltype(Into)>, std::nullptr_t>;
			static constexpr bool defaulted = Defaulted;

			using record_type = typename pointer_traits<std::remove_cv_t<decltype(Member)>>::class_type;
			using member_type = typename pointer_traits<std::remove_cv_t<decltype(Member)>>::value_type;

			static constexpr auto target_type()
			{
				if constexpr (has_into)
					return std::type_identity<typename pointer_traits<std::remove_cv_t<decltype(Into)>>::value_type>{};
				else
					return std::type_identity<member_type>{};
			}

			/// The member the text goes to.
			using value_type = typename decltype(target_type())::type;
		};

		template <auto Pointer>
		using bare_field = field_t<Pointer, by_type{}, nullptr, false>;

		// -------------------------------------------------- what patterns hold

		template <class... Lists>
		struct concat
		{
			using type = type_list<>;
		};

		template <class List>
		struct concat<List>
		{
			using type = List;
		};

		template <class A, class B, class... Rest>
		struct concat<A, B, Rest...>
		{
			using type = typename concat<typename list_join<A, B>::type, Rest...>::type;
		};

		template <class P>
		inline constexpr bool is_word = false;
		template <std::size_t N>
		inline constexpr bool is_word<word_t<N>> = true;

		template <class P>
		inline constexpr bool is_member = false;
		template <class T>
		inline constexpr bool is_member<member_t<T>> = true;

		template <class P>
		inline constexpr bool is_field = false;
		template <auto M, auto R, auto I, bool D, constant... V>
		inline constexpr bool is_field<field_t<M, R, I, D, V...>> = true;

		template <class P>
		inline constexpr bool is_call_pattern = false;
		template <std::size_t N, class... Parts>
		inline constexpr bool is_call_pattern<call_t<N, Parts...>> = true;

		template <class P>
		inline constexpr bool is_fields = false;
		template <auto S, class... Parts>
		inline constexpr bool is_fields<fields_t<S, Parts...>> = true;

		template <class P>
		inline constexpr bool is_variadic = false;
		template <class Part>
		inline constexpr bool is_variadic<variadic_t<Part>> = true;

		template <class P>
		inline constexpr bool is_one_of = false;
		template <class... Parts>
		inline constexpr bool is_one_of<one_of_t<Parts...>> = true;

		template <class R>
		inline constexpr bool is_words = false;
		template <auto C, std::size_t N>
		inline constexpr bool is_words<words_t<C, N>> = true;

		template <class R>
		inline constexpr bool is_expression_reader = false;
		template <class F, terms T>
		inline constexpr bool is_expression_reader<expression_t<F, T>> = true;

		/// The fields a pattern fills, as a list of their types.
		template <auto P>
		constexpr auto fields_in();

		template <auto L>
		constexpr auto fields_in_list()
		{
			if constexpr (std::same_as<std::remove_cv_t<decltype(L)>, list<>>) {
				return type_list<>{};
			} else {
				return typename list_join<decltype(fields_in<L.head>()), decltype(fields_in_list<L.tail>())>::type{};
			}
		}

		template <auto P>
		constexpr auto fields_in()
		{
			using type = std::remove_cv_t<decltype(P)>;
			if constexpr (is_member<type>) {
				return type_list<bare_field<P.pointer>>{};
			} else if constexpr (is_field<type>) {
				return type_list<type>{};
			} else if constexpr (is_call_pattern<type> || is_fields<type> || is_one_of<type>) {
				return fields_in_list<P.parts>();
			} else if constexpr (is_variadic<type>) {
				return fields_in<P.part>();
			} else {
				return type_list<>{};
			}
		}

		// ------------------------------------------------------------ matching

		template <auto P>
		constexpr bool is_literal();

		template <auto L>
		constexpr bool all_literal()
		{
			if constexpr (std::same_as<std::remove_cv_t<decltype(L)>, list<>>)
				return true;
			else
				return is_literal<L.head>() && all_literal<L.tail>();
		}

		template <class Field>
		struct reader_of;

		template <auto M, auto R, auto I, bool D, constant... V>
		struct reader_of<field_t<M, R, I, D, V...>>
		{
			static constexpr auto value = R;
			using type = std::remove_cv_t<decltype(R)>;
		};

		/// Whether a field's reader takes the tokens themselves.
		template <class Reader>
		concept reads_tokens = std::invocable<Reader, std::span<const parser::token>> || std::invocable<Reader, std::span<const parser::token>, location>;

		/// Calls a reader of tokens, with where they end if it takes that.
		template <class Reader>
		auto read_tokens(Reader read, std::span<const parser::token> tokens, location end)
		{
			if constexpr (std::invocable<Reader, std::span<const parser::token>, location>)
				return read(tokens, end);
			else
				return read(tokens);
		}

		template <auto P>
		constexpr bool is_literal()
		{
			using type = std::remove_cv_t<decltype(P)>;
			if constexpr (is_word<type> || is_call_pattern<type>) {
				return true;
			} else if constexpr (is_field<type>) {
				return is_words<typename reader_of<type>::type>;
			} else if constexpr (is_one_of<type>) {
				return all_literal<P.parts>();
			} else {
				return false;
			}
		}

		template <auto P>
		bool matches(const head& written);

		template <auto L>
		bool matches_any(const head& written)
		{
			if constexpr (std::same_as<std::remove_cv_t<decltype(L)>, list<>>)
				return false;
			else
				return matches<L.head>(written) || matches_any<L.tail>(written);
		}

		template <auto P>
		bool matches(const head& written)
		{
			using type = std::remove_cv_t<decltype(P)>;
			if constexpr (is_word<type>) {
				return !written.is_call && utils::iequals(written.name, P.text.view());
			} else if constexpr (is_call_pattern<type>) {
				return written.is_call && utils::iequals(written.name, P.name.view());
			} else if constexpr (is_field<type>) {
				using reader = typename reader_of<type>::type;
				constexpr auto read = reader_of<type>::value;
				if constexpr (is_words<reader>) {
					return !written.is_call && std::ranges::any_of(read.words, [&](const word_text& w) { return utils::iequals(written.name, w.view()); });
				} else if constexpr (reads_tokens<reader>) {
					// A reader of tokens may decline a header with an empty optional.
					const auto end = written.tokens.empty() ? location{ 0, 0, 0 } : after(written.tokens.back());
					if constexpr (requires { read_tokens(read, written.tokens, end).has_value(); })
						return read_tokens(read, written.tokens, end).has_value();
					else
						return true;
				} else {
					return true;
				}
			} else if constexpr (is_one_of<type>) {
				return matches_any<P.parts>(written);
			} else {
				return true;
			}
		}

		template <auto P>
		void add_names(std::vector<std::string_view>& keywords, std::vector<std::string_view>& calls);

		template <auto L>
		void add_names_of(std::vector<std::string_view>& keywords, std::vector<std::string_view>& calls)
		{
			if constexpr (!std::same_as<std::remove_cv_t<decltype(L)>, list<>>) {
				add_names<L.head>(keywords, calls);
				add_names_of<L.tail>(keywords, calls);
			}
		}

		template <auto P>
		void add_names(std::vector<std::string_view>& keywords, std::vector<std::string_view>& calls)
		{
			using type = std::remove_cv_t<decltype(P)>;
			if constexpr (is_word<type>) {
				keywords.push_back(P.text.view());
			} else if constexpr (is_call_pattern<type>) {
				calls.push_back(P.name.view());
			} else if constexpr (is_field<type>) {
				if constexpr (is_words<typename reader_of<type>::type>) {
					static constexpr auto read = reader_of<type>::value;
					for (const auto& word : read.words)
						keywords.push_back(word.view());
				}
			} else if constexpr (is_one_of<type>) {
				add_names_of<P.parts>(keywords, calls);
			}
		}

		// --------------------------------------------------------------- lines

		template <class Line>
		struct line_traits;

		template <detail::pattern Header, detail::pattern Body, bool Primary, bool Repeatable>
		struct line_traits<declaration_line<Header, Body, Primary, Repeatable>>
		{
			static constexpr bool annotation = false;
			static constexpr bool primary = Primary;
			static constexpr bool repeatable = Repeatable;

			static constexpr auto header = Header.value;
			static constexpr auto body = Body.value;

			using fields = typename list_join<decltype(fields_in<Header.value>()), decltype(fields_in<Body.value>())>::type;
		};

		template <detail::pattern Content, bool Primary, bool Repeatable, auto... Flag>
		struct line_traits<annotation_line<Content, Primary, Repeatable, Flag...>>
		{
			static constexpr bool annotation = true;
			static constexpr bool primary = Primary;
			static constexpr bool repeatable = Repeatable;

			static constexpr auto header = Content.value;

			using flags = type_list<std::remove_cvref_t<decltype(Flag)>...>;
			using fields = typename list_join<decltype(fields_in<Content.value>()), flags>::type;
		};

		template <class Member>
		inline char member_key{};

		template <auto Member>
		struct member_tag
		{};

		/// The same address for the same member pointer.
		template <auto Member>
		inline constexpr const void* key_of = &member_key<member_tag<Member>>;

		template <class Alternative, class Variant>
		inline constexpr std::size_t alternative_index = 0;

		template <class Alternative, class... Ts>
		inline constexpr std::size_t alternative_index<Alternative, std::variant<Ts...>> = [] {
			constexpr bool found[]{ std::same_as<Alternative, Ts>... };
			std::size_t    i = 0;
			while (i < sizeof...(Ts) && !found[i])
				++i;
			return i;
		}();

		template <class Fields>
		struct claims_of;

		template <class... Fields>
		struct claims_of<type_list<Fields...>>
		{
			static constexpr std::size_t count = (std::size_t{ field_traits<Fields>::has_into } + ... + 0);

			static std::span<const claim> get()
			{
				static const std::array<claim, count> claims = [] {
					std::array<claim, count> result{};
					std::size_t              next = 0;
					const auto               add = [&]<class F>(std::type_identity<F>) {
						using traits = field_traits<F>;
						if constexpr (traits::has_into) {
							using alternative = typename pointer_traits<std::remove_cv_t<decltype(traits::into)>>::class_type;
							using variant = typename held<typename traits::member_type>::type;
							static_assert(alternative_index<alternative, variant> < std::variant_size_v<variant>, "'into' names a member of a type the variant doesn't have");
							result[next++] = { key_of<traits::member>, alternative_index<alternative, variant> };
						}
					};
					(add(std::type_identity<Fields>{}), ...);
					return result;
				}();
				return claims;
			}
		};

		template <class Line>
		line_info info_of()
		{
			using traits = line_traits<Line>;
			static constexpr auto header = traits::header;
			return { traits::annotation, traits::primary, traits::repeatable, is_literal<header>(), &matches<header>,
				claims_of<typename traits::fields>::get(), &add_names<header> };
		}

		// -------------------------------------------------------------- checks

		/// Whether two fields may be in one record without filling the same thing.
		template <class A, class B>
		constexpr bool distinct_fields()
		{
			using a = field_traits<A>;
			using b = field_traits<B>;
			if constexpr (!std::same_as<std::remove_cv_t<decltype(a::member)>, std::remove_cv_t<decltype(b::member)>>) {
				return true;
			} else if constexpr (a::member != b::member) {
				return true;
			} else if constexpr (!a::has_into || !b::has_into) {
				return false;
			} else if constexpr (!std::same_as<std::remove_cv_t<decltype(a::into)>, std::remove_cv_t<decltype(b::into)>>) {
				return true;
			} else {
				return a::into != b::into;
			}
		}

		template <class List>
		struct all_distinct : std::true_type
		{};

		template <class Head, class... Tail>
		struct all_distinct<type_list<Head, Tail...>> :
			std::bool_constant<(distinct_fields<Head, Tail>() && ...) && all_distinct<type_list<Tail...>>::value>
		{};

		template <class Field>
		constexpr bool accumulates()
		{
			using value = typename held<typename field_traits<Field>::value_type>::type;
			// A condition is the only tree a member can hold.
			return is_vector<value> || requires(value v) { v.kind; v.children; };
		}

		template <class Fields>
		inline constexpr bool all_accumulate = false;

		template <class... Fields>
		inline constexpr bool all_accumulate<type_list<Fields...>> = (accumulates<Fields>() && ...);

		template <class Line>
		constexpr bool can_repeat()
		{
			if constexpr (line_traits<Line>::repeatable)
				return all_accumulate<typename line_traits<Line>::fields>;
			else
				return true;
		}

		// -------------------------------------------------------------- syntax

		/// What a resolver reads by: the kinds of record of a syntax and the modifiers of its terms.
		template <class Modifiers, class... Records>
		struct syntax_of
		{
			using modifier_list = Modifiers;
			using record_list = type_list<Records...>;

			static std::array<kind_info, sizeof...(Records)> kinds() { return { kind_info{ Records::lines() }... }; }
		};
	}

	/// The lines that fill a `T`. A `::primary` line starts a new one when the current one can't take it.
	/// `resolver{ record<...>{} }` reads files of this one kind of record.
	template <class T, class... Lines>
	struct record : detail::syntax_of<modifiers<>, record<T, Lines...>>
	{
		using value_type = T;
		using line_types = type_list<Lines...>;

		template <class Modifiers>
		using with = detail::syntax_of<Modifiers, record>;

		static_assert((detail::line_traits<Lines>::primary || ...), "a record has at least one '::primary' line");
		static_assert((detail::can_repeat<Lines>() && ...), "a '::repeatable' line needs members that hold several values: vectors or conditions");
		static_assert(detail::all_distinct<typename detail::concat<typename detail::line_traits<Lines>::fields...>::type>::value,
			"two lines are bound to one member");

		static std::span<const detail::line_info> lines()
		{
			static const std::array<detail::line_info, sizeof...(Lines)> infos{ detail::info_of<Lines>()... };
			return infos;
		}
	};

	/// A syntax with several kinds of record: `syntax<first, second>`, and `::with<modifiers<...>>` if terms take modifiers.
	template <class... Records>
	struct syntax : detail::syntax_of<modifiers<>, Records...>
	{
		template <class Modifiers>
		using with = detail::syntax_of<Modifiers, Records...>;
	};

	namespace detail
	{
		/// The two sides of a declaration.
		struct sides
		{
			std::span<const parser::token> header{};
			std::span<const parser::token> body{};

			/// Where something missing at the end of the body is.
			location end{};
		};

		sides split(const parser::item& declaration);

		/// Throws what is wrong with a header that no line took. `keywords` and `calls` are the names that are declared in that form.
		[[noreturn]] void reject_header(std::span<const parser::token> header, std::span<const std::string_view> keywords, std::span<const std::string_view> calls);
	}
}
