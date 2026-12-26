// Shared by the pages that make videos. Everything they show comes from the video service, through /api/studio.
export const $ = id => document.getElementById(id);

export async function ask(path, body, method = body === undefined ? "GET" : "POST") {
    const raw = body instanceof Blob;
    let response;
    try {
        response = await fetch("/api/studio" + path, { method, ...(body === undefined ? {} : { body: raw ? body : JSON.stringify(body), headers: { "Content-Type": raw ? "application/octet-stream" : "application/json" } }) });
    } catch {
        throw new Error("The dashboard does not answer. Is its window still open?");
    }
    const answer = await response.json().catch(() => ({}));
    if (!response.ok) throw Object.assign(new Error(answer.errors?.map(each => each.message).join(" ") || "The video service could not do that."), { offline: !!answer.offline, status: response.status });
    return answer.data;
}

/** An element with properties and children. Text always goes in as text, never as HTML. */
export function make(tag, properties = {}, ...children) {
    const element = Object.assign(document.createElement(tag), properties);
    element.append(...children.flat().filter(child => child != null));
    return element;
}

/** A button that waits for its action and shows what went wrong at the top of the page. */
export function button(text, action, main) {
    return make("button", {
        type: "button", textContent: text, className: main ? "main" : "",
        onclick: async event => {
            const pressed = event.currentTarget;
            pressed.disabled = true;
            try { await action(); trouble(""); } catch (error) { trouble(error.message); }
            pressed.disabled = false;
        },
    });
}

/** Asks before a video and its files are deleted for good. Returns whether it was deleted. */
export async function remove(job, before) {
    const files = (await ask(`/jobs/${job.id}/files`)).files;
    const dialog = make("dialog", { ariaLabel: "Delete this video?" }, make("h2", { textContent: "Delete this video?" }),
        make("p", { textContent: `"${job.title}" and all its files (${size(files.reduce((sum, each) => sum + each.bytes, 0))}) are removed from this computer. This cannot be undone.` }),
        make("form", { method: "dialog", className: "row" }, make("button", { value: "no", textContent: "Keep it", autofocus: true }), make("button", { value: "yes", className: "danger", textContent: "Delete for good" })));
    document.body.append(dialog);
    dialog.showModal();
    await new Promise(done => dialog.onclose = done);
    dialog.remove();
    if (dialog.returnValue !== "yes") return false;
    await before?.();
    await ask(`/jobs/${job.id}/delete`, {});
    return true;
}

export function say(place, text) {
    place.textContent = text;
    place.hidden = !text;
}
export function trouble(text) {
    say($("trouble"), text);
    if (text) $("trouble").scrollIntoView({ block: "nearest" });
}

/** Changes a part of the page only if there is something new, so that nothing moves under the mouse. */
const seen = new WeakMap();
export function show(place, state, draw) {
    const now = JSON.stringify(state);
    if (seen.get(place) === now) return;
    seen.set(place, now);
    place.replaceChildren(...[draw()].flat().filter(child => child != null));
}

export const file = (job, path, version = "") => `/api/studio/jobs/${job}/files/${path.split("/").map(encodeURIComponent).join("/")}${version ? `?v=${encodeURIComponent(version)}` : ""}`;

// ---- Words ----

export const STATES = {
    queued: ["In the queue", "quiet"], running: ["Being made", "busy"], paused: ["Paused", "quiet"], awaiting_approval: ["Waits for you", "busy"],
    completed: ["Finished", "good"], failed: ["Failed", "bad"], cancelled: ["Cancelled", "quiet"],
};
export const STAGES = {
    topic: "Topic", research: "Facts", script: "Script", script_review: "Script check", segmentation: "Parts", voice: "Voices", visual_planning: "Picture plan", timeline: "Timeline",
    scene_construction: "Scenes", animation: "Overview pictures", audio_mix: "Sound", preview_render: "Preview", preview_qa: "Preview check", final_render: "Final video", final_qa: "Final check", packaging: "Finishing",
};
export const ACTIVITIES = {
    waiting_for_model: "waiting for the language model", model_generating: "the language model is writing", engine_executing: "working", rendering_frames: "drawing", validating: "checking", waiting_for_approval: "waits for you",
};
export const CHECKPOINTS = { script: "script", storyboard: "picture plan", preview: "preview", final: "final video" };

export function duration(ms) {
    const seconds = Math.max(0, Math.round(ms / 1000));
    if (seconds < 60) return `${seconds} s`;
    return seconds < 3600 ? `${Math.floor(seconds / 60)} min ${seconds % 60} s` : `${Math.floor(seconds / 3600)} h ${Math.floor(seconds % 3600 / 60)} min`;
}
export const clock = ms => `${Math.floor(ms / 60000)}:${String(Math.floor(ms / 1000) % 60).padStart(2, "0")}`;
export const size = bytes => bytes >= 1e9 ? `${(bytes / 1e9).toFixed(1)} GB` : bytes >= 1e6 ? `${(bytes / 1e6).toFixed(1)} MB` : `${Math.max(1, Math.round(bytes / 1000))} kB`;

export const state = job => make("span", { className: `state ${STATES[job.state][1]}`, textContent: STATES[job.state][0] });
export const running = job => job.stages.find(stage => stage.status === "running");

/** How far a stage is: a bar only where something can really be counted, otherwise the time it has taken. */
export function progress(stage) {
    const count = stage.progress;
    const words = [ACTIVITIES[stage.activity] ?? "working"];
    if (count) words.push(`${count.done} of ${count.total} ${count.unit}`);
    const ticking = make("span", { className: "ticking" });
    if (stage.started_at) ticking.dataset.since = stage.started_at;
    return [make("span", { className: "quiet" }, words.join(", "), " ", ticking), count ? make("progress", { max: count.total, value: count.done, ariaLabel: STAGES[stage.id] }) : null];
}
function tick() {
    for (const each of document.querySelectorAll(".ticking[data-since]")) {
        const text = `(${duration(Date.now() - Date.parse(each.dataset.since))})`;
        if (each.textContent !== text) each.textContent = text;  // The observer below sees every change, also this one.
    }
}
setInterval(tick, 1000);
new MutationObserver(tick).observe(document.body, { childList: true, subtree: true });

// ---- Whether the service runs ----

let service;  // null until it is known.
/** Tells whether the video service runs, and offers to start it. */
export function online(yes) {
    if (service === yes) return;
    service = yes;
    $("service").hidden = yes;
    document.body.classList.toggle("offline", !yes);
    if (yes) return $("service").replaceChildren();
    $("service").replaceChildren(make("p", {}, make("strong", { textContent: "The video service is not running. " }), "It makes the videos, in a window of its own. If that window is open and still getting things ready, this page goes on by itself when it is done. The first time takes several minutes."),
        button("Start it", async () => {
            const response = await fetch("/api/service/start", { method: "POST" });
            if (!response.ok) throw new Error((await response.json()).message);
            for (let i = 0; i < 40 && !service; i++) await new Promise(done => setTimeout(done, 500));  // The page notices when it answers.
        }, true));
}

/**
 * Keeps a page up to date. `load` gets everything anew: at the start, after events, after a lost connection, and now and
 * then in case an event was missed. `progress` gets the stages that run, and `log` each event.
 */
export function follow({ job, load, progress, log }) {
    let source, wanted, busy = false, again = false;
    async function refresh() {
        if (busy) return void (again = true);
        busy = true;
        try {
            await load();
            online(true);
        } catch (error) {
            if (error.offline) online(false);
            else trouble(error.message);
        }
        busy = false;
        if (again) { again = false; soon(); }
    }
    function soon() {
        clearTimeout(wanted);
        wanted = setTimeout(refresh, 250);
    }
    function listen() {
        source?.close();
        source = new EventSource("/api/studio/events" + (job ? `?job=${job}` : ""));
        source.onopen = soon;
        source.addEventListener("log", event => { log?.(JSON.parse(event.data)); soon(); });
        source.addEventListener("progress", event => progress?.(JSON.parse(event.data)));
        source.onerror = () => {
            if (source.readyState === EventSource.CLOSED) setTimeout(listen, 2000);
            soon();
        };
    }
    refresh();
    listen();
    setInterval(() => { if (!document.hidden) refresh(); }, 5000);
    addEventListener("pagehide", () => source.close());
    addEventListener("pageshow", event => { if (event.persisted) listen(); });
    return refresh;
}

// ---- The language model ----

const MODEL = { ready: ["Ready", "good"], stopped: ["Ready when needed", "good"], starting: ["Loading", "busy"], missing: ["Not set up", "bad"], failed: ["Does not work", "bad"] };

/** Keeps a place showing how the language model is. With `quiet`, only when something is wrong or it is loading. */
export function followModel(place, quiet, changed) {
    async function look() {
        let model = null;
        try { model = await ask("/model"); } catch { }
        place.hidden = !model || quiet && ["ready", "stopped"].includes(model.state);
        if (model) {
            show(place, model, () => {
                const [word, colour] = MODEL[model.state] ?? [model.state, ""];
                const actions = make("div", { className: "row" });
                const act = what => async () => { await ask(`/model/${what}`, {}); await look(); };
                if (quiet && model.state === "missing") actions.append(make("a", { className: "button", href: "/settings", textContent: "Open Settings" }));
                if (model.state === "failed" || !quiet && model.state === "stopped") actions.append(button(quiet || model.state === "failed" ? "Try again" : "Load it now", act("start")));
                if (!quiet && ["ready", "starting"].includes(model.state)) actions.append(button("Unload", act("stop")));
                return [make("p", {}, make("strong", { textContent: `Language model: ${model.name || "none"}. ` }), make("span", { className: colour, textContent: `${word}. ` }), model.message), actions];
            });
            changed?.(model);
        }
        return model;
    }
    async function again() {
        const model = document.hidden ? null : await look();
        setTimeout(again, model?.state === "starting" ? 1500 : 5000);
    }
    again();
    return look;
}
