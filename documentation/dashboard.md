# Dashboard

A few web pages that run on your own computer. So far there is one, **Characters**, where you put Balthazar and Octavius together and choose their voices.

## Start

1. Download `animator-windows-x64` from the latest finished run under Actions on GitHub and unpack it.
2. Double-click `start-dashboard.cmd`. The page opens in your browser.

Close the black window to stop it. Windows may warn about a program it does not know, because the package is not signed.

From the source instead, build the engine as the [README](../README.md) says and install the .NET 10 SDK. The same file then builds and starts the dashboard.

## Characters

- Balthazar has a hat, something on his face, a shirt, trousers and an extra. Each has six choices, or none.
- Octavius has a hat, something on his face and something at his neck. Each of his eight arms holds one thing, or nothing.
- The picture is drawn by the engine, so it is exactly what a video shows. Poses and moods are only for looking; they are not saved.
- The play buttons speak the same sentence in each voice. They are Kokoro's stock voices, nobody's clone.

**Save** writes `settings/cast.json`. New videos start with these looks and voices. Videos you already have keep theirs; to change one, edit `look` in its `project.json`.

## When you update

Unpack the new version, then copy the folder `settings` from the old one into it.

## If something is wrong

- *The address is already in use*: another program has port 8791. Copy `config.example.json` to `config.json` and change `dashboard.port`.
- *The engine is missing*: `engine\bin\animator.exe` is not there. Use the package, or build the engine.

Only this computer can open the pages, and web pages from elsewhere cannot send them commands.
