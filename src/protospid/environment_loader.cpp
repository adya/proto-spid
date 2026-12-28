#include "protospid/environment_loader.h"

#include "protospid/loader.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>

#include <KnownFolders.h>
#include <ShlObj.h>

namespace protospid
{
	namespace
	{
		std::filesystem::path find_plugins_txt()
		{
			wchar_t*   buffer{ nullptr };
			const auto result = SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &buffer);

			const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> local_app_data(buffer, CoTaskMemFree);

			if (local_app_data && result == S_OK) {
				const std::filesystem::path known_path = local_app_data.get();
				return known_path / (std::filesystem::exists("steam_api64.dll") ? "Skyrim Special Edition"sv : "Skyrim Special Edition GOG"sv) / "plugins.txt"sv;
			}
			return "Data\\plugins.txt"sv;
		}

		std::optional<name_set> read_active_plugins(const std::filesystem::path& plugins_txt)
		{
			std::ifstream file(plugins_txt);
			if (!file)
				return std::nullopt;

			name_set    plugins;
			std::string raw;
			while (std::getline(file, raw)) {
				const auto first = raw.find_first_not_of(" \t");
				if (first == std::string::npos || raw[first] != '*')
					continue;

				const auto last = raw.find_last_not_of(" \t\r");
				if (last > first)
					plugins.emplace(raw, first + 1, last - first);
			}
			return plugins;
		}

		std::string utf8_of(const std::filesystem::path& path)
		{
			const auto text = path.generic_u8string();
			return { text.begin(), text.end() };
		}
	}

	std::vector<config_file> data_folder_loader::operator()(std::vector<config_file> files, list_context& context) const
	{
		context.set_default<data_folder>([] { return data_folder{}; });
		return files;
	}

	std::vector<config_file> plugins_txt_loader::operator()(std::vector<config_file> files, list_context& context) const
	{
		context.set_default<active_plugins>([] { return active_plugins{ read_active_plugins(find_plugins_txt()) }; });
		return files;
	}

	std::vector<config_file> skse_folder_loader::operator()(std::vector<config_file> files, list_context& context) const
	{
		context.set_default<active_skse_plugins>([&] {
			const auto folder = context.get<data_folder>().path / "SKSE" / "Plugins";

			active_skse_plugins result;
			const auto          listed = loader::list_files(folder, false);
			if (!listed) {
				context.trace("{} can't be read: {}", utf8_of(folder), listed.error());
				return result;
			}

			for (const auto& path : *listed)
				result.names.insert(utf8_of(path));
			return result;
		});
		return files;
	}

	std::vector<config_file> files_indexer::operator()(std::vector<config_file> files, list_context& context) const
	{
		context.set_default<config_files>([&] { return index(files); });
		return files;
	}

	config_files files_indexer::index(std::span<const config_file> files)
	{
		config_file_index index{};
		for (const auto& file : files) {
			std::string path = file.id;
			const auto  slash = path.rfind('/');
			auto&       matches = index[config_file_name(slash == std::string::npos ? path : path.substr(slash + 1))];
			if (std::ranges::find(matches, path) == matches.end())
				matches.push_back(std::move(path));
		}

		for (auto& [name, matches] : index) {
			std::ranges::sort(matches, [](const config_file_id& lhs, const config_file_id& rhs) {
				const auto lhs_depth = std::ranges::count(lhs, '/');
				const auto rhs_depth = std::ranges::count(rhs, '/');
				if (lhs_depth != rhs_depth)
					return lhs_depth < rhs_depth;
				const case_insensitive_less less;
				return less(lhs, rhs) || (!less(rhs, lhs) && lhs < rhs);
			});
		}
		return { std::move(index) };
	}
}
