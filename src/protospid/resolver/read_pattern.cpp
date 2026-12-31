#include "protospid/resolver/read_pattern.h"

namespace protospid::detail
{
	std::vector<span_input> split_fields(const span_input& input, lexer::token::type separator)
	{
		std::vector<span_input> parts;
		std::size_t             start = 0;
		for (std::size_t i = 0; i < input.tokens.size(); ++i) {
			if (!input.tokens[i].is_symbol(separator))
				continue;
			parts.push_back({ input.tokens.subspan(start, i - start), input.tokens[i].loc() });
			start = i + 1;
		}
		parts.push_back({ input.tokens.subspan(start), input.end });
		return parts;
	}
}
