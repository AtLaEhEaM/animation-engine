#include "rpc/serve.h"

#include <chrono>
#include <condition_variable>
#include <istream>
#include <mutex>
#include <ostream>
#include <thread>

#include "export/render_job.h"

namespace ae {
namespace {

enum RpcError : int { parse_error = -32700, invalid_request = -32600, method_not_found = -32601, invalid_params = -32602 };

class Server {
public:
    Server(Session session, std::ostream& out) : session_(std::move(session)), out_(out) {
        std::function<void(const Json&)> log = session_.log;
        session_.log = [this, log](const Json& line) {
            if (line.value("event", "") != "render.progress") return log ? log(line) : void();
            Json params = line;
            params.erase("event");
            params.erase("level");
            send({{"jsonrpc", "2.0"}, {"method", "render.progress"}, {"params", std::move(params)}});
        };
    }

    ~Server() {
        if (!thread_.joinable()) return;
        // Whoever started the render is gone. Finished chunks are kept. A render that is just ending has nothing to cancel.
        cancel_render(render_folder_, render_id_);
        thread_.join();
    }

    void take(const std::string& line) {
        const Json message = Json::parse(line, nullptr, false);
        if (message.is_discarded()) return send(error(nullptr, parse_error, "This line is not valid JSON. Send one message per line."));
        if (!message.is_array()) {
            if (const Json answer = answer_to(message); !answer.is_null()) send(answer);
            answered();
            return;
        }
        if (message.empty()) return send(error(nullptr, invalid_request, "An empty batch asks for nothing."));
        Json answers = Json::array();
        for (const Json& each : message)
            if (Json answer = answer_to(each); !answer.is_null()) answers.push_back(std::move(answer));
        if (!answers.empty()) send(answers);
        answered();
    }

private:
    static Json error(const Json& id, int code, const std::string& message, Json data = nullptr) {
        Json out = {{"jsonrpc", "2.0"}, {"id", id}, {"error", {{"code", code}, {"message", message}}}};
        if (!data.is_null()) out["error"]["data"] = std::move(data);
        return out;
    }

    void send(const Json& message) {
        const std::string text = message.dump(-1, ' ', false, Json::error_handler_t::replace) + "\n";
        const std::scoped_lock lock(out_mutex_);
        out_ << text << std::flush;
    }

    // Null for a notification, which gets no answer.
    Json answer_to(const Json& message) {
        const bool has_id = message.is_object() && message.contains("id");
        const Json id = has_id ? message["id"] : Json();
        const bool id_ok = !has_id || id.is_string() || id.is_number() || id.is_null();
        if (!message.is_object() || message.value("jsonrpc", Json()) != "2.0" || !message.contains("method") || !message["method"].is_string() || !id_ok)
            return error(id_ok ? id : Json(), invalid_request, "A request needs \"jsonrpc\": \"2.0\", a \"method\" and, for an answer, an \"id\".");
        const auto name = message["method"].get<std::string>();
        const Operation* operation = find_operation(name);
        if (!operation) {
            std::vector<std::string> known;
            for (const Operation& each : operations()) known.push_back(each.name);
            const std::string close = closest_match(name, known);
            return has_id ? error(id, method_not_found, "There is no operation called \"" + name + "\"." + (close.empty() ? "" : " Use \"" + close + "\"."), {{"allowed_values", known}}) : Json();
        }
        const Json params = message.value("params", Json::object());
        if (!params.is_object()) return has_id ? error(id, invalid_params, "\"params\" must be an object with names.") : Json();
        Json envelope = operation->renders_video ? start_render(*operation, params) : run_operation(session_, name, params).envelope;
        return has_id ? Json{{"jsonrpc", "2.0"}, {"id", id}, {"result", std::move(envelope)}} : Json();
    }

    // Lets a render say that it has finished, now that its ID has been sent.
    void answered() {
        const std::scoped_lock lock(mutex_);
        answered_ = true;
        changed_.notify_all();
    }

    // Starts a render in the background and waits until it has an ID, or has failed before that.
    Json start_render(const Operation& operation, const Json& params) {
        std::unique_lock lock(mutex_);
        if (thread_.joinable() && !ended_) {
            return run_custom(session_, operation.name, [&](Outcome& outcome) {
                outcome.exit_code = Exit::render_failed;
                outcome.diagnostics.add("E_BUSY", "The render " + render_id_ + " is still running. Wait for it, or stop it with render.cancel.");
            }).envelope;
        }
        if (thread_.joinable()) {
            lock.unlock();
            thread_.join();
            lock.lock();
        }
        // The card must be opened and closed on this thread. After a failure it is opened anew.
        if (gpu_failed_) gpu_.reset();
        if (!gpu_) gpu_ = keep_graphics_open(session_);
        ended_ = started_ = answered_ = gpu_failed_ = false;
        early_ = nullptr;
        thread_ = std::thread([this, name = operation.name, params] {
            const GraphicsThread uses_graphics;
            render(name, params);
        });
        changed_.wait(lock, [&] { return started_ || ended_; });
        if (!started_) return early_;
        render_folder_ = path_from_utf8(params["project"].get<std::string>());
        return run_custom(session_, operation.name, [&](Outcome& outcome) {
            outcome.render_id = render_id_;
            outcome.project_id = project_id_;
            outcome.data = {{"started", true}};
        }).envelope;
    }

    void render(const std::string& name, const Json& params) {
        Session session = session_;
        session.render_started = [this](const std::string& render_id, const std::string& project_id) {
            const std::scoped_lock lock(mutex_);
            render_id_ = render_id;
            project_id_ = project_id;
            started_ = true;
            changed_.notify_all();
        };
        Json envelope = run_operation(session, name, params).envelope;
        std::unique_lock lock(mutex_);
        gpu_failed_ = envelope.contains("errors") && envelope["errors"][0]["code"] == "E_GPU";
        if (started_) {
            changed_.wait(lock, [&] { return answered_; });
            envelope["render_id"] = render_id_;
            envelope["project_id"] = project_id_;
            // Sent before the next render may start, so that their messages do not mix.
            send({{"jsonrpc", "2.0"}, {"method", "render.finished"}, {"params", std::move(envelope)}});
        } else {
            early_ = std::move(envelope);
        }
        ended_ = true;
        changed_.notify_all();
    }

    Session session_;
    std::ostream& out_;
    std::mutex out_mutex_;
    std::shared_ptr<GpuDevice> gpu_;

    // One render at a time. The mutex guards what its thread shares with this one.
    std::thread thread_;
    fs::path render_folder_;
    std::mutex mutex_;
    std::condition_variable changed_;
    std::string render_id_;
    std::string project_id_;
    bool started_ = false;
    bool answered_ = false;
    bool ended_ = false;
    bool gpu_failed_ = false;
    Json early_;  // The envelope of a render that failed before it had an ID.
};

}  // namespace

int serve(Session session, std::istream& in, std::ostream& out) {
    Server server(std::move(session), out);
    for (std::string line; std::getline(in, line);)
        if (line.find_first_not_of(" \t\r") != std::string::npos) server.take(line);
    return Exit::ok;
}

}  // namespace ae
