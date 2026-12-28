#include "protospid/parser/types.h"

namespace protospid::parser_detail
{
	std::vector<bound_declaration> bound_declarations::operator()(std::vector<annotated_declaration> attached, file_context&) const
	{
		std::vector<bound_declaration> out;
		out.reserve(attached.size());

		for (std::size_t index = 0; index < attached.size(); ++index) {
			bound_declaration bound{ std::move(attached[index]) };
			if (!bound.trailing)
				bound.end = attached[index + 1].lead();
			out.push_back(std::move(bound));
		}
		return out;
	}
}
