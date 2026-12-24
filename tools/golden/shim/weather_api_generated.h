// SPDX-License-Identifier: GPL-3.0-only
// Stand-in for the flatbuffers header upstream generates: only what encoder.cpp reads.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace openmeteo_sdk {

enum class Variable { temperature, weather_code, precipitation_probability };
enum class Aggregation { none, minimum, maximum };
inline const char* EnumNameVariable(Variable) { return ""; }
inline const char* EnumNameAggregation(Aggregation) { return ""; }

struct Values {
    std::vector<float> data;
    size_t Length() const { return data.size(); }  // size_t: upstream passes it to max()
    float Get(size_t i) const { return data.at(i); }
};

struct VariableWithValues {
    Variable variable_;
    Aggregation aggregation_;
    Values values_;
    Variable variable() const { return variable_; }
    Aggregation aggregation() const { return aggregation_; }
    const Values* values() const { return &values_; }
};

struct Variables {
    std::vector<VariableWithValues> data;
    size_t Length() const { return data.size(); }
    const VariableWithValues* Get(size_t i) const { return &data.at(i); }
};

struct VariablesWithTime {
    Variables variables_;
    const Variables* variables() const { return &variables_; }
};

struct WeatherApiResponse {
    VariablesWithTime hourly_;
    const VariablesWithTime* hourly() const { return &hourly_; }
};

}  // namespace openmeteo_sdk
