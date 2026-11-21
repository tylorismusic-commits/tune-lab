// Tune Lab — shared hearth-dsp aliases
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <hdsp/db.hpp>
#include <hdsp/envelope.hpp>
#include <hdsp/util.hpp>

namespace tune {

using hdsp::clampf;
using hdsp::dbToGain;
using hdsp::gainToDb;
using hdsp::kPi;
using hdsp::OnePoleLP;
using hdsp::timeCoeff;

} // namespace tune
