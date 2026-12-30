// SPDX-License-Identifier: GPL-3.0-or-later
package main

import (
	"encoding/binary"
	"errors"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func auxvWithHWCAP(bits uint64) []byte {
	b := make([]byte, 48)
	binary.LittleEndian.PutUint64(b[0:], 6) // AT_PAGESZ
	binary.LittleEndian.PutUint64(b[8:], 4096)
	binary.LittleEndian.PutUint64(b[16:], atHWCap)
	binary.LittleEndian.PutUint64(b[24:], bits)
	return b // ends with AT_NULL
}

func TestCapabilityAuxvValidation(t *testing.T) {
	for _, bits := range []uint64{0, hwcapUSCAT, hwcapLRCPC | hwcapPACA | hwcapUSCAT} {
		got, err := parseAuxvHWCAP(auxvWithHWCAP(bits))
		if err != nil || got != bits { t.Fatalf("bits %#x: got %#x, %v", bits, got, err) }
	}
	missing := make([]byte, 32)
	binary.LittleEndian.PutUint64(missing, 6)
	duplicate := append(auxvWithHWCAP(0)[:32:32], auxvWithHWCAP(hwcapUSCAT)[16:32]...)
	dirtyEnd := auxvWithHWCAP(0)
	binary.LittleEndian.PutUint64(dirtyEnd[40:], 2)
	for name, b := range map[string][]byte{
		"empty": nil, "truncated": auxvWithHWCAP(0)[:47],
		"missing": missing, "duplicate": duplicate, "bad end": dirtyEnd,
		"no terminator": auxvWithHWCAP(0)[:32],
	} {
		if _, err := parseAuxvHWCAP(b); err == nil { t.Errorf("%s accepted", name) }
	}
}

func TestResolvedCapabilities(t *testing.T) {
	for _, tc := range []struct {
		bits uint64
		ldar, nopauth, nolse2 bool
	}{
		{0, true, true, true},
		{hwcapUSCAT | hwcapLRCPC | hwcapPACA, false, false, false},
		{hwcapUSCAT, true, true, false},
		{hwcapPACA, true, false, true},
		{hwcapLRCPC, false, true, true},
	} {
		o, err := resolveHostOptionsForPlatform("linux", "arm64", func(path string) ([]byte, error) {
			if path != "/proc/self/auxv" { t.Fatalf("wrong path %s", path) }
			return auxvWithHWCAP(tc.bits), nil
		})
		if err != nil || o.Ldar != tc.ldar || o.NoPauth != tc.nopauth || o.NoLse2 != tc.nolse2 {
			t.Errorf("bits %#x: %+v, %v", tc.bits, o, err)
		}
	}
	for name, read := range map[string]func(string) ([]byte, error){
		"unreadable": func(string) ([]byte, error) { return nil, os.ErrPermission },
		"missing": func(string) ([]byte, error) { return make([]byte, 16), nil },
		"truncated": func(string) ([]byte, error) { return []byte{16}, nil },
	} {
		if _, err := resolveHostOptionsForPlatform("linux", "arm64", read); err == nil {
			t.Errorf("%s silently assumed capabilities", name)
		}
	}
	if _, err := resolveHostOptionsForPlatform("darwin", "arm64", func(string) ([]byte, error) {
		t.Fatal("unsupported OS should not read Linux auxv")
		return nil, nil
	}); err != nil { t.Fatal(err) }
	if _, err := resolveHostOptionsForPlatform("linux", "amd64", func(string) ([]byte, error) {
		t.Fatal("non-arm64 should not read arm64 auxv")
		return nil, nil
	}); err != nil { t.Fatal(err) }
}

func TestProductionInstallPreflightPreservesExistingRoot(t *testing.T) {
	dir := t.TempDir()
	root := filepath.Join(dir, "root")
	if err := os.MkdirAll(root, 0700); err != nil { t.Fatal(err) }
	sentinel := filepath.Join(root, "existing-data")
	if err := os.WriteFile(sentinel, []byte("keep"), 0600); err != nil { t.Fatal(err) }
	err := installWithPreflight([]string{"-firmware", filepath.Join(dir, "firmware"),
		"-root", root, "-ikernel", filepath.Join(dir, "ikernel")},
		func() (Options, error) { return Options{}, os.ErrPermission })
	if err == nil || !strings.Contains(err.Error(), "root untouched") {
		t.Fatalf("expected pre-destruction error, got %v", err)
	}
	if b, err := os.ReadFile(sentinel); err != nil || string(b) != "keep" {
		t.Fatalf("install preflight destroyed existing root: %q, %v", b, err)
	}
	if installHostValidated { t.Fatal("preflight left a usable cached capability snapshot") }
}

func TestCacheCommandCapabilityPreflightBeforeMutation(t *testing.T) {
	dir := t.TempDir()
	file := filepath.Join(dir, "existing-cache")
	if err := os.WriteFile(file, []byte("keep"), 0600); err != nil { t.Fatal(err) }
	called := 0
	unknown := func() (Options, error) { called++; return Options{}, errors.New("auxv unavailable") }
	for _, args := range [][]string{{dir}, {"-cpu-only", dir}} {
		if err := cacheCmdWithResolver(args, unknown); err == nil ||
			!strings.Contains(err.Error(), "auxv unavailable") { t.Fatalf("%v: %v", args, err) }
	}
	if called != 2 { t.Fatalf("resolver called %d times", called) }
	if b, err := os.ReadFile(file); err != nil || string(b) != "keep" {
		t.Fatalf("cache preflight modified file: %q, %v", b, err)
	}
	// Static patching does not depend on CPU discovery. A pristine empty cache
	// directory may still return a cache-layout error, but never this resolver.
	if err := cacheCmdWithResolver([]string{"-patch-only", dir}, unknown); err != nil {
		t.Fatalf("static-only cache command should not require CPU capability: %v", err)
	}
	if called != 2 { t.Fatal("-patch-only unexpectedly probed CPU capabilities") }
}
