#include "protospid/parser/types.h"

namespace protospid::parser_detail
{
	std::vector<unchecked_item> list_items::operator()(std::vector<bound_declaration> bounded, file_context&) const
	{
		std::vector<unchecked_item> items;

		for (auto& d : bounded) {
			for (const auto& group : d.annotations)
				items.push_back({ { .kind_ = item::kind::annotation,
					.first = group.open,
					.last = group.close } });

			if (!d.trailing)
				items.push_back({ { .kind_ = item::kind::declaration,
									  .first = d.header_begin,
									  .last = d.end - 1 },
					d.equal,
					std::move(d.extra_equals),
					d.bad_start });
		}
		return items;
	}
}
