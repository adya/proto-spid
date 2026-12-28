#include "protospid/loader.h"

#include "protospid/environment_loader.h"
#include "protospid/pipeline/pipeline.h"
#include "protospid/utils.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>

namespace protospid
{
	namespace
	{
		std::string utf8_of(const std::filesystem::path& path)
		{
			const auto text = path.generic_u8string();
			return { text.begin(), text.end() };
		}

		template <class Iterator>
		std::expected<std::vector<std::filesystem::path>, std::string> walk(const std::filesystem::path& root)
		{
			std::error_code                    ec;
			std::vector<std::filesystem::path> files;
			for (Iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
				std::error_code entry_ec;
				if (!it->is_regular_file(entry_ec))
					continue;

				const auto relative = std::filesystem::relative(it->path(), root, entry_ec);
				if (!entry_ec)
					files.push_back(relative);
			}

			if (ec)
				return std::unexpected(ec.message());
			return files;
		}
	}

	bool config_source::matches(std::string_view file_name) const
	{
		const auto name = utils::tolower(file_name);
		return name.starts_with(utils::tolower(prefix.value)) && name.ends_with(utils::tolower(suffix.value));
	}

	namespace
	{
		struct keep_sources
		{
			using provides = type_list<config_sources>;

			config_sources operator()(config_sources sources, list_context& context) const
			{
				context.set(sources);
				return sources;
			}
		};

		struct list_sources
		{
			std::vector<config_file> operator()(config_sources sources, list_context& context) const
			{
				// Sources that search the same folder the same way share one walk.
				std::map<std::pair<std::filesystem::path, bool>, std::vector<const config_source*>> folders;
				for (const auto& source : sources.list)
					folders[{ loader::to_path(source.root.value), source.recursive }].push_back(&source);

				std::vector<config_file>                                files;
				std::set<std::pair<std::filesystem::path, std::string>> seen;
				for (const auto& [folder, sources_of_folder] : folders) {
					const auto& [root, recursive] = folder;

					auto listed = loader::list_files(root, recursive);
					if (!listed) {
						context.report(diagnostic::loader_folder_unreadable(utf8_of(root), listed.error()));
						continue;
					}

					for (auto& path : *listed) {
						config_file file{ root, std::move(path) };
						const auto  name = std::string_view{ file.id }.substr(file.id.rfind('/') + 1);
						const auto  matches = std::ranges::any_of(sources_of_folder, [&](const config_source* source) { return source->matches(name); });
						if (matches && seen.emplace(root, file.id).second)
							files.push_back(std::move(file));
					}
				}
				return files;
			}
		};
	}

	std::vector<config_file> loader::operator()(no_input, list_context& context) const
	{
		return pipeline(context)
		    .then(just{ config_sources{ sources_ } })
		    .then(keep_sources{})
		    .then(list_sources{})
		    .then(data_folder_loader{})
		    .then(plugins_txt_loader{})
		    .then(skse_folder_loader{})
		    .then(files_indexer{})
		    .run();
	}

	std::expected<std::vector<std::filesystem::path>, std::string> loader::list_files(const std::filesystem::path& root, bool recursive)
	{
		std::error_code ec;
		if (!std::filesystem::exists(root, ec)) {
			if (ec)
				return std::unexpected(ec.message());
			return std::vector<std::filesystem::path>{};
		}

		return recursive ? walk<std::filesystem::recursive_directory_iterator>(root) : walk<std::filesystem::directory_iterator>(root);
	}

	std::filesystem::path loader::to_path(std::string_view utf8)
	{
		return std::u8string(utf8.begin(), utf8.end());
	}
}
