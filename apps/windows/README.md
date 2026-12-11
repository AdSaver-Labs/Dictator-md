# Dictator-md for Windows

Native Windows 10/11 x64 app with microphone recording, offline whisper.cpp transcription, English/Bulgarian/Auto language selection, captured-target paste, transcript recovery, and a dark/yellow interface. No subscription or API key. This is the first functional Windows dictation release, not complete macOS feature parity.

## Install Without Building

1. Download `Dictator-md-windows-preview.zip` from [GitHub Releases](https://github.com/AdSaver-Labs/Dictator-md/releases/latest).
2. Extract **all** files to a permanent folder, then open `Dictator-md.exe`. Do not run it inside the zip. Close an older copy first.
3. In **Settings**, select **Download a model**. Choose **Small (190 MB)** for speed or **Medium (539 MB)** for higher accuracy, especially Bulgarian. Both are multilingual, downloaded from Hugging Face and SHA-256 verified before use. Alternatively, choose an existing whisper.cpp GGML `.bin` model. `.en` models cannot transcribe Bulgarian.
4. In Windows **Settings > Privacy & security > Microphone**, enable microphone access and **Let desktop apps access your microphone**. Choose your default input in **System > Sound > Input**.
5. Choose **F8**, **Right Alt**, or **Ctrl + Alt + Space** in Dictator-md Settings. No shortcut is required to launch the app. A conflict is reported without closing it or silently choosing a different key.
6. Click a text field in another app. Press the shortcut once, speak, then press again. The recording indicator changes to transcription progress. Right Alt is activated by a standalone tap/release, not an AltGr typing combination.

The **Start recording** button can also create a transcript inside Dictator-md without a global shortcut. **Copy transcript** and **History** provide recovery if an editor cannot accept an automatic paste.

The binary is not yet Authenticode-signed. Download only from the repository's release and compare the SHA-256 with the accompanying checksum. Do not disable Defender/SmartScreen globally. An organizational policy may require administrator approval for unsigned software.

## Controls and Data

- **Dictation:** language, start/stop, cancel, input level, progress, transcript, copy, retry after recognition failure.
- **History:** session transcripts, selection and copy, delete. Disk history is **off by default**; enable it explicitly in Settings. Existing saved history is retained when saving is switched off, and can be deleted with Clear history.
- **Settings:** model download/selection, shortcut, local-history setting, microphone privacy shortcut, link to latest release.
- **Tray:** open the app, select a shortcut, start/stop recording, quit.
- **Indicator:** nonactivating recording/progress window; click while recording to stop.

Models and preferences: `%LOCALAPPDATA%\Dictator-md`. Opt-in transcripts: `History` within that folder. Audio is held in RAM only; failed transcription audio can be retried during the session. A recording is limited to ten minutes, then transcribed automatically. No audio or transcript is uploaded. Only the explicit model-download action and the release-page link require internet.

The first transcription loads the model and will take longer. Subsequent dictations reuse it. CPU speed and model size determine latency. Select a larger multilingual model for better difficult-word recognition if your hardware permits it.

## Delivery Safety

The destination is captured **when recording begins**, not after recognition. Windows UI Automation restores the original field when the app exposes it. Native edit controls also preserve the original selection, provided their text has not changed. The app verifies the foreground window, process and focused field before sending Ctrl+V.

If the field closed, focus cannot be safely restored, the target is elevated/protected, or the user copied something newer, the app does not paste into another field. The transcript remains in the UI/session history. The transcript replaces the clipboard for normal automatic delivery; a newer manual copy is not overwritten. A submitted shortcut is not a universal proof that every third-party editor accepted it.

Password fields are excluded. Running Dictator-md as administrator to bypass another app's restrictions is not recommended.

## Build and Test

Install Git, CMake 3.24+, and Visual Studio with **Desktop development with C++**. Use Developer PowerShell:

```powershell
git clone --recurse-submodules https://github.com/AdSaver-Labs/Dictator-md.git
cd Dictator-md
cmake -S apps/windows -B build/windows -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/windows
ctest --test-dir build/windows --output-on-failure
.\build\windows\Dictator-md.exe
```

Visual Studio generator is also supported; use `--config Release`, `ctest -C Release`, and executables under `build/windows/Release/`.

CMake uses the existing pinned whisper.cpp submodule and a SHA-256-pinned miniaudio header. The C++ runtime is static; bundled recognition DLLs select a compatible optimized CPU backend at runtime. Keep those DLLs beside the executable. Do not change macOS code, bundle identity or signing for Windows development.

The CI test runner exercises repeated audio callback start/stop using miniaudio's null device, real Whisper transcription, external-process paste readback, changed-focus/closed-target/new-clipboard safety, and visible UI layout. A null device is **not a physical microphone test**. See [the hardware acceptance checklist](../../docs/WINDOWS_MANUAL_TESTING.md).

UI tests compile the same interface/controller with a separate test window identity and disposable profile. They never open the installed production app's preferences or history. Test executables and fixtures are not included in the release zip.

## Remaining Parity Gaps

The parity candidate adds Dashboard activity periods and a month calendar, searchable History, vocabulary hints and explicit corrections. Repeated capitalized terms from earlier transcripts can be reviewed and saved locally. This is vocabulary personalization, not model training.

Choose a single key in Settings and select Hold for hold/release or double-tap hands-free recording. Escape cancels key selection. Test international keyboards with their real AltGr combinations. Timing assertions in CI do not replace physical hardware tests.

Check and install update uses the official GitHub release digest, stages the Windows zip and preserves the previous binaries for rollback. It requires a writable application directory and permission to run the bundled PowerShell helper. No administrator privileges or policy bypass is requested.

Report a problem opens an optional public GitHub draft after confirmation. Only an allowlisted category is included. No automatic telemetry or crash-dump upload. Advanced Mac bilingual review, signed distribution and full visual parity are not claimed.
