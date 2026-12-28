#include "protospid/parser/types.h"

namespace protospid::parser_detail
{
	std::span<const entry> keep_entries::operator()(std::vector<entry> entries, file_context& context) const
	{
		context.set(entry_list{ std::move(entries) });
		return context.get<entry_list>().list;
	}
}
