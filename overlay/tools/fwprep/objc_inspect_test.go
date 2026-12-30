// SPDX-License-Identifier: GPL-3.0-or-later
package main

import (
	"encoding/binary"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func guardFixture(words []uint32) []byte {
	data := make([]byte, len(words)*4)
	for i, w := range words { binary.LittleEndian.PutUint32(data[i*4:], w) }
	return data
}

func TestInstalledGuardNeighborhood(t *testing.T) {
	lookup := []uint32{
		0xA8FF25B1, 0xEB01013F, 0x54000081,
		0xCA01014A, 0xCA10014A, 0xD61F0220,
		0xB4000089, 0xEB0A01BF, 0x54FFFF02,
		0xD503201F, 0xD503201F,
	}
	orig := inspectGuardWords(guardFixture(lookup))
	if orig.ranges != 1 || orig.eligible != 1 || orig.guarded != 0 || orig.unexpected != 0 {
		t.Fatalf("original code misclassified: %+v", orig)
	}
	patched := append([]uint32(nil), lookup...)
	patched[3] = 0xB40000F1
	g := inspectGuardWords(guardFixture(patched))
	if g.ranges != 1 || g.eligible != 0 || g.guarded != 1 || g.unexpected != 0 {
		t.Fatalf("guarded code misclassified: %+v", g)
	}
	patched[3] = 0xD503201F
	u := inspectGuardWords(guardFixture(patched))
	if u.ranges != 1 || u.unexpected != 1 || u.guarded != 0 {
		t.Fatalf("unexpected code misclassified: %+v", u)
	}
	patched = append([]uint32(nil), lookup...)
	patched[2] = 0x54000080 // wrong branch condition
	if g := inspectGuardWords(guardFixture(patched)); g.ranges != 0 {
		t.Fatalf("unrelated branch was accepted: %+v", g)
	}
	patched[2] = lookup[2]
	patched[6] = 0xB400008A // wrong register at miss check
	if g := inspectGuardWords(guardFixture(patched)); g.ranges != 0 {
		t.Fatalf("unrelated miss path was accepted: %+v", g)
	}
	if g := inspectGuardWords([]byte{1,2,3}); g.ranges != 0 {
		t.Fatalf("truncated instructions accepted: %+v", g)
	}
}

func TestInspectReadOnlyAndUnknownCache(t *testing.T) {
	root := t.TempDir()
	if s := inspectInstalledObjc(root); !strings.Contains(s, "state=unknown") {
		t.Fatalf("missing cache incorrectly classified: %s", s)
	}
	dir := inspectCacheDir(root)
	if err := os.MkdirAll(dir, 0700); err != nil { t.Fatal(err) }
	f := filepath.Join(dir, "dyld_shared_cache_arm64e")
	if err := os.WriteFile(f, []byte("dyld_v1"), 0400); err != nil { t.Fatal(err) }
	if s := inspectInstalledObjc(root); !strings.Contains(s, "state=unknown") {
		t.Fatalf("truncated cache accepted: %s", s)
	}
	// A structurally valid header with an unknown UUID cannot be treated as
	// proof of an intact libobjc guard. The file must not be rewritten.
	b := make([]byte, 0x400)
	copy(b, "dyld_v1")
	binary.LittleEndian.PutUint32(b[0x10:], 0x200)
	binary.LittleEndian.PutUint32(b[0x14:], 1)
	binary.LittleEndian.PutUint64(b[0x200:], 0x180000000)
	binary.LittleEndian.PutUint64(b[0x208:], 0x100)
	binary.LittleEndian.PutUint64(b[0x210:], 0x300)
	binary.LittleEndian.PutUint32(b[0x21c:], 5)
	_ = os.Chmod(f, 0600)
	if err := os.WriteFile(f, b, 0400); err != nil { t.Fatal(err) }
	before, err := os.ReadFile(f)
	if err != nil { t.Fatal(err) }
	if s := inspectInstalledObjc(root); !strings.Contains(s, "unrecognized-firmware") {
		t.Fatalf("unknown cache UUID accepted: %s", s)
	}
	after, err := os.ReadFile(f)
	if err != nil || string(before) != string(after) { t.Fatal("read-only inspector modified cache") }
}

func TestInspectorMappingBounds(t *testing.T) {
	if _, ok := mappedOffset(inspectMapping{address: 100, size: 16, offset: 300}, 116, 4); ok {
		t.Fatal("read crosses verified mapping")
	}
	if off, ok := mappedOffset(inspectMapping{address: 100, size: 16, offset: 300}, 108, 8); !ok || off != 308 {
		t.Fatalf("valid mapping rejected: %#x %v", off, ok)
	}
}
