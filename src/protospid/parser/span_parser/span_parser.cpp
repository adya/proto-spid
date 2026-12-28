#include "protospid/parser/span_parser/span_parser.h"

#include "protospid/report.h"

namespace protospid::parser_detail
{
	span_parser::span_parser(std::span<const entry> entries, const std::vector<std::size_t>& match, const options& opts, std::vector<diagnostic>& errors) :
		entries(entries), match(match), opts(opts), errors(errors)
	{}

	std::vector<token> span_parser::operator()(std::size_t begin, std::size_t end)
	{
		pos = begin;
		limit = end;
		while (pos < limit)
			step();
		settle();
		return std::exchange(out, {});
	}

	const entry* span_parser::peek(std::size_t n) const noexcept
	{
		return pos + n < limit ? &entries[pos + n] : nullptr;
	}

	bool span_parser::touches(std::size_t n) const noexcept
	{
		const auto* entry = peek(n);
		return entry && !entry->space_before;
	}

	bool span_parser::touches(std::size_t n, lex::type type) const noexcept
	{
		return touches(n) && peek(n)->type() == type;
	}

	const lex& span_parser::take() noexcept
	{
		return *entries[pos++].tok;
	}

	const lex& span_parser::take(std::size_t count) noexcept
	{
		pos += count;
		return *entries[pos - 1].tok;
	}

	token span_parser::make(token::value_type value, const entry& first, const lex& last)
	{
		token t;
		t.value = std::move(value);
		t.start = *first.tok;
		t.space_before = first.space_before;
		t.text = span(begin_of(*first.tok), end_of(last));
		return t;
	}

	token* span_parser::touching_last(const entry& next) noexcept
	{
		return !out.empty() && end_of(out.back()) == begin_of(*next.tok) ? &out.back() : nullptr;
	}

	void span_parser::step()
	{
		const entry first = entries[pos];
		switch (first.type()) {
		case lex::word:
		case lex::number:
			word_or_number();
			break;
		case lex::dollar:
			reference();
			break;
		case lex::tilde:
			tilde();
			break;
		case lex::dot:
			dots();
			break;
		case lex::l_paren:
		case lex::l_brace:
			open();
			break;
		case lex::r_paren:
		case lex::r_brace:
			errors.push_back(diagnostic::parser_stray_bracket(take()));
			break;
		case lex::unknown:
			errors.push_back(diagnostic::parser_unknown_character(take()));
			break;
		default:
			{
				const lex& t = take();
				push(make(symbol{}, first, t));
			}
			break;
		}
	}

	void span_parser::open()
	{
		const entry opener = entries[pos];
		const auto  close = match[pos];
		assert(close != none && close < limit);

		auto contents = span_parser{ entries, match, opts, errors }(pos + 1, close);
		pos = close + 1;
		const lex& closer = *entries[close].tok;

		const bool           paren = opener.type() == lex::l_paren;
		std::optional<token> name;
		if (auto* previous = paren ? touching_last(opener) : nullptr) {
			if (previous->is_function_name()) {
				name = std::move(*previous);
				out.pop_back();
			} else if (previous->is<ref>()) {
				errors.push_back(diagnostic::parser_invalid_ref("a reference can't be a function name", *previous));
			}
		}

		token t;
		t.start = name ? name->start : *opener.tok;
		t.space_before = name ? name->space_before : opener.space_before;
		t.text = span(name ? name->text.data() : begin_of(*opener.tok), end_of(closer));

		if (!paren) {
			t.value = block{ std::move(contents) };
		} else if (name) {
			t.value = function{ std::make_shared<const token>(std::move(*name)), std::move(contents) };
		} else {
			t.value = group{ std::move(contents) };
		}
		push(std::move(t));
	}
}
