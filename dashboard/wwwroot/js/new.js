import { $, ask, followModel, online, trouble } from "./studio.js";

let known = false, choices = null;
const fill = (select, options, chosen) => {
    select.replaceChildren(...options.map(([value, text]) => new Option(text, value, false, String(value) === String(chosen))));
};

/** What suits the chosen kind. A person can still change it. */
function suit() {
    const kind = choices.kinds.find(each => each.id === $("kind").value), roast = kind.id === "roast";
    const usual = choices.casts.find(each => each.id === kind.cast).label;
    $("kind-about").textContent = `${kind.about}.`;
    $("own-kind").hidden = kind.id !== "own";
    $("form").required = kind.id === "own";
    fill($("cast"), [["", `As it suits this kind: ${usual}`], ...(roast ? [] : choices.casts.map(each => [each.id, each.label]))], $("cast").value);
    const lengths = choices.lengths.filter(each => !roast || each.ms <= choices.longest_roast), long = Number($("length").value);
    fill($("length"), lengths.map(each => [each.ms, each.label]), lengths.some(each => each.ms === long) ? long : choices.default_length);
    $("true").checked = kind.true;
    $("swearing").checked = roast;
}

async function offer() {
    choices = await ask("/choices");
    fill($("kind"), choices.kinds.map(each => [each.id, each.label]), "roast");
    fill($("scheme"), [["", "Let the model choose"], ...choices.schemes.map(name => [name, name[0].toUpperCase() + name.slice(1)])], "");
    fill($("music"), choices.music.map(each => [each.id, each.label]), "upbeat");
    $("length").value = choices.default_length;
    suit();
    $("kind").onchange = suit;
}

/** Until the service answers, look again and again: at the first start it takes a while. */
async function look() {
    try {
        const settings = await ask("/config");
        online(true);
        if (!choices) await offer();
        if (!known) for (const box of document.querySelectorAll("#approvals input")) box.checked = settings.approvals.includes(box.value);
        known = true;
    } catch (error) {
        if (error.offline) online(false);
        else trouble(error.message);
    }
    setTimeout(look, 4000);
}
look();
followModel($("model"), true);

$("brief").onsubmit = async event => {
    event.preventDefault();
    $("send").disabled = true;
    try {
        const job = await ask("/jobs", {
            topic: $("topic").value, details: $("details").value.split("\n").map(line => line.trim()).filter(Boolean), notes: $("notes").value.trim() || null, audience: $("audience").value.trim() || null,
            kind: $("kind").value, form: $("kind").value === "own" ? $("form").value.trim() : null, cast: $("cast").value || null, target_duration_ms: Number($("length").value),
            scheme: $("scheme").value || null, music: $("music").value, true: $("true").checked, swearing: $("swearing").checked,
            format: document.querySelector("[name=format]:checked").value, priority: $("urgent").checked ? 1 : 0,
            approvals_required: [...document.querySelectorAll("#approvals input:checked")].map(box => box.value),
        });
        location.assign(`/videos/${job.id}`);
    } catch (error) {
        if (error.offline) online(false);
        trouble(error.message);
        $("send").disabled = false;
    }
};
