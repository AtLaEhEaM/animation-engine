import { $, ask, followModel, online, trouble } from "./studio.js";

let known = false;
/** Until the service answers, look again and again: at the first start it takes a while. */
async function look() {
    try {
        const settings = await ask("/config");
        online(true);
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
