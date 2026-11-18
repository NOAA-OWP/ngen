/*
Author: Nels Frazier
Copyright (C) 2026 Lynker
------------------------------------------------------------------------
Licensed under the Apache License, Version 2.0 (the "License");
you may not use this file except in compliance with the License.
You may obtain a copy of the License at

    http://www.apache.org/licenses/LICENSE-2.0

Unless required by applicable law or agreed to in writing, software
distributed under the License is distributed on an "AS IS" BASIS,
WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
See the License for the specific language governing permissions and
limitations under the License.
------------------------------------------------------------------------
The configuration every phase's tests start from.

A composition with its required keys filled in, so a case writes only the part it is about.
Shared because the phases are posed the same question -- what a configuration describes -- and
a copy per file drifts the moment one required key changes.
*/

#ifndef NGEN_REALIZATION_CONFIG_TEST_FIXTURES_H
#define NGEN_REALIZATION_CONFIG_TEST_FIXTURES_H

#include <utility>
#include <vector>

#include "realizations/config/composition.hpp"

/** A composition holding @p modules, with the two required keys filled in. */
inline geojson::PropertyMap a_composition(std::vector<geojson::JSONProperty> modules) {
    geojson::PropertyMap properties;
    properties.emplace(BMI_REALIZATION_CFG_PARAM_REQ__MAIN_OUT_VAR,
                       geojson::JSONProperty(BMI_REALIZATION_CFG_PARAM_REQ__MAIN_OUT_VAR, "OUT"));
    properties.emplace(BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE,
                       geojson::JSONProperty(BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE,
                                             "a_composition"));
    properties.emplace(BMI_REALIZATION_CFG_PARAM_REQ__MODULES,
                       geojson::JSONProperty(BMI_REALIZATION_CFG_PARAM_REQ__MODULES,
                                             std::move(modules)));
    return properties;
}

#endif // NGEN_REALIZATION_CONFIG_TEST_FIXTURES_H
