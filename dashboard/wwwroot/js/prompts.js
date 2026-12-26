import { $, ask, button, make, online, STAGES, trouble } from "./studio.js";

/** Pieces of a prompt: text, what is filled in, and parts that are only sent sometimes. */
const draw = pieces => pieces.map(piece => {
    if (typeof piece === "string") return piece;
    if (piece.slot) return make("mark", { textContent: piece.slot });
    const branch = (label, inside) => inside.length ? make("span", { className: "branch" }, make("span", { className: "when", textContent: label }), ...draw(inside)) : null;
    return [branch(`If ${piece.if}`, piece.then), branch(piece.then.length ? "Otherwise" : `Unless ${piece.if}`, piece.else)];
}).flat().filter(Boolean);

const quiet = text => make("p", { className: "quiet", textContent: text });
const title = text => text[0].toUpperCase() + text.slice(1);

function card(prompt) {
    const { edited, last } = prompt;
    const place = make("article", { className: "panel", id: prompt.role.replaceAll(" ", "-") });
    const heading = make("div", { className: "row" }, make("h2", { textContent: title(prompt.role) }), edited ? make("span", { className: "state busy", textContent: "Changed by you" }) : null);
    const about = quiet([prompt.stage && `Step: ${STAGES[prompt.stage]}.`, prompt.about, prompt.thinks && "May think first, if the settings let it."].filter(Boolean).join(" "));

    function read() {
        place.replaceChildren(...[heading, about,
            edited?.problem ? make("p", { className: "bad", textContent: `Your version cannot be used, so the built-in one is. ${edited.problem}` }) : null,
            edited?.outdated ? make("p", { className: "warning", textContent: "The built-in prompt has changed since you edited yours. Your version is still used." }) : null,
            edited?.left_out.length ? quiet(`Your version leaves out: ${edited.left_out.join(", ")}.`) : null,
            make("h3", { textContent: "System prompt" }), make("pre", {}, ...draw(prompt.system)),
            make("h3", { textContent: "Instructions" }), make("pre", {}, ...draw(prompt.prompt)),
            make("div", { className: "row" }, button("Edit", edit), edited ? button("Reset to the built-in prompt", reset) : null),
            edited ? make("details", {}, make("summary", { textContent: "The built-in prompt" }), make("pre", { textContent: `${prompt.builtin.system}\n\n${prompt.builtin.prompt}` })) : null,
            last ? make("details", {}, make("summary", { textContent: "What was sent last" }), quiet(`${last.title ? `For "${last.title}", ` : ""}${new Date(last.time).toLocaleString()}`), make("pre", { className: "sent", textContent: last.prompt })) : null,
            quiet(`In the program: ${prompt.source}`)].filter(Boolean));
    }

    async function edit() {
        const system = make("textarea", { value: prompt.text.system, rows: 2, spellcheck: false, ariaLabel: `System prompt of the ${prompt.role}` });
        const text = make("textarea", { value: prompt.text.prompt, rows: 24, spellcheck: false, ariaLabel: `Instructions of the ${prompt.role}` });
        const wrong = make("p", { className: "bad", role: "alert", hidden: true });
        const changed = () => system.value !== prompt.text.system || text.value !== prompt.text.prompt;
        const save = button("Save", async () => {
            try {
                again(await ask("/prompts", { role: prompt.role, system: system.value, prompt: text.value }));
            } catch (error) {  // Beside the button, because the top of the page is far away.
                wrong.textContent = error.message;
                wrong.hidden = false;
            }
        }, true);
        place.replaceChildren(heading, about, make("h3", { textContent: "System prompt" }), system, make("h3", { textContent: "Instructions" }), text,
            quiet("Words in << >> are filled in for each video. Move them or leave them out, but do not rename them. What stands between <<if ...>> and <<end>> is only sent when that is so. The form of the answer is fixed, so keep the names of the fields that the model has to fill in."),
            wrong, make("div", { className: "row" }, save, button("Cancel", async () => {
                if (!changed() || await sure("Throw away your changes?", "What you typed since the last save is lost.", "Throw away")) editing.delete(place), read();
            })));
        editing.set(place, changed);
        text.focus({ preventScroll: true });
    }

    async function reset() {
        if (await sure(`Reset the ${prompt.role}?`, "Your version is removed, and the built-in prompt is used again.", "Reset")) again(await ask("/prompts/reset", { role: prompt.role }));
    }

    /** Only this card is drawn anew, so that what is typed in another one stays. */
    function again(found) {
        editing.delete(place);
        place.replaceWith(card(found.prompts.find(each => each.role === prompt.role)));
    }
    read();
    return place;
}

const editing = new Map();
addEventListener("beforeunload", event => { if ([...editing.values()].some(changed => changed())) event.preventDefault(); });

async function sure(question, text, yes) {
    const dialog = make("dialog", { ariaLabel: question }, make("h2", { textContent: question }), make("p", { textContent: text }),
        make("form", { method: "dialog", className: "row" }, make("button", { value: "no", textContent: "Keep it", autofocus: true }), make("button", { value: "yes", className: "danger", textContent: yes })));
    document.body.append(dialog);
    dialog.showModal();
    await new Promise(done => dialog.onclose = done);
    dialog.remove();
    return dialog.returnValue === "yes";
}

async function load() {
    try {
        const found = await ask("/prompts");
        online(true);
        trouble("");
        $("jump").replaceChildren(...found.prompts.map(prompt => make("a", { href: `#${prompt.role.replaceAll(" ", "-")}`, textContent: title(prompt.role) })));
        $("prompts").replaceChildren(...found.prompts.map(card), make("section", { className: "panel" }, make("h2", { textContent: "After a mistake" }), quiet("Added to the end of any prompt when the last answer could not be used. This one cannot be changed."), make("pre", {}, ...draw(found.after_mistakes))));
    } catch (error) {
        if (error.offline) online(false);
        else trouble(error.message);
        setTimeout(load, 2000);
    }
}
load();
