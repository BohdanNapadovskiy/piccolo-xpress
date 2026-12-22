#pragma once
#include <string>
#include <vector>

namespace piccolo::model {
    struct Delimiters {
        char field = '|', repeat = '\\', component = '^', escape = '&';
    };

    // Сирі записи ASTM
    struct HeaderRecord {
        Delimiters delims{};
        std::string sender{};
        std::string timestamp_raw{};
    };

    struct PatientRecord {
        int seq = 0;
        std::string patient_id{};
    };

    struct OrderRecord {
        int seq = 0;
        std::string sample_id{};
    };

    struct ResultRecord {
        int seq = 0;
        std::string analyte_code{};
        std::string value_raw{};
        std::string unit{};
        std::string flags{};
        std::string measured_at_raw{};
    };

    struct TerminatorRecord {
        char code = 'N';
    };

    // Ієрархія H → P → O → R → L
    struct OrderBlock {
        OrderRecord order;
        std::vector<ResultRecord> results;
    };

    struct PatientBlock {
        PatientRecord patient;
        std::vector<OrderBlock> orders;
    };

    struct AstmMessage {
        HeaderRecord header;
        std::vector<PatientBlock> patients;
        TerminatorRecord terminator;
    };
}
