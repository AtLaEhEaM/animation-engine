import { $, ask, button, file, follow, followModel, make, progress, remove, running, show, size, STAGES, state } from "./studio.js";

const GROUPS = [["Waiting for you", ["awaiting_approval"]], ["In the works", ["running", "queued"]], ["Stopped", ["failed", "paused", "cancelled"]], ["Finished", ["completed"]]];

function row(job) {
    const act = what => async () => { await ask(`/jobs/${job.id}/${what}`, {}); await refresh(); };
    const now = running(job);
    const failed = job.stages.find(stage => stage.status === "failed");
    const picture = job.state === "completed" ? make("img", { src: file(job.id, "final/thumbnail.png", job.updated_at), alt: "", loading: "lazy" }) : make("span", { textContent: `${job.stages.filter(stage => stage.status === "completed").length} / ${job.stages.length}`, title: "Finished steps" });
    const what = make("div", { className: "what" }, make("a", { href: `/videos/${job.id}`, textContent: job.title }), make("p", {}, state(job), " ",
        job.state === "completed" ? make("span", { className: "quiet", textContent: new Date(job.updated_at).toLocaleString() }) : failed ? make("span", { className: "quiet", textContent: failed.errors?.[0]?.message ?? `at: ${STAGES[failed.id]}` }) : now ? make("span", { textContent: STAGES[now.id] }) : null));
    if (now) what.append(make("div", { className: "progress" }, ...progress(now).filter(Boolean)));
    const actions = make("div", { className: "row" });
    if (job.state === "awaiting_approval") actions.append(make("a", { className: "button main", href: `/videos/${job.id}`, textContent: "Look at it" }));
    if (["running", "queued"].includes(job.state)) actions.append(button("Pause", act("pause")));
    if (job.state === "paused") actions.append(button("Go on", act("resume"), true));
    if (job.state === "failed") actions.append(button("Try again", act("resume"), true));
    if (job.state === "completed") actions.append(make("a", { className: "button", href: `/publish?job=${job.id}`, textContent: "Publish" }));
    if (job.state !== "running") actions.append(button("Delete", async () => { if (await remove(job)) await refresh(); }));
    return make("article", { className: "panel job" }, make("div", { className: "thumbnail" }, picture), what, actions);
}

let jobs = [];
function draw() {
    show($("jobs"), jobs, () => jobs.length
        ? GROUPS.map(([title, states]) => {
            const mine = jobs.filter(job => states.includes(job.state));
            // What is made next comes first.
            if (title === "In the works") mine.sort((a, b) => (b.state === "running") - (a.state === "running") || b.priority - a.priority || a.created_at.localeCompare(b.created_at));
            return mine.length ? make("section", {}, make("h2", { textContent: title }), make("div", { className: "list" }, mine.map(row))) : null;
        })
        : make("div", { className: "panel empty" }, make("p", { textContent: "No videos yet. Give it a topic, and it writes, speaks and draws a video of 40 to 75 seconds." }), make("a", { className: "button main", href: "/new", textContent: "Make the first one" })));
}

const share = part => `${size(part.used)} of ${size(part.total)}`;
async function machine() {
    if (document.hidden) return;
    try {
        const now = await ask("/system");
        const facts = [["Processor", `${Math.round(now.cpu_percent)}%`], ["Memory", share(now.memory)], ["Graphics card", now.gpu ? `${now.gpu.percent}%, ${share(now.gpu.memory)}` : "no NVIDIA card found"], ["Free disk space", size(now.disk.free)],
            ["Language model", now.model.name + (now.model.requests.length ? ", busy" : ", idle")]];
        $("computer").hidden = false;
        show($("machine"), facts, () => facts.map(([name, value]) => make("div", {}, make("dt", { textContent: name }), make("dd", { textContent: value }))));
    } catch { $("computer").hidden = true; }
}

const refresh = follow({
    load: async () => { jobs = (await ask("/jobs")).jobs; draw(); },
    progress: stages => {
        for (const stage of stages) {
            const own = jobs.find(job => job.id === stage.job)?.stages.find(each => each.id === stage.stage);
            if (own) Object.assign(own, { status: stage.status, activity: stage.activity, progress: stage.total ? { done: stage.done, total: stage.total, unit: stage.unit } : undefined });
        }
        draw();
    },
});
machine();
setInterval(machine, 5000);
followModel($("model"), true);
