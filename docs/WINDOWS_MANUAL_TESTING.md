# Windows Acceptance Tests

Use the packaged release, not a source-code zip. Installation instructions are in [apps/windows/README.md](../apps/windows/README.md). No Visual Studio or agent is needed for normal use.

## Hardware Check

1. Open the app with no model or shortcut configured. All three pages must work; recording must show a setup message, not crash.
2. Download the multilingual model. Cancel once, retry, and confirm only a verified complete model becomes selectable.
3. Select the Windows default microphone and allow desktop-app microphone access. Record from Dictation. The input meter must respond to actual speech.
4. Stop, confirm actual words appear, and use Ctrl+C in the transcript or Copy transcript.
5. Choose a shortcut in Settings. Close/reopen the app and confirm the explicit choice persists. An unavailable shortcut must not prevent launch.
6. Repeat at least ten short recordings, then a one-minute recording. Check for crashes, truncation and stale text from previous recordings.
7. Cancel a recording and a transcription. Neither may paste cancelled text. Close during recording/processing and confirm the cancellation prompt works.
8. Disconnect/disable the microphone during capture. Confirm the app stops safely; no other text is lost.

## Language Checks

Use **English**, then **Bulgarian**, then **Auto**:

- Please ask Hermes to review the GitHub changes and check PostgreSQL.
- Днес в Благоевград обсъждахме новия проект и следващите задачи.
- Помоли Hermes да провери промените в GitHub.

Report the exact transcript and model name. Recognition of every specialist word and mixed-language phrase is not guaranteed. Manual modes must transcribe, not translate. Auto on Windows uses Whisper detection; it does not yet have all the Mac review safeguards.

## Delivery Matrix

Repeat recording in Notepad, Chrome URL bar, a browser textarea/contenteditable field, Telegram, VS Code, and the friend's actual agent/chat app. Verify visible text, not just a sound.

For each destination test:

- Remain in the original field until completion.
- Switch to another app while transcription runs. The other app must never receive the text.
- Close the original window. Recover from the transcript or History; do not retarget silently.
- Copy unrelated text during transcription. That newer clipboard must remain unchanged.
- Select existing text before dictating in Notepad. Only the original selection should be replaced, and only if document text did not change.
- Attempt recording in a password field. No recording/paste should begin.
- Try an administrator/elevated target. A safe recovery outcome is acceptable; do not elevate the dictation app to force delivery.

## Interface and Persistence

Test small/large windows and Windows display scaling at 100%, 125%, and 150%. All controls must remain reachable with no overlap. Check tab navigation, copy keyboard shortcuts, the tray, and the nonactivating recording indicator. Starting a second copy should bring the existing window forward, not create duplicate recordings.

History is session-only until explicitly enabled. After enabling disk history, record and restart; verify retrieval and copy. Clear history and verify saved files are removed. Turning persistence off must not silently delete existing saved files.

## Automated Evidence Boundaries

CI builds on a real Windows runner. Tests include audio callback lifecycle with a null device, valid/invalid audio handling, model download integrity, actual local ASR, Unicode round trips, external native-editor insertion readback, and UI controls at multiple sizes. CI does not prove a friend's physical microphone, every browser accessibility provider, AltGr layout, fullscreen game, antivirus policy, or administrator-target behavior.

Report Windows build, CPU/RAM, model, input device, shortcut/layout, exact error/transcript, target app, and whether the transcript was recoverable. Do not include private dictations in public issues.
