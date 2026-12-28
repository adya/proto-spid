#include "protospid/trace.h"

namespace protospid
{
	void trace_context::emit(log_level level, const std::string& text) const
	{
		if (prefix.empty())
			(*sink)(level, text);
		else
			(*sink)(level, std::format("{}: {}", prefix, text));
	}
}
