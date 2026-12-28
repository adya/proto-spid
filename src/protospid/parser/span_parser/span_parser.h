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

		/// A `..` waiting for what follows it.
		struct pending_range
		{
			lex                  dots{};
			bool                 dots_space{};
			const char*          dots_end{};
			std::optional<token> left{};
		};

		std::span<const entry>          entries;
		const std::vector<std::size_t>& match;
		const options&                  opts;
		std::vector<diagnostic>&        errors;

		std::vector<token>           out{};
		std::optional<pending_range> open_range{};
		std::size_t                  pos{ 0 };
		std::size_t                  limit{ 0 };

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

		/// Builds a range out of a pending `..` and what is after it, if anything.
		static token make_range(pending_range pending, token* right);

		/// Closes a pending `..` that nothing attached to: open on the right, or an error if it has no left end either.
		void settle();

		/// Adds a token, and makes it the right end of a pending `..` if it touches it.
		/// A name followed by a touching `(` leaves the `..` waiting: the function it becomes is the right end.
		void push(token t);

		void step();

		/// Reads what is between a bracket and its partner, then builds a function, a group or a block out of it.
		void open();

		/// The longest run of touching words, numbers and dots, from the nth token, up to the last piece that ends in an extension.
		std::optional<plugin_match> find_plugin(std::size_t from) const;

		void word_or_number();

		/// A hex FormID: before a `~plugin`, or alone when written with `0x`.
		void form_reference(const entry& first, std::uint32_t id);

		void number_literal(const entry& first);

		void reference();

		void tilde();

		/// A single `.` is a symbol, `..` makes a range with the values that touch it, and more dots are an error.
		void dots();
	};
}
