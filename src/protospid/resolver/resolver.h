#pragma once
#include "protospid/resolver/read_pattern.h"

namespace protospid
{
	/// What the resolver gives for a file: its records in file order, and how many were dropped.
	template <class Record>
	struct resolved
	{
		std::vector<Record> records{};
		std::size_t         skipped{ 0 };
	};

	namespace detail
	{
		// ------------------------------------------------------------- records

		/// The text a line is named by in a diagnostic.
		template <class Line>
		std::string label_of()
		{
			using traits = line_traits<Line>;
			static constexpr auto         header = traits::header;
			std::vector<std::string_view> keywords;
			std::vector<std::string_view> calls;
			add_names<header>(keywords, calls);
			if (!keywords.empty())
				return traits::annotation ? std::format("'[{}]'", keywords.front()) : std::format("'{}'", keywords.front());
			if (!calls.empty())
				return std::format("'{}(...)'", calls.front());
			return traits::annotation ? "'[...]'" : "a line";
		}

		template <class Field, class Record>
		void apply_default(state<Record>& into)
		{
			[&]<auto M, auto R, auto I, bool D, constant... V>(field_t<M, R, I, D, V...>) {
				using held_type = typename held<typename field_traits<Field>::value_type>::type;
				const auto convert = []<constant C>() {
					if constexpr (requires { C.value.view(); })
						return std::string{ C.value.view() };
					else
						return C.value;
				};
				if constexpr (is_vector<held_type>) {
					held_type values{ static_cast<typename held_type::value_type>(convert.template operator()<V>())... };
					fill<Field>(into, std::move(values), {});
				} else if constexpr (sizeof...(V) == 0) {
					static_assert(std::same_as<held_type, std::string>, "'otherwise<>' is for vectors and strings: give the value");
					fill<Field>(into, std::string{}, {});
				} else {
					static_assert(sizeof...(V) == 1, "only a vector can have several values by default");
					fill<Field>(into, static_cast<held_type>((convert.template operator()<V>(), ...)), {});
				}
			}(Field{});
		}

		/// Gives the members that no line filled their defaults, and reports those that can't be without a value.
		template <class Line, class Record, class Field>
		void complete_field(state<Record>& into, bool written, location at, reading& r, bool& reported)
		{
			using traits = field_traits<Field>;
			if (into.is_filled(&field_key<Field>::key))
				return;

			if constexpr (traits::has_into) {
				using alternative = typename pointer_traits<std::remove_cv_t<decltype(traits::into)>>::class_type;
				const auto& member = into.value.*traits::member;
				if constexpr (is_optional<std::remove_cvref_t<decltype(member)>>) {
					if (!member || !std::holds_alternative<alternative>(*member))
						return;
				} else {
					// The first alternative is held before any line chooses one.
					if (!into.is_filled(key_of<traits::member>) || !std::holds_alternative<alternative>(member))
						return;
				}
			}

			if constexpr (traits::defaulted) {
				apply_default<Field>(into);
			} else if constexpr (!is_optional<typename traits::value_type>) {
				if (!std::exchange(reported, true))
					r.fail(diagnostic::record_missing_value(written ?
															std::format("{} is missing a value", label_of<Line>()) :
															std::format("The record has no {}", label_of<Line>()),
					at));
			}
		}

		template <class Record, class Lines>
		struct record_reader;

		template <class Record, class... Lines>
		struct record_reader<Record, type_list<Lines...>>
		{
			using line_function = void (*)(const parser::item&, const header_choice*, state<Record>&, reading&);

			static void read(const grouped_data& data, const raw_line& line, state<Record>& into, reading& r, std::vector<location>& written)
			{
				static constexpr std::array<line_function, sizeof...(Lines)> readers{ &read_line<Lines, Record>... };

				const auto& item = data.items[line.item];
				written[line.line] = item.loc();
				const auto before = into.filled.size();
				readers[line.line](item, line.choice ? &*line.choice : nullptr, into, r);

				// Variant members remember that a line chose an alternative.
				if (into.filled.size() != before) {
					for (const auto& claim : claims(line.line))
						into.filled.push_back(claim.member);
				}
			}

			static constexpr std::size_t lines_count() { return sizeof...(Lines); }

			static std::span<const claim> claims(std::size_t line)
			{
				static const std::array<std::span<const claim>, sizeof...(Lines)> all{ claims_of<typename line_traits<Lines>::fields>::get()... };
				return all[line];
			}

			static std::optional<Record> build(const grouped_data& data, const raw_record& raw, reading& r)
			{
				state<Record>         into;
				std::vector<location> written(sizeof...(Lines), location{ 0, 0, 0 });
				r.ok = true;

				for (const auto& line : raw.lines)
					read(data, line, into, r, written);

				if (raw.broken || !r.ok)
					return std::nullopt;

				std::size_t index = 0;
				const auto  complete = [&]<class Line>(std::type_identity<Line>) {
					const bool here = written[index].line() != 0;
					const auto at = here ? written[index] : raw.loc;
					++index;
					bool reported = false;
					[&]<class... Fields>(type_list<Fields...>) {
						(complete_field<Line, Record, Fields>(into, here, at, r, reported), ...);
					}(typename line_traits<Line>::fields{});
				};
				(complete(std::type_identity<Lines>{}), ...);

				require_variants(into, raw.loc, r);

				if (!r.ok)
					return std::nullopt;
				return std::move(into.value);
			}

			/// A variant member that isn't optional needs a line that chooses its alternative.
			static void require_variants(const state<Record>& into, location at, reading& r)
			{
				std::vector<const void*> checked;
				const auto               check = [&]<class Field>(std::type_identity<Field>) {
					using traits = field_traits<Field>;
					if constexpr (traits::has_into) {
						if constexpr (!is_optional<typename traits::member_type>) {
							const void* key = key_of<traits::member>;
							if (!into.is_filled(key) && std::ranges::find(checked, key) == checked.end()) {
								checked.push_back(key);
								r.fail(diagnostic::record_missing_value("The record has none of the lines it needs one of", at));
							}
						}
					}
				};
				const auto lines = [&]<class... Fields>(type_list<Fields...>) {
					(check(std::type_identity<Fields>{}), ...);
				};
				(lines(typename line_traits<Lines>::fields{}), ...);
			}
		};

		template <class Record>
		using reader_for = record_reader<typename Record::value_type, typename Record::line_types>;
	}

	/// The stage after the parser: groups the lines of a file into the records of `Syntax`, looks every name up, fills the
	/// structs and drops the records with errors. Its records are the struct of the syntax, or a `std::variant` of them if it
	/// has several kinds of record.
	template <class Syntax>
	struct resolver
	{
		/// A `record` or a `syntax`.
		Syntax declared{};

		auto operator()(parser::output parsed, file_context& context) const
		{
			return fill_records(typename Syntax::record_list{}, std::move(parsed), context);
		}

	private:
		template <class... Records>
		static auto fill_records(type_list<Records...>, parser::output parsed, file_context& context)
		{
			using Modifiers = typename Syntax::modifier_list;

			const auto kinds = Syntax::kinds();
			const auto read = detail::group(std::move(parsed), kinds, Modifiers::table, context);

			using value_type = std::conditional_t<sizeof...(Records) == 1,
				std::tuple_element_t<0, std::tuple<typename Records::value_type...>>,
				std::variant<typename Records::value_type...>>;

			resolved<value_type> out;
			detail::reading      r{ Modifiers::table, context };

			for (const auto& raw : read.records) {
				if (raw.kind == detail::no_kind) {
					// Nothing is built, but what is wrong in the lines is still said.
					(check_lines<Records, Records...>(read, raw, r), ...);
					++out.skipped;
					continue;
				}

				bool        built = false;
				std::size_t index = 0;
				const auto  attempt = [&]<class Record>(std::type_identity<Record>) {
					if (index++ != raw.kind)
						return;
					if (auto value = detail::reader_for<Record>::build(read, raw, r)) {
						out.records.emplace_back(std::move(*value));
						built = true;
					}
				};
				(attempt(std::type_identity<Records>{}), ...);
				if (!built)
					++out.skipped;
			}

			context.note(std::format("{} record(s) read, {} skipped", out.records.size(), out.skipped));
			return out;
		}

		template <class Record, class... Records>
		static void check_lines(const detail::grouped_data& data, const detail::raw_record& raw, detail::reading& r)
		{
			constexpr std::array<bool, sizeof...(Records)> same{ std::same_as<Record, Records>... };
			const auto                                     kind = static_cast<std::size_t>(std::ranges::find(same, true) - same.begin());

			detail::state<typename Record::value_type> scratch;
			std::vector<location>                      written(detail::reader_for<Record>::lines_count(), location{ 0, 0, 0 });
			for (const auto& line : raw.lines) {
				if (line.kind == kind)
					detail::reader_for<Record>::read(data, line, scratch, r, written);
			}
		}
	};

	template <class Syntax>
	resolver(Syntax) -> resolver<Syntax>;
}
