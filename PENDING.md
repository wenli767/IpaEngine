# Standard keyboard candidate

[Source 5b91a07](https://github.com/wenli767/IpaEngine/commit/5b91a07e719f4ba24aae759470190c676de2d995) · [CI](https://github.com/wenli767/IpaEngine/actions/runs/52899181699) · [Prior handoff](https://github.com/wenli767/IpaEngine/blob/5b91a07e719f4ba24aae759470190c676de2d995/PENDING.md)

Standalone 0.3.17.1 (103243) retains the stock TextInput.kbd job on demand and bumps the prune stamp. It has the same package as the installed 103242 control. Its older updater predates the channel fix. No S20 acceptance. The manual keyboard recovery on 103242 is separate.

If keyboard work is resumed, review the isolated fwprep changes against current main and verify Standard typing, focus and cached-root behavior before adoption. Keep automatic registration out of control comparisons.

[Current project status](https://github.com/wenli767/IpaEngine/blob/main/PENDING.md) · [Build distinctions](https://github.com/wenli767/IpaEngine/blob/main/docs/investigation/compatibility.md#build-identity)
