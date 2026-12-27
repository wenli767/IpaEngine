# IPAEngine performance handoff

**December 27, 2026** · Work on [work/v0.3.1-keyboard](https://github.com/wenli767/IpaEngine/tree/work/v0.3.1-keyboard). The experiment at [76325f5](https://github.com/wenli767/IpaEngine/commit/76325f5bcc33c6de41baa171779e80742b80619b) combines the exact upstream v0.3.0 baseline (`7096030`) and fork guidance from main (`e5246d9`). iDroid v0.11.0 is pinned to `4dd8a9a`. The upstream release reports testing iOS 27.2.1, but the owner’s guest build is unconfirmed. The v0.2.x experimental work and service-manager plan stay on their original branches. No public release or tag.

## Evidence

The owner reached Frenzy’s phone field on official 0.3.0 on a Galaxy S20 (SM-G981U1, Snapdragon 865, Android 13). The keyboard disappeared. The initial app focus succeeded. In the retained trace tail, the app’s initial thread made 78,413 failed microphone-symbol probes and the board’s Back request went unanswered. A dictation retry loop is plausible. The missing interval and app-only tracing leave the reason for dismissal unresolved. See [findings and controls](docs/frenzy-compatibility-notes.md#dec-27-follow-up-on-the-s20-keyboard).

**Build verification** · [Run 52149701411](https://github.com/wenli767/IpaEngine/actions/runs/52149701411) passed staging, fwprep, slim, HID key-pair and trace tests, native compilation, APK signing and upload. Downloaded the [artifact](https://github.com/wenli767/IpaEngine/actions/runs/52149701411/artifacts/17991279963) and verified both SHA-256 digests and APK archive integrity. `0.3.1-test.76325f5` code `103014` and [v0.2.3](https://github.com/wenli767/IpaEngine/actions/runs/52087286892) code `100012` share package `dev.wenli767.ipaengine.experimental` and signer `ee08a76c337dda00a60e3cb589a960719f0746dc792d13fcde7ff77f8a585bdb`. The updater points to `wenli767/IpaEngine`. APK SHA-256 is `28067840bcc2e750e0bb145a3aba67c8346fadda6b370617a133c1fd5d7424ba`. The new ZIP confirms this build on the S20. The exact update path was not observed.

The default keeps the standard keyboard. The optional number pad presents a HID keyboard before field focus. It does not start extra daemons. A separate mode restores the on-demand assistant and speech jobs. The optional event trace is off by default and independent of Record logs. Keyboard mode is shared across guest apps and persists until changed. Existing v0.2.x experimental switches are absent on this v0.3.0-based branch.

## S20 performance after login

**2026-12-27** · The owner confirmed successful number entry. The UI stalled after the last verification digit, then reopened logged in. The new private ZIP covers the restart, with Standard keyboard selected, keyboard trace off and detailed Frenzy recording on. It cannot show why the earlier verification screen stalled. See the [timing analysis](docs/frenzy-compatibility-notes.md#s20-performance-after-login).

On-demand iOS file reads overlapped nearly all of the 131-second launch and a later 41-second pause. The final unresponsive period remains unexplained. Preserve the signed build, login, guest root and cached files for the comparison.

## One next action

Reopen Frenzy on the same S20 with Record logs off and repeat the same screens on the same connection. Compare the time to first content and response to taps. If still slow, use Settings → Share logs immediately after the problem without enabling Record logs. Compare new store requests to foreground, touch and frame times before changing prefetch, CPU or graphics settings.
