<img src="https://raw.githubusercontent.com/LunarWerxs/GPU265/main/assets/readme.webp" alt="GPU265 Ultraviolet: a cheerful piece of film pulls a tape measure tight around its waist." width="100%">

# GPU265 for OBS Studio

Small, good-looking recordings straight out of OBS. This add-on records your screen as H.265 with [GPU265](https://github.com/LunarWerxs/GPU265), the encoder that does its thinking on your graphics card instead of your processor. For recording to a file, not for streaming.

**[Windows](https://github.com/LunarWerxs/gpu265-obs/releases/latest/download/gpu265-obs-windows-x64.zip)** · **[Linux](https://github.com/LunarWerxs/gpu265-obs/releases/latest/download/gpu265-obs-linux-x64.tar.gz)** · [Website](https://gpu265.lunarwerx.com/obs/) · [Put it in](#put-it-in)

## You need

- OBS Studio 30 or newer, on Windows or Linux (tried in 30.2.3 and 33.0.3)
- An NVIDIA GTX 16, RTX 20, 30, 40 or 50 series card with a current driver, with about 2.5 GB of its memory free for 1080p
- The GPU265 library: [Windows](https://github.com/LunarWerxs/GPU265/releases/latest/download/gpu265-library-windows-x64.zip) or [Linux](https://github.com/LunarWerxs/GPU265/releases/latest/download/gpu265-library-linux-x64.tar.gz)

## Put it in

1. Close OBS.
2. Unpack this add-on, and put its folder `gpu265-obs` into `C:\ProgramData\obs-studio\plugins`. Linux: into `~/.config/obs-studio/plugins`. If there is no `plugins` folder, make one.
3. From the GPU265 library, copy `gpu265.dll` (Linux: `libgpu265.so`) into `gpu265-obs/bin/64bit`, beside the add-on.
4. Start OBS. Settings, Output, Output Mode **Advanced**, tab **Recording**, Video Encoder: **GPU265 Ultraviolet**.

## Settings

- **Quality (CRF):** lower looks better and makes a larger file. 20 to begin with; 18 to 24 suits most recordings.
- **Preset:** `Faster` is the lightest on the card, `Small` makes the smallest files with twice the work.

## Good to know

- It shares the card with your game. `Faster` recorded 1080p at 60 frames a second on an RTX 4070 Ti without dropping one, while other work kept the card 99% busy. `Small` dropped some there in HDR, even at 30. If OBS reports skipped frames, choose `Faster`.
- How many frames a game itself loses is not measured. If yours suffers, the NVENC encoder that comes with OBS runs on a separate chip.
- It works by quality and has no bit rate, and it needs a moment to look ahead. That does not suit streaming.
- No GPU265 in the list? Help, Log Files, View Current Log: the line that starts with `[gpu265]` says why.
- Color Range (Settings, Advanced) must be Limited, which it is unless you changed it.

## Build it

Linux: `cmake -B build && cmake --build build`, with the OBS development files installed. Windows: `build_windows.sh` in a Git Bash.

## License

This add-on is free software under the [GNU GPL, version 2 or later](LICENSE), with permission to work with the GPU265 library. The library is not part of it and has its own terms: free for people, schools and organisations below US$1 million of yearly revenue. Not connected with the OBS Project or NVIDIA.
