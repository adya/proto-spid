#include "protospid/resolver/parameter.h"

#include "protospid/utils.h"

namespace protospid
{
	namespace detail
	{
		std::string written(const argument& value)
		{
			std::string result;
			for (const auto& part : value)
				result += (result.empty() ? "" : ":") + part.text;
			return result;
		}

		const term* single(const argument& value)
		{
			return value.size() == 1 ? &value.front() : nullptr;
		}

		std::optional<std::int64_t> integer(const term& value)
		{
			if (const auto* n = value.as<parser::token::number>()) {
				if (n->is_integer())
					return std::get<std::int64_t>(n->value);
			} else if (const auto* form = value.as<parser::token::form_ref>(); form && !form->owner) {
				return form->id;
			}
			return std::nullopt;
		}

		std::optional<double> number(const term& value)
		{
			if (const auto* n = value.as<parser::token::number>())
				return std::visit([](auto v) { return static_cast<double>(v); }, n->value);
			return std::nullopt;
		}
	}

	std::expected<bool, std::string> parameter<bool>::resolve(const argument& value)
	{
		if (const auto* t = detail::single(value)) {
			if (const auto* word = t->as<parser::token::word>()) {
				if (utils::iequals(word->text, "true"))
					return true;
				if (utils::iequals(word->text, "false"))
					return false;
			}
		}
		return std::unexpected(std::format("Expected 'true' or 'false', got '{}'", detail::written(value)));
	}

	std::expected<std::string, std::string> parameter<std::string>::resolve(const argument& value)
	{
		if (const auto* t = detail::single(value)) {
			if (const auto* word = t->as<parser::token::word>())
				return word->text;
		}
		return std::unexpected(std::format("Expected a name, got '{}'", detail::written(value)));
	}
}
