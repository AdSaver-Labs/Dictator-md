# Dictator-md Windows Port Execution

Status: Windows local recording/transcription implementation replaces the placeholder scaffold. The macOS app remains the reference for complete product parity.

The Windows version should not be a rushed rewrite. It should share product behavior with macOS while using native Windows APIs for the parts that must feel system-level.

## Target MVP

1. Tray application named Dictator-md.
2. Global push-to-talk hotkey.
3. Toggle mode for long dictation.
4. Local microphone capture.
5. Local Whisper transcription through whisper.cpp.
6. Active-window text insertion.
7. Clipboard paste fallback.
8. History, vocabulary, and language settings.
9. English/Bulgarian language profiles.
10. No cloud requirement.

## Native Windows Responsibilities

The Windows shell owns:
- System tray UI.
- Global hotkey registration.
- Microphone device selection.
- Active foreground window tracking.
- Text insertion into the focused control.
- Installer and auto-start option.

Likely APIs:
- `RegisterHotKey` for global hotkeys.
- WASAPI for microphone capture.
- `GetForegroundWindow` and UI Automation for target detection.
- Clipboard plus `SendInput` for reliable paste.
- Optional UI Automation `ValuePattern`/`TextPattern` for direct insertion where supported.

## Shared Core Candidates

Move these concepts out of macOS-only Swift over time:
- Text correction rules.
- Custom term protection.
- Repetition collapse.
- Language guardrails.
- Learned vocabulary ranking.
- History schema.
- Model metadata and download catalog.
- Prosody analysis logic.

The first shared-core extraction can be language-neutral data and tests, not a full rewrite:
- `schemas/history.schema.json`
- `schemas/settings.schema.json`
- `docs/core-behavior.md`
- cross-platform correction test fixtures

## First Implementation Path

Phase 1: Desktop contract
- Document the exact dictation pipeline from macOS.
- Add portable JSON schemas for history/settings/vocabulary.
- Add correction fixtures for English and Bulgarian.

Phase 2: Windows prototype
- Build a minimal tray app.
- Capture audio.
- Run local whisper.cpp inference.
- Paste into Notepad and browser fields.

Phase 3: Product parity
- Add settings window.
- Add model manager.
- Add history/vocabulary.
- Add floating status node or tray mini-panel.

Phase 4: Packaging
- Build installer.
- Add Windows code signing plan.
- Add GitHub Actions build.
- Add release artifacts.

## Non-Negotiable Reliability Rules

- Never ship a Windows build that only copies text without attempting insertion.
- Always preserve the target window captured at recording start.
- Always keep a clipboard paste fallback.
- Do not block dictation on UI polish.
- Do not start mobile work before the shared history/vocabulary schema is stable.

## December 2026 Implementation

Implemented from local Mac Codex in `apps/windows`, without changing the Mac recognition, paste, hotkey, permissions or signing code:

- Native visible dark/yellow window, Dictation/History/Settings navigation, model selection/download, manual shortcut setup after launch, optional persisted history and tray controls.
- WASAPI input through hash-pinned miniaudio, resampled to mono 16 kHz, bounded ten-minute capture and input-level feedback. No audio files are saved.
- Existing whisper.cpp submodule runs on a joined background worker with cancellation, model reuse, explicit non-translation, EN/BG/Auto settings, Unicode-safe file loading, and compatible CPU backend selection.
- The model download is explicitly initiated, streamed to a partial file, bounded by expected size, SHA-256 verified and atomically moved into place. There is no cloud transcription.
- The original destination is frozen at recording start. Native fields guard original text/selection; UI Automation fields guard identity/value/document when exposed. Closed/changed/protected targets and a newer manual clipboard copy prevent blind pasting. Text remains available in the app.
- UI Automation stays on a persistent MTA worker with provider timeouts. Its originating apartment must outlive captured elements. Waiting callers service sent Windows activation/clipboard messages without reentering queued recording commands.
- The indicator is a separate nonactivating window; it never becomes the paste destination. A named mutex prevents duplicate instances.

### Release Gates

Windows CI must pass native build, dependency checks, repeated null-device audio lifecycle, invalid-input/silence/missing-model guards, selectable shortcut registration, Unicode round trips, external-process actual paste readback, changed-focus/closed-target/new-clipboard protections, visible UI launch/layout and real local ASR-to-editor tests. UI captures must be visually inspected. These are not physical microphone or universal third-party-editor proof.

Package the executable **and all bundled recognition DLLs**, licenses and human setup instructions. Static MSVC runtime means no separate Visual C++ redistributable is required; recognition DLLs still must remain beside the executable. Do not ship source-only instructions to normal users.

### Remaining Parity

Hardware/AltGr-layout acceptance, browser/Electron app matrix, Mac statistics/vocabulary/advanced recognition policy, push-to-talk/custom key capture, signed installer, automatic updating and optional GPU acceleration remain separate work. Do not silently substitute a different shortcut or claim those features are already shipped.
