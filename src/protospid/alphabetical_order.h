#pragma once
#include "protospid/config.h"
#include "protospid/context.h"

namespace protospid
{
	/// A list stage.
	///
	/// Sorts the files by relative path, compared case-insensitively, then by root.
	struct alphabetical_order
	{
		std::vector<config_file> operator()(std::vector<config_file> files, run_context& context) const;
	};
}
