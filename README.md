# EasyRdp Manager

Run extra Windows profiles on your own PC, side by side, through local RDP. No manual setup.

> The app is in English, and switches to Portuguese by itself if your Windows is in Portuguese. You can change it in **Settings**.

![A Bee Swarm Simulator macro farming live in the Monitoring tab](prints/monitoring.png)

## Why this exists

Honestly? I was bored.

I wanted to leave my **Bee Swarm Simulator** macro running in a separate profile while I used my PC normally. Doing that with RDP is annoying: you download a bunch of stuff, then you still have to configure all of it. So I made an app that does it in a few clicks.

That's the whole story. There's no big plan behind it. It was made for Bee Swarm, but nothing in it depends on the game, so you can use it for other games and programs too.

## What it does

- **Installs and sets up RDP** for you, and checks if your Windows is compatible
- **Creates profiles** with a name, photo, password and resolution
- **Hides a profile without stopping your macro**, because its screen keeps being drawn
- **Monitoring:** every open profile live on one screen
- **Startup programs:** pick what opens by itself in each profile, and open the profile when your PC starts
- **Clones a profile** with the same files and programs
- **Shows CPU, GPU, RAM, disk space and uptime** for each profile
- **Light mode:** turns off useless Windows stuff, only inside that profile
- **Fully deletes a profile**, account and files included
- **Blocks other PCs**, so only your computer can open the profiles

**Profiles:** what each one is using, right on its card

![Profile list with CPU, GPU, RAM, disk and uptime](prints/profiles.png)

**Startup programs:** pick your macro once and it opens by itself

![Choosing a macro to open by itself](prints/startup-programs.png)

## How to use

1. Download `EasyRdpManager.exe` from **Releases**
2. Open it (it asks for administrator)
3. Click **Install everything** and wait
4. Go to **Profiles**, click **New profile**, then **Open**

The X button only hides the app. To really close it, right-click its icon near the clock.

## Requirements

- Windows 10 or 11, 64-bit, Intel or AMD (ARM doesn't work)
- Administrator rights
- Internet for the first install

## Read this first

- It uses [RDP Wrapper](https://github.com/stascorp/rdpwrap). **Your antivirus may complain about it**, and the app adds a Windows Defender exclusion for the RDP Wrapper folder.
- Running several sessions at once **may go against the Windows license**. Use it at your own risk.
- After a Windows update, RDP may stop working until a new config comes out. The app looks for it automatically.
- Every game has its own rules about macros and multiple accounts, and some anti-cheats don't work over RDP.
- Saved passwords stay on your PC, encrypted by Windows.

## Building

You need MinGW-w64 (`g++` and `windres` in your PATH).

```powershell
.\build.ps1
```

The app ends up in `dist\EasyRdpManager.exe`.

Some code, comments and file names are in Portuguese, because this was made by a Brazilian, with help from an AI assistant.

What changed in each version: [CHANGELOG.md](CHANGELOG.md)

## Credits

- [RDP Wrapper](https://github.com/stascorp/rdpwrap) by Stas'M
- RDP Wrapper configs by [sebaxakerhtc](https://github.com/sebaxakerhtc/rdpwrap.ini), [affinityv](https://github.com/affinityv/INI-RDPWRAP) and [asmtron](https://github.com/asmtron/rdpwrap)
- [Dear ImGui](https://github.com/ocornut/imgui)

Made by higola. Not affiliated with Roblox, Bee Swarm Simulator or Microsoft.
