#pragma once
#include "protospid/config.h"
#include "protospid/context.h"

namespace protospid
{
	/// A stage over one file.
	struct read_file
	{
		std::string_view operator()(const config_file& file, file_context& context) const;
	};
}
