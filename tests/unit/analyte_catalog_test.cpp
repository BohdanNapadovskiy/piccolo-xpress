#include "model/analyte_catalog.hpp"

#include <unordered_set>
#include <gtest/gtest.h>
#include <vector>

TEST(AnalyteCatalogTest, IsKnownReturnsTrueForKnownCode) {
    auto catalog = piccolo::model::AnalyteCatalog::builtin();
    ASSERT_TRUE(catalog.is_known("GLU")) << "the GLU code should be found";
}

TEST(AnalyteCatalogTest, IsKnownReturnsFalseForUnknownCode) {
    auto catalog = piccolo::model::AnalyteCatalog::builtin();
    ASSERT_FALSE(catalog.is_known("XYZ")) << "the XYZ code should not have been found";
}

TEST(AnalyteCatalogTest, IsKnownIsCaseSensitive) {
    auto catalog = piccolo::model::AnalyteCatalog::builtin();
    EXPECT_FALSE(catalog.is_known("glu")) << "Lookup should be case-sensitive: 'glu' must not match 'GLU'";
    EXPECT_FALSE(catalog.is_known("Glu")) << "Lookup should be case-sensitive: 'Glu' must not match 'GLU'";
}

TEST(AnalyteCatalogTest, IsKnownReturnsFalseForEmptyCode) {
    auto catalog = piccolo::model::AnalyteCatalog::builtin();
    EXPECT_FALSE(catalog.is_known("")) << "Empty string '' should not be recognized as a known analyte code";
    EXPECT_FALSE(
        catalog.is_known(" ")) << "Whitespace-only string ' ' should not be recognized as a known analyte code";
}

TEST(AnalyteCatalogTest, ExpectedUnitReturnsUnitForKnownCode) {
    auto catalog = piccolo::model::AnalyteCatalog::builtin();
    auto unit = catalog.expected_unit("GLU");
    ASSERT_TRUE(unit.has_value());
    ASSERT_EQ(*unit, "mg/dL");
}

TEST(AnalyteCatalogTest, ExpectedUnitReturnsNulloptForUnknownCode) {
    auto catalog = piccolo::model::AnalyteCatalog::builtin();
    auto unit = catalog.expected_unit("XYZ");
    ASSERT_EQ(unit, std::nullopt);
}

TEST(AnalyteCatalogTest, CustomCatalogKnowsOnlyItsEntries) {
    std::vector<piccolo::model::AnalyteInfo> entries;
    entries.emplace_back(piccolo::model::AnalyteInfo{"TST", "some name", "u"});
    auto catalog = piccolo::model::AnalyteCatalog(std::move(entries));
    EXPECT_TRUE(catalog.is_known("TST"));
    EXPECT_FALSE(catalog.is_known("GLU"));
    auto test_unit = catalog.expected_unit("TST");
    ASSERT_TRUE(test_unit.has_value());
    EXPECT_EQ(*test_unit, "u");
}

TEST(AnalyteCatalogDeathTest, DuplicateCodeTriggersAssertInDebug) {
    std::vector<piccolo::model::AnalyteInfo> entries;
    entries.emplace_back(piccolo::model::AnalyteInfo{"GLU", "Glucose", "mg/dL"});
    entries.emplace_back(piccolo::model::AnalyteInfo{"GLU", "Glucose_copy", "mg/dL"});
    EXPECT_DEBUG_DEATH(piccolo::model::AnalyteCatalog(std::move(entries)), "Duplicate analyte code");
}

TEST(AnalyteCatalogTest, BuiltinHasUniqueCodes) {
    const auto catalog = piccolo::model::AnalyteCatalog::builtin();
    std::unordered_set<std::string> set;
    for (const auto &entry: catalog.entries()) {
        set.insert(entry.code);
    }
    EXPECT_EQ(set.size(), catalog.entries().size());
}

TEST(AnalyteCatalogTest, BuiltinRangesAreValid) {
    const auto catalog = piccolo::model::AnalyteCatalog::builtin();
    for (const auto &entry: catalog.entries()) {
        EXPECT_LT(entry.typical_min, entry.typical_max) << "min and max for code: " << entry.code;
    }
}
