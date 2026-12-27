# Experimental APK signing: one key for all installable builds

GitHub Actions PR builds compile and test, but **do not upload an installable APK**. A trusted, manual **Experimental APK** workflow run uploads an APK only when a permanent test-signing key is configured and its SHA-256 certificate fingerprint matches the pinned value.

## One-time setup

1. On a trusted computer or private Codespace, generate a dedicated Android test-signing keystore using `keytool`, choosing a strong password and recording its alias. Keep the **same keystore** offline for every subsequent test version; never commit it to Git.
2. In [GitHub repository Actions secrets and variables](https://github.com/wenli767/IpaEngine/settings/secrets/actions), configure these **repository secrets**:
   - `TEST_KEYSTORE_BASE64`: base64 encoding of the **entire keystore file** (not its certificate).
   - `TEST_KEYSTORE_PASSWORD`: keystore password.
   - `TEST_KEY_ALIAS`: alias of its signing key.
   - `TEST_KEY_PASSWORD`: key password (may equal the keystore password).
3. Configure the **repository variable** `TEST_CERT_SHA256`: the same keystore's signing certificate SHA-256 fingerprint as **64 hexadecimal characters without colons**. Obtain this using `keytool -list -v -keystore <file>` (certificate SHA256).
4. Manually run [Experimental APK](https://github.com/wenli767/IpaEngine/actions/workflows/build.yml) on the intended development branch. Confirm that tests pass and the artifact includes `signing=persistent`, the expected package ID, a matching certificate digest, and an increasing Android `versionCode`.
5. For every future build, **reuse the original keystore and fingerprint**. Changing either breaks in-place Android updates. Do not delete an installation or iOS data to solve a signing mismatch.

**Important limitation:** The original `0.2.1-test.491ffed` APK was signed using a freshly generated debug key in an ephemeral GitHub runner. That private key was not preserved in the published four-file artifact or Git. A *new* permanent key cannot update that already installed APK in place, even though both use the same package ID. Only the **original private signing key** can enable that upgrade. Preserve the installation unless you separately choose a migration or fresh setup.

No official releases or tags are involved.
