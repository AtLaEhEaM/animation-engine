# Dashboard

Web pages that run on your own computer. You give a topic, watch the video being made, and publish it.

## Start

1. Download `animator-windows-x64` from the latest finished run under Actions on GitHub and unpack it.
2. Double-click `start-dashboard.cmd`. The pages open in your browser.

A second window opens, the **video service**. It makes the videos. The first time it gets what it needs, which takes several minutes: Python packages (into `.venv` in this folder) and the voices, 350 MB. If you have no Python from 3.11 to 3.13, it offers to install 3.13. The pages go on by themselves when it is ready.

Close a window to stop that part. You can close the dashboard while a video is being made. If you close the video service, a video goes on where it stopped at the next start. Windows may warn about a program it does not know, because the package is not signed.

From the source instead, build the engine as the [README](../README.md) says and install the .NET 10 SDK. The same file then builds and starts the dashboard.

## Make a video

1. **New video**: choose the kind of video and type what it is about. Paste facts under **Notes** if it should use yours. Everything else is optional. Choose vertical for Shorts, Reels and TikTok.
2. Its page shows each step as it happens. Where you asked for it, it stops and asks you. With "No", say what should be different.
3. When it is finished, press play. **Publish** takes it to the Publish page.

The kinds are an absurd accusation (the usual one, with Balthazar and Octavius), an explanation, an invented story, a true story, a list, instructions, a product clip, news, and **My own kind**, which you describe in your own words. Each has a cast that suits it. You can change who is in it (both, one of them, or only a voice with pictures), the length (30 seconds to 5 minutes), the colours, the music, whether everything has to be true and whether they swear. The voices speak English.

To show your own product, logo or photo, add it under Library as a PNG with a clear background, with a name such as `prop.moon_mug`, and approve it. When a video speaks of a moon mug, it shows that picture.

Below the player is the script. The ▶ button at a part jumps there, and "Make a new picture" draws only that part anew. To compare two versions, choose the second one beside "next to". "Do again" at a step repeats it and what depends on it. At the voices, it records every line anew, so it sounds a little different.

**Download** below the player saves the final video. Untick **Sound effects** or **Background music** to leave them out; the voices always stay. The sound is then mixed again, which takes a few seconds, and is as loud as before.

**Delete** removes a video and all its files from this computer, after asking. A video that is being made has to be cancelled first. What was published stays online.

A failed video says why. "Try again" goes on from there; finished steps are kept. What the steps do is in [the pipeline guide](pipeline.md).

## Library

The tabs **Images** and **Sound effects** show everything that videos can use. A number at a tab says how much waits for your review.

If a video needs something that has no drawing, it shows the word instead. When no video is being made, the model draws it and names it. Then it checks its own drawing: it has to recognise it among other things. What it recognises goes into the library, and new videos use it. What it does not waits for you, so that you can approve it, reject it or have it drawn again. Finished videos do not change.

The model sees the shapes as text and not the picture, so bad drawings can get through. **Remove** takes one out, and it stays out; under "Removed drawings" you can put it back. Two switches turn the drawing or the model's review off. The model makes no sounds of its own.

You can also add files: PNG pictures and WAV or OGG sounds, or have an image model draw a picture if you set one up in Settings. Each file is checked and then waits until you approve it. A new file under an existing name becomes its next version; older videos keep theirs.

The tab **Filters** has a switch for each filter that redraws the whole picture of a video. **Hand-drawn** gives rough ink lines that move a little, warm paint and hatching. **Splats** makes large, soft, stretched blobs of colour, as in a Gaussian splat scene, so that shapes become abstract while letters stay sharp. With both on, the splats are made from the hand-drawn picture. A picture below the switches shows the result. What is on counts for every video whose timeline is made after that. For a finished video, open it and press "Do again" beside Timeline. Filters need a graphics card; without one the video is made without them, with a warning.

## System prompts

Everything that the language model is told, in the order of the steps. The page reads it from the program itself, so it always shows what is used now. Yellow words are filled in for each video, and a box marked "If" is only sent when that is so. "What was sent last" has the whole text of the newest video.

**Edit** changes a prompt. Words in `<< >>` are the yellow ones: move them or leave them out, but do not rename them. The model still has to answer in the same form, so keep the names of its fields. A change counts for every step that starts after you save it; finished steps of older videos stay as they are. An update of the engine keeps your version, and the page says so if the built-in prompt has changed since. If your version can no longer be used, the built-in one is, and the video's log says why. **Reset to the built-in prompt** removes your version.

## Settings

The top shows what is ready and what is missing. Below are the language model, where facts come from, who draws, and where new videos stop for you. They are saved in `config.json`.

## Characters

- Balthazar has a hat, something on his face, a shirt, trousers and an extra. Each has six choices, or none.
- Octavius has a hat, something on his face and something at his neck. Each of his eight arms holds one thing, or nothing.
- The picture is drawn by the engine, so it is exactly what a video shows. Poses and moods are only for looking; they are not saved.
- The play buttons speak the same sentence in each voice. They are Kokoro's stock voices, nobody's clone.

**Save** writes `settings/cast.json`. New videos start with these looks and voices. Videos you already have keep theirs; to change one, edit `look` in its `project.json`.

## When you update

Unpack the new version, then copy these from the old one into it: the folders `settings`, `jobs`, `database` and `notes`, and the file `config.json`. To save the download, also copy `tools\kokoro`. Drawings by the model are in `database`. Files that you added are in `assets`; add them again.

## If something is wrong

- *The address is already in use*: another program has port 8791. Copy `config.example.json` to `config.json` and change `dashboard.port`.
- *The video service is not running*: press "Start it" and look at its window. It says what is missing.
- *The engine is missing*: `engine\bin\animator.exe` is not there. Use the package, or build the engine.

Only this computer can open the pages, and web pages from elsewhere cannot send them commands.
