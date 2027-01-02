import { $, ask, button, CHECKPOINTS, clock, duration, file, follow, make, progress, remove, show, size, STAGES, state } from "./studio.js";

const id = location.pathname.split("/").at(-1);
let job, files = [], script, story, plan, times = {};

// ---- The files of the job, read again only when they changed ----

const read = {};
async function json(path) {
    const stamp = job.stages.filter(stage => stage.outputs.includes(path)).map(stage => stage.completed_at + stage.input_hash).join();
    if (!files.some(each => each.path === path)) return null;
    if (read[path]?.stamp !== stamp) {
        const answer = await fetch(file(id, path, stamp));
        read[path] = { stamp, value: answer.ok ? await answer.json().catch(() => null) : null };
    }
    return read[path].value;
}

async function load() {
    job = await ask(`/jobs/${id}`);
    files = (await ask(`/jobs/${id}/files`)).files;
    let resolved, board;
    [script, story, board, resolved] = await Promise.all(["script/script.json", "script/story_chunks.json", "storyboard/storyboard.json", "timeline/resolved.json"].map(json));
    // After a change to the script, older plans speak of lines that are gone.
    const lines = new Set(script?.lines.map(line => line.id));
    const fits = each => each && each.script_revision === script?.revision && each.chunks.every(chunk => chunk.line_ids.every(line => lines.has(line)));
    if (!fits(story)) story = null;
    plan = fits(board) ? board : null;
    times = Object.fromEntries(resolved?.audio.dialogue.map(line => [line.id, line.start_ms]) ?? []);
    draw();
}

// ---- Drawing ----

const act = (what, body = {}) => async () => { await ask(`/jobs/${id}/${what}`, body); await refresh(); };
const idle = () => !["running", "queued"].includes(job.state);

function draw() {
    document.title = `${job.title} - Animation Engine`;
    $("title").textContent = job.title;
    show($("about"), [job.state, job.brief], () => [state(job), make("span", { className: "quiet", textContent: ` ${job.brief.format === "vertical" ? "Vertical" : "Wide"}${job.brief.kind && job.brief.kind !== "roast" ? `, ${{ howto: "instructions", own: "your own kind", product: "product clip", history: "true story" }[job.brief.kind] ?? job.brief.kind}` : ""}${job.brief.audience ? `, for ${job.brief.audience}` : ""}${job.brief.details?.length ? `. Wishes: ${job.brief.details.join("; ")}` : ""}${job.brief.form ? `. ${job.brief.form}` : ""}` })]);
    show($("actions"), [job.state, files.some(each => each.path === "project.json")], () => {
        const out = [];
        if (["running", "queued"].includes(job.state)) out.push(button("Pause", act("pause")));
        if (["paused", "cancelled"].includes(job.state)) out.push(button("Go on", act("resume"), true));
        if (job.state === "failed") out.push(button("Try again", act("stages/" + job.stages.find(stage => stage.status === "failed").id + "/retry"), true));
        if (!["completed", "cancelled"].includes(job.state)) out.push(button("Cancel", act("cancel")));
        if (job.state === "completed") out.push(make("a", { className: "button main", href: `/publish?job=${id}`, textContent: "Publish" }));
        out.push(button("Open folder", async () => { await ask(`/jobs/${id}/open`, {}); }));
        if (job.state !== "running") out.push(button("Delete", async () => {
            // Windows does not delete a file that a player still holds.
            const close = () => { for (const player of [$("player"), $("second")]) player.removeAttribute("src"), player.load(); };
            if (await remove(job, close)) location.href = "/videos";
        }));
        return out;
    });
    drawQuestion();
    drawStages();
    drawPlayers();
    drawScript();
    $("sheet").hidden = !files.some(each => each.path === "previews/contact_sheet.png");
    if (!$("sheet").hidden) {
        const source = file(id, "previews/contact_sheet.png", job.stages.find(stage => stage.id === "animation").completed_at ?? "");
        if ($("sheet-picture").getAttribute("src") !== source) $("sheet-picture").src = source;
    }
    $("files-section").hidden = !files.length;
    $("files-count").textContent = `${files.length} files, ${size(files.reduce((sum, each) => sum + each.bytes, 0))}`;
    show($("files"), files, () => files.map(each => make("li", {}, make("a", { href: file(id, each.path), target: "_blank", rel: "noopener", textContent: each.path }), make("span", { className: "quiet", textContent: size(each.bytes) }))));
}

function drawStages() {
    const free = idle();
    show($("stages"), [job.stages, free, job.waits_for], () => job.stages.map(stage => {
        const waits = stage.activity === "waiting_for_approval";
        const look = stage.status === "running" ? "busy" : waits ? "busy" : { completed: "good", failed: "bad" }[stage.status] ?? "quiet";
        const mark = { completed: "✓", failed: "✗", running: "●" }[stage.status] ?? "○";
        const out = make("li", { className: look }, make("span", { className: "mark", textContent: waits ? "?" : mark, ariaHidden: "true" }), make("strong", { textContent: STAGES[stage.id] }), make("span", { className: "hidden", textContent: waits ? " waits for you" : ` ${stage.status}` }));
        out.dataset.stage = stage.id;
        if (stage.status === "running") out.append(make("div", { className: "progress" }, ...progress(stage).filter(Boolean)));
        else if (waits) out.append(make("span", { className: "quiet", textContent: "waits for you" }));
        else if (stage.status === "completed" && stage.started_at && stage.completed_at) out.append(make("span", { className: "quiet", textContent: duration(Date.parse(stage.completed_at) - Date.parse(stage.started_at)) }));
        if (stage.attempt > 1) out.append(make("span", { className: "quiet", textContent: `attempt ${stage.attempt} of ${stage.max_attempts}` }));
        if (free && stage.status === "completed") out.append(button("Do again", act(`stages/${stage.id}/retry`)));
        for (const error of stage.errors ?? []) out.append(make("p", { className: stage.status === "failed" ? "bad" : "quiet", textContent: error.message }));
        return out;
    }));
}

const QUESTIONS = {
    script: "Read the script below. Nothing is spoken or drawn before you agree.",
    storyboard: "Below, each part says what it will show. The pictures are drawn after you agree.",
    preview: "Watch the preview below. It is smaller than the final video, but nothing else is different.",
    final: "Watch the final video below. It is packed up when you agree.",
};
function drawQuestion() {
    const point = job.state === "awaiting_approval" ? job.waits_for : null;
    $("question").hidden = !point;
    if (!point) return;
    $("question-title").textContent = `Is the ${CHECKPOINTS[point]} right?`;
    $("question-text").textContent = QUESTIONS[point];
    $("where").hidden = point === "script" || !story;
    show($("part"), story?.chunks.length, () => [make("option", { value: "", textContent: "In all of them" }), ...(story?.chunks ?? []).map((chunk, i) => make("option", { value: chunk.id, textContent: `Part ${i + 1}` }))]);
    show($("answers"), point, () => [
        button("Yes, go on", act(`approvals/${point}`), true),
        button("No, do it again", async () => {
            const comment = $("comment").value.trim();
            if (!comment) {
                $("comment").focus();
                throw new Error("Say what should be different, so that it does not come out the same.");
            }
            await ask(`/jobs/${id}/approvals/${point}/reject`, { comment, chunk: point === "script" ? null : $("part").value || null });
            $("comment").value = "";
            await refresh();
        }),
    ]);
}

function drawScript() {
    $("script").hidden = !script;
    if (!script) return;
    const free = idle() && job.state !== "awaiting_approval";
    show($("parts"), [script, story, plan, times, free], () => {
        const lines = Object.fromEntries(script.lines.map(line => [line.id, line]));
        const speech = ids => ids.map(line => make("p", { className: "line" }, make("strong", { className: lines[line].speaker, textContent: lines[line].speaker === "octopus" ? "Octavius" : "Balthazar" }), make("span", { textContent: lines[line].text })));
        if (!story) return [make("div", { className: "panel part" }, make("h3", { textContent: script.title }), ...speech(Object.keys(lines)))];
        return story.chunks.map((chunk, i) => {
            const start = times[chunk.line_ids[0]];
            const shown = plan?.chunks.find(each => each.id === chunk.id)?.visuals.map(visual => visual.component) ?? chunk.required_components;
            const heading = make("div", { className: "row" }, make("h3", { textContent: `Part ${i + 1}` }));
            if (start !== undefined && versions().length) heading.append(button(`▶ ${clock(start)}`, async () => { $("player").currentTime = start / 1000; $("player").scrollIntoView({ block: "center" }); await $("player").play(); }));
            const out = make("article", { className: "panel part" }, heading, ...speech(chunk.line_ids), make("p", { className: "quiet", textContent: `Shows: ${chunk.visual_concept} (${[...new Set(shown)].join(", ") || "only the characters"})` }));
            if (free && plan) {
                const wish = make("input", { ariaLabel: `What should be different in part ${i + 1}?`, placeholder: "What should be different?" });
                out.append(make("details", {}, make("summary", { textContent: "Make a new picture" }), make("div", { className: "row" }, wish, button("Make it", async () => {
                    await ask(`/jobs/${id}/chunks/${chunk.id}/regenerate`, { comment: wish.value.trim() || null });
                    await refresh();
                }))));
            }
            return out;
        });
    });
}

// ---- Watching, also two versions side by side ----

const versions = () => files.map(each => each.path).filter(path => path === "final/video.mp4" || /^previews\/preview_\d+\.mp4$/.test(path)).sort((a, b) => a.startsWith("final") ? -1 : b.startsWith("final") ? 1 : b.localeCompare(a));
const named = path => path === "final/video.mp4" ? "Final video" : `Preview ${Number(path.match(/\d+/)[0])}`;

function drawPlayers() {
    const all = versions();
    $("watch").hidden = !all.length;
    if (!all.length) return;
    const finished = job.stages.find(stage => stage.id === "final_render").completed_at ?? "";
    $("download").hidden = !all.includes("final/video.mp4") || !idle() || job.stages.find(stage => stage.id === "final_render").status !== "completed";
    show($("get"), id, () => button("Download", download));
    const stamp = path => path.startsWith("final") ? finished : "";
    show($("version"), all, () => {
        const newest = !all.includes($("version").value) || $("version").value === $("version").dataset.newest;
        const now = newest ? all[0] : $("version").value;
        $("version").dataset.newest = all[0];
        queueMicrotask(() => { $("version").value = now; pick(); });
        return all.map(path => make("option", { value: path, textContent: named(path) }));
    });
    show($("other"), all, () => {
        const now = $("other").value;
        queueMicrotask(() => { $("other").value = all.includes(now) ? now : ""; pick(); });
        return [make("option", { value: "", textContent: "nothing" }), ...all.map(path => make("option", { value: path, textContent: named(path) }))];
    });
    function pick() {
        for (const [player, path] of [[$("player"), $("version").value], [$("second"), $("other").value]]) {
            const source = path && file(id, path, stamp(path));
            if ((player.getAttribute("src") ?? "") === source) continue;
            const at = $("player").currentTime;
            if (source) player.src = source;
            else player.removeAttribute("src"), player.load();
            player.currentTime = at;
        }
        $("second").hidden = !$("other").value;
        $("players").classList.toggle("two", !!$("other").value);
    }
    $("version").onchange = $("other").onchange = pick;
}
/** Saves the final video, without what is not ticked. Leaving something out takes a few seconds, because the sound is mixed again. */
async function download() {
    const sounds = $("with-sounds").checked, music = $("with-music").checked;
    const without = [sounds ? "" : "sound effects", music ? "" : "music"].filter(Boolean).join(" or ");
    $("making").textContent = without ? "Mixing the sound..." : "";
    try {
        const { path } = await ask(`/jobs/${id}/download`, { sounds, music });
        const name = (job.title + (without ? ` (without ${without})` : "")).replace(/[\\/:*?"<>|]/g, "").trim();
        const link = make("a", { href: file(id, path, Date.now()), download: `${name}.mp4` });
        document.body.append(link);
        link.click();
        link.remove();
    } finally {
        $("making").textContent = "";
    }
}
// The second one does what the first one does.
const second = () => $("second").hidden ? null : $("second");
$("player").onplay = () => second()?.play().catch(() => { });
$("player").onpause = () => second()?.pause();
$("player").onratechange = () => { if (second()) second().playbackRate = $("player").playbackRate; };
$("player").onseeking = () => { if (second()) second().currentTime = $("player").currentTime; };
$("player").ontimeupdate = () => { if (second() && Math.abs(second().currentTime - $("player").currentTime) > 0.15) second().currentTime = $("player").currentTime; };

// ---- What happened ----

let last = 0;
function note(event) {
    if (event.number <= last || event.component === "model") return;  // The model's own words stay in the log file.
    last = event.number;
    const list = $("log"), atEnd = list.scrollTop + list.clientHeight > list.scrollHeight - 30;
    list.append(make("li", { className: { warning: "warning", error: "bad" }[event.severity] ?? "" }, make("time", { className: "quiet", dateTime: event.time, textContent: new Date(event.time).toLocaleTimeString() }), make("span", { textContent: event.stage && event.message.startsWith(event.stage) ? STAGES[event.stage] + event.message.slice(event.stage.length) : event.message })));
    while (list.children.length > 500) list.firstChild.remove();
    if (atEnd) list.scrollTop = list.scrollHeight;
}
$("serious").onchange = () => $("log").classList.toggle("serious", $("serious").checked);

let caught = false;
const early = [];
const refresh = follow({
    job: id,
    load: async () => {
        await load();
        const missed = (await ask(`/logs?job=${id}&limit=500${last ? `&after=${last}` : ""}`)).events;
        missed.forEach(note);
        caught = true;
        early.splice(0).forEach(note);
    },
    log: event => caught ? note(event) : early.push(event),
    progress: stages => {
        for (const stage of stages) {
            const own = job?.stages.find(each => each.id === stage.stage);
            if (own) Object.assign(own, { status: stage.status, activity: stage.activity, progress: stage.total ? { done: stage.done, total: stage.total, unit: stage.unit } : undefined });
        }
        if (job) drawStages();
    },
});
