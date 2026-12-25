// The engine must accept the samples and give the listed code for every case in tests/invalid_cases.json.
#include <catch2/catch_test_macros.hpp>

#include "support.h"

using namespace ae;
using namespace ae::test;

namespace {

void apply(Json& document, const Json& edit) {
    const Json::json_pointer pointer(edit["pointer"].get<std::string>());
    Json& holder = document.at(pointer.parent_pointer());
    if (edit["op"] == "add" && holder.is_array())
        holder.insert(holder.begin() + std::stoi(pointer.back()), edit["value"]);
    else
        document[pointer] = edit["value"];
}

}  // namespace

TEST_CASE("the sample projects are valid") {
    for (const char* name : {"pointer_demo", "studio_frame", "sprite_movement", "character_demo", "visuals_demo", "vertical_demo"}) {
        Diagnostics diagnostics;
        const auto valid = validate_project(kRoot / "examples" / name, library(), diagnostics);
        INFO(name << ": " << (diagnostics.ok() ? "" : diagnostics.errors().front().to_json().dump()));
        REQUIRE(valid);
        CHECK(diagnostics.warnings().empty());
    }
}

TEST_CASE("every invalid case gives exactly its code") {
    const Json suite = read_json(kRoot / "tests/invalid_cases.json");
    const fs::path folder = kRoot / suite["base"].get<std::string>();
    const Json project = read_json(folder / "project.json");
    const Json timeline = read_json(folder / "timeline/timeline.json");
    for (const Json& test : suite["cases"]) {
        Json edited_project = project;
        Json edited_timeline = timeline;
        apply(test["file"] == "project.json" ? edited_project : edited_timeline, test);
        Diagnostics diagnostics;
        check(edited_project, edited_timeline, folder, diagnostics);
        INFO(test["name"].get<std::string>());
        for (const Diagnostic& error : diagnostics.errors()) UNSCOPED_INFO(error.to_json().dump());
        CHECK(error_codes(diagnostics) == std::set<std::string>{test["expect"].get<std::string>()});
    }
}

TEST_CASE("cases only the engine checks give their code") {
    const Json suite = read_json(kRoot / "tests/invalid_cases_engine.json");
    for (const Json& test : suite["cases"]) {
        const fs::path folder = kRoot / test["base"].get<std::string>();
        Json project = read_json(folder / "project.json");
        Json timeline = read_json(folder / "timeline/timeline.json");
        for (const Json& edit : test["edits"]) apply(edit["file"] == "project.json" ? project : timeline, edit);
        Diagnostics diagnostics;
        if (const auto valid = check(project, timeline, folder, diagnostics))
            Resources::load(*compile_project(*valid, library()), *valid, diagnostics);
        INFO(test["name"].get<std::string>());
        for (const Diagnostic& error : diagnostics.errors()) UNSCOPED_INFO(error.to_json().dump());
        CHECK(error_codes(diagnostics) == std::set<std::string>{test["expect"].get<std::string>()});
    }
}

TEST_CASE("an unknown name is located and a close one suggested") {
    const fs::path folder = kRoot / "examples/pointer_demo";
    std::string text(as_text(*read_file(folder / "timeline/timeline.json")));
    text.replace(text.find("\"target\": \"balthazar\""), 21, "\"target\": \"baltazar\"");
    Diagnostics diagnostics;
    auto timeline = JsonDoc::parse(text, "timeline/timeline.json", diagnostics);
    REQUIRE(timeline);
    check_meaning({folder, JsonDoc::from_value(read_json(folder / "project.json"), "project.json"), *timeline}, library(), diagnostics);
    REQUIRE(diagnostics.errors().size() == 1);
    const Diagnostic& error = diagnostics.errors().front();
    CHECK(error.code == "E_REF_UNKNOWN");
    CHECK(error.pointer == "/clips/0/target");
    CHECK(error.line == 63);
    CHECK(error.column == 17);
    CHECK(error.clip_id == "b_run_in");
    CHECK(error.suggestion == "Use \"balthazar\".");
}

TEST_CASE("time references resolve to milliseconds") {
    Diagnostics diagnostics;
    const auto valid = validate_project(kRoot / "examples/pointer_demo", library(), diagnostics);
    REQUIRE(valid);
    CHECK(valid->start_ms.at("b_talk") == 300);
    CHECK(valid->start_ms.at("m_connect") == valid->start_ms.at("m_alloc") + 700);
    CHECK(valid->start_ms.at("shot_02") > 3300);
}
