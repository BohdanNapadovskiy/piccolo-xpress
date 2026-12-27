#include "model/analyte_catalog.hpp"
#include <algorithm>
#include <cassert>
#include <unordered_set>
#include <utility>

namespace piccolo::model {
    AnalyteCatalog::AnalyteCatalog(std::vector<AnalyteInfo> entries) : entries_(std::move(entries)) {
        assert(([this] {
            std::unordered_set<std::string_view> seen_codes;
            seen_codes.reserve(entries_.size());
            for (const auto& entry : entries_) {
                if (!seen_codes.emplace(entry.code).second) {
                    return false;
                }
            }
            return true;
        }()) && "Duplicate analyte code in AnalyteCatalog");
    }

    std::optional<std::string> AnalyteCatalog::expected_unit(std::string_view code) const {
        if (const auto *entry = find_entry(code)) {
            return entry->unit;
        }
        return std::nullopt;
    }

    bool AnalyteCatalog::is_known(std::string_view code) const {
        return find_entry(code) != nullptr;
    }

    AnalyteCatalog AnalyteCatalog::builtin() {
        return AnalyteCatalog{
            std::vector<AnalyteInfo>{
                {"GLU", "Glucose", "mg/dL", 60, 200},
                {"CRE", "Creatinine", "mg/dL", 0.5, 2.0},
                {"BUN", "Blood Urea Nitrogen", "mg/dL", 5, 30},
                {"ALT", "Alanine Aminotransferase", "U/L", 5, 80},
                {"AST", "Aspartate Aminotransferase", "U/L", 5, 80},
                {"ALB", "Albumin", "g/dL", 3.0, 5.5},
                {"TP", "Total Protein", "g/dL", 5.5, 8.5},
                {"CHOL", "Total Cholesterol", "mg/dL", 120, 280},
            }
        };
    }

    const std::vector<AnalyteInfo> & AnalyteCatalog::entries() const {
        return entries_;
    }

    const AnalyteInfo *AnalyteCatalog::find_entry(std::string_view code) const {
        const auto res = std::ranges::find(entries_, code, &AnalyteInfo::code);
        return res != entries_.end() ? &(*res) : nullptr;
    }
}
