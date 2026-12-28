#pragma once
#include "protospid/config.h"
#include "protospid/diagnostic.h"

namespace protospid
{
	/// What happened to one item, such as a config file.
	struct file_report
	{
		config_file_id id{};

		/// Where the item's text can be read from again, for the source lines the diagnostics point at. Empty: there are none to show.
		std::filesystem::path source{};

		/// A fatal problem has occurred and the file was skipped.
		bool skipped{ false };

		std::vector<diagnostic> diagnostics{};

		/// Additional summary lines a stage adds.
		std::vector<std::string> notes{};

		/// The source lines the diagnostics point at, read from `source`. Nothing is read when no diagnostic has a location,
		/// and the result is empty when the source can't be read.
		source_lines read_source_lines() const;
	};

	/// Everything a load has to say in load order.
	struct load_report
	{
		/// Problems that belong to no item, such as an unreadable folder.
		std::vector<diagnostic> general{};

		std::vector<file_report> files{};

		/// Additional summary lines the all-files stage adds.
		std::vector<std::string> summary{};

		std::size_t errors() const;
		std::size_t warnings() const;
		std::size_t skipped() const;
	};
}
