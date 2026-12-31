#include "protospid/resolver/read_field.h"

namespace protospid::detail
{
	argument read_argument(const span_input& input, std::span<const modifier_info> modifiers)
	{
		const auto tokens = input.tokens;
		if (tokens.size() == 3 && tokens[1].is_symbol(lexer::token::colon) && !tokens[1].space_before && !tokens[2].space_before) {
			return { read_value(tokens.first(1), tokens[1].loc(), modifiers), read_value(tokens.subspan(2), input.end, modifiers) };
		}
		return { read_value(tokens, input.end, modifiers) };
	}
}
