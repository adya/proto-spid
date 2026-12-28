#pragma once
#include "protospid/preprocessor.h"

namespace protospid::builtin
{
	/// `active(<name>)`: a plugin (.esp/.esm/.esl), an SKSE plugin (.dll), or a config file that was loaded.
	preprocessor::status active(function_context& context, std::string_view argument);

	/// `exists(<path>)`: a file in the data folder.
	/// Doesn't allow traversing outside the data folder.
	preprocessor::status exists(function_context& context, std::string_view argument);
}
