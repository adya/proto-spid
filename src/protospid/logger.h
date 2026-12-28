#pragma once
#include "protospid/context.h"

namespace protospid
{
	void log(const load_report& report, const log_sink& sink, bool show_source = true);

	/// A report stage that logs the report to `sink` and passes its input on.
	struct logger
	{
		log_sink sink;
		bool     show_source{ true };

		template <class T>
		T operator()(T input, report_context& context) const
		{
			log(context.read_report(), sink, show_source);
			return input;
		}
	};
}
