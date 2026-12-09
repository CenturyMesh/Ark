#pragma once
#include "ark/json.hpp"
namespace ark {
// Read-only command palette. Recipes produce ordinary host tool arguments;
// execution, revisions, permissions and geometry validation stay with that tool.
arkjson::Value agentCommandCatalog(const arkjson::Value& args);
// 090B: the native operations added in 090B, each with its feature type, op,
// documenting onboarding topic and key (array of catalogue entries).
arkjson::Value nativeOperationIndex090B();
}
