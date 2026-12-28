#include "protospid/builtins.h"

#include "protospid/loader.h"
#include "protospid/utils.h"

namespace protospid::builtin
{
	namespace
	{
		using status = preprocessor::status;

		/// Rejects absolute paths (leading separator or drive letter) and any '..' segment.
		void require_relative_path(std::string_view arg, const lexer::token& at)
		{
			if (!arg.empty() && (arg.front() == '/' || arg.front() == '\\'))
				throw diagnostic::preprocessor_absolute_path_not_allowed(arg, at);
			if (arg.size() >= 2 && std::isalpha(static_cast<unsigned char>(arg[0])) && arg[1] == ':')
				throw diagnostic::preprocessor_absolute_path_not_allowed(arg, at);

			for (std::string_view remaining = arg; !remaining.empty();) {
				const auto sep = remaining.find_first_of("/\\");
				if (remaining.substr(0, sep) == "..")
					throw diagnostic::preprocessor_path_traversal_not_allowed(arg, at);
				remaining = (sep == std::string_view::npos) ? ""sv : remaining.substr(sep + 1);
			}
		}

		/// A plugin/SKSE-plugin target must be a bare filename, never a path.
		void require_name(std::string_view arg, const lexer::token& at)
		{
			if (arg.find_first_of("/\\") != std::string_view::npos)
				throw diagnostic::preprocessor_path_not_allowed(arg, at);
		}

		std::string supported_active_targets(const config_sources& sources)
		{
			std::vector<std::string> patterns;
			for (const auto& source : sources.list) {
				auto pattern = source.prefix.value.empty() ? std::string(source.suffix.value) : std::format("{}*{}", source.prefix.value, source.suffix.value);
				if (std::ranges::find(patterns, pattern) == patterns.end())
					patterns.push_back(std::move(pattern));
			}

			std::vector<std::string> accepted{ "a plugin (.esp/.esm/.esl)" };
			if (!patterns.empty()) {
				std::string joined;
				for (const auto& pattern : patterns)
					joined += (joined.empty() ? "" : "/") + pattern;
				accepted.push_back(std::format("config file ({})", joined));
			}
			accepted.push_back("SKSE plugin (.dll)");
			return utils::one_of(accepted);
		}

		/// Resolves a config file argument against the discovered files, honoring the four forms:
		///   ./name       - the file at the configs folder root only
		///   */name       - any file named `name`, anywhere (explicit wildcard, silences ambiguity)
		///   sub/dir/name - the file at the exact relative path
		///   name         - any file named `name`; more than one match resolves to the closest to
		///                  the root and is reported as a warning, so the author can disambiguate.
		status resolve_config_file(std::string_view written, const config_file_index& index, function_context& context)
		{
			std::string arg(written);
			std::ranges::replace(arg, '\\', '/');

			bool             root = false, wildcard = false, explicit_path = false;
			std::string_view body = arg;
			if (arg.starts_with("./")) {
				root = true;
				body.remove_prefix(2);
			} else if (arg.starts_with("*/")) {
				wildcard = true;
				body.remove_prefix(2);
			} else if (arg.find('/') != std::string_view::npos) {
				explicit_path = true;
			}

			const auto             slash = body.rfind('/');
			const std::string_view filename = slash == std::string_view::npos ? body : body.substr(slash + 1);

			static const std::vector<config_file_id> none{};
			const auto                               it = index.find(filename);
			const std::vector<config_file_id>&       candidates = it != index.end() ? it->second : none;

			const auto contains = [&](std::string_view path) {
				return std::ranges::find(candidates, path) != candidates.end();
			};

			if (root)
				return contains(filename) ? status::active : status::inactive;  // root-level relpath equals the bare name
			if (wildcard)
				return candidates.empty() ? status::inactive : status::active;
			if (explicit_path)
				return contains(arg) ? status::active : status::inactive;

			if (candidates.empty())
				return status::inactive;
			if (candidates.size() > 1)
				context.report(diagnostic::preprocessor_ambiguous_config(candidates.front(), candidates, "*/" + std::string(filename), context.argument()));
			return status::active;
		}
	}

	status active(function_context& context, std::string_view argument)
	{
		const auto& sources = context.get<config_sources>();

		const auto extension = utils::extension_of(argument);
		const auto file_name = argument.substr(argument.find_last_of("/\\") + 1);
		const bool is_config = std::ranges::any_of(sources.list, [&](const config_source& source) { return source.matches(file_name); });
		const bool is_dll = utils::iequals(extension, "dll"sv);
		const bool is_plugin = utils::iequals(extension, "esp"sv) || utils::iequals(extension, "esm"sv) || utils::iequals(extension, "esl"sv);

		if (!is_config && !is_plugin && !is_dll)
			throw diagnostic::preprocessor_invalid_active_argument(argument, supported_active_targets(sources), context.argument());

		if (is_config) {
			require_relative_path(argument, context.argument());
			return resolve_config_file(argument, context.get<config_files>().files, context);
		}

		require_name(argument, context.argument());

		if (is_dll)
			return context.get<active_skse_plugins>().names.contains(argument) ? status::active : status::inactive;

		const auto& plugins = context.get<active_plugins>();
		if (!plugins.names) {
			context.report(diagnostic::preprocessor_plugins_txt_unavailable(context.function()));
			return status::unknown;
		}

		return plugins.names->contains(argument) ? status::active : status::inactive;
	}

	status exists(function_context& context, std::string_view argument)
	{
		require_relative_path(argument, context.argument());

		std::error_code ec;
		return std::filesystem::exists(context.get<data_folder>().path / loader::to_path(argument), ec) ? status::active : status::inactive;
	}
}
