# Voice Casting - Metamagic

Modifier words said with an incantation that change the cast: "magna ka zuka" is a stronger Sparks.

An add-on for [Voice Casting](https://github.com/ScrapPlus/Darkon47-Voice-Casting-Skyrim) (Skyrim SE/AE,
SKSE). It uses only Voice Casting's public API.

- `src/` the plugin's source
- `SKSE/` the files that ship in the mod's Data folder
- `VERSION` the add-on's version

## Building

This repository is a git submodule of Voice Casting at `submods/Metamagic` and is built by its CMake
project (`native/build.ps1`), which supplies `VoiceCastingAPI.h`, `VoiceCastingAddon.h` and
CommonLibSSE-NG. `build.ps1 -PackageAddons` there writes the release zip.
