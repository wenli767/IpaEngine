# Experimental APK signing: one secret, one-time setup

**You do not need to generate a signing key or manage multiple passwords.** The owner receives a single `ipaengine-github-signing-secret.txt` file containing a pre-generated, permanent experimental signing keystore and its password, encoded as one line. The private key is **not committed to Git**. The certificate SHA-256 fingerprint is pinned in `.github/workflows/build.yml`.

## Owner action — once

1. Open the private `ipaengine-github-signing-secret.txt` file supplied with the implementation. **Select all and copy its only line**. Keep this file privately as a backup; never post it in a GitHub issue, commit, public artifact or chat message.
2. Open [this repository's GitHub Actions secrets settings](https://github.com/wenli767/IpaEngine/settings/secrets/actions) → **New repository secret**. Name it `TEST_SIGNING_BUNDLE`, paste the copied line as its value, and save. **No other secrets or repository variables are needed.**
3. To obtain an installable APK, open [Experimental APK workflow](https://github.com/wenli767/IpaEngine/actions/workflows/build.yml) → **Run workflow**, choose the intended trusted development branch, and run. Download the test artifact after both jobs pass.

PR checks run normally but never upload disposable-key APKs. Manual builds always use the **same** `TEST_SIGNING_BUNDLE` and compare the actual APK signing certificate to the public, pinned certificate SHA-256 value. Do not change the secret or fingerprint on later versions; the branch's `versionCode` must also increase. The workflow does not publish official releases or tags.

## Previous APK cannot be updated by a different certificate

The original `0.2.1-test.491ffed` APK was signed by a **different, newly generated debug key** in a temporary GitHub Actions runner. That original private key was not kept in Git or the artifact. **A new signing key cannot update that installation in place.** Preserve the installed app and its iOS root; do not uninstall without owner authorization. This one-time setup makes **all newly signed test APKs** update-compatible with *one another*, not with the previously installed disposable-key build.
