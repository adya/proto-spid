#pragma once
#include "protospid/config.h"

namespace protospid
{
	struct case_insensitive_less
	{
		using is_transparent = void;

		bool operator()(std::string_view lhs, std::string_view rhs) const noexcept
		{
			return std::ranges::lexicographical_compare(lhs, rhs, [](char a, char b) {
				return std::tolower(static_cast<unsigned char>(a)) < std::tolower(static_cast<unsigned char>(b));
			});
		}
	};

	using name_set = std::set<std::string, case_insensitive_less>;

	/// The plugins that plugins.txt lists as active.
	struct active_plugins
	{
		std::optional<name_set> names{};
	};

	/// The SKSE plugins (.dll) found in Data/SKSE/Plugins.
	struct active_skse_plugins
	{
		name_set names{};
	};

	/// The game's Data folder.
	struct data_folder
	{
		std::filesystem::path path{ "Data" };
	};

	/// Where the config files are looked for.
	struct config_sources
	{
		std::span<const config_source> list{};
	};

	/// Config file ids by their file name, which is compared ignoring case.
	using config_file_index = std::map<config_file_name, std::vector<config_file_id>, case_insensitive_less>;

	/// The config files that were found, once every list stage has run.
	struct config_files
	{
		config_file_index files{};
	};
}
