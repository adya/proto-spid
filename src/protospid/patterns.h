#pragma once
#include "protospid/functions.h"

/// The building blocks of a declared syntax: what a header, a body or an annotation's content may be.
namespace protospid
{
	/// A value and where it was written.
	template <class T>
	struct located
	{
		T        value{};
		location loc{};
	};

	/// A compile-time value: a number, a `bool`, an enum or a string literal.
	template <class T>
	struct constant
	{
		T value{};

		constexpr constant(T v) :
			value(v) {}

		template <std::size_t N>
		constexpr constant(const char (&text)[N]) :
			value(text) {}
	};

	template <class T>
	constant(T) -> constant<T>;

	template <std::size_t N>
	constant(const char (&)[N]) -> constant<fixed_string<N>>;

	/// The reader of a field that is read by its member's type.
	struct by_type
	{};

	/// A pointer to a member of the record, or of an alternative of one of its variants, and how its text is read.
	/// `Reader` is `by_type`, a function, `one_of<function>(words...)` or `expression<functions>`.
	template <auto Member, auto Reader, auto Into, bool Defaulted, constant... Default>
	struct field_t
	{
		/// The same field, which has this value when the config doesn't. No value is an empty vector or string.
		template <constant... Value>
		static constexpr field_t<Member, Reader, Into, true, Value...> otherwise{};

		/// The same field, which fills a member of an alternative of the variant `Member` points at.
		template <auto Alternative>
		static constexpr field_t<Member, Reader, Alternative, Defaulted, Default...> into{};
	};

	/// `proto::field<&T::member>` or `proto::field<&T::member, reader>`.
	template <auto Member, auto Reader = by_type{}>
	inline constexpr field_t<Member, Reader, nullptr, false> field{};

	namespace detail
	{
		template <class... Ts>
		struct list
		{};

		template <class Head, class... Tail>
		struct list<Head, Tail...>
		{
			Head          head;
			list<Tail...> tail;
		};

		constexpr list<> make_list() { return {}; }

		template <class Head, class... Tail>
		constexpr list<Head, Tail...> make_list(Head head, Tail... tail)
		{
			return { head, make_list(tail...) };
		}

		/// A literal word.
		template <std::size_t N>
		struct word_t
		{
			fixed_string<N> text;
		};

		/// A member pointer written bare.
		template <class Pointer>
		struct member_t
		{
			Pointer pointer;
		};

		template <std::size_t N, class... Parts>
		struct call_t
		{
			fixed_string<N> name;
			list<Parts...>  parts;
		};

		template <auto Separator, class... Parts>
		struct fields_t
		{
			list<Parts...> parts;
		};

		template <class Part>
		struct variadic_t
		{
			Part part;
		};

		template <class... Parts>
		struct one_of_t
		{
			list<Parts...> parts;
		};

		struct word_text
		{
			char        data[48]{};
			std::size_t size{};

			constexpr word_text() = default;

			template <std::size_t N>
			constexpr word_text(const char (&text)[N]) :
				size(N - 1)
			{
				static_assert(N <= 48, "a word of 'one_of' is at most 47 characters");
				std::copy_n(text, N, data);
			}

			constexpr std::string_view view() const noexcept { return { data, size }; }
		};

		template <auto Convert, std::size_t Count>
		struct words_t
		{
			std::array<word_text, Count> words;
		};

		template <class Functions, terms Terms>
		struct expression_t
		{};

		template <std::size_t N>
		constexpr word_t<N> normalize(const char (&text)[N])
		{
			return { fixed_string<N>{ text } };
		}

		template <class T, class V>
		constexpr member_t<V T::*> normalize(V T::* pointer)
		{
			return { pointer };
		}

		template <class P>
			requires std::is_class_v<P>
		constexpr P normalize(P pattern)
		{
			return pattern;
		}

		template <class A>
		using normalized = decltype(normalize(std::declval<const A&>()));

		/// What a template parameter that takes a pattern holds.
		template <class P>
		struct pattern
		{
			P value;

			template <class A>
			constexpr pattern(const A& written) :
				value(normalize(written)) {}
		};

		template <class A>
		pattern(const A&) -> pattern<normalized<A>>;
	}

	/// `Name(arguments)`, each argument read by its own pattern.
	template <std::size_t N, class... Parts>
	constexpr auto call(const char (&name)[N], const Parts&... parts)
	{
		return detail::call_t<N, detail::normalized<Parts>...>{ fixed_string<N>{ name }, detail::make_list(detail::normalize(parts)...) };
	}

	/// Parts split by the token `Separator`.
	template <auto Separator, class... Parts>
	constexpr auto fields_of(const Parts&... parts)
	{
		return detail::fields_t<Separator, detail::normalized<Parts>...>{ detail::make_list(detail::normalize(parts)...) };
	}

	namespace detail
	{
		template <auto Separator>
		struct fields_maker
		{
			template <class... Parts>
			constexpr auto operator()(const Parts&... parts) const
			{
				return fields_of<Separator>(parts...);
			}
		};
	}

	/// `proto::fields<proto::lexer::token::pipe>(patterns...)`: parts split by that token.
	template <auto Separator>
	inline constexpr detail::fields_maker<Separator> fields{};

	/// As the last part of `fields`: all the parts that are left.
	template <class Part>
	constexpr auto variadic(const Part& part)
	{
		return detail::variadic_t<detail::normalized<Part>>{ detail::normalize(part) };
	}

	/// Any one of the patterns.
	template <class... Parts>
	constexpr auto one_of(const Parts&... parts)
	{
		return detail::one_of_t<detail::normalized<Parts>...>{ detail::make_list(detail::normalize(parts)...) };
	}

	/// A reader that accepts these words and gives `Convert` the one written, spelled as here.
	template <auto Convert, std::size_t... N>
	constexpr auto one_of(const char (&... words)[N])
	{
		return detail::words_t<Convert, sizeof...(N)>{ { detail::word_text{ words }... } };
	}

	/// A reader of a condition made of the calls of `Functions`, numbers and, if allowed, plain terms.
	template <class Functions, terms Terms = terms::forbidden>
	inline constexpr detail::expression_t<Functions, Terms> expression{};
}
