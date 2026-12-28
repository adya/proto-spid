#pragma once
#include "protospid/executor.h"
#include "protospid/pipeline/plan.h"
#include "protospid/context.h"

namespace protospid::detail
{
	class main_runner
	{
	public:
		static constexpr bool advances = true;

		void trace(log_sink sink)
		{
			tracer_ = std::move(sink);
		}

		/// Runs the stages up to `Scope` and returns what its last stage returned: the items in the `list` scope, one output for each item that did not fail in the `file` scope.
		/// The report is finished and given to the stages of the `report` scope, and dropped with the run: without those, nobody sees it.
		template <class Scope, class Plan, executor::strategy Executor = executor::serial>
			requires Scope::reachable
		auto run(Plan& plan, Executor executor = {}) const
		{
			load_report     report;
			const log_sink* sink = tracer_ ? &tracer_ : nullptr;
			list_context    listing{ report, sink };

			auto items = run_list(plan, listing);
			if constexpr (std::same_as<Scope, scope::list>) {
				return items;
			} else {
				auto results = run_items(plan, items, executor, report, listing, sink);
				if constexpr (std::same_as<Scope, scope::file>) {
					return results;
				} else {
					merged_context merged_scope{ report, sink };
					merged_scope.inherit(listing);
					auto merged = run_merge(plan, std::move(results), merged_scope);
					if constexpr (std::same_as<Scope, scope::merge>) {
						return merged;
					} else {
						using report_output = typename Plan::template at<scope::report>::output;
						static_assert(std::default_initializable<report_output>, "the last stage's output must be default-constructible: it is what a failed load returns");

						report_output output{};
						try {
							report_context context{ report, sink };
							context.inherit(merged_scope);
							output = plan.template get<scope::report>()(std::move(merged), context);
						} catch (const diagnostic& d) {
							report.general.push_back(d);
						} catch (const std::exception& e) {
							report.general.push_back(diagnostic::pipeline_stage_failed(e.what()));
						} catch (...) {
							report.general.push_back(diagnostic::pipeline_stage_failed("unknown error"));
						}
						return output;
					}
				}
			}
		}

	private:
		log_sink tracer_{};

		/// Runs the list stages. A failure is reported and leaves no items.
		template <class Plan>
		static auto run_list(Plan& plan, list_context& listing)
		{
			using items = typename Plan::template at<scope::list>::output;
			static_assert(std::ranges::random_access_range<items> && std::ranges::sized_range<items> && identifiable<std::ranges::range_value_t<items>>,
				"the list stages must end with a list of items, each with an `id`");
			static_assert(std::default_initializable<items>, "the list stages' output must be default-constructible: it is what a failed list returns");

			items output{};
			try {
				output = plan.template get<scope::list>()(no_input{}, listing);
				listing.trace("{} item(s) listed", std::ranges::size(output));
			} catch (const diagnostic& d) {
				listing.report(d);
			} catch (const std::exception& e) {
				listing.report(diagnostic::pipeline_stage_failed(e.what()));
			} catch (...) {
				listing.report(diagnostic::pipeline_stage_failed("unknown error"));
			}
			return output;
		}

		/// Runs the file stages on every item, one slot for each, and returns the outputs of the items that didn't fail, in item order.
		template <class Plan, class Items, class Executor>
		static auto run_items(Plan& plan, const Items& items, const Executor& executor, load_report& report, list_context& listing, const log_sink* sink)
		{
			using item = std::ranges::range_value_t<Items>;
			using output = typename Plan::template at<scope::file>::output;

			const std::size_t count = std::ranges::size(items);

			report.files.resize(count);
			for (std::size_t i = 0; i < count; ++i) {
				report.files[i].id = std::string(std::string_view(items[i].id));
				if constexpr (requires { items[i].full_path(); })
					report.files[i].source = items[i].full_path();
			}

			std::vector<std::optional<output>> outputs(count);

			const auto& stages = plan.template get<scope::file>();
			executor(count, [&](std::size_t i) {
				auto&               file = report.files[i];
				item_context<item> context{ file, items[i], i, sink };
				context.inherit(listing);
				try {
					outputs[i].emplace(stages(items[i], context));
				} catch (const diagnostic& d) {
					file.diagnostics.push_back(d);
					file.skipped = true;
				} catch (const std::exception& e) {
					file.diagnostics.push_back(diagnostic::loader_file_unreadable(file.id, e.what()));
					file.skipped = true;
				} catch (...) {
					file.diagnostics.push_back(diagnostic::loader_file_unreadable(file.id, "unknown error"));
					file.skipped = true;
				}
			});

			std::vector<output> results;
			for (auto& slot : outputs) {
				if (slot)
					results.push_back(std::move(*slot));
			}
			return results;
		}

		/// Runs the merge stages over what the file stages gave.
		template <class Plan, class Results>
		static auto run_merge(Plan& plan, Results results, merged_context& context)
		{
			using merge_output = typename Plan::template at<scope::merge>::output;
			static_assert(std::default_initializable<merge_output>, "the last stage's output must be default-constructible: it is what a failed load returns");

			merge_output output{};
			try {
				output = plan.template get<scope::merge>()(std::move(results), context);
			} catch (const diagnostic& d) {
				context.report(d);
			} catch (const std::exception& e) {
				context.report(diagnostic::pipeline_stage_failed(e.what()));
			} catch (...) {
				context.report(diagnostic::pipeline_stage_failed("unknown error"));
			}
			return output;
		}
	};
}
