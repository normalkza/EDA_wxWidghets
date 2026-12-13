#pragma once
#include "CircuitDocument.h"

namespace AdderLayout
{
bool IsSingleAdder(const CircuitDocument &document);
// Recognize closed, standard-orientation half/full adders by connectivity.
// Only newly added blocks are normalized by default; other designs are kept.
// Failed staging never changes candidate.
bool Improve(const CircuitDocument &original, CircuitDocument &candidate, const wxSize &available,
             wxString &error, bool onlyNew = true);
} // namespace AdderLayout
