#pragma once
#include "protospid/resolver/write.h"

namespace protospid
{
	namespace detail
	{
		struct span_input
		{
			std::span<const parser::token> tokens{};

			/// Where something missing at the end is.
			location end{};

			location loc() const noexcept { return tokens.empty() ? end : tokens.front().loc(); }
		};

		/// A single term, or two joined by `:`.
		argument read_argument(const span_input& input, std::span<const modifier_info> modifiers);

		/// Reads a value of type `T` from an argument, reporting why it can't.
		template <class T>
		std::optional<T> resolve_argument(const argument& value, reading& r)
		{
			auto read = parameter<T>::resolve(value);
			if (!read) {
				r.invalid(std::move(read.error()), value.front().loc);
				return std::nullopt;
			}
			return std::move(*read);
		}

		template <auto Convert, std::size_t Count>
		auto convert_word(const words_t<Convert, Count>&, std::string_view word)
		{
			return Convert(word);
		}

		/// Reads one argument into a field.
		template <class Field, class Record>
		void read_field(const argument& value, state<Record>& into, reading& r)
		{
			using reader = typename reader_of<Field>::type;
			constexpr auto read = reader_of<Field>::value;
			using held_type = typename held<typename field_traits<Field>::value_type>::type;
			const auto at = value.front().loc;

			if constexpr (std::same_as<reader, by_type>) {
				if constexpr (is_vector<held_type>) {
					if (auto found = resolve_argument<typename held_type::value_type>(value, r))
						fill<Field>(into, std::move(*found), at);
				} else {
					if (auto found = resolve_argument<held_type>(value, r))
						fill<Field>(into, std::move(*found), at);
				}
			} else if constexpr (is_words<reader>) {
				const auto* t = single(value);
				const auto* word = t ? t->template as<parser::token::word>() : nullptr;
				if (word) {
					static constexpr auto words = reader_of<Field>::value;
					for (const auto& known : words.words) {
						if (utils::iequals(known.view(), word->text)) {
							fill_read<Field>(into, convert_word(words, known.view()), at, r);
							return;
						}
					}
				}
				r.invalid(std::format("'{}' is not one of the words expected here", written(value)), at);
			} else if constexpr (is_expression_reader<reader> || reads_tokens<reader>) {
				static_assert(!is_expression_reader<reader> && !reads_tokens<reader>,
					"an argument of a call is read by its member's type, words or a function taking a value");
			} else {
				using source = typename first_parameter<reader>::type;
				if constexpr (std::same_as<source, std::string_view>) {
					if (const auto found = resolve_argument<std::string>(value, r))
						fill_read<Field>(into, read(std::string_view{ *found }), at, r);
				} else {
					if (auto found = resolve_argument<source>(value, r))
						fill_read<Field>(into, read(std::move(*found)), at, r);
				}
			}
		}

		/// Reads the tokens of a header, a body, a content or a part of a line into a field.
		template <class Field, class Record>
		void read_field(const span_input& input, state<Record>& into, reading& r)
		{
			using reader = typename reader_of<Field>::type;
			constexpr auto read = reader_of<Field>::value;
			using held_type = typename held<typename field_traits<Field>::value_type>::type;

			if constexpr (is_expression_reader<reader>) {
				[&]<class Functions, terms Terms>(expression_t<Functions, Terms>) {
					std::vector<diagnostic> warnings;
					const auto              tree = read_expression(input.tokens, input.end, Functions::table, r.modifiers, Terms, warnings);
					for (auto& warning : warnings)
						r.context.report(std::move(warning));

					static_assert(std::same_as<held_type, condition>, "an expression is read into a 'protospid::condition'");
					static const auto binders = binder_table<Functions>::get();
					auto              bound = bind_condition(tree, binders, r.context, r.ok);
					fill<Field>(into, std::move(bound), input.loc());
				}(read);
			} else if constexpr (std::same_as<reader, by_type> && is_vector<held_type>) {
				const auto terms = read_list(input.tokens, input.end, r.modifiers);
				// An empty vector still counts as written.
				for (const auto& item : terms)
					read_field<Field>(argument{ item }, into, r);
			} else if constexpr (std::same_as<reader, by_type> || is_words<reader>) {
				read_field<Field>(read_argument(input, r.modifiers), into, r);
			} else if constexpr (reads_tokens<reader>) {
				fill_read<Field>(into, read_tokens(read, input.tokens, input.end), input.loc(), r);
			} else {
				using source = typename first_parameter<reader>::type;
				if constexpr (is_vector<source>) {
					source values;
					for (const auto& item : read_list(input.tokens, input.end, r.modifiers)) {
						if (auto found = resolve_argument<typename source::value_type>({ item }, r))
							values.push_back(std::move(*found));
					}
					fill_read<Field>(into, read(std::move(values)), input.loc(), r);
				} else {
					read_field<Field>(read_argument(input, r.modifiers), into, r);
				}
			}
		}
	}
}
