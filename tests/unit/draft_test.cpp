#include <gtest/gtest.h>

#include <filesystem>

#include <nlohmann/json.hpp>

#include "app/draft.hpp"
#include "config/presets.hpp"

using namespace profiler;
using namespace profiler::app;

TEST(Draft, PresetRoundTripsThroughTheEditorUnchanged)
{
    for (const auto preset : {Preset::Oltp, Preset::Olap})
    {
        const Config original = make_preset(preset);
        const auto result = ConfigDraft::from_config(original).to_config();

        ASSERT_TRUE(result.config.has_value())
            << (result.errors.empty() ? "" : result.errors.front());
        EXPECT_EQ(to_json(*result.config), to_json(original));
    }
}

TEST(Draft, ParsesListsWithMixedSeparators)
{
    EXPECT_EQ(parse_int_list("1, 4;16  32", "Wątki"), (std::vector<int>{1, 4, 16, 32}));
    EXPECT_EQ(parse_double_list("0.5 1,2", "CPU"), (std::vector<double>{0.5, 1.0, 2.0}));
}

TEST(Draft, RejectsBadListsWithFieldNameInMessage)
{
    try
    {
        parse_int_list("1, x", "Wątki");
        FAIL();
    }
    catch (const ConfigError& error)
    {
        EXPECT_NE(std::string(error.what()).find("Wątki"), std::string::npos);
    }
    EXPECT_THROW(parse_int_list("0", "Wątki"), ConfigError);
    EXPECT_THROW(parse_int_list("  ", "Wątki"), ConfigError);
    EXPECT_THROW(parse_double_list("-1", "CPU"), ConfigError);
}

TEST(Draft, CollectsAllErrorsAtOnce)
{
    auto draft = ConfigDraft::from_config(make_preset(Preset::Oltp));
    draft.threads = "a";
    draft.duration_seconds = "0";
    draft.variants = {false, false, false};
    draft.name = "zła nazwa!";

    const auto result = draft.to_config();

    EXPECT_FALSE(result.config.has_value());
    EXPECT_GE(result.errors.size(), 4u);
}

TEST(Draft, MonitoringTogglesMapToConfig)
{
    auto draft = ConfigDraft::from_config(make_preset(Preset::Oltp));
    draft.monitor = false;

    const auto result = draft.to_config();

    ASSERT_TRUE(result.config.has_value());
    EXPECT_FALSE(result.config->monitoring.enabled);
}

TEST(Draft, PlanPreviewCountsRunsAndEstimatesTime)
{
    const Config oltp = make_preset(Preset::Oltp);
    const auto plan = preview_plan(oltp);

    EXPECT_EQ(plan.runs, 108u); // 3 warianty × 2 CPU × 2 scenariusze × 3 wątki × 3 powtórzenia
    EXPECT_NE(plan.breakdown.find("= 108"), std::string::npos);
    EXPECT_GT(plan.estimated_seconds, 108 * 60);
    EXPECT_EQ(format_duration(45), "45 s");
    EXPECT_EQ(format_duration(14 * 60), "14 min");
    EXPECT_EQ(format_duration(3 * 3600 + 5 * 60), "3 h 05 min");
}
