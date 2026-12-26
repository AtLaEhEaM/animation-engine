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

async function load() {
    const [inbox, all] = await Promise.all([ask("/assets/inbox"), ask("/assets/library")]);
    online(true);
    library = all.assets;
    $("generate").hidden = !inbox.image_model;
    show($("inbox"), inbox.files, () => inbox.files.length ? inbox.files.map(review) : make("p", { className: "quiet", textContent: "Nothing waits." }));
    const newest = Object.values(Object.fromEntries(library.map(each => [each.id, each])));
    show($("library"), newest, () => newest.map(each => make("article", { className: "panel asset" }, view(`/api/studio/assets/library/${each.id}/${each.version}`, each), make("strong", { textContent: each.id }),
        make("span", { className: "quiet", textContent: `${NAMES[each.type] ?? each.type}, version ${each.version}, ${facts(each)}` }))));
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
