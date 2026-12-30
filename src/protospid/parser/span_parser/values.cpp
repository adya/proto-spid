#include "protospid/parser/span_parser/span_parser.h"

#include "protospid/report.h"
#include "protospid/utils.h"

namespace protospid::parser_detail
{
	namespace
	{
		constexpr std::uint32_t out_of_bounds = std::numeric_limits<std::uint32_t>::max();

		/// Attempts to parse `text` as a hex number.
		///
		/// Returns `std::nullopt` if it isn't all hex digits or 0xFFFFFFFF if it's out of bounds.
		std::optional<std::uint32_t> parse_hex(std::string_view text)
		{
			std::uint32_t value{};
			const char*   end = text.data() + text.size();
			const auto [ptr, ec] = std::from_chars(text.data(), end, value, 16);

			if (ptr != end || ec == std::errc::invalid_argument)
				return std::nullopt;
			return ec == std::errc::result_out_of_range ? out_of_bounds : value;
		}

		std::string text_of(const lex& t)
		{
			return is_quoted(t) ? t.unescaped_value() : std::string{ t.value };
		}

		word make_word(const lex& t)
		{
			word w{};
			w.text = text_of(t);
			if (t.quoted()) {
				w.quoted = true;
			} else if (const auto hex = parse_hex(t.value); hex && *hex != out_of_bounds) {
				w.hex_value = *hex;
			}
			w.special_chars = t.is(lex::flags::special_chars);
			return w;
		}
	}

	std::optional<span_parser::plugin_match> span_parser::find_plugin(std::size_t from) const
	{
		const auto* first = peek(from);
		if (!first || (first->type() != lex::word && first->type() != lex::number))
			return std::nullopt;

		std::string                 name;
		bool                        quoted = false;
		std::optional<plugin_match> found;
		for (auto j = from;;) {
			const auto& t = *peek(j)->tok;
			name += text_of(t);
			quoted = quoted || is_quoted(t);

			const auto ends_name = [&](const std::string& extension) { return name.size() > extension.size() && utils::iends_with(name, extension); };
			if (std::ranges::any_of(opts.plugin_extensions, ends_name))
				found = plugin_match{ j - from + 1, plugin{ name, quoted, first->tok->loc } };

			const auto k = j + 1;
			if (!touches(k))
				break;

			const auto type = peek(k)->type();
			if (type != lex::word && type != lex::number && type != lex::dot)
				break;
			if (type == lex::dot && touches(k + 1, lex::dot))
				break;
			j = k;
		}
		return found;
	}

	void span_parser::word_or_number()
	{
		const entry first = entries[pos];

		if (auto found = find_plugin(0)) {
			const auto& last_piece = take(found->count);
			push(make(std::move(found->value), first, last_piece));
			return;
		}

		const lex& t = *first.tok;
		const bool explicit_hex = t.type_ == lex::number && t.hex();

		std::optional<std::uint32_t> hex;
		if (explicit_hex) {
			hex = parse_hex(t.value.substr(2));
		} else if ((t.type_ == lex::number && t.integer()) || (t.type_ == lex::word && !t.quoted())) {
			hex = parse_hex(t.value);
		}

		if (hex && (explicit_hex || touches(1, lex::tilde))) {
			form_reference(first, *hex);
		} else if (t.type_ == lex::word) {
			take();
			push(make(make_word(t), first, t));
		} else {
			number_literal(first);
		}
	}

	void span_parser::form_reference(const entry& first, std::uint32_t id)
	{
		const lex& t = *first.tok;
		const bool has_tilde = touches(1, lex::tilde);

		if (id == out_of_bounds) {
			errors.push_back(diagnostic::parser_invalid_form_ref("the FormID doesn't fit in 8 hex digits", t));
			take(has_tilde ? 2 : 1);
			return;
		}

		if (!has_tilde) {
			take();
			push(make(form_ref{ id, std::nullopt }, first, t));
			return;
		}

		if (const auto found = touches(2) ? find_plugin(2) : std::nullopt) {
			const auto& last_piece = take(2 + found->count);
			push(make(form_ref{ id, found->value }, first, last_piece));
			return;
		}

		if (opts.lenient_plugins) {
			take();
			push(make(form_ref{ id, std::nullopt }, first, t));
			return;
		}

		errors.push_back(diagnostic::parser_invalid_form_ref(
			std::format("expected a plugin name ending in {} after '~'; quote names with other characters", opts.extensions()),
			*peek(1)->tok));
		take(2);
	}

	void span_parser::number_literal(const entry& first)
	{
		const lex&  t = take();
		const auto* begin = t.value.data();
		const auto* end = begin + t.value.size();

		// Trailing characters are as wrong as no number at all.
		const auto read = [&](auto& value) {
			const auto [p, ec] = std::from_chars(begin, end, value);
			return ec == std::errc{} && p != end ? std::errc::invalid_argument : ec;
		};

		number n{};
		if (t.decimal()) {
			double value{};
			if (read(value) != std::errc{}) {
				errors.push_back(diagnostic::parser_invalid_number("not a valid decimal", t));
				return;
			}
			n.value = value;
		} else {
			std::int64_t value{};
			if (const auto ec = read(value); ec != std::errc{}) {
				errors.push_back(diagnostic::parser_invalid_number(ec == std::errc::result_out_of_range ? "too large" : "not a valid integer", t));
				return;
			}
			n.value = value;
		}
		push(make(std::move(n), first, t));
	}

	void span_parser::reference()
	{
		const entry dollar = entries[pos];
		if (!touches(1, lex::word)) {
			errors.push_back(diagnostic::parser_invalid_ref("'$' must be followed by a word", *dollar.tok));
			take();
			return;
		}

		ref         r{};
		std::size_t count = 2;
		r.name = make_word(*peek(1)->tok);

		if (touches(2, lex::is_at)) {
			if (touches(3, lex::word)) {
				r.scope = make_word(*peek(3)->tok);
				count = 4;
			} else {
				errors.push_back(diagnostic::parser_invalid_ref("'@' must be followed by a scope word", *peek(2)->tok));
				take(3);
				return;
			}
		}

		const auto& last_piece = take(count);
		push(make(std::move(r), dollar, last_piece));
	}

	void span_parser::tilde()
	{
		const entry current = entries[pos];
		if (opts.lenient_plugins) {
			if (const auto* previous = touching_last(current)) {
				const auto* owner = previous->as<form_ref>();
				if (owner && !owner->owner) {
					const lex& t = take();
					push(make(symbol{}, current, t));
					return;
				}
			}
		}

		errors.push_back(diagnostic::parser_invalid_form_ref("'~' must follow a hex FormID and be followed by a plugin name", *current.tok));
		take();
	}
}
