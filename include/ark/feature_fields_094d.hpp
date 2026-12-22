#pragma once
#include "ark/model.hpp"

namespace ark {
// 094D (D.02): names the parameters a feature.add/feature.edit command authors
// that its operation never reads, so a misplaced or misspelled key is reported
// instead of being ignored under a success receipt.
//
// feature is the definition after the command was applied. before is the stored
// definition of an edited feature (null when adding): a key that already had
// the same value there is carried over, not authored, and is not reported.
// Returns an empty text when every authored key is read, and for operations
// whose accepted keys are not listed here: those either reject unknown fields
// themselves when they evaluate, or have no key list established from the code.
//
// Authoring only. Opening and evaluating a document never call this.
std::string unusedFeatureFields(const Feature& feature,const arkjson::Value& command,const Feature* before);

// The same report for fields of the command itself, such as position beside p.
// feature is the resulting definition for feature.add and feature.edit, used to
// say that a misplaced key belongs in p or native; null for other operations.
// Empty for an operation whose fields are not listed.
std::string unusedCommandFields(const arkjson::Value& command,const Feature* feature);
}
