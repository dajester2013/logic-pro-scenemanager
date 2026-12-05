// Saving and loading a show.
#pragma once
#include <string>
#include "Model.h"

// Versioned text format. This string is the whole plugin state, so Logic stores it
// in projects and templates.
namespace snap {

std::string save(const Show& show);
// Returns false and leaves `out` untouched if the data is not valid.
bool load(const std::string& text, Show& out);

} // namespace snap
