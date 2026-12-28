#include "protospid/read_file.h"

namespace protospid
{
	std::string_view read_file::operator()(const config_file& file, file_context& context) const
	{
		std::ifstream stream(file.full_path(), std::ios::binary | std::ios::ate);
		const auto    size = stream ? stream.tellg() : std::ifstream::pos_type{ -1 };
		if (size < 0)
			throw diagnostic::loader_file_unreadable(file.id, "the file could not be opened");

		std::string text(static_cast<std::size_t>(size), '\0');
		stream.seekg(0);
		if (!stream.read(text.data(), size))
			throw diagnostic::loader_file_unreadable(file.id, "the file could not be read");

		return context.keep(std::move(text));
	}
}
