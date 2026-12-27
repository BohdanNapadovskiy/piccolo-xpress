#include "model/astm_records.hpp"
#include "model/lab_result.hpp"
#include <gtest/gtest.h>


TEST(ModelDefaults, RecordsHaveZeroSequenceByDefault) {
    piccolo::model::PatientRecord record{};
    EXPECT_EQ(record.seq, 0);
    piccolo::model::OrderRecord order_record{};
    EXPECT_EQ(order_record.seq, 0);
    piccolo::model::ResultRecord result_record{};
    EXPECT_EQ(result_record.seq, 0);
}

TEST(ModelDefaults, DelimitersHaveAstmDefaults) {
    piccolo::model::Delimiters delimiters{};
    EXPECT_EQ(delimiters.field, '|');
    EXPECT_EQ(delimiters.repeat, '\\');
    EXPECT_EQ(delimiters.component, '^');
    EXPECT_EQ(delimiters.escape, '&');
}

TEST(ModelDefaults, TerminatorDefaultsToNormal) {
    piccolo::model::TerminatorRecord terminator_record{};
    EXPECT_EQ(terminator_record.code, 'N');
}

TEST(ModelDefaults, LabResultIsUnknownAnalyteByDefault) {
    piccolo::model::LabResult lab_result{};
    EXPECT_FALSE(lab_result.known_analyte);
    EXPECT_FALSE(lab_result.value_numeric.has_value());
    EXPECT_FALSE(lab_result.measured_at.has_value());
}
