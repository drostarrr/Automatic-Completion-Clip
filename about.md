# Completion Recorder

Saves a video of your level completions - **only** when you beat the level, and **only** when you've turned recording on. No more digging through hours of failed attempts.

It works with **OBS Studio's Replay Buffer**: OBS keeps the last few minutes in memory, and when you win, this mod tells OBS to save it, then trims the clip down to just your winning attempt.

## Turning it on/off
- Press **Alt+F8** (change it in the mod settings), or
- Tap the **REC** button in the pause menu (red = on), or
- Flip **Record completions** in the mod settings.

Optional: **Always record demons** records every demon you beat, even when recording is off.

## Setup (one time)
1. In OBS: **Tools > WebSocket Server Settings** - tick *Enable WebSocket server*, click *Show Connect Info*, copy the password into this mod's settings.
2. In OBS: **Settings > Output > Replay Buffer** - tick *Enable Replay Buffer* and set *Maximum Replay Time* longer than your longest attempt plus 15 seconds (e.g. 300 seconds).
3. For trimming, install **ffmpeg** (or point the mod's *ffmpeg location* setting at `ffmpeg.exe`).

Clips are saved in your OBS recording folder as `Level Name - 1234 attempts - date.mkv`.

Practice-mode and start-position completions are never recorded.
