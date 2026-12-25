#pragma once
#include "calculations.h"

namespace toolkit {
const Calculator &advancedCalculator(Mode mode);
Result calculateAdvanced(Mode mode, const std::vector<Value> &values);
} // namespace toolkit
