#include <catch2/catch_test_macros.hpp>

#include "support.h"

using namespace ae;
using namespace ae::test;

namespace {

Diagnostics parse_errors(std::string_view text) {
    Diagnostics diagnostics;
    JsonDoc::parse(text, "x.json", diagnostics);
    return diagnostics;
}

Diagnostics timeline_errors(const Json& timeline) {
    Diagnostics diagnostics;
    library().schemas().validate(JsonDoc::from_value(timeline, "timeline.json"), "timeline", diagnostics);
    return diagnostics;
}

}  // namespace

TEST_CASE("syntax errors give a line and column") {
    const Diagnostics missing = parse_errors("{\n  \"a\": 1,\n  \"b\" 2\n}");
    REQUIRE(missing.errors().size() == 1);
    CHECK(missing.errors()[0].code == "E_JSON_SYNTAX");
    CHECK(missing.errors()[0].line == 3);
    CHECK(parse_errors("{\"a\": 1, \"a\": 2}").errors().at(0).message.find("twice") != std::string::npos);
    CHECK_FALSE(parse_errors(std::string(100, '[') + std::string(100, ']')).ok());
    CHECK_FALSE(parse_errors("").ok());
    CHECK_FALSE(parse_errors("[1e999]").ok());
    CHECK_FALSE(parse_errors("\"\xFF\"").ok());
    CHECK(parse_errors("\xEF\xBB\xBF{\"a\\u0041\": [1, {}, \"x\"]}").ok());
}

TEST_CASE("schema errors say what to change") {
    Json timeline = studio_timeline();
    timeline["clips"] = Json::array({{{"id", "a"}, {"type", "tween"}, {"target", "card"}, {"property", "opacity"}, {"start_ms", 0}, {"duration_ms", 100}, {"to", 1}, {"easing", "ease_inn"}, {"durration", 3}}});
    const Diagnostics found = timeline_errors(timeline);
    REQUIRE(found.errors().size() == 2);  // Both problems of the clip at once.
    CHECK(found.errors()[0].pointer == "/clips/0/durration");
    CHECK(found.errors()[0].clip_id == "a");
    CHECK(found.errors()[1].pointer == "/clips/0/easing");
    CHECK(found.errors()[1].suggestion == "Use \"ease_in\".");
    CHECK(found.errors()[1].allowed_values.size() == 6);

    timeline["clips"] = Json::array({{{"id", "a"}, {"type", "twen"}, {"start_ms", 0}}});
    const Diagnostics type = timeline_errors(timeline);
    REQUIRE(type.errors().size() == 1);
    CHECK(type.errors()[0].suggestion == "Use \"tween\".");
}

TEST_CASE("whole numbers may be written with a decimal point") {
    Json timeline = studio_timeline();
    timeline["duration_ms"] = 3000.0;
    CHECK(timeline_errors(timeline).ok());
    timeline["duration_ms"] = 3000.5;
    CHECK_FALSE(timeline_errors(timeline).ok());
}

TEST_CASE("very long strings do not exhaust the stack") {
    Json timeline = studio_timeline();
    timeline["project_id"] = std::string(5'000'000, 'a');
    CHECK(error_codes(timeline_errors(timeline)) == std::set<std::string>{"E_SCHEMA"});
}

TEST_CASE("a schema with an unsupported keyword is refused") {
    CHECK_THROWS(SchemaSet({{"x", {{"type", "object"}, {"dependencies", Json::object()}}}}));
    CHECK_THROWS(SchemaSet({{"x", {{"$ref", "#/definitions/missing"}}}}));
}
