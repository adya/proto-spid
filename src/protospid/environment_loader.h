#pragma once
#include "protospid/environment.h"
#include "protospid/context.h"
#include "protospid/type_list.h"

namespace protospid
{
	/// The game's Data folder: `Data`, relative to where the game runs.
	struct data_folder_loader
	{
		using provides = type_list<data_folder>;

		std::vector<config_file> operator()(std::vector<config_file> files, list_context& context) const;
	};

	/// Reads the active plugins from plugins.txt. When it can't be read the names are empty: plugin checks are then `unknown`.
	struct plugins_txt_loader
	{
		using provides = type_list<active_plugins>;

		std::vector<config_file> operator()(std::vector<config_file> files, list_context& context) const;
	};

	/// Lists the SKSE plugins in `<data folder>/SKSE/Plugins`. A missing folder has no plugins.
	struct skse_folder_loader
	{
		using needs = type_list<data_folder>;
		using provides = type_list<active_skse_plugins>;

		std::vector<config_file> operator()(std::vector<config_file> files, list_context& context) const;
	};

	/// Keys every listed file by its bare file name, with matches ordered closest-to-root first, then alphabetically ignoring case.
	struct files_indexer
	{
		using provides = type_list<config_files>;

		std::vector<config_file> operator()(std::vector<config_file> files, list_context& context) const;

		/// What the stage keeps for `files`.
		static config_files index(std::span<const config_file> files);
	};
}
