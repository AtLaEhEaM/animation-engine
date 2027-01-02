import { $, ask, button, clock, make, online, show, size, trouble } from "./studio.js";

const TYPES = { sprite: ["Prop", "prop"], sprite_sheet: ["Animated effect", "effect"], background: ["Background", "environment"], audio_sfx: ["Sound effect", "sfx"], audio_music: ["Music", "music"] };
const NAMES = Object.fromEntries(Object.entries(TYPES).map(([type, [name]]) => [type, name]));
let library = [];

const view = (source, asset) => make("div", { className: "see" }, asset.kind === "sound" || asset.type?.startsWith("audio") ? make("audio", { controls: true, preload: "none", src: source }) : asset.problems?.length && !asset.kind ? make("span", { textContent: "No picture" }) : make("img", { src: source, alt: "", loading: "lazy" }));
const facts = each => [each.width ? `${each.width} × ${each.height}` : null, each.duration_ms ? each.duration_ms < 10000 ? `${(each.duration_ms / 1000).toFixed(1)} s` : clock(each.duration_ms) : null, size(each.bytes)].filter(Boolean).join(", ");

function field(label, control) {
    const id = `f${crypto.randomUUID()}`;
    control.id = id;
    return make("div", {}, make("label", { htmlFor: id, textContent: label }), control);
}

let beside;
/** Both characters as the engine draws them, to compare a new picture's style with. */
function characters() {
    beside ??= Promise.all(["balthazar", "octopus"].map(async id => {
        const { characters } = await (await fetch("/api/characters")).json();
        const answer = await fetch(`/api/characters/${id}/preview`, { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify({ look: characters.find(each => each.id === id).look }) });
        return answer.ok ? URL.createObjectURL(await answer.blob()) : null;
    })).catch(() => []);
    const place = make("div", { className: "beside" });
    beside.then(pictures => place.append(...pictures.filter(Boolean).map(source => make("img", { src: source, alt: "One of the characters, to compare" }))));
    return place;
}

function review(entry) {
    const source = `/api/studio/assets/inbox/${entry.id}/file`;
    const act = (what, body) => async () => { await ask(`/assets/inbox/${entry.id}/${what}`, body()); await load(); };
    const look = make("div", {}, view(source, entry), entry.kind === "picture" ? characters() : null);
    const about = make("div", { className: "fields" }, make("h3", { textContent: entry.name }), make("p", { className: "quiet", textContent: facts(entry) + (entry.source?.model ? `, made by ${entry.source.model}` : "") }));
    for (const text of entry.problems) about.append(make("p", { className: "bad", textContent: text }));
    for (const text of entry.warnings) about.append(make("p", { className: "warning", textContent: text }));
    if (entry.problems.length) about.append(make("div", { className: "row" }, button("Put it away", act("reject", () => ({})))));
    else {
        const type = make("select", {}, ...Object.keys(TYPES).filter(each => each.startsWith("audio") === (entry.kind === "sound")).map(each => make("option", { value: each, textContent: NAMES[each] })));
        type.value = entry.suggestion.type;
        const name = make("input", { value: entry.suggestion.asset_id, spellcheck: false });
        const scale = make("input", { type: "number", min: "0.05", max: "10", step: "0.05", value: entry.suggestion.scale });
        const license = make("input", { placeholder: "My own, or for example CC0 from a site" });
        const numbers = Object.fromEntries([["columns", 4], ["rows", 1], ["count", 4], ["fps", 8]].map(([key, value]) => [key, make("input", { type: "number", min: "1", value })]));
        const frames = make("div", { className: "columns" }, field("Columns", numbers.columns), field("Rows", numbers.rows), field("Pictures", numbers.count), field("Pictures per second", numbers.fps));
        const version = make("p", { className: "quiet" });
        const changed = () => {
            frames.hidden = type.value !== "sprite_sheet";
            const before = library.filter(each => each.id === name.value).length;
            version.textContent = before ? `This becomes version ${before + 1}. Videos that use an older version keep it.` : "";
        };
        type.onchange = () => { name.value = `${TYPES[type.value][1]}.${name.value.split(".").slice(1).join(".") || "new"}`; changed(); };
        name.oninput = changed;
        changed();
        about.append(field("What is it?", type), field("Name in projects", name), version);
        if (entry.kind === "picture") about.append(field("Size in the video (0.5 is half its pixels)", scale), frames);
        about.append(field("Where it comes from, and its licence (optional)", license), make("div", { className: "row" },
            button("Approve", act("approve", () => ({ asset_id: name.value.trim(), type: type.value, scale: Number(scale.value), license: license.value.trim() || null, frames: type.value === "sprite_sheet" ? Object.fromEntries(Object.entries(numbers).map(([key, input]) => [key, Number(input.value)])) : null })), true),
            button("Reject", act("reject", () => ({})))));
    }
    return make("article", { className: "panel review" }, look, about);
}

// ---- What the model draws ----

const drawn = each => `/api/studio/assets/drawings/${each.id}/picture?v=${each.tries}`;
const act = (each, what, body = {}) => async () => { await ask(`/assets/drawings/${each.id}/${what}`, body); await load(); };
const origin = each => each.video ? `For the video "${each.video}"` : "";
const card = (source, name, about, ...more) => make("article", { className: "panel asset" }, view(source, {}), make("strong", { textContent: name }), about ? make("span", { className: "quiet", textContent: about }) : null, ...more);

function reviewDrawing(each) {
    const name = make("input", { value: each.name, maxLength: 40 });
    const called = make("input", { value: each.called.join(", "), placeholder: "For example: engine block, motor block" });
    const wish = make("input", { placeholder: "For example: the handle is missing" });
    return make("article", { className: "panel review" }, make("div", {}, view(drawn(each), {})), make("div", { className: "fields" },
        make("h3", { textContent: each.name }), make("p", { className: "quiet", textContent: ["Drawn by the model", origin(each)].filter(Boolean).join(". ") + "." }), each.verdict ? make("p", { className: "warning", textContent: each.verdict }) : null,
        field("Name", name), field("Other words for exactly this thing, with commas (optional)", called),
        make("div", { className: "row" }, button("Approve", () => act(each, "approve", { name: name.value, called: called.value.split(",").map(word => word.trim()).filter(Boolean) })(), true), button("Reject", act(each, "reject"))),
        field("What should be different? (optional)", wish), make("div", { className: "row" }, button("Draw it again", () => act(each, "again", { comment: wish.value.trim() || null })()))));
}

for (const [id, key] of [["draw-missing", "draw_missing"], ["auto-review", "auto_review"]]) $(id).onchange = async event => {
    const box = event.target;
    box.disabled = true;
    try { await ask("/config", { asset_library: { [key]: box.checked } }, "PATCH"); trouble(""); } catch (error) { box.checked = !box.checked; trouble(error.message); }
    box.disabled = false;
};

// ---- The tabs ----

const TABS = ["images", "sounds", "filters"];
let tab = TABS.find(name => location.hash === `#${name}`) ?? "images", last, active;
function choose(name, focus) {
    tab = name;
    history.replaceState(null, "", `#${name}`);
    if (focus) $(`tab-${name}`).focus();
    draw();
}
for (const [place, name] of TABS.entries()) {
    $(`tab-${name}`).onclick = () => choose(name);
    $(`tab-${name}`).onkeydown = event => { const step = { ArrowLeft: -1, ArrowRight: 1 }[event.key]; if (step) choose(TABS.at((place + step) % TABS.length), true); };
}
$("filter").oninput = () => draw();

const group = (title, cards) => cards.length ? [make("h3", { textContent: `${title} (${cards.length})` }), make("div", { className: "gallery" }, ...cards)] : [];

function draw() {
    for (const name of TABS) {
        $(`tab-${name}`).ariaSelected = String(name === tab);
        $(`tab-${name}`).tabIndex = name === tab ? 0 : -1;
    }
    $("filters").hidden = tab !== "filters";
    $("shown").hidden = $("add").hidden = tab === "filters";
    if (tab === "filters") return drawFilters();
    $("shown").setAttribute("aria-labelledby", `tab-${tab}`);
    if (!last) return;
    const { inbox, model } = last, images = tab === "images";
    const isSound = each => each.kind === "sound" || !each.kind && /\.(wav|ogg)$/i.test(each.name);
    const having = state => model.drawings.filter(each => each.state === state);
    const files = { images: inbox.files.filter(each => !isSound(each)), sounds: inbox.files.filter(isSound) };
    const waiting = having("waiting").filter(each => each.verdict || !model.settings.auto_review);  // The others are the model's to look at first.
    for (const [name, count] of [["images", files.images.length + waiting.length], ["sounds", files.sounds.length]]) {
        const badge = $(`tab-${name}`).querySelector(".count");
        badge.textContent = count;
        badge.hidden = !count;
        badge.title = `${count} waiting for your review`;
    }
    $("model-does").hidden = !images;
    for (const [id, key] of [["draw-missing", "draw_missing"], ["auto-review", "auto_review"]]) if (!$(id).disabled) $(id).checked = model.settings[key];
    const wanted = having("wanted"), looking = having("waiting").filter(each => !waiting.includes(each)), failed = having("failed");
    show($("to-do"), [wanted, looking, failed], () => [
        wanted.length ? make("p", { textContent: `To be drawn: ${wanted.map(each => each.name).join(", ")}.` }) : null,
        looking.length ? make("p", { textContent: `The model will check: ${looking.map(each => each.name).join(", ")}.` }) : null,
        ...failed.map(each => make("div", { className: "row" }, make("span", { textContent: `No good drawing of "${each.name}" came out.` }), make("div", { className: "row" }, button("Try again", act(each, "again")), button("Never mind", act(each, "reject")))))]);

    show($("inbox"), [tab, files[tab], images && waiting], () => {
        const entries = [...(images ? waiting.map(reviewDrawing) : []), ...files[tab].map(review)];
        return entries.length ? entries : make("p", { className: "quiet", textContent: "Nothing waits." });
    });

    const wish = $("filter").value.trim().toLowerCase(), fits = (...words) => words.join(" ").toLowerCase().replaceAll("_", " ").includes(wish.replaceAll("_", " "));
    const newest = Object.values(Object.fromEntries(library.map(each => [each.id, each]))).filter(each => fits(each.id));
    const approved = having("approved").filter(each => fits(each.name, ...each.called));
    const ready = model.ready.filter(each => fits(each.name, ...each.called));
    const sounds = type => newest.filter(each => each.type === type).map(asset);
    show($("library"), [tab, wish, newest, approved], () => {
        const groups = images ? [
            ...group("Drawn by the model", approved.map(each => card(drawn(each), each.name, [each.called.length ? `Also: ${each.called.join(", ")}` : "", origin(each), each.decided_by === "model" ? "Approved by the model" : "Approved by you"].filter(Boolean).join(". ") + ".", button("Remove", act(each, "reject"))))),
            ...group("Pictures", newest.filter(each => !each.type.startsWith("audio") && each.path.endsWith(".png")).map(asset)),
            ...group("Ready drawings", ready.map(each => card(`/api/studio/assets/drawings/ready/${each.name}/picture`, each.name.replaceAll("_", " "), each.called.length ? `Also: ${each.called.join(", ")}` : ""))),
        ] : [...group("Sound effects", sounds("audio_sfx")), ...group("Music", sounds("audio_music"))];
        return groups.length ? groups : make("p", { className: "quiet", textContent: "Nothing has this name." });
    });
    const removed = having("rejected");
    $("removed").hidden = !images || !removed.length;
    show($("removed-list"), removed, () => removed.map(each => make("article", { className: "panel asset" }, each.drawn ? view(drawn(each), {}) : null, make("strong", { textContent: each.name }),
        make("div", { className: "row" }, each.drawn ? button("Put it back", act(each, "approve", { name: each.name, called: each.called })) : null, button("Draw it again", act(each, "again"))))));
}

const FILTERS = { hand_drawn: "Hand-drawn", dots: "Splats" };
function drawFilters() {
    if (!active) return;
    for (const name of Object.keys(FILTERS)) {
        const box = $(`filter-${name}`);
        if (box.dataset.saving) continue;
        box.disabled = false;
        box.checked = active.includes(name);
    }
    const on = Object.keys(FILTERS).filter(name => active.includes(name));
    $("filter-says").textContent = on.length ? `New videos look like this, with ${on.map(name => FILTERS[name]).join(" and ")}:` : "No filter is on, so new videos look like this:";
    const source = `/img/filters/${on.join("_") || "none"}.jpg`, sample = $("filter-sample");
    if (sample.getAttribute("src") !== source) sample.src = source;
    sample.alt = on.length ? `A scene with ${on.map(name => FILTERS[name]).join(" and ")}` : "A scene without a filter";
    sample.hidden = false;
}
for (const name of Object.keys(FILTERS)) $(`filter-${name}`).onchange = async event => {
    const box = event.target;
    box.dataset.saving = "yes";
    box.disabled = true;
    try {
        ({ active } = await ask("/filters", { name, on: box.checked }));
        trouble("");
    } catch (error) {
        trouble(error.message);
    }
    delete box.dataset.saving;
    drawFilters();
};
const asset = each => make("article", { className: "panel asset" }, view(`/api/studio/assets/library/${each.id}/${each.version}`, each), make("strong", { textContent: each.id }),
    make("span", { className: "quiet", textContent: `${NAMES[each.type] ?? each.type}, version ${each.version}, ${facts(each)}` }));

async function load() {
    const [inbox, all, model, filters] = await Promise.all([ask("/assets/inbox"), ask("/assets/library"), ask("/assets/drawings"), ask("/filters")]);
    online(true);
    library = all.assets;
    last = { inbox, model };
    active = filters.active;
    $("generate").hidden = !inbox.image_model;
    draw();
}

async function add(files) {
    const refused = [];
    for (const each of files) {
        try { await ask(`/assets/inbox?name=${encodeURIComponent(each.name)}`, each, "POST"); } catch (error) { refused.push(`${each.name}: ${error.message}`); }
    }
    trouble(refused.join(" "));
    await load();
}
$("pick").onchange = async () => { await add([...$("pick").files]); $("pick").value = ""; };
$("drop").ondragover = event => { event.preventDefault(); $("drop").classList.add("over"); };
$("drop").ondragleave = () => $("drop").classList.remove("over");
$("drop").ondrop = event => { event.preventDefault(); $("drop").classList.remove("over"); add([...event.dataTransfer.files]); };

$("generate").onsubmit = async event => {
    event.preventDefault();
    $("make").disabled = true;
    $("making").textContent = "The image model is drawing. This can take a minute or two.";
    try {
        await ask("/assets/generate", { prompt: $("prompt").value, name: $("picture-name").value, size: $("picture-size").value, transparent: $("clear").checked });
        trouble("");
        await load();
    } catch (error) { trouble(error.message); }
    $("making").textContent = "";
    $("make").disabled = false;
};

async function follow() {
    try { if (!document.hidden) await load(); } catch (error) {
        if (error.offline) online(false);
        else trouble(error.message);
    }
    setTimeout(follow, 5000);
}
follow();
