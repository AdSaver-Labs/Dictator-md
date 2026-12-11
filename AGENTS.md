# AGENTS.md - Dictator MD

## Read This First

This file is the operating guide for AI agents working in this repository.

Before making changes, read:

1. `README.md` - product overview and public-facing setup.
2. `DOWNLOAD.md` - human download instructions.
3. `docs/UI_QUALITY_PROTOCOL.md` - UI verification rules.
4. `docs/WINDOWS_PORT_EXECUTION.md` - Windows status and direction.
5. `docs/WINDOWS_MANUAL_TESTING.md` - Windows tester checklist.
6. `docs/mobile/MOBILE_EXECUTION_PLAN.md` - mobile platform strategy.
7. `docs/PLATFORM_READINESS_BLUEPRINT.md` - current cross-platform audit and release gates.
8. `docs/RECOGNITION_QUALITY_PROTOCOL.md` - local vocabulary, correction and ASR verification rules.

## Project Purpose

Dictator MD is no longer only a local macOS dictation utility. Its long-term direction is a local/private voice platform for humans and agents:

- dictate anywhere on the computer;
- talk with one agent by voice;
- join open voice rooms/channels with multiple agents;
- create podcast-like conversations with agents;
- ground conversations in documents, transcripts, and project memory;
- preserve privacy-first, local-first behavior wherever possible.

## Engineering Owner

Codex owns the code implementation lane for this repository when working through the OpenClaw team.

Dexter remains operator/orchestrator. Alej remains product owner.

## Required Routing Gate

Before any meaningful Dictator MD code change through OpenClaw:

1. Confirm the active execution runtime is Codex/OpenAI Codex, or record why Codex is unavailable.
2. If Codex is unavailable, record the exact blocker in the active OpenClaw task before using a fallback.
3. Do not route Dictator MD implementation to Jacques, Hermes/Jack, QA, or any sub-agent/helper unless Alej explicitly approves that exact run.
4. Keep the proof package with the change: diff summary, tests/builds or blocker, privacy note, and current-dictation regression note.
5. Run `scripts/verify-codex-routing.sh` before claiming the repo is ready for OpenClaw-managed Dictator MD development.

## Local Mac Codex Compatibility

Alej may also run Codex locally on a Mac against this same repository.

Local Mac Codex work is allowed and should follow this file as normal repo guidance. These OpenClaw routing rules do not install hooks, block commits, change remotes, or prevent local Mac Codex from implementing and pushing changes.

To avoid collisions between the VPS/OpenClaw clone and Alej's Mac clone:

1. Pull or rebase from `origin/main` before starting work.
2. Keep each change small and push promptly after verification.
3. If Git rejects a push because the other environment pushed first, fetch and rebase instead of force-pushing.
4. Never use force-push or destructive resets unless Alej explicitly approves.
5. Mention in the completion summary whether the work was done from OpenClaw/Codex or local Mac Codex.

## Current Product Invariant

Do not break the current dictation product:

- macOS menu bar app;
- microphone and accessibility permissions;
- global hotkey/toggle;
- local Whisper.cpp transcription;
- text insertion into any app;
- privacy-first/no-telemetry behavior.

Any voice-platform expansion must preserve this working core.

For focus/insertion changes, also read `docs/DICTATION_COMPATIBILITY.md` and run
`make live-insertion-smoke` on a Mac with Accessibility permission. This opens
disposable external editors and checks real delivered text. A build, grep-based
contract check, or posted Cmd-V event alone is not delivery proof. Do not make a
captured destination depend on the latest mouse click or an elapsed recording
timeout. Keep stable signing and retain failed/unverified transcripts for recovery.

## Current Platform Status

### macOS

macOS is the primary working product.

Working:

- SwiftUI app.
- Local whisper.cpp transcription.
- Microphone capture.
- Accessibility-based hotkey/text insertion.
- Floating node.
- History/statistics/vocabulary.
- GitHub Release DMG.
- In-app GitHub release updater.

Release asset:

- `Dictator-md.dmg`

### Error reporting standard

Offer recoverable operational failures a nonblocking, optional reporting action. Never steal the dictation destination's focus. Use allowlisted categories; do not attach transcripts, clipboard, audio, paths, identifiers or raw logs. Explain the destination and visibility, require affirmative consent before opening an external draft, and let the user review and submit it. Never send on dismissal. Do not treat cancellation or protected-field refusal as a crash.

### Windows

Windows now has a functional local dictation path, with hardware acceptance and full Mac feature parity tracked separately.

Working:

- Native Win32 app window and tray support.
- Manual hotkey setup after launch.
- Foreground/focused-window capture.
- WASAPI microphone capture through pinned miniaudio.
- Local whisper.cpp inference on a background worker; multilingual model download with pinned SHA-256.
- English/Bulgarian/Auto selection, toggle recording, cancel, input level/progress and transcript recovery.
- Original-target clipboard plus `SendInput` delivery, with UI Automation on a persistent MTA worker and native-edit safeguards.
- Dictation/History/Settings UI, opt-in disk history, DPI-aware sizing and nonactivating recording indicator.
- GitHub Release zip artifact.

Not working yet:

- Mac analytics/vocabulary learning and advanced bilingual review parity.
- Push-to-talk/custom key recorder (Windows currently uses toggle shortcuts).
- Signed installer and automatic updater (the current release button opens GitHub).

Release asset:

- `Dictator-md-windows-preview.zip`

Do not describe automated null-device tests as physical microphone proof, or native-editor delivery as universal compatibility. Keep recovery available. Do not call UI Automation providers on the window thread or change macOS code/signing to fix Windows.

### Mobile

iOS and Android are scaffolds only.

Current source:

- `core/` shared schemas and portable language/correction/memory contracts.
- `apps/ios/` main app plus keyboard extension scaffold.
- `apps/android/` main app plus `InputMethodService` keyboard scaffold.

Do not describe iOS or Android as downloadable or production-ready until real signed builds exist and have been tested on devices.

iOS must respect Apple's platform limitations: Dictator-md cannot replace Apple's system dictation key globally. Android should use a custom IME for text-field insertion.

## Human Download Contract

Humans should not need to build from source.

Point them to:

- `DOWNLOAD.md`
- https://github.com/AdSaver-Labs/Dictator-md/releases/latest

Use these exact asset names:

- macOS: `Dictator-md.dmg`
- Windows preview: `Dictator-md-windows-preview.zip`

If an agent changes release packaging, it must update:

- `DOWNLOAD.md`
- `README.md`
- `.github/workflows/release.yml`
- the relevant platform README under `apps/`

## Architecture Direction

Prefer incremental modules over broad rewrites:

1. `Dictation Mode` - existing local transcription flow.
2. `Voice Console` - live voice conversation with one agent.
3. `Voice Rooms` - multi-agent open conversation spaces.
4. `Study / Podcast Mode` - source-grounded brief, debate, critique, deep dive, and human-joins-live sessions.
5. `Adapters` - OpenClaw, Codex, Hermes/Jack, MCP, HTTP, CLI, and local mock adapters.

Keep agent adapters pluggable. Do not hardcode Dexter, OpenClaw, or any single provider as the only supported participant.

## Implementation Rules

- Inspect existing code before editing.
- Keep changes small and reversible.
- Add or update tests with behavior changes.
- Run the relevant build/test command before claiming completion.
- Document architecture decisions for major module boundaries.
- Keep local/offline and cloud/agent-connected modes clearly separated.
- Do not store sensitive audio/transcripts without explicit settings and user control.
- Do not add external services as required dependencies without approval.

## Verification Commands

Use the smallest relevant set, then report exactly what passed or why it could not run.

macOS build:

```bash
make app
```

Install local macOS build:

```bash
make install-local
```

UI checks:

```bash
make node-smoke
make history-smoke
make ui-smoke
make dashboard-resize-smoke
```

Windows build is verified by GitHub Actions on `windows-latest`. Do not claim a Windows build passes unless the Windows CI/release job passed or a real Windows machine built it successfully.

Mobile scaffold verification:

```bash
scripts/verify-mobile-scaffolds.sh
scripts/verify-platform-contracts.sh
```

## Release Rules

When publishing a user-visible release:

1. Bump `CFBundleShortVersionString` and `CFBundleVersion` in `DictatorMD/Info.plist`.
2. Commit and push `main`.
3. Tag the same version as `vX.Y.Z`.
4. Push the tag.
5. Confirm GitHub Actions finished successfully.
6. Confirm the release contains the expected assets:
   - `Dictator-md.dmg`
   - `Dictator-md.dmg.sha256`
   - `Dictator-md-windows-preview.zip`
   - `Dictator-md-windows-preview.zip.sha256`

Do not tell users an update is available until the GitHub Release assets are uploaded.

## Git Safety

This repo may be edited from multiple environments, including local Mac Codex and VPS/OpenClaw.

Before pushing:

```bash
git fetch origin main
git rebase origin/main
```

If push is rejected, fetch and rebase. Never force-push unless Alej explicitly approves.

## First Preferred Slice

If no narrower task is specified, start with:

1. Define a `VoiceSession` domain model.
2. Add a local transcript/session store abstraction.
3. Add a mock agent adapter.
4. Add a minimal Voice Console path separate from the current dictation flow.
5. Verify the existing dictation flow still builds and behaves as before.

## Proof Standard

Completion requires:

- code diff summary;
- test/build output or exact blocker;
- privacy-impact note;
- regression note for current dictation behavior;
- next smallest proof step.
