# Experimental APK signing: one secret, one-time setup

**You do not need to generate a signing key or manage multiple passwords.** The owner receives a single `ipaengine-github-signing-secret.txt` file containing a pre-generated, permanent experimental signing keystore and its password, encoded as one line. The private key is **not committed to Git**. The certificate SHA-256 fingerprint is pinned in `.github/workflows/build.yml`.

## Owner action — once

1. Open the private `ipaengine-github-signing-secret.txt` file supplied with the implementation. **Select all and copy its only line**. Keep this file privately as a backup; never post it in a GitHub issue, commit, public artifact or chat message.
2. Open [this repository's GitHub Actions secrets settings](https://github.com/wenli767/IpaEngine/settings/secrets/actions) → **New repository secret**. Name it `TEST_SIGNING_BUNDLE`, paste the copied line as its value, and save. **No other secrets or repository variables are needed.**
3. The owner completed this one-time step on **December 27, 2026**. [GitHub Actions confirmed the secret and pinned certificate](https://github.com/wenli767/IpaEngine/actions/runs/52083286337); [the first persistently signed test APK also passed](https://github.com/wenli767/IpaEngine/actions/runs/52083672843). **No more signing setup is required.** New trusted v0.2.2 branch pushes build automatically; [Experimental APK workflow](https://github.com/wenli767/IpaEngine/actions/workflows/build.yml) may also be run manually on the intended development branch.

PR checks never upload disposable-key APKs. Trusted pushes/manual builds reuse the **same** `TEST_SIGNING_BUNDLE` and compare the actual APK signing certificate to the pinned SHA-256 value. The Actions `versionCode` now grows with the workflow run number. Keep the private one-line file as a backup. The workflow creates test artifacts, **not** official releases or tags.

## Previous APK cannot be updated by a different certificate

The original `0.2.1-test.491ffed` APK was signed by a **different, newly generated debug key** in a temporary GitHub Actions runner. That original private key was not kept in Git or the artifact. **A new signing key cannot update that installation in place.** Preserve the installed app and its iOS root; do not uninstall without owner authorization. This one-time setup makes **all newly signed test APKs** update-compatible with *one another*, not with the previously installed disposable-key build.
