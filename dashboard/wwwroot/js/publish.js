// The Publish page. It shows names and results only: the server never gives it a key.
const $ = id => document.getElementById(id);
const api = "/api/publish";

async function ask(path, body) {
    const response = await fetch(api + path, body === undefined ? {} : { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(body) });
    const text = await response.text();
    let answer = null;
    try { answer = text ? JSON.parse(text) : null; } catch { }
    if (!response.ok) throw Object.assign(new Error(answer?.error ?? "The dashboard could not do that."), { alreadySent: answer?.alreadySent });
    return answer;
}

/** An element with properties and children. Text always goes in as text, never as HTML. */
function make(tag, properties = {}, ...children) {
    const element = Object.assign(document.createElement(tag), properties);
    element.append(...children.filter(child => child != null));
    return element;
}
const link = (address, text) => make("a", { href: address, target: "_blank", rel: "noopener", textContent: text });
const button = (text, action, main) => make("button", {
    type: "button", textContent: text, className: main ? "main" : "",
    onclick: async event => {
        event.target.disabled = true;
        try { await action(); say($("trouble"), ""); } catch (error) { say($("trouble"), error.message); }
        event.target.disabled = false;
    },
});

function say(place, text) {
    place.textContent = text;
    place.hidden = !text;
}

// Setting up

const guides = {
    youtube: {
        id: "Client ID", secret: "Client secret",
        steps: site => [
            ["Open ", link("https://console.cloud.google.com/auth/overview/personal", "Google's setup for personal use"), " with the Google account that owns your channel, and finish it. Personal mode can't be changed later for that project, which is fine here."],
            ["Switch on the ", link("https://console.cloud.google.com/apis/library/youtube.googleapis.com", "YouTube Data API"), " for the same project."],
            ["If Google asks for the kind of client, choose Desktop app. If it asks for a redirect address, give it ", make("code", { textContent: site.callback })],
            ["Copy the client ID and secret here."],
        ],
    },
    instagram: {
        id: "App ID", secret: "App secret",
        steps: site => [
            ["In the Instagram app, switch to a Business or Creator account and link it to a Facebook Page that you manage. Both are free."],
            ["Create an app at ", link("https://developers.facebook.com/apps/", "Meta for Developers"), " with the use case for managing messaging and content on Instagram."],
            ["In that use case, open \"API setup with Facebook login\" and add all the required content permissions."],
            ["In the settings of Facebook Login, add this under \"Valid OAuth redirect URIs\": ", make("code", { textContent: $("secure").checked ? site.secureCallbackAddress : site.callback })],
            ["Copy the app ID and app secret from App settings, Basic."],
        ],
    },
    tiktok: {
        id: "Client key", secret: "Client secret",
        steps: site => [
            ["Create an app at ", link("https://developers.tiktok.com/apps/", "TikTok for Developers"), " and add a sandbox to it. The sandbox needs no review."],
            ["In the sandbox, add Login Kit (for desktop) and the Content Posting API, with the scopes user.info.basic and video.upload."],
            ["Give Login Kit this redirect address: ", make("code", { textContent: site.callback })],
            ["Add your own TikTok account under the sandbox's target users."],
            ["Copy the sandbox's client key and secret here."],
        ],
    },
};

let sites = [];
let settingUp = null;

function openSetup(site) {
    settingUp = site;
    const guide = guides[site.id];
    $("setup-title").textContent = `Set up ${site.name}`;
    $("app-id-label").textContent = guide.id;
    $("app-secret-label").textContent = site.appId ? `${guide.secret} (leave empty to keep the saved one)` : guide.secret;
    $("app-id").value = site.appId ?? "";
    $("app-secret").value = "";
    $("app-secret").required = !site.appId;
    $("secure").checked = site.secureCallback;
    $("secure-row").hidden = site.id !== "instagram";
    say($("setup-refusal"), "");
    showSteps();
    $("setup").showModal();
}

const showSteps = () => $("steps").replaceChildren(...guides[settingUp.id].steps(settingUp).map(parts => make("li", {}, ...parts)));
$("secure").onchange = showSteps;
$("setup-close").onclick = () => $("setup").close();
$("setup-form").onsubmit = async event => {
    event.preventDefault();
    try {
        await ask(`/sites/${settingUp.id}/setup`, { id: $("app-id").value, secret: $("app-secret").value || null, secureCallback: $("secure").checked });
        $("app-secret").value = "";
        $("setup").close();
        await showSites();
    } catch (error) { say($("setup-refusal"), error.message); }
};

async function connect(site) {
    const { address } = await ask(`/sites/${site.id}/connect`, {});
    // With the https address the browser cannot come back by itself, so this page must stay open.
    if (site.secureCallback) window.open(address, "_blank", "noopener");
    else location.assign(address);
}

function accountCard(site) {
    const card = make("div", { className: "panel account" }, make("h2", { textContent: site.name }));
    if (site.choices.length) {
        const pick = make("select", { ariaLabel: `${site.name} account` }, ...site.choices.map(c => make("option", { value: c.id, textContent: c.name })));
        card.append(make("p", { textContent: "Which account do you want to use?" }), pick,
            make("div", { className: "row" }, button("Use this account", async () => { await ask(`/sites/${site.id}/choose`, { id: pick.value }); await showSites(); }, true)));
    } else if (site.account) {
        card.append(make("p", { className: "good" }, "Connected as ", site.account.link ? link(site.account.link, site.account.name) : site.account.name),
            make("div", { className: "row" }, button("Connect again", () => connect(site)), button("Disconnect", async () => {
                const { revoked } = await ask(`/sites/${site.id}/disconnect`, {});
                await showSites();
                if (!revoked) throw new Error(`Forgotten on this PC, but ${site.name} could not be reached. Remove the app in your ${site.name} settings too.`);
            })));
    } else if (site.appId) {
        card.append(make("p", { className: "quiet", textContent: `Set up. Next, sign in on ${site.name}'s own page.` }),
            make("div", { className: "row" }, button("Connect", () => connect(site), true), button("Change setup", async () => openSetup(site))));
        if (site.secureCallback) {
            const pasted = make("input", { ariaLabel: "Address after signing in", placeholder: "https://localhost..." });
            card.append(make("p", { className: "quiet", textContent: "After signing in, the browser says that it can't open the page. Copy that page's address and paste it here." }), pasted,
                make("div", { className: "row" }, button("Finish", async () => { await ask(`/sites/${site.id}/finish`, { address: pasted.value }); await showSites(); })));
        }
    } else {
        card.append(make("p", { className: "quiet", textContent: "Not connected. The setup is done once." }), make("div", { className: "row" }, button("Set up", async () => openSetup(site), true)));
    }
    return card;
}

async function showSites() {
    const ticked = new Set([...document.querySelectorAll("#sites input:checked")].map(box => box.value));
    const before = new Set(sites.filter(site => site.account).map(site => site.id));
    sites = await ask("/sites");
    $("accounts").replaceChildren(...sites.map(accountCard));
    for (const old of document.querySelectorAll("#sites label")) old.remove();
    for (const site of sites) {
        const box = make("input", { type: "checkbox", value: site.id, disabled: !site.account, checked: !!site.account && (ticked.has(site.id) || !before.has(site.id)), onchange: showOptions });
        $("sites").append(make("label", { className: "tick" }, box, site.account ? `${site.name} (${site.account.name})` : `${site.name} (not connected)`));
    }
    showOptions();
}

// Writing a post

let videos = [];
let filledIn = null; // The title that came from the script, until the person changes it.
let postId = crypto.randomUUID(); // The same until it is sent, so pressing Publish twice is still one post.
const chosen = () => [...document.querySelectorAll("#sites input:checked")].map(box => box.value);

function showOptions() {
    const ids = chosen();
    $("youtube-options").hidden = !ids.includes("youtube");
    $("kids").required = ids.includes("youtube");
    const names = sites.filter(site => ids.includes(site.id)).map(site => site.name);
    $("publish").textContent = names.length ? `Publish to ${names.join(", ").replace(/, ([^,]*)$/, " and $1")}` : "Publish";
    $("publish").disabled = !names.length;
    count();
}

function count() {
    const [title, description] = [$("title").value.trim(), $("description").value.trim()];
    const caption = title + (description ? "\n\n" + description : "");
    const captions = chosen().some(id => id !== "youtube");
    $("title-count").textContent = `${title.length} of 100`;
    $("description-count").textContent = captions ? `${caption.length} of 2,200 with the title` : `${description.length} of 5,000`;
}
$("title").oninput = $("description").oninput = count;

async function showVideos(select) {
    videos = await ask("/videos");
    const now = select ?? $("video").value;
    $("video").replaceChildren(...videos.length ? videos.map(v => make("option", { value: v.id, textContent: v.title ? `${v.title} (${new Date(v.changed).toLocaleDateString()})` : v.name.replaceAll("_", " ") })) : [make("option", { value: "", textContent: "No finished videos yet" })]);
    // The page of a finished video links here with its job.
    const wanted = videos.find(v => v.id === now) ?? videos.find(v => v.name === new URLSearchParams(location.search).get("job"));
    if (wanted) $("video").value = wanted.id;
    showVideo();
}

function showVideo() {
    const video = videos.find(v => v.id === $("video").value);
    $("player").hidden = !video;
    if (!video) return say($("facts"), "");
    const address = `${api}/videos/${video.id}/file`;
    if (!$("player").src.endsWith(address)) $("player").src = address;
    if (video.title && (!$("title").value || $("title").value === filledIn)) $("title").value = filledIn = video.title.slice(0, 100);
    count();
    say($("facts"), `${Math.round(video.seconds)} seconds, ${video.width} × ${video.height}, ${(video.bytes / 1e6).toFixed(1)} MB`);
}
$("video").onchange = showVideo;
$("add").onclick = async () => {
    try {
        const added = await ask("/videos", { path: $("path").value });
        $("path").value = "";
        say($("refusal"), "");
        await showVideos(added.id);
    } catch (error) { say($("refusal"), error.message); }
};
// Enter in the path field adds the file. It must never publish.
$("path").onkeydown = event => { if (event.key === "Enter") { event.preventDefault(); $("add").click(); } };

async function publish(again) {
    $("publish").disabled = $("again").disabled = true;
    say($("refusal"), "");
    $("again").hidden = true;
    try {
        await ask("/posts", {
            id: postId, video: $("video").value, sites: chosen(), again,
            details: { title: $("title").value, description: $("description").value, visibility: $("visibility").value, madeForKids: $("kids").value ? $("kids").value === "yes" : null, madeWithAi: $("ai").checked },
        });
        postId = crypto.randomUUID();
        $("title").value = $("description").value = "";
        await showPosts();
        $("posts").scrollIntoView({ block: "nearest" });
    } catch (error) {
        say($("refusal"), error.message);
        $("again").hidden = !error.alreadySent;
    }
    $("again").disabled = false;
    showOptions();
}
// Only the button publishes. Enter in a text field does nothing.
$("post").onsubmit = event => event.preventDefault();
$("publish").onclick = () => { if ($("post").reportValidity()) publish(false); };
$("post").onchange = () => { $("again").hidden = true; };
$("again").onclick = () => publish(true);

// What was sent

const words = {
    waiting: ["Waiting", ""], uploading: ["Sending", ""], processing: ["Almost there", ""], published: ["Published", "good"], needs_you: ["Finish in the app", "good"],
    failed: ["Failed", "bad"], stopped: ["Stopped", "quiet"], interrupted: ["Interrupted", "bad"], unsure: ["Not confirmed", "bad"],
};
const active = state => ["waiting", "uploading", "processing"].includes(state);

function outcomeRow(post, result) {
    const site = sites.find(s => s.id === result.site);
    const [word, colour] = words[result.state];
    const act = (what, query = "") => async () => { await ask(`/posts/${post.id}/${result.site}/${what}${query}`, {}); await showPosts(); };
    const actions = make("div", { className: "row" });
    if (result.link && ["published", "processing"].includes(result.state)) actions.append(link(result.link, "Open"));
    if (["waiting", "uploading"].includes(result.state)) actions.append(button("Stop", act("stop")));
    if (result.state === "needs_you") actions.append(button("Copy caption", () => navigator.clipboard.writeText(post.caption)));
    if (result.state === "failed" || result.state === "stopped") actions.append(button("Try again", act("retry")));
    if (result.state === "interrupted") actions.append(button("Continue", act("retry")));
    if (result.state === "unsure") actions.append(button("Check again", act("retry")), button("It isn't there, send it again", act("retry", "?fresh=true")));
    const what = make("div", { className: "what" }, make("span", { textContent: result.message }));
    if (result.state === "uploading") {
        const bar = make("progress", { max: 1, value: result.progress, ariaLabel: `Sent to ${site?.name}` });
        bars.set(post.id + result.site, bar);
        what.append(bar);
    }
    return make("div", { className: "outcome" }, make("strong", { textContent: site?.name ?? result.site }), make("span", { className: colour, textContent: word }), what, actions);
}

const bars = new Map();
let shown = "";
let lastCheck = 0;
async function showPosts() {
    const posts = await ask("/posts");
    const now = JSON.stringify(posts, (key, value) => key === "progress" ? undefined : value);
    if (now === shown) {
        // Only the bars move, so that a button doesn't change under the mouse.
        for (const post of posts) for (const result of post.sites) if (bars.has(post.id + result.site)) bars.get(post.id + result.site).value = result.progress;
    } else {
        bars.clear();
        shown = now;
        $("posts").replaceChildren(...posts.length ? posts.map(post => make("article", { className: "panel" },
            make("h3", { textContent: post.title }), make("p", { className: "quiet", textContent: `${post.video.replaceAll("_", " ")}, ${new Date(post.created).toLocaleString()}` }),
            ...post.sites.map(result => outcomeRow(post, result)))) : [make("p", { className: "quiet", textContent: "Nothing yet. Nothing is ever sent until you press Publish." })]);
    }
    // Once a minute, ask TikTok whether the newest waiting videos were posted from the app.
    if (Date.now() - lastCheck > 60000) {
        lastCheck = Date.now();
        for (const post of posts.slice(0, 5)) for (const result of post.sites) if (result.state === "needs_you") ask(`/posts/${post.id}/${result.site}/check`, {}).catch(() => { });
    }
    return posts.some(post => post.sites.some(result => active(result.state)));
}

async function follow() {
    let busy = false;
    try { busy = await showPosts(); } catch { }
    setTimeout(follow, busy ? 1000 : 4000);
}

const trouble = new URLSearchParams(location.search).get("trouble");
if (trouble) {
    say($("trouble"), trouble);
    history.replaceState(null, "", location.pathname);
}
await showSites();
await Promise.all([showVideos(), follow()]);
