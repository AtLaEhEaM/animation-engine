// The registry and the capability manifest: complete, true, and with examples that work.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <regex>

#include "compile/catalog.h"
#include "core/codes.h"
#include "core/files.h"
#include "core/zip.h"
#include "registry/operations.h"
#include "support.h"

using namespace ae;
using namespace ae::test;

namespace {

Session session() {
    Session out;
    out.home = kRoot;
    out.renderer = "cpu";
    return out;
}

const Json& manifest() {
    static const Json all = run_operation(session(), "engine.capabilities", Json::object()).envelope["data"];
    return all;
}

// The demo with both characters, a stage for objects, and nothing happening yet.
struct Documents {
    Json project = read_json(kRoot / "examples/character_demo/project.json");
    Json timeline = read_json(kRoot / "examples/character_demo/timeline/timeline.json");
    Documents() {
        project["stages"].push_back({{"id", "concept"}, {"environment", "concept_stage"}});
        project["assets"].push_back({{"id", "prop.memory_chip"}, {"version", 1}});
        timeline["clips"] = Json::array();
    }
    std::string problem() const {
        Diagnostics diagnostics;
        const auto valid = check(project, timeline, kRoot / "examples/character_demo", diagnostics);
        return valid ? "" : diagnostics.errors().front().to_json().dump();
    }
};

}  // namespace

TEST_CASE("the capability manifest matches its schema") {
    Diagnostics diagnostics;
    built_in_schemas().validate(JsonDoc::from_value(manifest(), "manifest"), "capabilities", diagnostics);
    for (const Diagnostic& each : diagnostics.errors()) UNSCOPED_INFO(each.to_json().dump());
    CHECK(diagnostics.ok());
    CHECK(manifest()["operations"].size() == operations().size());
}

TEST_CASE("every schema in the manifest uses only what the validator knows") {
    std::map<std::string, Json> all;
    for (const Json& operation : manifest()["operations"]) {
        all.emplace(operation["name"].get<std::string>(), operation["params_schema"]);
        all.emplace(operation["name"].get<std::string>() + "/result", operation["result_schema"]);
    }
    for (std::size_t i = 0; i < manifest()["actions"].size(); ++i) all.emplace("action" + std::to_string(i), manifest()["actions"][i]["params_schema"]);
    for (const Json& effect : manifest()["effects"]) all.emplace(effect["id"].get<std::string>(), effect["params_schema"]);
    CHECK_NOTHROW(SchemaSet(std::move(all)));
}

TEST_CASE("the examples of actions, effects and objects are valid") {
    for (const Json& action : manifest()["actions"])
        for (const Json& who : action["applies_to"]) {
            Documents documents;
            Json clip = action["example"];
            clip["target"] = who;
            // Lines belong to whoever speaks them.
            if (clip.contains("params") && clip["params"].contains("line"))
                for (const Json& line : documents.timeline["audio"]["dialogue"])
                    if (line["speaker"] == who) clip["params"]["line"] = line["id"];
            documents.timeline["clips"].push_back(clip);
            INFO(clip.dump());
            CHECK(documents.problem() == "");
            // The published schema says the same as the engine's own check.
            Diagnostics problems;
            CHECK(SchemaSet({{"params", action["params_schema"]}}).validate(JsonDoc::from_value(clip.value("params", Json::object()), ""), "params", problems));
        }
    for (const Json& effect : manifest()["effects"]) {
        Documents documents;
        documents.timeline["clips"].push_back(effect["example"]);
        INFO(effect["id"]);
        CHECK(documents.problem() == "");
    }
    for (const Json& type : manifest()["object_types"]) {
        if (!type.contains("example")) continue;
        Documents documents;
        documents.project["objects"].push_back(type["example"]);
        INFO(type["type"]);
        CHECK(documents.problem() == "");
    }
}

TEST_CASE("the examples of components work one after another") {
    for (const Json& component : manifest()["components"]) {
        Documents documents;
        documents.project["objects"].push_back(component["example"]);
        int start = 0;
        for (const Json& action : component["actions"]) {
            Json clip = action["example"];
            clip["start_ms"] = start;
            start += clip["duration_ms"].get<int>();
            documents.timeline["clips"].push_back(std::move(clip));
        }
        INFO(component["id"]);
        CHECK(documents.problem() == "");
    }
}

TEST_CASE("the words of the schemas are the ones the manifest explains") {
    const auto same = [](const Json& allowed, const std::vector<catalog::Named>& explained) {
        std::set<std::string> names;
        for (const catalog::Named& each : explained)
            if (each.id != "cubic_bezier") names.insert(each.id);
        return names == allowed.get<std::set<std::string>>();
    };
    const Json common = read_json(kRoot / "schemas/common.schema.json");
    const Json timeline = read_json(kRoot / "schemas/timeline.schema.json");
    CHECK(same(common["definitions"]["easing"]["anyOf"][0]["enum"], catalog::easings()));
    CHECK(same(common["definitions"]["interpolation"]["enum"], catalog::interpolations()));
    CHECK(same(timeline["definitions"]["shot"]["properties"]["transition_in"]["properties"]["type"]["enum"], catalog::transitions()));
}

TEST_CASE("every error and warning code in the source is explained") {
    std::set<std::string> known;
    for (const Code& each : codes()) CHECK(known.insert(each.code).second);
    const std::regex pattern("\"([EW]_[A-Z_]+)\"");
    for (const auto& entry : fs::recursive_directory_iterator(kRoot / "engine/src")) {
        if (!entry.is_regular_file() || entry.path().filename() == "codes.cpp") continue;
        const auto bytes = read_file(entry.path());
        const std::string text(as_text(*bytes));
        for (std::sregex_iterator found(text.begin(), text.end(), pattern), end; found != end; ++found) {
            INFO(entry.path().filename().string() << " " << (*found)[1].str());
            CHECK(known.contains((*found)[1].str()));
        }
    }
}

TEST_CASE("parameters are checked before an operation runs") {
    const auto problem = [](const char* name, Json params) {
        const Result result = run_operation(session(), name, params);
        CHECK(result.exit_code == Exit::bad_usage);
        return result.envelope["errors"][0];
    };
    CHECK(problem("scene.preview", Json::object())["code"] == "E_PARAMS");
    CHECK(problem("scene.preview", {{"project", "x"}, {"at_ms", "soon"}})["pointer"] == "/at_ms");
    CHECK(problem("render.final", {{"project", "x"}, {"encoder", "libx265"}})["suggestion"] == "Use \"libx264\".");
    // A program to run is the business of whoever starts the engine.
    CHECK(problem("render.final", {{"project", "x"}, {"ffmpeg", "/bin/sh"}})["code"] == "E_PARAMS");
}

TEST_CASE("a zip archive is the same every time") {
    const auto bytes = std::as_bytes(std::span("123456789", 9));
    const std::vector<ZipEntry> entries = {{"a.txt", {bytes.begin(), bytes.end()}}};
    const auto zip = make_zip(entries);
    REQUIRE(zip);
    CHECK(*zip == *make_zip(entries));
    // The checksum of "123456789" is the published test value of CRC-32.
    CHECK((std::to_integer<int>((*zip)[14]) == 0x26 && std::to_integer<int>((*zip)[15]) == 0x39 && std::to_integer<int>((*zip)[16]) == 0xF4 && std::to_integer<int>((*zip)[17]) == 0xCB));
}

TEST_CASE("a new project gets the looks chosen in the dashboard") {
    const fs::path home = fs::temp_directory_path() / "ae_cast_test";
    fs::remove_all(home);
    fs::create_directories(home / "settings");
    fs::copy(kRoot / "templates", home / "templates", fs::copy_options::recursive);
    Session with_cast = session();
    with_cast.home = home;
    with_cast.assets = kRoot / "assets";
    const auto create = [&](const char* name, const Json& characters) {
        const std::string cast = Json{{"schema_version", "1.0"}, {"kind", "cast"}, {"characters", characters}}.dump();
        REQUIRE(write_file_atomic(home / "settings" / "cast.json", std::as_bytes(std::span(cast))));
        return run_operation(with_cast, "project.create", {{"project", path_to_utf8(home / "jobs" / name)}}).envelope;
    };
    const auto looks = [&](const char* name) {
        std::map<std::string, Json> out;
        const Json project = read_json(home / "jobs" / name / "project.json");
        for (const Json& object : project["objects"])
            if (object["type"] == "character") out[object["character"].get<std::string>()] = object.value("look", Json());
        return out;
    };
    const Json hat = {{"hat", "beanie"}};
    const Json good = create("good", {{"balthazar", {{"look", hat}, {"voice", {{"id", "am_puck"}, {"speed", 1.0}}}}}});
    INFO(good.dump());
    REQUIRE(good["ok"] == true);
    CHECK(looks("good").at("balthazar") == hat);
    CHECK(looks("good").at("octopus").is_null());
    CHECK(run_operation(with_cast, "project.validate", {{"project", path_to_utf8(home / "jobs/good")}}).envelope["ok"] == true);

    const Json wrong = create("wrong", {{"balthazar", {{"look", {{"hat", "sombrero"}}}}}});
    CHECK(wrong["errors"][0]["code"] == "E_REF_UNKNOWN");
    CHECK(wrong["errors"][0]["file"] == "settings/cast.json");
    CHECK_FALSE(fs::exists(home / "jobs/wrong"));
    fs::remove_all(home);
}

TEST_CASE("the example look of every character works") {
    for (const Json& character : manifest()["characters"]) {
        Documents documents;
        for (Json& object : documents.project["objects"])
            if (object["id"] == character["id"]) object["look"] = character["wardrobe"]["example"];
        CHECK(documents.problem() == "");
    }
}
