#pragma once

#include "dsp.h"

#include <string>

namespace eq {

// Saves only channel effect settings. Writes a temporary file beside `path`
// and atomically replaces the destination after the complete write succeeds.
bool saveEffectPreset(const std::wstring& path, const Strip& strip);

// Loads and validates a complete EQEFFECTS1/2 preset. On any failure,
// `destination` is left untouched, including its coefficients and routing.
bool loadEffectPreset(const std::wstring& path, Strip& destination);

} // namespace eq
