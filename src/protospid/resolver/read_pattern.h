#pragma once
#include "protospid/resolver/read_field.h"

namespace protospid
{
	namespace detail
	{
		/// The parts of a line split by `separator`, each with where it ends.
		std::vector<span_input> split_fields(const span_input& input, lexer::token::type separator);

		// ------------------------------------------------------------ patterns

		/// How many arguments a call has to be given: up to its last part that can't be left out.
		template <class Field>
		constexpr bool required_field()
		{
			using traits = field_traits<Field>;
			return !traits::defaulted && !is_optional<typename traits::value_type>;
		}

		template <class Fields>
		inline constexpr bool any_required = false;

		template <class... Fields>
		inline constexpr bool any_required<type_list<Fields...>> = (required_field<Fields>() || ...);

		template <auto L>
		constexpr std::size_t list_size()
		{
			if constexpr (std::same_as<std::remove_cv_t<decltype(L)>, list<>>)
				return 0;
			else
				return 1 + list_size<L.tail>();
		}

		template <auto L>
		constexpr std::size_t required_arguments(std::size_t index = 0)
		{
			if constexpr (std::same_as<std::remove_cv_t<decltype(L)>, list<>>) {
				return 0;
			} else {
				const std::size_t rest = required_arguments<L.tail>(index + 1);
				const bool        word = is_word<std::remove_cv_t<decltype(L.head)>>;
				const std::size_t mine = word || any_required<decltype(fields_in<L.head>())> ? index + 1 : 0;
				return rest > mine ? rest : mine;
			}
		}

		template <auto P, class Record>
		void read_argument_pattern(const argument& value, state<Record>& into, reading& r)
		{
			using type = std::remove_cv_t<decltype(P)>;
			if constexpr (is_word<type>) {
				const auto* t = single(value);
				const auto* word = t ? t->template as<parser::token::word>() : nullptr;
				if (!word || !utils::iequals(word->text, P.text.view()))
					r.invalid(std::format("Expected '{}', got '{}'", P.text.view(), written(value)), value.front().loc);
			} else if constexpr (is_member<type>) {
				read_field<bare_field<P.pointer>>(value, into, r);
			} else {
				static_assert(is_field<type>, "an argument of a call is a word, a member or a field");
				read_field<type>(value, into, r);
			}
		}

		template <auto L, class Record>
		void read_arguments_into(std::span<const argument> values, state<Record>& into, reading& r)
		{
			if constexpr (!std::same_as<std::remove_cv_t<decltype(L)>, list<>>) {
				if (values.empty())
					return;
				read_argument_pattern<L.head>(values.front(), into, r);
				read_arguments_into<L.tail>(values.subspan(1), into, r);
			}
		}

		template <auto P, class Record>
		void read_call(const std::vector<argument>& arguments, location at, state<Record>& into, reading& r)
		{
			constexpr std::size_t most = list_size<P.parts>();
			constexpr std::size_t least = required_arguments<P.parts>();
			if (arguments.size() < least || arguments.size() > most) {
				const auto expected = least == most ? std::to_string(most) : std::format("{} to {}", least, most);
				r.fail(diagnostic::syntax_argument_count(P.name.view(), expected, arguments.size(), at));
				return;
			}
			read_arguments_into<P.parts>(arguments, into, r);
		}

		template <auto P, class Record>
		void read_pattern(const span_input& input, state<Record>& into, reading& r);

		template <auto L, class Record>
		void read_parts(std::span<const span_input> parts, state<Record>& into, reading& r)
		{
			if constexpr (!std::same_as<std::remove_cv_t<decltype(L)>, list<>>) {
				if (parts.empty())
					return;

				using type = std::remove_cv_t<decltype(L.head)>;
				if constexpr (is_variadic<type>) {
					static_assert(std::same_as<std::remove_cv_t<decltype(L.tail)>, list<>>, "only the last field can be 'variadic'");
					for (const auto& part : parts) {
						if (!part.tokens.empty())
							read_pattern<L.head.part>(part, into, r);
					}
				} else {
					if (!parts.front().tokens.empty())
						read_pattern<L.head>(parts.front(), into, r);
					if constexpr (std::same_as<std::remove_cv_t<decltype(L.tail)>, list<>>) {
						if (parts.size() > 1)
							r.invalid("There are more fields than this line takes", parts[1].loc());
					} else {
						read_parts<L.tail>(parts.subspan(1), into, r);
					}
				}
			}
		}

		/// Reads the tokens as the first of the alternatives that matches them.
		template <auto L, class Record>
		bool read_one_of(const span_input& input, state<Record>& into, reading& r)
		{
			if constexpr (std::same_as<std::remove_cv_t<decltype(L)>, list<>>) {
				return false;
			} else {
				if (!matches<L.head>(head_of(input.tokens)))
					return read_one_of<L.tail>(input, into, r);
				read_pattern<L.head>(input, into, r);
				return true;
			}
		}

		template <auto P, class Record>
		void read_pattern(const span_input& input, state<Record>& into, reading& r)
		{
			using type = std::remove_cv_t<decltype(P)>;
			try {
				if constexpr (is_word<type>) {
					if (!matches<P>(head_of(input.tokens)))
						r.invalid(std::format("Expected '{}'", P.text.view()), input.loc());
				} else if constexpr (is_member<type>) {
					read_field<bare_field<P.pointer>>(input, into, r);
				} else if constexpr (is_field<type>) {
					read_field<type>(input, into, r);
				} else if constexpr (is_call_pattern<type>) {
					if (!matches<P>(head_of(input.tokens)))
						r.invalid(std::format("Expected '{}(...)'", P.name.view()), input.loc());
					else
						read_call<P>(read_arguments(input.tokens.front(), r.modifiers), input.loc(), into, r);
				} else if constexpr (is_fields<type>) {
					[&]<auto Separator, class... Parts>(fields_t<Separator, Parts...>) {
						read_parts<P.parts>(split_fields(input, Separator), into, r);
					}(P);
				} else if constexpr (is_one_of<type>) {
					if (!read_one_of<P.parts>(input, into, r))
						r.invalid("This is not one of the forms expected here", input.loc());
				} else {
					static_assert(is_variadic<type>, "this pattern can't be used here");
				}
			} catch (const diagnostic& error) {
				r.fail(error);
			}
		}

		template <auto P, class Record>
		void read_choice(const header_choice& choice, state<Record>& into, reading& r);

		/// Reads a choice as the first of the alternatives that matches its name.
		template <auto L, class Record>
		void read_one_choice(const header_choice& choice, state<Record>& into, reading& r)
		{
			if constexpr (!std::same_as<std::remove_cv_t<decltype(L)>, list<>>) {
				if (matches<L.head>(head_of({ &choice.name, 1 })))
					read_choice<L.head>(choice, into, r);
				else
					read_one_choice<L.tail>(choice, into, r);
			}
		}

		/// Reads the header a written one with expansions stands for.
		template <auto P, class Record>
		void read_choice(const header_choice& choice, state<Record>& into, reading& r)
		{
			using type = std::remove_cv_t<decltype(P)>;
			if constexpr (is_call_pattern<type>) {
				if (choice.arguments)
					read_call<P>(*choice.arguments, choice.name.loc(), into, r);
			} else if constexpr (is_one_of<type>) {
				read_one_choice<P.parts>(choice, into, r);
			} else {
				read_pattern<P>({ { &choice.name, 1 }, choice.name.loc() }, into, r);
			}
		}

		// -------------------------------------------------------------- lines

		template <class Record, class Fields>
		struct set_flags;

		template <class Record, class... Flags>
		struct set_flags<Record, type_list<Flags...>>
		{
			static void apply(state<Record>& into, location at) { (fill<Flags>(into, true, at), ...); }
		};

		template <class Line, class Record>
		void read_line(const parser::item& item, const header_choice* choice, state<Record>& into, reading& r)
		{
			using traits = line_traits<Line>;
			static constexpr auto header = traits::header;

			if constexpr (traits::annotation) {
				const auto contents = std::span<const parser::token>{ item.contents };
				const auto end = contents.empty() ? item.loc() : after(contents.back());
				set_flags<Record, typename traits::flags>::apply(into, item.loc());
				// A word only has to be there, which matching it has checked.
				if constexpr (!is_word<std::remove_cv_t<decltype(header)>>)
					read_pattern<header>({ contents, end }, into, r);
			} else {
				static constexpr auto body = traits::body;
				const auto            sides = split(item);
				if constexpr (!is_word<std::remove_cv_t<decltype(header)>>) {
					if (choice)
						read_choice<header>(*choice, into, r);
					else
						read_pattern<header>({ sides.header, sides.header.empty() ? sides.end : after(sides.header.back()) }, into, r);
				}
				read_pattern<body>({ sides.body, sides.end }, into, r);
			}
		}
	}
}
