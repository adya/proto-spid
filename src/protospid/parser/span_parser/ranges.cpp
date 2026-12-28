#include "protospid/parser/span_parser/span_parser.h"

#include "protospid/report.h"

namespace protospid::parser_detail
{
	namespace
	{
		constexpr std::string_view bad_neighbour = "'..' takes a word, FormID or function on each side, or a space";

		/// What may touch a `..` without being one of its ends.
		bool separates(const token& t)
		{
			return t.is_symbol(lex::comma) || t.is_symbol(lex::equal);
		}
	}

	token span_parser::make_range(pending_range pending, token* right)
	{
		token t;
		range r;

		const char* begin = nullptr;
		if (pending.left) {
			t.start = pending.left->start;
			t.space_before = pending.left->space_before;
			begin = pending.left->text.data();
		} else {
			t.start = pending.dots;
			t.space_before = pending.dots_space;
			begin = begin_of(pending.dots);
		}

		auto end = pending.dots_end;
		if (right)
			end = end_of(*right);
		t.text = span(begin, end);

		if (pending.left)
			r.from = std::make_shared<const token>(std::move(*pending.left));
		if (right)
			r.to = std::make_shared<const token>(std::move(*right));
		t.value = std::move(r);
		return t;
	}

	void span_parser::settle()
	{
		if (!open_range)
			return;

		auto pending = std::move(*open_range);
		open_range.reset();

		if (!pending.left) {
			errors.push_back(diagnostic::parser_invalid_range("'..' needs a value right next to it on at least one side, with no spaces", pending.dots));
			return;
		}
		out.push_back(make_range(std::move(pending), nullptr));
	}

	void span_parser::push(token t)
	{
		if (open_range) {
			if (t.space_before || separates(t)) {
				settle();
			} else if (t.is_function_name() && touches(0, lex::l_paren)) {
				// The function it is about to become is the right end.
			} else if (t.is_range_bound()) {
				t = make_range(std::move(*open_range), &t);
				open_range.reset();
			} else {
				errors.push_back(diagnostic::parser_invalid_range(bad_neighbour, open_range->dots));
				open_range.reset();
			}
		}
		out.push_back(std::move(t));
	}

	void span_parser::dots()
	{
		const entry first = entries[pos];

		std::size_t length = 1;
		while (touches(length, lex::dot))
			++length;

		if (length == 1) {
			const lex& t = take();
			push(make(symbol{}, first, t));
			return;
		}

		settle();

		const lex& dot = take();
		const lex& second = take(length - 1);
		const auto end = end_of(second);

		if (length > 2) {
			errors.push_back(diagnostic::parser_invalid_range("'..' can't be followed by another '.'", dot));
			return;
		}

		auto* left = touching_last(first);
		if (left && left->is<range>()) {
			errors.push_back(diagnostic::parser_invalid_range("ranges can't be chained", dot));
			return;
		}

		pending_range pending;
		pending.dots = dot;
		pending.dots_space = first.space_before;
		pending.dots_end = end;
		if (left && left->is_range_bound()) {
			pending.left = std::move(*left);
			out.pop_back();
		} else if (left && !separates(*left)) {
			errors.push_back(diagnostic::parser_invalid_range(bad_neighbour, dot));
			return;
		}
		open_range = std::move(pending);
	}
}
