// SPDX-License-Identifier: GPL-3.0-or-later

package main

import (
	"fmt"
	"os"
	"path/filepath"
	"runtime"
	"testing"
)

// The layout of a cache with as many images as iOS's keeps their names, not the list for each.
func TestLayoutMemory(t *testing.T) {
	const images, table = 4000, 0x1000
	b := make([]byte, table+32*images)
	copy(b, "dyld_v1  arm64e")
	le.PutUint32(b[0x10:], 0x200) // one mapping
	le.PutUint32(b[0x14:], 1)
	le.PutUint64(b[0x200:], 0x180000000)
	le.PutUint64(b[0x208:], 1<<30)
	le.PutUint32(b[0x1C0:], table)
	le.PutUint32(b[0x1C4:], images)
	name := func(i int) string {
		return fmt.Sprintf("/System/Library/PrivateFrameworks/Example%d.framework/Example%d", i, i)
	}
	for i := range images {
		e := b[table+32*i:]
		le.PutUint64(e, 0x180000000+uint64(i)<<14)
		le.PutUint32(e[24:], uint32(len(b)))
		b = append(b, name(i)+"\x00"...)
	}
	root := filepath.Join(t.TempDir(), "root")
	os.MkdirAll(root, 0o755)
	if err := os.WriteFile(filepath.Join(root, "dyld_shared_cache_arm64e"), b, 0o644); err != nil {
		t.Fatal(err)
	}
	s := &store{roots: []string{root}}
	var before, after runtime.MemStats
	runtime.GC()
	runtime.ReadMemStats(&before)
	l, err := s.readLayout(root)
	if err != nil {
		t.Fatal(err)
	}
	runtime.GC()
	runtime.ReadMemStats(&after)
	if len(l.images) != images || l.images[0].path != name(0) || l.images[images-1].path != name(images-1) {
		t.Fatalf("%d images, from %q to %q", len(l.images), l.images[0].path, l.images[len(l.images)-1].path)
	}
	kept, made := int64(after.HeapAlloc)-int64(before.HeapAlloc), after.TotalAlloc-before.TotalAlloc
	t.Logf("%d KB kept, %d KB allocated", kept>>10, made>>10)
	if kept > 4<<20 || made > 16<<20 {
		t.Errorf("%d MB kept, %d MB allocated", kept>>20, made>>20)
	}
	runtime.KeepAlive(l)
}
