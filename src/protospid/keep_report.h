#pragma once
#include "protospid/context.h"

namespace protospid
{
	/// A report stage that copies the finished report to `*target` and passes its input on.
	struct keep_report
	{
		load_report* target;

		template <class T>
		T operator()(T input, report_context& context) const
		{
			*target = context.read_report();
			return input;
		}
	};
}
