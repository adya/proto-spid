#include "protospid/alphabetical_order.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>

namespace protospid
{
	namespace
	{
		int compare_ignoring_case(const std::filesystem::path& a, const std::filesystem::path& b)
		{
			const auto wa = a.generic_wstring();
			const auto wb = b.generic_wstring();
			return CompareStringOrdinal(wa.c_str(), static_cast<int>(wa.size()), wb.c_str(), static_cast<int>(wb.size()), TRUE) - CSTR_EQUAL;
		}
	}

	std::vector<config_file> alphabetical_order::operator()(std::vector<config_file> files, run_context&) const
	{
		std::ranges::sort(files, [](const config_file& a, const config_file& b) {
			if (const auto order = compare_ignoring_case(a.path, b.path); order != 0)
				return order < 0;
			return a.id != b.id ? a.id < b.id : a.root < b.root;
		});
		return files;
	}
}
