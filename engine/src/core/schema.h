#pragma once

#include <map>
#include <string>
#include <vector>

#include "core/diagnostics.h"
#include "core/json_doc.h"

namespace ae {

// Validates documents against the project's JSON Schemas (draft-07).
//
// It implements the keywords those schemas use, and nothing else: the constructor throws on any other
// keyword, so a schema can never contain a rule that is silently ignored. Written here rather than taken
// from a library because agents repair files from these messages, and general validators report only
// "a subschema failed" for the way our objects and clips select a schema by "type".
class SchemaSet {
public:
    // Keyed by kind: "project" for project.schema.json, and so on.
    explicit SchemaSet(std::map<std::string, Json> schemas);

    // Checks "schema_version" first (E_SCHEMA_VERSION), then everything else (E_SCHEMA).
    bool validate(const JsonDoc& doc, const std::string& kind, Diagnostics& diagnostics) const;

    const std::map<std::string, Json>& all() const { return schemas_; }

private:
    std::map<std::string, Json> schemas_;
};

}  // namespace ae
