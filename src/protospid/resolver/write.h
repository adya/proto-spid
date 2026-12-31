#pragma once
#include "protospid/resolver/condition.h"

namespace protospid
{
	namespace detail
	{
		// -------------------------------------------------------------- values

		struct reading
		{
			std::span<const modifier_info> modifiers;
			file_context&                  context;
			bool                           ok{ true };

			/// Where the values being read were written.
			location loc{};

			void fail(diagnostic d)
			{
				context.report(std::move(d));
				ok = false;
			}

			void invalid(std::string message, location at) { fail(diagnostic::record_invalid_value(std::move(message), at)); }
		};

		template <class T, class V>
		void write(T& member, V&& value, location at)
		{
			if constexpr (is_optional<T>) {
				if (!member)
					member.emplace();
				write(*member, std::forward<V>(value), at);
			} else if constexpr (is_located<T>) {
				write(member.value, std::forward<V>(value), at);
				member.loc = at;
			} else if constexpr (is_vector<T>) {
				if constexpr (is_vector<std::remove_cvref_t<V>>) {
					for (auto&& element : value)
						member.emplace_back(std::move(element));
				} else {
					member.emplace_back(std::forward<V>(value));
				}
			} else if constexpr (std::same_as<T, condition>) {
				if (member.kind == expression_op::leaf && !member.value) {
					member = std::forward<V>(value);
				} else {
					if (member.kind != expression_op::all)
						member = condition{ expression_op::all, { member }, std::nullopt, member.loc };
					member.children.push_back(std::forward<V>(value));
				}
			} else if constexpr (std::is_arithmetic_v<T>) {
				member = static_cast<T>(value);
			} else {
				member = std::forward<V>(value);
			}
		}

		template <class Record>
		struct state
		{
			Record value{};

			/// The members that have a value.
			std::vector<const void*> filled{};

			bool is_filled(const void* key) const { return std::ranges::find(filled, key) != filled.end(); }
		};

		template <class Field>
		struct field_key
		{
			static inline const char key{};
		};

		/// Where the field's text goes, making the variant's alternative if it has to.
		template <class Field, class Record>
		auto& target_of(Record& record)
		{
			using traits = field_traits<Field>;
			auto& member = record.*traits::member;
			if constexpr (!traits::has_into) {
				return member;
			} else {
				using alternative = typename pointer_traits<std::remove_cv_t<decltype(traits::into)>>::class_type;
				auto& variant = [&]() -> auto& {
					if constexpr (is_optional<std::remove_cvref_t<decltype(member)>>) {
						if (!member)
							member.emplace(std::in_place_type<alternative>);
						return *member;
					} else {
						return member;
					}
				}();
				if (!std::holds_alternative<alternative>(variant))
					variant.template emplace<alternative>();
				return std::get<alternative>(variant).*traits::into;
			}
		}

		template <class Field, class Record, class V>
		void fill(state<Record>& into, V&& value, location at)
		{
			write(target_of<Field>(into.value), std::forward<V>(value), at);
			into.filled.push_back(&field_key<Field>::key);
		}

		/// The type a value reader takes.
		template <class F>
		struct first_parameter;

		template <class R, class A, class... Rest>
		struct first_parameter<R (*)(A, Rest...)>
		{
			using type = std::remove_cvref_t<A>;
		};

		template <class R, class A, class... Rest>
		struct first_parameter<R (*)(A, Rest...) noexcept>
		{
			using type = std::remove_cvref_t<A>;
		};

		/// Writes what a reader gave, which may be a `std::optional` or a `std::expected` of the value.
		template <class Field, class Record, class V>
		void fill_read(state<Record>& into, V&& value, location at, reading& r)
		{
			using type = std::remove_cvref_t<V>;
			if constexpr (requires { value.error(); }) {
				if (!value)
					r.invalid(std::string{ value.error() }, at);
				else
					fill<Field>(into, std::move(*value), at);
			} else if constexpr (is_optional<type>) {
				if (!value)
					r.invalid("This can't be read", at);
				else
					fill<Field>(into, std::move(*value), at);
			} else {
				fill<Field>(into, std::forward<V>(value), at);
			}
		}
	}
}
