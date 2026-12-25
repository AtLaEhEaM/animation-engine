import { $, ask, followModel, make, online, show, trouble } from "./studio.js";

let settings;
const provider = () => document.querySelector("[name=provider]:checked")?.value;
function shape() {
    $("gguf").hidden = provider() !== "gguf";
    $("server").hidden = provider() !== "server";
}
$("settings").onchange = () => { shape(); $("saved").textContent = ""; };

function fill() {
    const { llm, research, render, image_generation: image, approvals } = settings;
    for (const radio of document.querySelectorAll("[name=provider]")) radio.checked = radio.value === (llm.provider ?? "server");
    $("folder").value = llm.model_folder ?? "";
    $("endpoint").value = llm.endpoint ?? "";
    $("name").value = llm.model ?? "";
    $("effort").value = llm.reasoning_effort ?? "none";
    $("research").value = research?.provider ?? "none";
    $("renderer").value = render.renderer ?? "auto";
    for (const box of document.querySelectorAll("#approvals input")) box.checked = approvals.includes(box.value);
    $("image-provider").value = image.provider;
    $("image-model").value = image.model ?? "";
    $("image-endpoint").value = image.endpoint ?? "";
    $("image-secret").value = image.secret_ref ?? "";
    shape();
    $("settings").hidden = false;
}

const filled = entries => Object.fromEntries(Object.entries(entries).filter(([, value]) => value));
$("settings").onsubmit = async event => {
    event.preventDefault();
    $("save").disabled = true;
    $("saved").textContent = "";
    const own = provider() === "gguf";
    const folder = $("folder").value.trim().replace(/^"|"$/g, "");
    try {
        settings = await ask("/config", {
            llm: { provider: provider(), reasoning_effort: $("effort").value, ...filled(own ? { model_folder: folder, model_file: folder === settings.llm.model_folder ? $("file").value : "" } : { endpoint: $("endpoint").value.trim(), model: $("name").value.trim() }) },
            research: { provider: $("research").value }, render: { renderer: $("renderer").value },
            approvals: [...document.querySelectorAll("#approvals input:checked")].map(box => box.value),
            image_generation: { provider: $("image-provider").value, ...filled({ model: $("image-model").value.trim(), endpoint: $("image-endpoint").value.trim(), secret_ref: $("image-secret").value.trim() }) },
        }, "PATCH");
        trouble("");
        $("saved").textContent = "Saved.";
        await Promise.all([look(), check()]);
    } catch (error) { trouble(error.message); }
    $("save").disabled = false;
};

const NAMES = { engine: "Animation engine", ffmpeg: "FFmpeg", ffprobe: "FFprobe", "language model": "Language model", voices: "Voices", research: "Facts", disk: "Disk" };
async function check() {
    const { checks } = await ask("/doctor");
    show($("checks"), checks, () => checks.map(each => make("li", {}, make("span", { className: each.ok ? "good" : "bad", textContent: each.ok ? "✓" : "✗" }), make("strong", { textContent: NAMES[each.name] ?? each.name }), make("span", { className: each.ok ? "quiet" : "", textContent: each.message }))));
}

const look = followModel($("model"), false, model => {
    const files = model.choices ?? [];
    $("choices").hidden = files.length < 2;
    show($("file"), files, () => files.map(each => make("option", { value: each.file, textContent: `${each.file} (${(each.bytes / 1e9).toFixed(1)} GB)`, selected: each.file === settings?.llm.model_file })));
});

async function start() {
    try {
        settings = await ask("/config");
        online(true);
        fill();
        await check();
    } catch (error) {
        if (error.offline) online(false);
        else trouble(error.message);
        setTimeout(start, 3000);
    }
}
start();
