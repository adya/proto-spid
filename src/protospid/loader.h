#pragma once
#include "protospid/config.h"
#include "protospid/environment.h"
#include "protospid/pipeline/just.h"
#include "protospid/context.h"
#include "protospid/type_list.h"

namespace protospid
{
	/// The first stage of a pipeline that reads config files from disk: it lists the files of its sources and makes what the `#if` of the preprocessor answers from.
	/// That is the Data folder, the active plugins, the SKSE plugins and the index of the config files, each kept in the context unless an earlier stage kept it already.
	class loader
	{
	public:
		using provides = type_list<config_sources, data_folder, active_plugins, active_skse_plugins, config_files>;

		loader() = default;

		/// `sources` has to outlive the loader: declare it `constexpr` or `static`.
		explicit loader(std::span<const config_source> sources) :
			sources_(sources) {}

		template <std::size_t N>
		explicit loader(std::array<config_source, N>&&) = delete;

		std::vector<config_file> operator()(no_input, list_context& context) const;

		/// Every file under `root` as paths relative to `root`, in no particular order.
		/// A missing `root` is not an error and yields an empty list. Returns the reason when `root` can't be walked.
		static std::expected<std::vector<std::filesystem::path>, std::string> list_files(const std::filesystem::path& root, bool recursive);

		/// The path of a UTF-8 string, such as a name written in a script. A plain `std::filesystem::path` would read it in the system code page.
		static std::filesystem::path to_path(std::string_view utf8);

	private:
		std::span<const config_source> sources_{};
	};
}
