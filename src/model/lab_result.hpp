#pragma once
#include <chrono>
#include <optional>
#include <string>

namespace piccolo::model {
    struct LabResult {
        std::string sample_id, patient_id, message_id;
        std::string analyte, value_raw, unit, flags;
        std::optional<double> value_numeric; // nullopt, якщо не число
        std::optional<std::string> measured_at; // час вимірювання (з приладу)
        std::chrono::system_clock::time_point received_at; // час прийому (наш)
        bool known_analyte = false;
    };
}
