#pragma once

#include "protospid/parser/types.h"

namespace protospid::parser_detail
{
	/// Reads the tokens of a range of entries one after another, building the typed tokens. A bracket's contents are read by another span_parser, over the range inside it.
	class span_parser
	{
	public:
		span_parser(std::span<const entry> entries, const std::vector<std::size_t>& match, const options& opts, std::vector<diagnostic>& errors);

		std::vector<token> operator()(std::size_t begin, std::size_t end);

	private:
		struct plugin_match
		{
			std::size_t count{};
			plugin      value{};
		};

		std::span<const entry>          entries;
		const std::vector<std::size_t>& match;
		const options&                  opts;
		std::vector<diagnostic>&        errors;

		std::vector<token> out{};
		std::size_t        pos{ 0 };
		std::size_t        limit{ 0 };

		const entry* peek(std::size_t n = 0) const noexcept;

		bool touches(std::size_t n) const noexcept;

		bool touches(std::size_t n, lex::type type) const noexcept;

		/// Consumes the next token.
		const lex& take() noexcept;

		/// Consumes `count` tokens and returns the last one.
		const lex& take(std::size_t count) noexcept;

		static token make(token::value_type value, const entry& first, const lex& last);

		/// The last token added, if it ends right where `next` begins.
		token* touching_last(const entry& next) noexcept;

		/// Adds `t`, joining it to the last token if they touch and either of them is an expansion.
		void push(token t);

		void step();

		/// Reads what is between a bracket and its partner, then builds a function, a group or an expansion out of it.
		void open();

		/// The longest run of touching words, numbers and dots, from the nth token, up to the last piece that ends in an extension.
		std::optional<plugin_match> find_plugin(std::size_t from) const;

		void word_or_number();

		/// A hex FormID: before a `~plugin`, or alone when written with `0x`.
		void form_reference(const entry& first, std::uint32_t id);

		void number_literal(const entry& first);

		void reference();

		void tilde();
	};
}
