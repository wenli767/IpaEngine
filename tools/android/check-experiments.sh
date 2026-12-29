#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
P=overlay/app/src/dev/idroid/panel
javac --release 8 -d "$out" $(find tools/android/experiment-fixtures -name '*.java') "$P/ExperimentState.java" "$P/JitPauth.java" tools/android/ExperimentStateTest.java
java -cp "$out" dev.idroid.panel.ExperimentStateTest

javac --release 8 -d "$out" "$P/CheckedGuestPrep.java" upstream/idroid/app/src/dev/idroid/panel/BootWait.java tools/android/CheckedGuestPrepTest.java
java -cp "$out" dev.idroid.panel.CheckedGuestPrepTest

S=out/tree/app/src/dev/idroid/panel
javac --release 8 -cp "$out" -d "$out" "$S/PanelOutput.java" "$S/PanelOutbox.java" out/tree/tests/host/PanelOutputTest.java out/tree/tests/host/PanelOutboxTest.java
java -cp "$out" dev.idroid.panel.PanelOutputTest
java -cp "$out" dev.idroid.panel.PanelOutboxTest
# The normal keyboard implementation, Back handler and guest keyboard observers
# must match the clean upstream foundation; the panel wire tests above exercise
# the ported diagnostic version of the queue.
cmp "$S/Keyboard.java" upstream/idroid/app/src/dev/idroid/panel/Keyboard.java
git show 70960304e824a29070440e5e31af3fe80ae77698:overlay/app/src/dev/idroid/panel/AppBack.java | cmp - "$S/AppBack.java"
git show 70960304e824a29070440e5e31af3fe80ae77698:overlay/guest/board/ipa-back.c | cmp - out/tree/guest/board/ipa-back.c
