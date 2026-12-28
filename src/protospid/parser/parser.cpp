#include "protospid/parser.h"

#include "protospid/parser/types.h"
#include "protospid/pipeline/pipeline.h"
#include "protospid/context.h"

namespace protospid
{
	parser::output parser::operator()(lexer::output lexed, file_context& context) const
	{
		using namespace parser_detail;

		return pipeline(context)
		    .then(just{ lexed })
		    .then(significant{})
		    .context<parser_errors>({})
		    .then(keep_entries{})
		    .then(pair_brackets{})
		    .then(locate_declarations{})
		    .then(attach_annotations{})
		    .then(bound_declarations{})
		    .then(list_items{})
		    .then(check_items{})
		    .then(parse_items{ settings })
		    .then(report_items{})
		    .then(make_items{})
		    .then("make_output", [&](std::vector<item> items, file_context&) {
			    return output{ std::move(items), std::move(lexed.lines) };
		    })
		    .context_erase<parser_errors>()
		    .context_erase<bracket_table>()
		    .context_erase<entry_list>()
		    .run();
	}
}
