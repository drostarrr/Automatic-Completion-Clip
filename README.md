# Completion Recorder (Geometry Dash / Geode mod)

Records **only your level completions**, and only when you switch recording on.

How it works: OBS's *Replay Buffer* constantly keeps the last few minutes in memory (nothing is written to disk). When you beat a level with recording ON, the mod keeps going for 14 seconds (end animation + ~10 s of your reaction), tells OBS to save the buffer, then uses ffmpeg to cut the clip so it starts right before your winning attempt. Deaths are never saved.

- Toggle: **Alt+F8**, the **REC** button in the pause menu, or the mod settings
- Optional: *Always record demons*
- Skips practice mode and start-position runs
- Platformer levels: respawning at a checkpoint keeps the same run, so the clip covers the whole run

---

## 1. Build the mod (easiest: GitHub, no installs)

1. Make a free GitHub account and create a **new repository** (any name, e.g. `completion-recorder`).
2. Upload **everything in this folder** — including the hidden `.github` folder. (Tip: on GitHub's "uploading an existing file" page you can drag the whole folder in. If `.github` doesn't come along, create the file `.github/workflows/build.yml` by hand and paste its contents in.)
3. Open the **Actions** tab. A "Build Geode Mod" run starts automatically (takes ~5–10 min).
4. When it turns green, open the run and download **Build Output** at the bottom. Unzip it to get `me.completion-recorder.geode`.

### Or build locally
Install the Geode SDK + CLI (https://docs.geode-sdk.org/getting-started/), then in this folder run `geode build`.

## 2. Install it

Copy `me.completion-recorder.geode` into Geometry Dash's `geode/mods` folder (Steam: right-click GD → Manage → Browse local files → `geode/mods`). Restart the game. It requires the **Node IDs** mod, which Geode will offer to install.

## 3. Set up OBS (one time)

1. **Capture GD:** add a *Game Capture* (or *Window Capture*) source for Geometry Dash, plus your desktop audio.
2. **WebSocket:** *Tools → WebSocket Server Settings* → tick **Enable WebSocket server** → **Show Connect Info** → copy the password.
3. **Replay Buffer:** *Settings → Output → Replay Buffer* → tick **Enable Replay Buffer** and set **Maximum Replay Time** longer than your longest attempt plus 15 seconds for the reaction (300 s covers almost every classic level; give long platformers more). The mod starts the buffer for you.
4. *(Optional, for tighter cuts)* *Settings → Output → Recording* → set the keyframe interval to 1–2 s.

## 4. Set up the mod

In GD: Geode button → Completion Recorder → ⚙ settings:
- **OBS WebSocket password** — paste it from step 3.2.
- **ffmpeg location** — needed for trimming. Easiest on Windows: open a terminal and run `winget install ffmpeg`, then restart GD. Or download ffmpeg and paste the full path to `ffmpeg.exe` here. Without ffmpeg, clips still save, just untrimmed (they'll include the end of earlier attempts).

Then press **Alt+F8** (you'll see "Completion recording ON"), go beat something hard, and the clip lands in your OBS recordings folder as:

```
Bloodbath - 1234 attempts - 2026-12-04 21-30-00.mkv
```

## Settings

| Setting | Default | What it does |
|---|---|---|
| Record completions | off | The main on/off switch |
| Toggle recording | Alt+F8 | Keybind for the switch |
| Always record demons | off | Record demons even when the switch is off |
| OBS address / port / password | 127.0.0.1 / 4455 / — | How to reach OBS |
| Keep recording after win | 14 s | End animation (~4 s) + ~10 s of your reaction |
| Trim to the winning attempt | on | Cut out earlier deaths (needs ffmpeg) |
| Seconds before the attempt | 1 s | Padding kept before the run starts |
| ffmpeg location | (PATH) | Path to ffmpeg.exe if it isn't on PATH |
| Keep untrimmed copy | off | Also keep OBS's full replay |

## Troubleshooting

- **"couldn't connect to OBS"** — OBS isn't open, or the WebSocket server isn't enabled.
- **"OBS rejected the WebSocket password"** — re-copy it from *Show Connect Info*.
- **"Replay Buffer wasn't running" / "couldn't start the Replay Buffer"** — enable Replay Buffer in OBS's Output settings.
- **"Saved untrimmed (ffmpeg not found)"** — install ffmpeg or set *ffmpeg location*.
- **Clip starts partway into the run** — your Replay Buffer max time is shorter than the attempt; raise it.
- **Black video** — that's an OBS capture problem; try Window Capture instead of Game Capture.

Supports Windows and macOS (Geode 6.1, GD 2.2091). Mobile isn't supported because it needs OBS.

## Code layout

- `src/main.cpp` — Geode hooks (level start/reset/complete, pause-menu button, keybind)
- `src/Recorder.cpp` — saving, trimming, naming the clip
- `src/obs/ObsClient.cpp` — small built-in obs-websocket v5 client (WebSocket + password auth)
- `src/Process.cpp` — runs ffmpeg without popping up a console window
