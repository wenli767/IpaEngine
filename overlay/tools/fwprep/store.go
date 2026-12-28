package main

import (
	"bufio"
	"bytes"
	"errors"
	"flag"
	"fmt"
	"io"
	"net"
	"net/http"
	"net/url"
	"os"
	"path"
	"path/filepath"
	"sort"
	"strconv"
	"strings"
	"sync"
	"sync/atomic"
	"syscall"
	"time"
)

// The lazy store (docs/lazy-store.md in IpaEngine). The root's files have holes, parts not
// fetched yet; ikernel asks for them on store.sock ("need OFFSET LENGTH HOSTPATH\n") when iOS
// first touches them. The store fetches every hole in that range from its source, rewrites a
// piece of the dyld cache's code for this processor (as cache -cpu-only did the rest), writes it
// into the file and answers "ok\n" (or "err ERRNO\n"). Each fetch is logged.
//
// The source is slim serve on the PC (HTTP range requests for the full root's files, through adb
// reverse), or the IPSW itself (ipswsource.go): "ipsw" for Apple's server, "ipsw URL" for the
// same file elsewhere (slim mirror). Beside the root, the IPSW needs ios.index.gz (fwprep index);
// what is downloaded of it is kept in ios.ipsw, up to -keep MB, and the images' keys there too.
//
// With a prefetch profile (store.prefetch beside the root: "NAME\tOFFSET\tLENGTH" lines, as
// slim profile writes them) the store also fetches those ranges ahead of iOS, in order, a few at
// a time; while ikernel's requests are being fetched, one of them goes on. Once all of it is
// there, the profile becomes store.prefetch.done.
//
// "ahead NAME\n" asks for the profile NAME.profile beside the root, what a kind of program uses,
// and "soon NAME\n" for the same without haste (ahead.go).
//
// Its progress goes to store.progress beside the root (progress.go).
//
// "name HOSTPATH\n" and "list HOSTPATH\n" ask for entries that are not made yet (names.go).

const (
	seekData = 3
	seekHole = 4
)

func storeCmd(args []string) error {
	fl := flag.NewFlagSet("store", flag.ExitOnError)
	root := fl.String("root", "", "the root (the app's files/root)")
	sock := fl.String("sock", "", "the socket (default: store.sock beside the root)")
	source := fl.String("source", "http://127.0.0.1:47124", "where the pieces come from: slim serve's address, or ipsw [URL]")
	keep := fl.Int64("keep", ipswKeep, "how much of the IPSW to keep, in MB")
	logPath := fl.String("log", "", "the fetch log (default: store-fetch.log beside the root)")
	prefetch := fl.String("prefetch", "", "the prefetch profile (default: store.prefetch beside the root)")
	if err := fl.Parse(args); err != nil {
		return err
	}
	if *root == "" {
		return errors.New("store: -root is required")
	}
	r, err := filepath.Abs(*root)
	if err != nil {
		return err
	}
	if *sock == "" {
		*sock = filepath.Join(filepath.Dir(r), "store.sock")
	}
	if *logPath == "" {
		*logPath = filepath.Join(filepath.Dir(r), "store-fetch.log")
	}
	if *prefetch == "" {
		*prefetch = filepath.Join(filepath.Dir(r), "store.prefetch")
	}
	s, err := openStore(r, *source, *logPath, *keep<<20)
	if err != nil {
		return err
	}
	defer s.close()
	s.waits = true
	ln, err := s.listen(*sock)
	if err != nil {
		return err
	}
	defer ln.Close()
	fmt.Printf("store: %s from %s (ldar %v, nopauth %v, nolse2 %v, softpacga %v)\n", *sock, s.source,
		s.opts.Ldar, s.opts.NoPauth, s.opts.NoLse2, s.opts.SoftPacga)
	if _, err := os.Stat(*prefetch); err == nil {
		go s.prefetch(*prefetch)
	} else {
		s.prog.ended.Store(1)
	}
	return s.accept(ln)
}

// openStore opens the store of the root r (an absolute path). keep is how many bytes of the
// IPSW stay on the disk.
func openStore(r, source, logPath string, keep int64) (*store, error) {
	dir := filepath.Dir(r)
	s := &store{
		roots: rootNames(r),
		opts:  HostOptions(),
		keep:  keep,
		files: map[string]*fileClaims{},
		words: map[string][]byte{},
	}
	var err error
	if os.Getenv("IPA_NO_LOGGING") != "1" {
		if s.log, err = os.OpenFile(logPath, os.O_CREATE|os.O_WRONLY|os.O_APPEND, 0o600); err != nil {
			return nil, err
		}
	}
	if url, ok := strings.CutPrefix(source+" ", "ipsw "); ok {
		s.ipsw, err = openIPSWSource(filepath.Join(dir, "ios.index.gz"), strings.TrimSpace(url),
			filepath.Join(dir, "ios.ipsw"), dir, keep)
		if err != nil {
			s.close()
			return nil, fmt.Errorf("the IPSW: %w", err)
		}
		s.source = s.ipsw
	} else {
		s.source = &serveSource{strings.TrimRight(source, "/"),
			&http.Client{Transport: &http.Transport{MaxIdleConnsPerHost: 16}, Timeout: 5 * time.Minute}}
	}
	return s, nil
}

// listen makes the socket, once the list of names beside the root is open.
func (s *store) listen(sock string) (net.Listener, error) {
	dir := filepath.Dir(s.roots[0])
	var err error
	if os.Getenv("IPA_NO_LOGGING") != "1" {
		if s.namesLog, err = os.OpenFile(filepath.Join(dir, "store-names.log"), os.O_CREATE|os.O_WRONLY|os.O_APPEND, 0o600); err != nil {
			return nil, err
		}
	}
	if s.names, err = openNames(s.roots[0], s.namesLog); err != nil {
		return nil, fmt.Errorf("%s: %w", namesFile, err)
	}
	s.prog.path = filepath.Join(dir, "store.progress")
	go s.prog.run()
	os.Remove(sock)
	return net.Listen("unix", sock)
}

func (s *store) accept(ln net.Listener) error {
	for {
		c, err := ln.Accept()
		if err != nil {
			return err
		}
		go s.serve(c)
	}
}

func (s *store) close() {
	if s.ipsw != nil {
		s.ipsw.file.Close()
	}
	if s.log != nil {
		s.log.Close()
	}
	if s.namesLog != nil {
		s.namesLog.Close()
	}
}

// pieceSource gives [off, off+n) of the archive's file name ("root/..."), or ENOENT.
type pieceSource interface {
	fetch(name string, off, n int64) ([]byte, error)
	fmt.Stringer
}

type store struct {
	roots  []string // the root's path, and its other name (/data/data and /data/user/0)
	source pieceSource
	ipsw   *ipswSource // the source, where it is the IPSW
	keep   int64       // how much of the IPSW stays on the disk, in bytes
	opts   Options
	logMu  sync.Mutex
	log    *os.File

	namesLog *os.File

	filesMu sync.Mutex
	files   map[string]*fileClaims // the ranges being fetched, by file

	needing atomic.Int32 // ikernel's requests being fetched
	waits   bool         // for a connection, rather than fail ikernel's requests

	cacheMu sync.Mutex
	cache   *cacheLayout

	wordsMu sync.Mutex
	words   map[string][]byte // the source's 16 KiB pages read for the rewrite, by "name@page"

	prog storeProgress

	aheadMu    sync.Mutex
	aheadOf    map[string]bool // the profiles asked for: true while being fetched, false once there
	aheadNow   map[string]bool // those of them iOS waits for
	urgent     atomic.Bool     // iOS waits for one of them
	extra      atomic.Bool     // the profile being fetched is one of them, not the first prefetch
	prefetchMu sync.Mutex      // held by the profile being fetched: one at a time

	names *names // nil without root.names.gz
}

// rootNames are the root's path and, on Android, its other name: an app's folder is both
// /data/data/PKG and /data/user/0/PKG.
func rootNames(r string) []string {
	names := []string{r}
	if real, err := filepath.EvalSymlinks(r); err == nil && real != r {
		names = append(names, real)
	}
	for _, pair := range [][2]string{{"/data/data/", "/data/user/0/"}, {"/data/user/0/", "/data/data/"}} {
		if strings.HasPrefix(r, pair[0]) {
			names = append(names, pair[1]+strings.TrimPrefix(r, pair[0]))
		}
	}
	return names
}

// name is the archive's name of the root's file p ("root/..."), and whether p is in the root.
func (s *store) name(p string) (string, bool) {
	for _, r := range s.roots {
		if strings.HasPrefix(p, r+"/") {
			return "root" + strings.TrimPrefix(p, r), true
		}
	}
	return "", false
}

func (s *store) serve(c net.Conn) {
	defer c.Close()
	line, err := bufio.NewReader(c).ReadString('\n')
	if err != nil {
		return // a probe: ikernel looks for the store at boot
	}
	line = strings.TrimSuffix(line, "\n")
	if verb, p, _ := strings.Cut(line, " "); verb == "name" || verb == "list" {
		answer(c, s.nameRequest(verb, filepath.Clean(p)))
		return
	} else if verb == "ahead" || verb == "soon" {
		answer(c, s.ahead(p, verb == "ahead"))
		return
	}
	f := strings.SplitN(line, " ", 4)
	if len(f) != 4 || f[0] != "need" {
		fmt.Fprintf(c, "err %d\n", syscall.EINVAL)
		return
	}
	off, err1 := strconv.ParseInt(f[1], 10, 64)
	n, err2 := strconv.ParseInt(f[2], 10, 64)
	p := filepath.Clean(f[3])
	if _, ok := s.name(p); err1 != nil || err2 != nil || off < 0 || n <= 0 || !ok {
		fmt.Fprintf(c, "err %d\n", syscall.EINVAL)
		return
	}
	if err := s.needOnline(c, p, off, n); err != nil {
		s.prog.failed()
		fmt.Fprintf(os.Stderr, "store: %s @%d+%d: %v\n", p, off, n, err)
		answer(c, err)
		return
	}
	answer(c, nil)
}

var (
	onlineRetry = time.Second     // between two tries without a connection
	onlineMark  = 2 * time.Second // how often the app is told that there is none
)

// needOnline is need, which without a connection tries again until there is one, or until who
// asked on c is gone (ikernel waits for 5 minutes). The app shows a message meanwhile.
func (s *store) needOnline(c net.Conn, p string, off, n int64) error {
	err := s.need(p, off, n)
	if !s.waits || !offline(err) {
		return err
	}
	fmt.Fprintf(os.Stderr, "store: %s @%d+%d waits for a connection: %v\n", p, off, n, err)
	gone, done := make(chan struct{}), make(chan struct{})
	go func() {
		c.Read(make([]byte, 1)) // nothing more is sent: it ends when c does
		close(gone)
	}()
	var marks sync.WaitGroup
	marks.Add(1)
	go func() {
		defer marks.Done()
		for {
			s.prog.failed()
			select {
			case <-done:
				return
			case <-time.After(onlineMark):
			}
		}
	}()
	for wait := true; wait && offline(err); {
		select {
		case <-gone:
			wait = false
		case <-time.After(onlineRetry):
			err = s.need(p, off, n)
		}
	}
	close(done)
	marks.Wait()
	if err == nil {
		s.prog.lastErr.Store(0)
	}
	return err
}

// offline is whether err is a failed download that may work later.
func offline(err error) bool {
	var r *rangeError
	var u *url.Error
	return (errors.As(err, &r) || errors.As(err, &u)) && !final(err)
}

// answer tells ikernel "ok" or "err ERRNO".
func answer(c io.Writer, err error) {
	if err == nil {
		io.WriteString(c, "ok\n")
		return
	}
	e := syscall.EIO
	errors.As(err, &e)
	fmt.Fprintf(c, "err %d\n", int(e))
}

// nameRequest makes the entry at the host path p, or, for "list", the folder's entries.
func (s *store) nameRequest(verb, p string) error {
	name, ok := s.name(p)
	if !ok || s.names == nil {
		return syscall.EINVAL
	}
	rel := strings.TrimPrefix(name, "root/")
	var err error
	if verb == "list" {
		err = s.names.list(rel)
	} else {
		err = s.names.make(rel)
	}
	if err != nil && !errors.Is(err, os.ErrNotExist) {
		fmt.Fprintf(os.Stderr, "store: %s %s: %v\n", verb, p, err)
	}
	return err
}

// A file's ranges being fetched: each hole is claimed before it is fetched, and a fetch of a
// range that overlaps a claim waits for it to be written.
type fileClaims struct {
	mu     sync.Mutex
	claims []*claim
}

type claim struct {
	lo, hi int64
	done   chan struct{}
}

// claimHoles waits until no claim overlaps [off, end) of p, then claims its holes there.
func (s *store) claimHoles(p string, fd int, off, end int64) (*fileClaims, []*claim) {
	s.filesMu.Lock()
	fc := s.files[p]
	if fc == nil {
		fc = &fileClaims{}
		s.files[p] = fc
	}
	s.filesMu.Unlock()
	for {
		fc.mu.Lock()
		var wait chan struct{}
		for _, c := range fc.claims {
			if c.lo < end && off < c.hi {
				wait = c.done
				break
			}
		}
		if wait != nil {
			fc.mu.Unlock()
			<-wait
			continue
		}
		var out []*claim
		for _, h := range holes(fd, off, end) {
			c := &claim{h[0], h[1], make(chan struct{})}
			out = append(out, c)
			fc.claims = append(fc.claims, c)
		}
		fc.mu.Unlock()
		return fc, out
	}
}

func (fc *fileClaims) release(c *claim) {
	fc.mu.Lock()
	for i, o := range fc.claims {
		if o == c {
			fc.claims = append(fc.claims[:i], fc.claims[i+1:]...)
			break
		}
	}
	fc.mu.Unlock()
	close(c.done)
}

// need fetches the holes of p in [off, off+n) for ikernel.
func (s *store) need(p string, off, n int64) error {
	_, err := s.fill(p, off, n, false)
	return err
}

// fill fetches the holes of p in [off, off+n), and gives how much it fetched.
func (s *store) fill(p string, off, n int64, ahead bool) (int64, error) {
	f, err := os.OpenFile(p, os.O_RDWR, 0)
	if errors.Is(err, os.ErrNotExist) && s.names != nil && s.nameRequest("name", p) == nil {
		f, err = os.OpenFile(p, os.O_RDWR, 0)
	}
	if err != nil {
		return 0, err
	}
	defer f.Close()
	st, err := f.Stat()
	if err != nil {
		return 0, err
	}
	// dyld's prebuilt loaders hold each file's mtime: a fetch keeps the file's times.
	if sys, ok := st.Sys().(*syscall.Stat_t); ok {
		times := []syscall.Timespec{sys.Atim, sys.Mtim}
		defer syscall.UtimesNano(p, times)
	}
	// To whole blocks: a block written in part would be data, the rest of it zeros.
	end := (off + n + 4095) &^ 4095
	off &^= 4095
	if end > st.Size() {
		end = st.Size()
	}
	if off >= end {
		return 0, nil
	}
	name, _ := s.name(p)
	t0 := time.Now()
	fc, cs := s.claimHoles(p, int(f.Fd()), off, end)
	if len(cs) > 0 && !ahead {
		s.needing.Add(1)
		defer s.needing.Add(-1)
	}
	var fetched int64
	for i, c := range cs {
		b, err := s.fetch(name, c.lo, c.hi-c.lo)
		if err == nil && strings.Contains(p, "/com.apple.dyld/dyld_shared_cache_arm64e") {
			if err = s.rewrite(p, c.lo, b); err != nil {
				err = fmt.Errorf("rewrite: %w", err)
			}
		}
		if err == nil {
			_, err = f.WriteAt(b, c.lo)
		}
		if err != nil {
			for _, r := range cs[i:] {
				fc.release(r)
			}
			return fetched, err
		}
		fc.release(c)
		fetched += int64(len(b))
		s.prog.fetched.Add(int64(len(b)))
	}
	if fetched > 0 && s.log != nil {
		tag := ""
		if ahead {
			tag = "\tprefetch"
		}
		s.logMu.Lock()
		fmt.Fprintf(s.log, "%d\t%s\t%d\t%d\t%d\t%d%s\n", time.Now().UnixMilli(), name, off, n, fetched,
			time.Since(t0).Milliseconds(), tag)
		s.logMu.Unlock()
	}
	return fetched, nil
}

// prefetch fetches the profile's ranges; once all of it is there, the profile becomes PROFILE.done.
func (s *store) prefetch(profile string) {
	s.prefetchMu.Lock()
	defer s.prefetchMu.Unlock()
	defer s.prog.ended.Store(1)
	ranges, err := readProfile(profile)
	if err != nil {
		fmt.Fprintf(os.Stderr, "store: prefetch: %v\n", err)
		return
	}
	if s.ipsw != nil {
		s.prefetchIPSW(profile, ranges)
		return
	}
	if s.fetchRanges(ranges, 4) == nil {
		os.Rename(profile, profile+".done")
	}
}

// fetchRanges fetches the ranges, in their order, in pieces of at most prefetchPiece, some
// workers at a time; while ikernel's requests are being fetched, only the first worker goes on,
// unless iOS waits for these ranges (urgent). A file the root lacks is passed over; after
// prefetchErrors failed fetches it stops. It returns the last failure.
func (s *store) fetchRanges(ranges []profilePiece, workers int) error {
	const (
		prefetchPiece  = 1 << 20
		prefetchErrors = 8
	)
	var last atomic.Pointer[error]
	type piece struct {
		p      string
		off, n int64
	}
	var pieces []piece
	for _, r := range ranges {
		p := s.path(r.name)
		for at := r.off; at < r.off+r.n; at += prefetchPiece {
			pieces = append(pieces, piece{p, at, min(prefetchPiece, r.off+r.n-at)})
		}
	}
	for _, pc := range pieces {
		s.prog.total.Add(pc.n)
	}
	t0 := time.Now()
	var next, failed atomic.Int64
	var fetched atomic.Int64
	var wg sync.WaitGroup
	for w := 0; w < workers; w++ {
		wg.Add(1)
		go func(w int) {
			defer wg.Done()
			for failed.Load() < prefetchErrors {
				for w > 0 && s.needing.Load() > 0 && !s.urgent.Load() {
					time.Sleep(5 * time.Millisecond)
				}
				i := next.Add(1) - 1
				if i >= int64(len(pieces)) {
					return
				}
				pc := pieces[i]
				n, err := s.fill(pc.p, pc.off, pc.n, true)
				fetched.Add(n)
				s.prog.done.Add(pc.n)
				if err != nil && !errors.Is(err, os.ErrNotExist) {
					s.prefetchFailed()
					fmt.Fprintf(os.Stderr, "store: prefetch: %s @%d+%d: %v\n", pc.p, pc.off, pc.n, err)
					last.Store(&err)
					failed.Add(1)
				}
			}
		}(w)
	}
	wg.Wait()
	fmt.Printf("store: prefetch: %d pieces, %.1f MB fetched in %.0f s, %d failed\n", len(pieces),
		float64(fetched.Load())/(1<<20), time.Since(t0).Seconds(), failed.Load())
	if e := last.Load(); e != nil {
		return *e
	}
	return nil
}

// path is the root's file of the archive's name.
func (s *store) path(name string) string { return s.roots[0] + strings.TrimPrefix(name, "root") }

// parseProfile reads a profile's lines, "root/PATH\tOFFSET\tLENGTH".
func parseProfile(b string) []profilePiece {
	var out []profilePiece
	for _, line := range strings.Split(b, "\n") {
		c := strings.Split(line, "\t")
		if len(c) != 3 || !strings.HasPrefix(c[0], "root/") {
			continue
		}
		off, err1 := strconv.ParseInt(c[1], 10, 64)
		n, err2 := strconv.ParseInt(c[2], 10, 64)
		name := path.Clean(c[0])
		if err1 != nil || err2 != nil || off < 0 || n <= 0 || !strings.HasPrefix(name, "root/") {
			continue
		}
		out = append(out, profilePiece{name, off, n})
	}
	return out
}

// holes are the file's [start, end) ranges without data inside [off, end).
func holes(fd int, off, end int64) [][2]int64 {
	var out [][2]int64
	for pos := off; pos < end; {
		h, err := syscall.Seek(fd, pos, seekHole)
		if err != nil || h >= end {
			break
		}
		d, err := syscall.Seek(fd, h, seekData)
		if err != nil || d > end {
			d = end // ENXIO: no data after h
		}
		out = append(out, [2]int64{h, d})
		if d <= pos {
			break
		}
		pos = d
	}
	return out
}

func (s *store) fetch(name string, off, n int64) ([]byte, error) { return s.source.fetch(name, off, n) }

// serveSource is slim serve.
type serveSource struct {
	url    string
	client *http.Client
}

func (s *serveSource) String() string { return s.url }

func (s *serveSource) fetch(name string, off, n int64) ([]byte, error) {
	var segs []string
	for _, p := range strings.Split(name, "/") {
		segs = append(segs, url.PathEscape(p))
	}
	req, err := http.NewRequest("GET", s.url+"/"+strings.Join(segs, "/"), nil)
	if err != nil {
		return nil, err
	}
	req.Header.Set("Range", fmt.Sprintf("bytes=%d-%d", off, off+n-1))
	resp, err := s.client.Do(req)
	if err != nil {
		return nil, err
	}
	defer resp.Body.Close()
	switch resp.StatusCode {
	case http.StatusPartialContent:
	case http.StatusNotFound:
		return nil, syscall.ENOENT
	default:
		return nil, fmt.Errorf("%s: %s", name, resp.Status)
	}
	b := make([]byte, n)
	if _, err := io.ReadFull(resp.Body, b); err != nil {
		return nil, fmt.Errorf("%s @%d+%d: %w", name, off, n, err)
	}
	return b, nil
}

// word reads a word of the archive's file name at off, for the rewrite (a page at a time, kept).
func (s *store) word(name string, off uint64) (uint32, error) {
	const page = 16 << 10
	key := name + "@" + strconv.FormatUint(off/page, 10)
	s.wordsMu.Lock()
	b := s.words[key]
	s.wordsMu.Unlock()
	if b == nil {
		var err error
		if b, err = s.fetch(name, int64(off/page*page), page); err != nil {
			return 0, err
		}
		s.wordsMu.Lock()
		s.words[key] = b
		s.wordsMu.Unlock()
	}
	return le.Uint32(b[off%page:]), nil
}

// The dyld cache as far as the rewrite needs it: every file's mappings and every image.
type cacheLayout struct {
	maps   []cacheMap // all files', by address
	images []*cacheImage
}

type cacheMap struct {
	mapping
	file string // the archive's name of the file
}

type cacheImage struct {
	addr  uint64
	path  string
	mu    sync.Mutex
	known bool
	sects [][2]uint64 // instruction sections: addresses [lo, hi)
}

func (s *store) layout(p string) (*cacheLayout, error) {
	s.cacheMu.Lock()
	defer s.cacheMu.Unlock()
	if s.cache == nil {
		l, err := s.readLayout(filepath.Dir(p))
		if err != nil {
			return nil, err // tried again for the next piece
		}
		s.cache = l
	}
	return s.cache, nil
}

// readLayout reads the cache's headers and image list: from the phone's files, or from the
// source where they are not there yet.
func (s *store) readLayout(dir string) (*cacheLayout, error) {
	all, err := filepath.Glob(filepath.Join(dir, "dyld_shared_cache_arm64e*"))
	if err != nil {
		return nil, err
	}
	l := &cacheLayout{}
	for _, p := range all {
		if !cacheFileName.MatchString(filepath.Base(p)) {
			continue
		}
		f, err := os.Open(p)
		if err != nil {
			return nil, err
		}
		name, _ := s.name(p)
		st, err := f.Stat()
		if err != nil {
			f.Close()
			return nil, err
		}
		read := func(off, n int64) ([]byte, error) {
			if off < 0 || off+n > st.Size() {
				return nil, fmt.Errorf("%s: [%d, +%d) of %d bytes", name, off, n, st.Size())
			}
			if len(holes(int(f.Fd()), off, off+n)) > 0 {
				return s.fetch(name, off, n)
			}
			b := make([]byte, n)
			_, err := f.ReadAt(b, off)
			return b, err
		}
		if st.Size() < 0x200 {
			f.Close()
			continue
		}
		hdr, err := read(0, 0x200)
		if err != nil {
			f.Close()
			return nil, err
		}
		if string(hdr[:7]) != "dyld_v1" {
			f.Close()
			continue
		}
		moff, mcount := le.Uint32(hdr[0x10:]), le.Uint32(hdr[0x14:])
		tab, err := read(int64(moff), 32*int64(mcount))
		if err != nil {
			f.Close()
			return nil, err
		}
		for i := uint32(0); i < mcount; i++ {
			e := tab[32*i:]
			l.maps = append(l.maps, cacheMap{mapping{addr: le.Uint64(e), size: le.Uint64(e[8:]),
				foff: le.Uint64(e[16:]), initp: le.Uint32(e[28:])}, name})
		}
		if filepath.Base(p) == "dyld_shared_cache_arm64e" {
			ioff, icount := le.Uint32(hdr[0x1C0:]), le.Uint32(hdr[0x1C4:])
			list, err := read(int64(ioff), 32*int64(icount))
			var names []byte
			from, to := st.Size(), int64(0)
			for i := uint32(0); err == nil && i < icount; i++ {
				at := int64(le.Uint32(list[32*i+24:]))
				from, to = min(from, at), max(to, min(at+1024, st.Size()))
			}
			if err == nil && from < to {
				names, err = read(from, to-from)
			}
			if err != nil {
				f.Close()
				return nil, err
			}
			for i := uint32(0); i < icount; i++ {
				e := list[32*i:]
				path, _, _ := bytes.Cut(names[min(int64(le.Uint32(e[24:]))-from, int64(len(names))):], []byte{0})
				l.images = append(l.images, &cacheImage{addr: le.Uint64(e), path: string(path)})
			}
		}
		f.Close()
	}
	sort.Slice(l.maps, func(i, j int) bool { return l.maps[i].addr < l.maps[j].addr })
	sort.Slice(l.images, func(i, j int) bool { return l.images[i].addr < l.images[j].addr })
	if len(l.images) == 0 {
		return nil, errors.New("no image list in the cache's main file")
	}
	return l, nil
}

// sections reads an image's instruction sections from its load commands (from the source:
// the phone may not have them yet).
func (s *store) sections(l *cacheLayout, im *cacheImage) ([][2]uint64, error) {
	im.mu.Lock()
	defer im.mu.Unlock()
	if im.known {
		return im.sects, nil
	}
	var sects [][2]uint64
	m := l.mappingAt(im.addr)
	if m == nil {
		return nil, fmt.Errorf("image %s at %#x is in no mapping", im.path, im.addr)
	}
	at := func(a uint64) uint64 { return m.foff + a - m.addr }
	read := func(a uint64, n int) ([]byte, error) { return s.fetch(m.file, int64(at(a)), int64(n)) }
	h, err := read(im.addr, 32)
	if err != nil {
		return nil, err
	}
	if le.Uint32(h) != machMagic64 {
		return nil, fmt.Errorf("image %s at %#x has no Mach-O header", im.path, im.addr)
	}
	ncmds, size := le.Uint32(h[16:]), le.Uint32(h[20:])
	cmds, err := read(im.addr+32, int(size))
	if err != nil {
		return nil, err
	}
	for i, lc := uint32(0), uint32(0); i < ncmds && lc+8 <= size; i++ {
		cmd, csize := le.Uint32(cmds[lc:]), le.Uint32(cmds[lc+4:])
		if csize < 8 || lc+csize > size {
			break
		}
		if cmd == lcSegment64 && csize >= 72 {
			nsects := le.Uint32(cmds[lc+64:])
			for k, sp := uint32(0), lc+72; k < nsects && sp+80 <= lc+csize; k, sp = k+1, sp+80 {
				addr, ssize, flags := le.Uint64(cmds[sp+32:]), le.Uint64(cmds[sp+40:]), le.Uint32(cmds[sp+64:])
				if flags&(sectInstrPure|sectInstrSome) != 0 {
					sects = append(sects, [2]uint64{addr, addr + ssize})
				}
			}
		}
		lc += csize
	}
	im.sects, im.known = sects, true
	return sects, nil
}

func (l *cacheLayout) mappingAt(addr uint64) *cacheMap {
	i := sort.Search(len(l.maps), func(i int) bool { return l.maps[i].addr+l.maps[i].size > addr })
	if i < len(l.maps) && l.maps[i].addr <= addr {
		return &l.maps[i]
	}
	return nil
}

// rewrite gives a piece of the cache's file p, at file offset off, the processor rewrite of
// cache -cpu-only (rewriteCode): the instruction sections of the images in an executable
// mapping, the stubs of an executable mapping with no image. It does not slide the cache or
// make the code patches (cache's full preparation): the source has them.
func (s *store) rewrite(p string, off int64, b []byte) error {
	l, err := s.layout(p)
	if err != nil {
		return err
	}
	name, _ := s.name(p)
	lo, hi := uint64(off), uint64(off)+uint64(len(b))
	var wordErr error // a word beyond the piece that could not be read: the piece is not right
	for i := range l.maps {
		m := &l.maps[i]
		if m.file != name || m.initp&4 == 0 || m.foff >= hi || m.foff+m.size <= lo {
			continue
		}
		// Words by file offset: the piece's own, or the source's beyond it.
		word := func(at uint64) uint32 {
			if at >= lo && at+4 <= hi {
				return le.Uint32(b[at-lo:])
			}
			w, err := s.word(name, at)
			if err != nil {
				wordErr = err
				return 0
			}
			return w
		}
		put := func(at uint64, w uint32) {
			if at >= lo && at+4 <= hi {
				le.PutUint32(b[at-lo:], w)
			}
		}
		toAddr := func(fo uint64) uint64 { return m.addr + fo - m.foff }
		alo, ahi := toAddr(max(lo, m.foff)), toAddr(min(hi, m.foff+m.size))
		// The images whose code can lie in [alo, ahi): from the last one at or before alo.
		first := sort.Search(len(l.images), func(k int) bool { return l.images[k].addr > alo }) - 1
		if first < 0 {
			first = 0
		}
		inMap := false
		for k := range l.images {
			if a := l.images[k].addr; a >= m.addr && a < m.addr+m.size {
				inMap = true
				break
			}
		}
		if !inMap {
			if s.opts.NoPauth {
				// A stub's two words may begin before the piece.
				start := m.foff
				if lo >= m.foff+4 {
					start = lo - 4
				}
				for at := start; at+8 <= m.foff+m.size && at+4 < hi; at += 4 {
					if word(at) == stubLoad && word(at+4) == stubBranch {
						put(at+4, plainPauth(stubBranch))
					}
				}
			}
			continue
		}
		for k := first; k < len(l.images) && l.images[k].addr < ahi; k++ {
			im := l.images[k]
			if im.addr < m.addr || im.addr >= m.addr+m.size || codeKeep[im.path] {
				continue
			}
			sects, err := s.sections(l, im)
			if err != nil {
				return err
			}
			for _, sc := range sects {
				if sc[0] < m.addr || sc[1] > m.addr+m.size {
					continue
				}
				from, to := m.foff+sc[0]-m.addr, m.foff+sc[1]-m.addr // the section, in the file
				for at := max(from, lo); at+4 <= min(to, hi); at += 4 {
					w := word(at)
					r := plainPauth(w)
					if r == 0 && s.opts.NoPauth && w&xpacdMask == xpaci {
						r = insnNop
					}
					if r == 0 && s.opts.Ldar {
						r = plainLdapr(w)
					}
					if r == 0 && s.opts.NoLse2 {
						r = emptySlotCheckAt(word, at, from, to)
					}
					if r == 0 && s.opts.SoftPacga {
						r = softPacga(w)
					}
					if r != 0 {
						put(at, r)
					}
				}
			}
		}
	}
	return wordErr
}
