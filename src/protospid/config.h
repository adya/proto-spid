#pragma once

namespace protospid
{
	struct string_literal
	{
		constexpr string_literal() = default;
		consteval string_literal(const char* text) :
			value(text) {}

		std::string_view value{};
	};

	struct file_suffix : string_literal
	{
		consteval file_suffix(const char* text) :
			string_literal(text)
		{
			const auto dot = value.rfind('.');
			if (dot == std::string_view::npos || dot + 1 == value.size())
				throw "a file suffix has to end in an extension";

			const auto extension = value.substr(dot);
			if (is_extension(extension, ".esp") || is_extension(extension, ".esm") || is_extension(extension, ".esl") || is_extension(extension, ".dll"))
				throw "a file suffix can't be a plugin's or SKSE plugin's extension";
		}

	private:
		static consteval bool is_extension(std::string_view extension, std::string_view wanted)
		{
			return std::ranges::equal(extension, wanted, [](char a, char b) {
				return (a >= 'A' && a <= 'Z' ? static_cast<char>(a + ('a' - 'A')) : a) == b;
			});
		}
	};

	/// One kind of config file in one folder.
	///
	/// A file belongs to it when its name has both `prefix` and `suffix`, ignoring case.
	struct config_source
	{
		/// The folder, relative to the game folder or absolute.
		string_literal root;

		/// Whether subfolders are searched too.
		bool recursive;

		/// The end of the file name, extension included.
		file_suffix suffix;

		/// The start of the file name. Empty: any.
		string_literal prefix;

		constexpr config_source(string_literal root, bool recursive, file_suffix suffix, string_literal prefix = {}) :
			root(root), recursive(recursive), suffix(suffix), prefix(prefix) {}

		/// Whether a file of this name belongs to the source.
		bool matches(std::string_view file_name) const;
	};

	/// Identifies a config file: its path relative to its root, with forward slashes.
	using config_file_id = std::string;

	/// The last segment of a config file's id.
	using config_file_name = std::string;

	/// A file that a loader found.
	struct config_file
	{
		std::filesystem::path root{};

		/// Relative to `root`.
		std::filesystem::path path{};

		/// Identifier for the file.
		config_file_id id{};

		config_file() = default;
		config_file(std::filesystem::path root, std::filesystem::path path) :
			root(std::move(root)), path(std::move(path))
		{
			const auto text = this->path.generic_u8string();
			id.assign(text.begin(), text.end());
		}

		/// Where the file is: `path` under `root`.
		std::filesystem::path full_path() const { return root / path; }
	};

	/// What a pipeline processes one at a time: it has an `id` that names it in traces and reports.
	template <class T>
	concept identifiable = requires(const T& item) {
		{ item.id } -> std::convertible_to<std::string_view>;
	};
}
