#pragma once
#include <string_view>
#include <optional>
#include <vector>
#include <string>

namespace piccolo::model {
    struct AnalyteInfo {
        std::string code{};
        std::string name{};
        std::string unit{};
        double typical_min = 0, typical_max = 0;
    };

    // Каталог відомих аналітів (GLU, CRE, ALT...) з очікуваною одиницею виміру.
    class AnalyteCatalog {
    public:
        explicit AnalyteCatalog(std::vector<AnalyteInfo> entries);
        [[nodiscard]] bool is_known(std::string_view code) const;
        [[nodiscard]] std::optional<std::string> expected_unit(std::string_view code) const;
        static AnalyteCatalog builtin();
        [[nodiscard]] const std::vector<AnalyteInfo>& entries() const;
    private:
        std::vector<AnalyteInfo> entries_;
        [[nodiscard]] const AnalyteInfo* find_entry(std::string_view code) const;
    };
}
