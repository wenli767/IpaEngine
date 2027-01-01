package main

import (
	"bytes"
	"errors"
	"fmt"
	"io"
	"net"
	"os"
	"path/filepath"
	"sync/atomic"
	"syscall"
	"testing"
	"time"
)

// slow is a source that takes a while for each piece, and fails while bad is set.
type slow struct {
	wait    time.Duration
	bad     atomic.Bool
	fetches atomic.Int64
}

func (s *slow) String() string { return "slow" }

func (s *slow) fetch(name string, off, n int64) ([]byte, error) {
	s.fetches.Add(1)
	time.Sleep(s.wait)
	if s.bad.Load() {
		return nil, errors.New("no source")
	}
	return bytes.Repeat([]byte{7}, int(n)), nil
}

// "ahead NAME" answers at once and fetches the profile's missing ranges beside iOS's own requests.
func TestAhead(t *testing.T) {
	dir := t.TempDir()
	root := filepath.Join(dir, "root")
	os.MkdirAll(root, 0o755)
	p := filepath.Join(root, "f")
	os.WriteFile(p, nil, 0o644)
	os.Truncate(p, 16<<20)
	var list string
	for i := range 64 {
		list += fmt.Sprintf("root/f\t%d\t16384\n", i*64<<10)
	}
	os.WriteFile(filepath.Join(dir, "web.profile"), []byte(list+"root/gone\t0\t100\n"), 0o644)
	log, err := os.Create(filepath.Join(dir, "log"))
	if err != nil {
		t.Fatal(err)
	}
	defer log.Close()
	src := &slow{wait: 20 * time.Millisecond}
	s := &store{roots: []string{root}, source: src, files: map[string]*fileClaims{}, log: log}
	s.prog.ended.Store(1)
	s.prog.total.Store(5) // of the first prefetch
	s.prog.done.Store(5)
	ask := func(line string) string {
		here, there := net.Pipe()
		defer here.Close()
		go s.serve(there)
		fmt.Fprintf(here, "%s\n", line)
		here.SetReadDeadline(time.Now().Add(10 * time.Second))
		b, _ := io.ReadAll(here)
		return string(b)
	}
	ends := func(what string) {
		t.Helper()
		idle := func() bool {
			s.prefetchMu.Lock()
			defer s.prefetchMu.Unlock()
			s.aheadMu.Lock()
			defer s.aheadMu.Unlock()
			return s.prog.ended.Load() == 1 && !s.aheadOf["web"]
		}
		for end := time.Now().Add(10 * time.Second); !idle(); time.Sleep(time.Millisecond) {
			if time.Now().After(end) {
				t.Fatal("never ends: " + what)
			}
		}
	}

	for _, bad := range []string{"", "../x", "a b", "WEB"} {
		if got := ask("ahead " + bad); got != fmt.Sprintf("err %d\n", syscall.EINVAL) {
			t.Errorf("ahead %q: %q", bad, got)
		}
	}
	if got := ask("ahead none"); got != fmt.Sprintf("err %d\n", syscall.ENOENT) {
		t.Errorf("a profile that is not there: %q", got)
	}

	src.bad.Store(true)
	if got := ask("ahead web"); got != "ok\n" {
		t.Fatalf("ahead web: %q", got)
	}
	ends("the failing one")
	src.bad.Store(false)
	src.fetches.Store(0)

	t0 := time.Now()
	if got := ask("ahead web"); got != "ok\n" || time.Since(t0) > 15*time.Millisecond {
		t.Errorf("after a failure: %q in %v", got, time.Since(t0))
	}
	if got := ask("ahead web"); got != "ok\n" {
		t.Errorf("again: %q", got)
	}
	for i := range 4 { // iOS goes on asking
		if got := ask(fmt.Sprintf("need %d 16384 %s", (63-i)*64<<10, p)); got != "ok\n" {
			t.Errorf("iOS's request: %q", got)
		}
	}
	ends("the good one")
	if took := time.Since(t0); took > 640*time.Millisecond {
		t.Errorf("not together: %v for 64 pieces of 20 ms", took)
	}
	if n := src.fetches.Load(); n != 64 {
		t.Errorf("%d fetches for 64 pieces", n)
	}
	if s.prog.total.Load() != 64*16384 || s.prog.done.Load() != s.prog.total.Load() {
		t.Errorf("progress: %d of %d", s.prog.done.Load(), s.prog.total.Load())
	}
	b, _ := os.ReadFile(p)
	for i := range 64 {
		if b[i*64<<10] != 7 || b[i*64<<10+16383] != 7 || b[i*64<<10+16384] != 0 {
			t.Fatalf("piece %d is not in the file", i)
		}
	}
	if got := ask("ahead web"); got != "ok\n" || src.fetches.Load() != 64 {
		t.Errorf("all there: %q, %d fetches", got, src.fetches.Load())
	}
}

// "soon NAME" leaves the source to iOS's own requests, until "ahead NAME" says that iOS waits.
func TestSoon(t *testing.T) {
	dir := t.TempDir()
	root := filepath.Join(dir, "root")
	os.MkdirAll(root, 0o755)
	p := filepath.Join(root, "f")
	os.WriteFile(p, nil, 0o644)
	os.Truncate(p, 64<<20)
	var list string
	for i := range 200 {
		list += fmt.Sprintf("root/f\t%d\t16384\n", i*64<<10)
	}
	os.WriteFile(filepath.Join(dir, "web.profile"), []byte(list), 0o644)
	log, err := os.Create(filepath.Join(dir, "log"))
	if err != nil {
		t.Fatal(err)
	}
	defer log.Close()
	src := &slow{wait: 10 * time.Millisecond}
	s := &store{roots: []string{root}, source: src, files: map[string]*fileClaims{}, log: log}
	s.needing.Store(1) // iOS is being served all the time
	if err := s.ahead("web", false); err != nil {
		t.Fatal(err)
	}
	time.Sleep(200 * time.Millisecond)
	if n := src.fetches.Load(); n < 5 || n > 25 {
		t.Errorf("%d fetches in 200 ms beside iOS's: not one worker's", n)
	}
	t0 := time.Now()
	if err := s.ahead("web", true); err != nil {
		t.Fatal(err)
	}
	for s.prog.ended.Load() == 0 {
		if time.Since(t0) > time.Second {
			t.Fatal("not faster once iOS waits")
		}
		time.Sleep(time.Millisecond)
	}
	if n := src.fetches.Load(); n != 200 {
		t.Errorf("%d fetches for 200 pieces", n)
	}
}

// A profile iOS waits for hurries the one before it, and stays hurried when that one ends.
func TestAheadTwo(t *testing.T) {
	dir := t.TempDir()
	root := filepath.Join(dir, "root")
	os.MkdirAll(root, 0o755)
	p := filepath.Join(root, "f")
	os.WriteFile(p, nil, 0o644)
	os.Truncate(p, 64<<20)
	for i, name := range []string{"keyboard", "web"} {
		var list string
		for j := range 100 {
			list += fmt.Sprintf("root/f\t%d\t16384\n", (i*100+j)*64<<10)
		}
		os.WriteFile(filepath.Join(dir, name+".profile"), []byte(list), 0o644)
	}
	log, err := os.Create(filepath.Join(dir, "log"))
	if err != nil {
		t.Fatal(err)
	}
	defer log.Close()
	src := &slow{wait: 10 * time.Millisecond}
	s := &store{roots: []string{root}, source: src, files: map[string]*fileClaims{}, log: log}
	s.needing.Store(1) // iOS is being served all the time
	if err := s.ahead("keyboard", false); err != nil {
		t.Fatal(err)
	}
	time.Sleep(50 * time.Millisecond)
	t0 := time.Now()
	if err := s.ahead("web", true); err != nil {
		t.Fatal(err)
	}
	for done := false; !done; time.Sleep(time.Millisecond) {
		if time.Since(t0) > time.Second {
			t.Fatalf("%d of 200 pieces after a second", src.fetches.Load())
		}
		s.aheadMu.Lock()
		done = !s.aheadOf["keyboard"] && !s.aheadOf["web"]
		s.aheadMu.Unlock()
	}
	if n := src.fetches.Load(); n != 200 || s.urgent.Load() {
		t.Errorf("%d fetches for 200 pieces, urgent %v", n, s.urgent.Load())
	}
}

// A profile that cannot be fetched is an error for the app only while iOS waits for it.
func TestAheadFails(t *testing.T) {
	for _, now := range []bool{false, true} {
		dir := t.TempDir()
		root := filepath.Join(dir, "root")
		os.MkdirAll(root, 0o755)
		p := filepath.Join(root, "f")
		os.WriteFile(p, nil, 0o644)
		os.Truncate(p, 1<<20)
		list := filepath.Join(dir, "web.profile")
		os.WriteFile(list, []byte("root/f\t0\t65536\n"), 0o644)
		log, err := os.Create(filepath.Join(dir, "log"))
		if err != nil {
			t.Fatal(err)
		}
		defer log.Close()
		src := &slow{}
		src.bad.Store(true)
		s := &store{roots: []string{root}, source: src, files: map[string]*fileClaims{}, log: log}
		if err := s.ahead("web", now); err != nil {
			t.Fatal(err)
		}
		for end := time.Now().Add(5 * time.Second); s.prog.ended.Load() == 0; time.Sleep(time.Millisecond) {
			if time.Now().After(end) {
				t.Fatal("does not end")
			}
		}
		if told := s.prog.lastErr.Load() != 0; told != now {
			t.Errorf("iOS waits %v: the app is told %v", now, told)
		}
		s.prog.lastErr.Store(0)
		s.prefetch(list) // the first prefetch
		if s.prog.lastErr.Load() == 0 {
			t.Error("the app is not told of the first prefetch")
		}
	}
}
