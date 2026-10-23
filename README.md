# Church Studio UI

A calmer interface for OBS Studio, made for church live streams and useful for any small production team. It's a plugin, plus a theme, for the official OBS Studio. OBS itself stays unchanged:
- your settings, scenes and profiles stay;
- YouTube's Connect Account stays;
- NDI (DistroAV) stays;
- OBS keeps updating normally.

Uninstall it and OBS is exactly as it was.

![Church Studio UI with the Mixing Console docked](docs/screenshot.png)

## What it adds

- **Top bar** in the empty end of OBS's menu row. It has:
  - **Go live**, which checks the stream first (sound going out, no black camera or NDI feed, a stream key, auto-reconnect);
  - **Record**, Virtual camera and Replay buffer;
  - **Layout**, Mixer and **Sound desk** (with the Mixing Console);
  - **Studio mode** and Settings.

  Red always means what goes out or records, blue means Preview.
- **Scene cards:** each scene's live picture, name, group colour and 1–9 key. The **Live** and **Preview** tags show what's on air.
- **Sources** with the picked source's main setting inline: camera, mic, file, browser address, text or NDI source.
- **Five layouts:** Full, Sound, Picture, Split and Quad. Each keeps the sizes you dragged, and **Reset this layout** puts its own back.
- **Multiview panel** in the same look. While any Multiview is open, OBS's two big screens step aside. They come back when it closes.
- **Audio Mixer** as console strips, with **Going out** (the loudness of the stream, aim for about −14 LUFS) and **Mic clean-up…**.
- **Stream health** light while live, and **Mark** for YouTube chapters.
- Options are in **Tools → Studio**.

The **[Mixing Console](https://github.com/flyhighbarney/church-studio-mixing-console)** is a separate plugin: a DAW-style mixer with every input of your audio interface as a track. Install it too, and the top bar's **Sound desk** button opens it.

## Install

1. You need OBS Studio 31.1 or newer from [obsproject.com](https://obsproject.com). It's tested on 32.2.2.
2. Close OBS.
3. Download `ChurchStudioUI-Setup-<version>.exe` from [Releases](https://github.com/flyhighbarney/church-studio-ui/releases) and run it. Windows asks for admin rights, because the plugin goes to `C:\ProgramData\obs-studio\plugins\studio-ui`, where installed OBS looks for plugins.
4. Start OBS.

The installer can switch OBS to the Studio theme (on by default; Settings → Appearance changes it back). Uninstalling (Settings → Apps) puts back the theme you had.

**Church Studio Portable**, on the same Releases page, is a ready-to-run portable OBS. It holds:
- the official OBS Studio 32.2.2, unchanged;
- DistroAV (NDI);
- this plugin, the Mixing Console and the theme.

Unzip it and run `bin\64bit\obs64.exe`. It keeps its settings in its own folder, so it doesn't touch an installed OBS. For NDI, install the [NDI 6 Runtime](https://ndi.video/tools/).

Church Studio UI won't load next to the Church Control plugin of the full Church Studio, which already has this interface. The installer warns about it.

## Build

Windows, Visual Studio 2022 or newer, CMake 3.28 or newer. Based on [obs-plugintemplate](https://github.com/obsproject/obs-plugintemplate); OBS sources, obs-deps and Qt are downloaded into `.deps` by the first configure.

```
cmake --preset windows-x64
cmake --build --preset windows-x64 --config Release
```

To make the installer (needs Inno Setup 6, `winget install JRSoftware.InnoSetup`), run `installer\build.ps1`. It builds the plugin, then writes the installer, a source zip and `SHA256SUMS.txt` to `installer\output\`.

Installer test options:
- `/DIR=<folder>`: the plugin folder;
- `/CONFIGDIR=<folder>`: OBS's settings folder;
- `/CURRENTUSER`: no admin rights.

With these you can try it without touching an installed OBS. OBS also reads `OBS_PLUGINS_PATH` and `OBS_PLUGINS_DATA_PATH` from the environment.

## Licence

GPL-2.0-or-later, see `LICENSE`. The Onest font is under the SIL Open Font Licence (`data/fonts/Onest-OFL.txt`). `theme/Studio.ovt` is a variant of OBS's Yami theme.

Not affiliated with or endorsed by the OBS Project. OBS and OBS Studio are trademarks of Lain Bailey.
