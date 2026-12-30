// SPDX-License-Identifier: GPL-3.0-or-later
package main

import (
	"crypto/sha256"
	"encoding/hex"
	"fmt"
	"time"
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

// A complete, synthetic cache fixture: 70 subcache descriptors and exactly
// one valid libobjc Mach-O. No real Apple firmware bytes leave the device.
func buildLargeInspectFixture(t *testing.T, separateText bool, guarded bool) (string, string) {
    t.Helper()
    root := t.TempDir()
    dir := inspectCacheDir(root)
    if err := os.MkdirAll(dir, 0700); err != nil { t.Fatal(err) }
    main := make([]byte, 0x3000)
    copy(main, []byte("dyld_v1"))
    binary.LittleEndian.PutUint32(main[0x10:], 0x200)
    binary.LittleEndian.PutUint32(main[0x14:], 1)
    binary.LittleEndian.PutUint32(main[0x188:], 0x400)
    binary.LittleEndian.PutUint32(main[0x18c:], 70)
    binary.LittleEndian.PutUint32(main[0x1c0:], 0x1800)
    binary.LittleEndian.PutUint32(main[0x1c4:], 1)
    binary.LittleEndian.PutUint64(main[0x200:], 0x180000000)
    binary.LittleEndian.PutUint64(main[0x208:], 0x3000)
    binary.LittleEndian.PutUint64(main[0x210:], 0)
    binary.LittleEndian.PutUint32(main[0x21c:], 5)
    uuid, _ := hex.DecodeString(phoneCacheUUID)
    copy(main[0x58:], uuid)
    path := []byte(inspectImageName)
    copy(main[0x1a00:], append(path, 0))
    binary.LittleEndian.PutUint32(main[0x1800+24:], 0x1a00)
    base := uint64(0x181000000)
    image := base+70*0x10000+0x100
    binary.LittleEndian.PutUint64(main[0x1800:], image)
    textAddr := base+70*0x10000+0x1000
    if separateText { textAddr = base+69*0x10000+0x1000 }

    // Preserve the original upstream bucket probe fixture, then optionally
    // replace the eligible EOR with the exact validated CBZ x17.
    words := []uint32{0xA8FF25B1, 0xEB01013F, 0x54000081,
        0xCA01014A, 0xCA10014A, 0xD61F0220,
        0xB4000089, 0xEB0A01BF, 0x54FFFF02, 0xD503201F, 0xD503201F}
    if guarded { words[3] = 0xB40000F1 }
    for i := 1; i <= 70; i++ {
        name := fmt.Sprintf(".%d", i)
        if separateText && i == 69 { name += ".dylddata" }
        off := 0x400+(i-1)*56
        subUUID := make([]byte, 16)
        binary.LittleEndian.PutUint32(subUUID, uint32(i))
        copy(main[off:], subUUID)
        binary.LittleEndian.PutUint64(main[off+16:], uint64(i)*0x10000)
        copy(main[off+24:], append([]byte(name), 0))
        data := make([]byte, 0x2000)
        copy(data, []byte("dyld_v1"))
        copy(data[0x58:], subUUID)
        binary.LittleEndian.PutUint32(data[0x10:], 0x200)
        binary.LittleEndian.PutUint32(data[0x14:], 1)
        binary.LittleEndian.PutUint64(data[0x200:], base+uint64(i)*0x10000)
        binary.LittleEndian.PutUint64(data[0x208:], 0x2000)
        binary.LittleEndian.PutUint32(data[0x21c:], 5)
        if i == 70 {
            m := data[0x100:]
            binary.LittleEndian.PutUint32(m, machMagic64)
            binary.LittleEndian.PutUint32(m[4:], cpuTypeArm64)
            binary.LittleEndian.PutUint32(m[16:], 2)
            nameSize := (24+len(path)+1+7)&^7
            binary.LittleEndian.PutUint32(m[20:], uint32(nameSize+152))
            cmds := m[32:]
            binary.LittleEndian.PutUint32(cmds, lcIDDylib)
            binary.LittleEndian.PutUint32(cmds[4:], uint32(nameSize))
            binary.LittleEndian.PutUint32(cmds[8:], 24)
            copy(cmds[24:], append(path, 0))
            seg := cmds[nameSize:]
            binary.LittleEndian.PutUint32(seg, lcSegment64)
            binary.LittleEndian.PutUint32(seg[4:], 152)
            binary.LittleEndian.PutUint32(seg[64:], 1)
            sect := seg[72:152]
            copy(sect, []byte("__text"))
            copy(sect[16:], []byte("__TEXT"))
            binary.LittleEndian.PutUint64(sect[32:], textAddr)
            binary.LittleEndian.PutUint64(sect[40:], uint64(len(words)*4))
            binary.LittleEndian.PutUint32(sect[64:], sectInstrPure)
        }
        if (separateText && i == 69) || (!separateText && i == 70) {
            copy(data[0x1000:], guardFixture(words))
        }
        if err := os.WriteFile(filepath.Join(dir, "dyld_shared_cache_arm64e"+name), data, 0400); err != nil { t.Fatal(err) }
    }
    if err := os.WriteFile(filepath.Join(dir, "dyld_shared_cache_arm64e"), main, 0400); err != nil { t.Fatal(err) }
    return root, dir
}

func TestLargeInstalledGuardExactClassification(t *testing.T) {
    for _, tt := range []struct {
        split bool
        guarded bool
        expected string
        file string
    }{
        {false, false, "eligible-unpatched", ".70"},
        {false, true, "guarded", ".70"},
        {true, false, "eligible-unpatched", ".69.dylddata"},
        {true, true, "guarded", ".69.dylddata"},
    } {
        t.Run(fmt.Sprintf("split=%t/guard=%t", tt.split, tt.guarded), func(t *testing.T) {
            root, dir := buildLargeInspectFixture(t, tt.split, tt.guarded)
            before := make(map[string][32]byte)
            entries, err := os.ReadDir(dir)
            if err != nil { t.Fatal(err) }
            for _, e := range entries {
                b, err := os.ReadFile(filepath.Join(dir, e.Name()))
                if err != nil { t.Fatal(err) }
                before[e.Name()] = sha256.Sum256(b)
            }
            start := time.Now()
            report := inspectInstalledObjc(root)
            if time.Since(start) >= 6*time.Second { t.Fatalf("inspector exceeded time budget: %s", report) }
            if !strings.Contains(report, "state="+tt.expected+" ") ||
                !strings.Contains(report, "file="+tt.file+" ") ||
                !strings.Contains(report, "ranges=1 ") {
                t.Fatalf("valid >64-subcache fixture was not classified: %s", report)
            }
            for _, e := range entries {
                b, err := os.ReadFile(filepath.Join(dir, e.Name()))
                if err != nil || sha256.Sum256(b) != before[e.Name()] {
                    t.Fatalf("read-only inspector changed %s", e.Name())
                }
            }
        })
    }
}

func TestLargeInspectorRejectsWrongBackingAndSymlink(t *testing.T) {
    root, dir := buildLargeInspectFixture(t, false, true)
    target := filepath.Join(dir, "dyld_shared_cache_arm64e.70")
    b, err := os.ReadFile(target)
    if err != nil { t.Fatal(err) }
    b[0x58] ^= 0xFF // known filename, wrong UUID
    if err := os.Chmod(target, 0600); err != nil { t.Fatal(err) }
    if err := os.WriteFile(target, b, 0400); err != nil { t.Fatal(err) }
    if s := inspectInstalledObjc(root); !strings.Contains(s, "reason=subcache-uuid-mismatch") {
        t.Fatalf("wrong subcache UUID accepted: %s", s)
    }
    if err := os.Remove(target); err != nil { t.Fatal(err) }
    if err := os.Symlink(filepath.Join(dir, "dyld_shared_cache_arm64e.69"), target); err != nil { t.Fatal(err) }
    if s := inspectInstalledObjc(root); !strings.Contains(s, "reason=unsafe-cache-file") {
        t.Fatalf("symlink cache file accepted: %s", s)
    }
}

func TestLargeInspectorRejectsMalformedModernImageIndex(t *testing.T) {
    root, dir := buildLargeInspectFixture(t, false, true)
    file := filepath.Join(dir, "dyld_shared_cache_arm64e")
    b, err := os.ReadFile(file)
    if err != nil { t.Fatal(err) }
    binary.LittleEndian.PutUint32(b[0x1c0:], 0xFFFFF000)
    if err := os.Chmod(file, 0600); err != nil { t.Fatal(err) }
    if err := os.WriteFile(file, b, 0400); err != nil { t.Fatal(err) }
    if s := inspectInstalledObjc(root); !strings.Contains(s, "reason=unrecognized-image-index") {
        t.Fatalf("bad modern image index accepted: %s", s)
    }
}


func TestLargeInspectorLegacyImageIndexAndAbsentGuardWords(t *testing.T) {
    root, dir := buildLargeInspectFixture(t, false, true)
    mainPath := filepath.Join(dir, "dyld_shared_cache_arm64e")
    b, err := os.ReadFile(mainPath)
    if err != nil { t.Fatal(err) }
    // Legacy index fallback is legal only when modern count is exactly zero.
    binary.LittleEndian.PutUint32(b[0x1c4:], 0)
    binary.LittleEndian.PutUint32(b[0x18:], 0x1800)
    binary.LittleEndian.PutUint32(b[0x1c:], 1)
    if err := os.Chmod(mainPath, 0600); err != nil { t.Fatal(err) }
    if err := os.WriteFile(mainPath, b, 0400); err != nil { t.Fatal(err) }
    if s := inspectInstalledObjc(root); !strings.Contains(s, "state=guarded ") {
        t.Fatalf("valid legacy image index not accepted: %s", s)
    }
    codePath := filepath.Join(dir, "dyld_shared_cache_arm64e.70")
    code, err := os.ReadFile(codePath)
    if err != nil { t.Fatal(err) }
    for i := 0; i < 44; i++ { code[0x1000+i] = 0 }
    if err := os.Chmod(codePath, 0600); err != nil { t.Fatal(err) }
    if err := os.WriteFile(codePath, code, 0400); err != nil { t.Fatal(err) }
    if s := inspectInstalledObjc(root); !strings.Contains(s, "state=unknown ") ||
        !strings.Contains(s, "ranges=0 ") {
        t.Fatalf("zero matching guard candidates were misclassified: %s", s)
    }
}

func TestLargeInspectorRejectsDuplicateAndMissingImageBacking(t *testing.T) {
    root, dir := buildLargeInspectFixture(t, false, true)
    mainPath := filepath.Join(dir, "dyld_shared_cache_arm64e")
    b, err := os.ReadFile(mainPath)
    if err != nil { t.Fatal(err) }
    // Duplicate image-info path is ambiguous even when its address agrees.
    copy(b[0x1820:0x1840], b[0x1800:0x1820])
    binary.LittleEndian.PutUint32(b[0x1c4:], 2)
    if err := os.Chmod(mainPath, 0600); err != nil { t.Fatal(err) }
    if err := os.WriteFile(mainPath, b, 0400); err != nil { t.Fatal(err) }
    if s := inspectInstalledObjc(root); !strings.Contains(s, "reason=ambiguous-image") {
        t.Fatalf("duplicate libobjc images accepted: %s", s)
    }
    binary.LittleEndian.PutUint32(b[0x1c4:], 1)
    if err := os.WriteFile(mainPath, b, 0400); err != nil { t.Fatal(err) }
    if err := os.Remove(filepath.Join(dir, "dyld_shared_cache_arm64e.70")); err != nil { t.Fatal(err) }
    if s := inspectInstalledObjc(root); !strings.Contains(s, "state=unknown ") {
        t.Fatalf("missing target subcache was classified: %s", s)
    }
}
