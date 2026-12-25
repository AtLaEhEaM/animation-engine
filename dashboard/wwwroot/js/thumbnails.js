// Small drawings of a character's parts. The shapes come from the same files as the engine's, so a new item needs no picture.
// The big preview is drawn by the engine itself.
const SVG = "http://www.w3.org/2000/svg";
// What each slot is about, in the character's own space: x, y, width, height.
const VIEWS = {
    balthazar: { hat: [-150, -768, 320, 288], face: [-75, -620, 190, 171], shirt: [-125, -500, 270, 243], pants: [-140, -305, 340, 306], extra: [-200, -640, 420, 378] },
    octopus: { hat: [-140, -355, 330, 297], face: [-125, -130, 250, 225], neck: [-150, -20, 300, 270] },
};
const MOOD = { shade: "#55308A", base: "#8A4FD0", light: "#BD93EE" };

export function make(name, attributes = {}) {
    const out = document.createElementNS(SVG, name);
    for (const [key, value] of Object.entries(attributes)) out.setAttribute(key, value);
    return out;
}

function patched(target, change) {  // A JSON merge patch, as in the engine.
    if (change === null || typeof change !== "object" || Array.isArray(change)) return change;
    const out = target && typeof target === "object" && !Array.isArray(target) ? { ...target } : {};
    for (const [key, value] of Object.entries(change)) {
        if (value === null) delete out[key];
        else out[key] = patched(out[key], value);
    }
    return out;
}

function paint(part, svg, x, y, outline) {
    const art = part.placeholder;
    if (!art) return;
    const [left, top] = [x - part.pivot[0], y - part.pivot[1]];
    const [width, height] = art.size;
    const grey = parseInt(art.color.slice(1, 3), 16);
    const fill = !part.recolor ? art.color : grey > 180 ? MOOD.light : grey > 90 ? MOOD.base : MOOD.shade;
    const look = { fill, stroke: "#17131C", "stroke-width": part.outline ?? outline, "stroke-linejoin": "round" };
    if (art.shape === "path") svg.append(make("path", { d: art.path, transform: `translate(${left} ${top})`, ...look }));
    else if (art.shape === "ellipse") svg.append(make("ellipse", { cx: left + width / 2, cy: top + height / 2, rx: width / 2, ry: height / 2, ...look }));
    else svg.append(make("rect", { x: left, y: top, width, height, rx: art.shape === "capsule" ? Math.min(width, height) / 2 : 0, ...look }));
}

function eyes(face, x, y, svg) {
    for (const side of [-1, 1]) {
        const at = [x + side * face.eye[0], y + face.eye[1]];
        svg.append(make("ellipse", { cx: at[0], cy: at[1], rx: face.eye_size[0] / 2, ry: face.eye_size[1] / 2, fill: face.white, stroke: face.line, "stroke-width": face.outline }));
        svg.append(make("circle", { cx: at[0] + 5, cy: at[1], r: face.pupil, fill: face.iris }));
    }
    svg.append(make("path", { d: `M ${x + face.mouth[0] - 14} ${y + face.mouth[1]} h 28`, stroke: face.line, "stroke-width": face.outline, "stroke-linecap": "round" }));
    if (!face.monocle) return;
    const glass = { cx: x + face.eye[0], cy: y + face.eye[1], r: face.monocle.radius, fill: "none" };
    svg.append(make("circle", { ...glass, stroke: face.line, "stroke-width": face.monocle.width + 2 * face.outline }), make("circle", { ...glass, stroke: face.monocle.color, "stroke-width": face.monocle.width }));
}

function picture(view) {
    return make("svg", { viewBox: view.join(" "), "aria-hidden": "true" });
}

function around(parts, joints) {  // Extras can be anywhere, from the head to a hand.
    const boxes = parts.filter(part => part.placeholder).map(part => {
        const [left, top] = [joints[part.id][0] - part.pivot[0], joints[part.id][1] - part.pivot[1]];
        return [left, top, left + part.placeholder.size[0], top + part.placeholder.size[1]];
    });
    if (!boxes.length) return undefined;
    const edge = (i, pick) => pick(...boxes.map(box => box[i]));
    const [left, top, right, bottom] = [edge(0, Math.min), edge(1, Math.min), edge(2, Math.max), edge(3, Math.max)];
    const size = Math.max(200, right - left + 60, bottom - top + 60);
    return [(left + right - size) / 2, (top + bottom - size) / 2, size, size];
}

/** An item on the character, seen from near. */
export function worn(character, slot, item) {
    const { rig } = character;
    let parts = rig.parts.filter(part => part.id !== "stool" && !part.id.startsWith("finger_"));
    for (const [id, change] of Object.entries(item.changes ?? {})) parts = parts.flatMap(part => part.id !== id ? [part] : change === null ? [] : [patched(part, change)]);
    parts = [...parts, ...(item.parts ?? [])];
    const joints = {};
    for (const part of parts) {
        const base = part.parent ? joints[part.parent] ?? [0, 0] : [0, 0];
        joints[part.id] = [base[0] + part.position[0], base[1] + part.position[1]];
    }
    const svg = picture(slot === "extra" ? around(item.parts ?? [], joints) ?? VIEWS[character.id].extra : VIEWS[character.id][slot]);
    const anchor = rig.anchors.find(each => each.id === "face");
    const holder = parts.find(part => part.id === anchor.part);
    let faceless = true;
    const face = () => {
        faceless = false;
        eyes(patched(rig.face, item.face ?? {}), joints[holder.id][0] + anchor.position[0], joints[holder.id][1] + anchor.position[1], svg);
    };
    for (const part of [...parts].sort((a, b) => a.z - b.z)) {
        if (faceless && part.z > holder.z + 1) face();
        paint(part, svg, ...joints[part.id], rig.ink.outline);
    }
    if (faceless) face();
    return svg;
}

/** Something for an arm, by itself. */
export function held(character, item) {
    const joints = {};
    const svg = picture([-48, -95, 132, 132]);
    for (const part of item.parts) {
        const base = part.parent ? joints[part.parent] : [0, 0];
        joints[part.id] = [base[0] + part.position[0], base[1] + part.position[1]];
        paint(part, svg, ...joints[part.id], character.rig.ink.outline);
    }
    return svg;
}
