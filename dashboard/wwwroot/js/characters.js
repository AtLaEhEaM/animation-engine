import { held, make, worn } from "./thumbnails.js";

const NAMES = { balthazar: "Balthazar", octopus: "Octavius" };
const STANDARD = { balthazar: "Tired Balthazar", octopus: "Lord Octavius" };
const MOOD_COLORS = { purple: "#8A4FD0", red: "#D0453F", yellow: "#EDB93A", green: "#4FB286" };
// As they are on the picture, from the top down.
const ARMS = { left: ["tentacle_1", "tentacle_2", "tentacle_3", "tentacle_4"], right: ["tentacle_8", "tentacle_7", "tentacle_6", "tentacle_5"] };
const ARM_NAMES = Object.fromEntries(Object.entries(ARMS).flatMap(([side, arms]) => arms.map((arm, i) => [arm, `${side === "left" ? "Left" : "Right"} arm ${i + 1}`])));

const at = id => document.getElementById(id);
const copy = value => JSON.parse(JSON.stringify(value));
const capital = text => text[0].toUpperCase() + text.slice(1);

let all = [];
let now;  // The character on the page.
let arm = "tentacle_1";
let drawing;
let sound;

function element(name, properties = {}, ...children) {
    const out = Object.assign(document.createElement(name), properties);
    out.append(...children);
    return out;
}

async function ask(path, options = {}) {
    let answer;
    try {
        answer = await fetch(`/api/characters${path}`, { ...options, headers: { "Content-Type": "application/json" } });
    } catch (problem) {
        if (problem.name === "AbortError") throw problem;
        throw new Error("The dashboard does not answer. Is its window still open?");
    }
    if (!answer.ok) throw new Error((await answer.json().catch(() => ({}))).message ?? `The dashboard answered with error ${answer.status}.`);
    return answer;
}

// ---- What is chosen ----

const chosen = character => JSON.stringify([Object.entries(character.look).filter(([slot]) => slot !== "arms").sort(), Object.entries(character.look.arms ?? {}).sort(), character.voice]);
const changed = character => chosen(character) !== character.saved;

function choose(slot, item) {
    if (item) now.look[slot] = item;
    else delete now.look[slot];
    refresh();
}

function hold(arms, item) {
    const held = { ...now.look.arms };
    for (const each of arms) {
        if (item) held[each] = item;
        else delete held[each];
    }
    if (Object.keys(held).length) now.look.arms = held;
    else delete now.look.arms;
    refresh();
}

function refresh() {
    draw();
    showState();
    showArms();
}

function showState(text, kind = "") {
    const open = all.filter(changed).map(character => NAMES[character.id]);
    at("state").textContent = text ?? (open.length ? `Not saved: ${open.join(" and ")}` : "");
    at("state").className = kind;
    at("save").disabled = !open.length;
}

// ---- The picture ----

async function draw() {
    drawing?.abort();
    const mine = drawing = new AbortController();
    try {
        const answer = await ask(`/${now.id}/preview`, { method: "POST", body: JSON.stringify({ look: now.look, pose: now.pose, mood: now.mood }), signal: mine.signal });
        const url = URL.createObjectURL(await answer.blob());
        if (mine.signal.aborted) return URL.revokeObjectURL(url);
        const image = at("picture");
        URL.revokeObjectURL(image.src);
        image.src = url;
        image.alt = `${NAMES[now.id]}, ${now.pose}`;
        at("problem").hidden = true;
    } catch (problem) {
        if (problem.name === "AbortError") return;
        at("problem").textContent = problem.message;
        at("problem").hidden = false;
    }
}

// ---- The controls ----

function tabs(place, values, current, label, pick) {
    place.hidden = !values.length;
    place.replaceChildren(...values.map(value => {
        const button = element("button", { type: "button", onclick: () => {
            for (const other of place.children) other.setAttribute("aria-pressed", String(other === button));
            pick(value);
        } }, ...label(value));
        button.setAttribute("aria-pressed", String(value === current));
        return button;
    }));
}

function choice(group, item, picture, checked, pick) {
    const input = element("input", { type: "radio", name: group, checked, onchange: pick });
    input.dataset.item = item?.id ?? "";
    return element("label", { className: "item" }, input, picture ?? element("div", { className: "none", ariaHidden: "true" }, "–"), element("span", {}, item?.title ?? "None"));
}

function slotOf(slot) {
    if (slot.id === "arms") return armsOf(slot);
    const current = now.look[slot.id];
    return element("fieldset", {}, element("legend", {}, slot.title), element("div", { className: "items" },
        choice(slot.id, null, null, !current, () => choose(slot.id)),
        ...slot.items.map(item => choice(slot.id, item, worn(now, slot.id, item), item.id === current, () => choose(slot.id, item.id)))));
}

function armsOf(slot) {
    const picker = element("div", { className: "arms", id: "arms" });
    const items = element("div", { className: "items", id: "held" }, choice("held", null, null, false, () => hold([arm])), ...slot.items.map(item => choice("held", item, held(now, item), false, () => hold([arm], item.id))));
    return element("fieldset", {}, element("legend", {}, "In his arms"), element("p", { className: "quiet", id: "arms_help" }, "Pick an arm, then what it holds."), picker,
        element("div", { className: "row" }, element("p", { id: "arm_name" }),
            element("button", { type: "button", onclick: () => hold(Object.keys(ARM_NAMES), now.look.arms?.[arm]) }, "Same in all arms"),
            element("button", { type: "button", onclick: () => hold(Object.keys(ARM_NAMES)) }, "Empty all arms")), items);
}

function showArms() {
    const picker = at("arms");
    if (!picker) return;
    const { items } = now.wardrobe.slots.find(slot => slot.id === "arms");
    const focused = document.activeElement?.dataset.arm;
    picker.replaceChildren(...ARMS.left.flatMap((left, i) => [left, ARMS.right[i]]).map(id => {
        const item = items.find(each => each.id === now.look.arms?.[id]);
        const button = element("button", { type: "button", onclick: () => { arm = id; showArms(); } }, item ? held(now, item) : element("span", { className: "empty" }), element("span", {}, element("b", {}, ARM_NAMES[id]), item?.title ?? "Empty"));
        button.dataset.arm = id;
        button.setAttribute("aria-pressed", String(id === arm));
        return button;
    }));
    if (focused) picker.querySelector(`[data-arm="${focused}"]`)?.focus();
    at("arm_name").textContent = `${ARM_NAMES[arm]} holds:`;
    for (const input of at("held").querySelectorAll("input")) input.checked = input.dataset.item === (now.look.arms?.[arm] ?? "");
}

const icon = playing => {
    const out = make("svg", { viewBox: "0 0 16 16", "aria-hidden": "true" });
    out.append(make("path", { d: playing ? "M2 2h12v12H2z" : "M3 1l11 7-11 7z" }));
    return out;
};

function silence() {
    sound?.audio.pause();
    sound?.button.replaceChildren(icon(false));
    sound?.button.setAttribute("aria-label", sound.label);
    sound = undefined;
}

function voicesOf({ line, voices }) {
    return element("fieldset", {}, element("legend", {}, "Voice"), element("p", { className: "quiet" }, `Every sample says: “${line}”`),
        element("div", { className: "voices" }, ...voices.map(voice => {
            const label = `Play ${voice.title}`;
            const button = element("button", { type: "button", onclick: async () => {
                const again = sound?.button === button;
                silence();
                if (again) return;
                const mine = sound = { button, label, audio: new Audio(`/voices/${now.id}/${voice.id}.ogg`) };
                button.replaceChildren(icon(true));
                button.setAttribute("aria-label", `Stop ${voice.title}`);
                mine.audio.onended = () => sound === mine && silence();
                try {
                    await mine.audio.play();
                } catch {
                    if (sound !== mine) return;
                    silence();
                    showState("This sample could not be played.", "bad");
                }
            } }, icon(false));
            button.setAttribute("aria-label", label);
            const id = `voice_${voice.id}`;
            const input = element("input", { type: "radio", name: "voice", id, checked: voice.id === now.voice, onchange: () => { now.voice = voice.id; showState(); } });
            const text = element("label", { htmlFor: id }, element("b", {}, voice.title), element("small", {}, voice.description));
            return element("div", { className: "voice" }, button, text, input);
        })));
}

function show(character) {
    silence();
    now = character;
    at("standard").textContent = `Back to ${STANDARD[now.id]}`;
    tabs(at("poses"), now.poses, now.pose, pose => [capital(pose)], pose => { now.pose = pose; draw(); });
    tabs(at("moods"), now.moods, now.mood, mood => {
        const dot = element("span", { className: "dot" });
        dot.style.background = MOOD_COLORS[mood];
        return [dot, capital(mood)];
    }, mood => { now.mood = mood; draw(); });
    at("slots").replaceChildren(...now.wardrobe.slots.map(slotOf), voicesOf(now.voices));
    refresh();
}

function shuffle() {
    const any = list => list[Math.floor(Math.random() * list.length)];
    const look = {};
    for (const slot of now.wardrobe.slots) {
        // Mostly something, sometimes nothing. Trousers always.
        const one = () => slot.id === "pants" || slot.id === "shirt" || Math.random() < 0.8 ? any(slot.items).id : undefined;
        if (slot.id !== "arms") {
            const item = one();
            if (item) look[slot.id] = item;
        } else {
            const some = Object.keys(ARM_NAMES).filter(() => Math.random() < 0.4);
            if (some.length) look.arms = Object.fromEntries(some.map(id => [id, any(slot.items).id]));
        }
    }
    now.look = look;
    show(now);
}

async function save() {
    at("save").disabled = true;
    const open = all.filter(changed);
    showState("Saving …");
    at("save").disabled = true;
    try {
        for (const character of open) {
            const state = chosen(character);
            await ask(`/${character.id}`, { method: "PUT", body: JSON.stringify({ look: character.look, voice: character.voice }) });
            character.saved = state;
        }
        showState(all.some(changed) ? undefined : "Saved. New videos use this.", all.some(changed) ? "" : "good");
    } catch (problem) {
        showState(`Not saved. ${problem.message}`, "bad");
    }
}

at("save").onclick = save;
at("shuffle").onclick = shuffle;
at("standard").onclick = () => { now.look = copy(now.wardrobe.default); show(now); };
addEventListener("beforeunload", event => { if (all.some(changed)) event.preventDefault(); });

try {
    ({ characters: all } = await (await ask("")).json());
    for (const character of all) Object.assign(character, { saved: chosen(character), pose: character.poses[0], mood: character.moods[0] });
    const first = all.find(character => `#${NAMES[character.id].toLowerCase()}` === location.hash) ?? all[0];
    tabs(at("who"), all, first, character => [NAMES[character.id]], character => { history.replaceState(null, "", `#${NAMES[character.id].toLowerCase()}`); show(character); });
    show(first);
} catch (problem) {
    at("problem").textContent = problem.message;
    at("problem").hidden = false;
}
