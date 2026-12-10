# Download Dictator-md

This page is for people who just want to download and run the app.

## macOS

The macOS app is the current main product.

1. Open the latest release:
   https://github.com/AdSaver-Labs/Dictator-md/releases/latest
2. Download `Dictator-md.dmg`.
3. Open the DMG.
4. Drag `Dictator-md.app` into Applications.
5. Open Dictator-md from Applications.

macOS may block the first launch because the app is not notarized yet.

If that happens:

1. Try opening Dictator-md once.
2. Open System Settings.
3. Go to Privacy & Security.
4. Scroll down and click Open Anyway for Dictator-md.
5. Open Dictator-md again.

After launch, grant:

- Microphone access, for recording your voice.
- Accessibility access, for global hotkey and text insertion.

## Windows

Windows 10/11 x64 now has real microphone recording and offline transcription. The zip keeps its existing `windows-preview` name for download compatibility; this is not full Mac feature parity.

1. Open the latest release:
   https://github.com/AdSaver-Labs/Dictator-md/releases/latest
2. Download `Dictator-md-windows-preview.zip`.
3. Extract the zip.
4. Run `Dictator-md.exe`.

The Windows preview opens a normal app window first. If you do not see it, check the taskbar and the Windows tray overflow menu near the clock.

5. In **Settings**, click **Download a model**: Small (190 MB) favors speed; Medium (539 MB) favors accuracy, especially Bulgarian. Wait for verification, or select an existing multilingual whisper.cpp `.bin` model.
6. Allow desktop microphone access in Windows Settings and select the correct default input under Sound.
7. Choose **Right Alt**, **F8**, or **Ctrl + Alt + Space** in the app. This is optional until you want global dictation.
8. Click the intended text field, press the shortcut once, speak, then press it again. The transcript is also available in Dictation and History if automatic paste fails.

No subscription, API key, developer tools or agent is required. Disk history is opt-in. The app is currently unsigned: use only the official release, verify its checksum, and do not disable your security software globally.

See [Windows setup and limitations](apps/windows/README.md). Windows currently uses toggle recording and manual release downloads; Mac analytics, vocabulary learning and the automatic updater are not yet ported.

## Build From Source

Use this path only if you are a developer.

```bash
git clone --recurse-submodules https://github.com/AdSaver-Labs/Dictator-md.git
cd Dictator-md
```

For macOS:

```bash
./scripts/build-whisper.sh
make app
make install-local
```

For Windows, see:

- `apps/windows/README.md`
- `docs/WINDOWS_MANUAL_TESTING.md`

## Which File Should I Download?

| Platform | Download |
| --- | --- |
| macOS | `Dictator-md.dmg` |
| Windows | `Dictator-md-windows-preview.zip` |
| iOS | Not available yet |
| Android | Not available yet |

If you are not sure which file to download, use the table above.
