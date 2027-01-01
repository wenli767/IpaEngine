# Experimental graphics recovery

[Release source adb9b3a](https://github.com/wenli767/IpaEngine/commit/adb9b3ae1d758096f650b42b2a04191fbf9e2a41) · [Prior handoff and evidence](https://github.com/wenli767/IpaEngine/blob/2294301f5fbe6fc088c912ef174fcf4dac0f40f6/PENDING.md) · [Experimental capture guide](tools/performance/S20.md)

Experimental 0.3.30 (103342) restores the 0.3.24 graphics stack. This is a separate Android package from the S20 standalone control. The [offline parser repair](https://github.com/wenli767/IpaEngine/commit/2294301f5fbe6fc088c912ef174fcf4dac0f40f6) recognizes matching 0.3.25–30 export identities. No APK was changed by that repair.

If graphics recovery is resumed, first confirm visible content and usable input with the exact experimental build. Android presents alone cannot establish visible rendering.

[Current project status](https://github.com/wenli767/IpaEngine/blob/main/PENDING.md) · [Build distinctions](https://github.com/wenli767/IpaEngine/blob/main/docs/investigation/compatibility.md#build-identity)
