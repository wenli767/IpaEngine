# Hosted Android UI catalogue — IPAEngine upstream v0.3.0

This is a **version-specific, observed navigation map** for the native ARM64 Redroid Android 13 testing environment on `work/free-arm64-game-staging`. It records paths and safe controls for future test agents. It is **not** a claim that a different fork build or a physical phone exposes the same screens.

## Verified baseline (December 30, 2026)

From [Actions run 52807703316](https://github.com/wenli767/IpaEngine/actions/runs/52807703316), artifact `ipaengine-v03-highway-test-evidence`:

| Screen | Navigation / recognition | Observed evidence |
| --- | --- | --- |
| IPAEngine Home | Launch `ma7moud3ly.ipaengine/dev.idroid.panel.HomeActivity` | `before-import.png` and `before-import.xml` show **IpaEngine**, **Settings**, engine status, Memory, Processor, Processes, Storage, Apps, and Import IPA. |
| Installed game entry | Home → **Highway Afterglow** | The same UI dump shows the installed app and its `More for Highway Afterglow` button. |
| Game launch / loading | Home → tap Highway Afterglow | `game-at-20s.png`, `game-at-60s.png`, and `game-at-70s.png` were captured; the later screenshots still show **Starting…**, not verified gameplay. The UI hierarchy exposes no useful in-game labels. |

Those images belong to the run's evidence artifact (currently retained for 7 days); screenshots are **not** committed to the repository.

## Read-only exploration on subsequent runs

The [ARM64 test harness](../tools/ci/ipaengine-native-arm64-game.sh) now records a separate `ui-catalog.md` **inside each run's evidence artifact**, listing only actually captured screens, their screenshot/XML pairs, visible labels, state flags and observed navigation paths.

It starts from Home, uses Android's accessibility/UI hierarchy for known labels, and attempts to photograph these paths **without selecting or changing options**:

| Navigation | Capture |
| --- | --- |
| Home → Settings | `catalog-settings-top.*` |
| Settings → Theme → dismiss | `catalog-theme-options.*` |
| Settings → Language → dismiss | `catalog-language-options.*` |
| Settings → Graphics → dismiss | `catalog-graphics-options.*` |
| Settings → scroll down | `catalog-settings-bottom.*` |
| Home → More for Highway Afterglow → dismiss | `catalog-app-menu.*` |
| Home → launch Highway Afterglow | Existing game screenshots and UI dumps |

**Source-code candidates, not yet runtime observations:** the upstream v0.3 settings implementation includes Theme, Language, Graphics, battery optimization/background permission, Stop iOS, Share logs, version/check updates, upstream link and Licenses. Verify their actual labels and values in the new screenshots/XML before treating them as discovered.

If a control cannot be located, the harness records that failure and retains a screenshot for manual/AI inspection; it does not guess coordinates or press an unrelated control. No destructive actions (Uninstall, Stop iOS, changing preferences, installing updates) are part of this catalogue pass.

## Review and maintenance

1. Run the preserved Android workflow with `bootstrap=false` and no APK update. Download `ipaengine-v03-highway-test-evidence` and open `ui-catalog.md`.
2. Compare the screenshot with the hierarchy for each screen. Use the hierarchy for ordinary navigation and screenshots only when it is incomplete or navigation fails.
3. Record **observed** settings/options here with a dated run link. Keep source-only expectations explicitly unverified. Do not add guessed screen states or maintain a second catalogue elsewhere.
4. Revisit the catalogue when the installed IPAEngine version or screen layout changes; the raw evidence artifact may expire.

[Hosted testing architecture and operation](github-hosted-android-testing.md) · [Workflow](../.github/workflows/arm64-staging-syntax.yml)
