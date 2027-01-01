// SPDX-License-Identifier: GPL-3.0-or-later

package main

import (
	"errors"
	"flag"
	"fmt"
	"io"
	"net"
	"net/http"
	"os"
	"path"
	"path/filepath"
	"slices"
	"strings"
	"sync"
	"sync/atomic"
	"syscall"
	"time"

	"idroid/tools/fwprep/aea"
)

// ipswSource gives the store pieces of the root's files from the IPSW itself (docs/lazy-store.md
// in IpaEngine, "Fetching from Apple"): the index says where an image holds a file, and the
// images are decrypted a segment of 1 MiB at a time. A piece of the dyld cache comes slid and
// with its reads of TPIDRRO_EL0 rewritten, as prepareCacheFile does to a whole file. The
// processor's rewrite is the store's (rewrite), and the code patches are fwprep job's.
type ipswSource struct {
	ix     *netIndex
	url    string
	file   *rangeFile
	ipsw   *localIPSW
	images []*ipswImage

	mu    sync.Mutex
	cache map[string]*rawCache // the dyld cache's files, by name
}

type ipswImage struct {
	archive *aea.Reader
	offset  int64 // of the member in the IPSW
}

// ipswSegment is a segment of an image: the least that can be downloaded.
type ipswSegment struct{ image, index int }

const (
	ipswPlainCache = 8 << 20 // decrypted segments kept in memory, for each image
	ipswKeep       = 64      // MB of the IPSW kept on the disk, by default
)

// openIPSWSource opens the IPSW the index names, or the same file at url, with what is
// downloaded of it kept in the file cache.
func openIPSWSource(index, url, cache, keys string, limit int64) (*ipswSource, error) {
	ix, err := readIndex(index)
	if err != nil {
		return nil, err
	}
	if url == "" {
		url = ix.url
	}
	r, err := openRangeFile(cache, &httpReader{url: url, size: ix.size, client: ipswClient(), once: true}, ix.size, limit)
	if err != nil {
		return nil, err
	}
	s, err := newIPSWSource(ix, r, keys)
	if err != nil {
		r.Close()
		return nil, err
	}
	s.url = url
	return s, nil
}

func newIPSWSource(ix *netIndex, r *rangeFile, keys string) (*ipswSource, error) {
	fw := firmwares[phoneDevice]
	if ix.size != fw.ipswSize {
		return nil, fmt.Errorf("the index is of an IPSW of %d bytes, not %d", ix.size, fw.ipswSize)
	}
	ipsw, err := parseLocalIPSW(r, ix.size, fw.members())
	if err != nil {
		return nil, err
	}
	s := &ipswSource{ix: ix, file: r, ipsw: ipsw, cache: map[string]*rawCache{}}
	for _, im := range ix.images {
		section, size, err := ipsw.section(im.name)
		if err != nil {
			return nil, err
		}
		offset, err := ipsw.members[im.name].DataOffset()
		if err != nil {
			return nil, err
		}
		key, err := archiveKey(section, size, filepath.Join(keys, im.name+".key"))
		if err != nil {
			return nil, fmt.Errorf("%s: %w", im.name, err)
		}
		a, err := aea.NewReader(section, size, key, ipswPlainCache)
		if err != nil {
			return nil, fmt.Errorf("%s: %w", im.name, err)
		}
		s.images = append(s.images, &ipswImage{a, offset})
	}
	return s, nil
}

// image reads an image's plaintext. A segment that does not authenticate is downloaded again,
// once.
func (s *ipswSource) image(i int) io.ReaderAt { return imageReader{s, i} }

type imageReader struct {
	s *ipswSource
	i int
}

func (r imageReader) ReadAt(p []byte, off int64) (int, error) {
	im := r.s.images[r.i]
	n, err := im.archive.ReadAt(p, off)
	if err == nil || err == io.EOF || errors.As(err, new(*rangeError)) {
		return n, err
	}
	for _, g := range r.s.segments(r.i, off, int64(len(p))) {
		r.s.file.forget(r.s.source(g))
	}
	return im.archive.ReadAt(p, off)
}

// segments are the image's segments that hold [off, off+n) of its plaintext.
func (s *ipswSource) segments(image int, off, n int64) []ipswSegment {
	var out []ipswSegment
	if n <= 0 {
		return nil
	}
	size := s.images[image].archive.SegmentSize()
	for i := off / size; i*size < off+n; i++ {
		out = append(out, ipswSegment{image, int(i)})
	}
	return out
}

// source is where the IPSW holds a segment.
func (s *ipswSource) source(g ipswSegment) span {
	im := s.images[g.image]
	off, n, ok := im.archive.SourceSpan(int64(g.index) * im.archive.SegmentSize())
	if !ok {
		return span{}
	}
	return span{im.offset + off, im.offset + off + n}
}

func (s *ipswSource) lookup(name string) (*netFile, error) {
	f := s.ix.files[strings.TrimPrefix(name, "root/")]
	if f == nil {
		return nil, syscall.ENOENT
	}
	return f, nil
}

// needs are the segments that hold [off, off+n) of the archive's file name. A compressed file's
// chunk table says where, and is downloaded for it; with guess, the place is taken in
// proportion instead, and nothing is downloaded.
func (s *ipswSource) needs(name string, off, n int64, guess bool) ([]ipswSegment, error) {
	f, err := s.lookup(name)
	if err != nil {
		return nil, err
	}
	if isCacheFile(name) {
		end := (off + n + cachePage - 1) &^ (cachePage - 1)
		off &^= cachePage - 1
		n = end - off
	}
	n = min(n, f.size-off)
	if n <= 0 {
		return nil, nil
	}
	var parts []span // of the stream
	size := extents{ranges: f.stream}.size()
	switch {
	case f.method == 0:
		parts = []span{{off, off + n}}
	case !decmpfsInResource(f.method) || size <= 1<<20:
		parts = []span{{0, size}}
	case guess:
		table := 4 * (f.size/decmpfsChunk + 2)
		at := func(o int64) int64 { return int64(float64(o) / float64(f.size) * float64(size)) }
		parts = []span{{0, min(table, size)}, {at(off), min(at(off+n)+1, size)}}
	default:
		chunks, err := decmpfsChunks(f.method, extents{s.image(f.image), f.stream}, size, uint64(f.size))
		if err != nil {
			return nil, err
		}
		for i := off / decmpfsChunk; i*decmpfsChunk < off+n; i++ {
			parts = append(parts, span{chunks[i][0], chunks[i][0] + chunks[i][1]})
		}
		parts = mergeSpans(parts)
	}
	var out []ipswSegment
	for _, p := range parts {
		at := int64(0)
		for _, r := range f.stream {
			lo, hi := max(p.Start, at), min(p.End, at+r.Length)
			if lo < hi {
				out = append(out, s.segments(f.image, r.Offset+lo-at, hi-lo)...)
			}
			at += r.Length
		}
	}
	return sortSegments(out), nil
}

// sortSegments puts them in the IPSW's order, each once.
func sortSegments(g []ipswSegment) []ipswSegment {
	slices.SortFunc(g, func(a, b ipswSegment) int {
		if a.image != b.image {
			return a.image - b.image
		}
		return a.index - b.index
	})
	return slices.Compact(g)
}

func (s *ipswSource) fetch(name string, off, n int64) ([]byte, error) {
	f, err := s.lookup(name)
	if err != nil {
		return nil, err
	}
	if !isCacheFile(name) {
		return f.read(s.image(f.image), off, n)
	}
	s.mu.Lock()
	c := s.cache[name]
	if c == nil {
		c = &rawCache{size: f.size, read: func(off, n int64) ([]byte, error) { return f.read(s.image(f.image), off, n) }}
		s.cache[name] = c
	}
	s.mu.Unlock()
	return c.prepared(off, n)
}

func (s *ipswSource) String() string { return s.url }

// ipswClient gives up on a server that is silent, not on a slow one: a segment is 1 MB at most,
// a run of them ipswBatch.
func ipswClient() *http.Client {
	return &http.Client{Timeout: 5 * time.Minute, Transport: &http.Transport{
		Proxy: http.ProxyFromEnvironment, MaxIdleConnsPerHost: 8,
		DialContext:           (&net.Dialer{Timeout: 15 * time.Second}).DialContext,
		TLSHandshakeTimeout:   15 * time.Second,
		ResponseHeaderTimeout: 30 * time.Second,
	}}
}

// Prefetch ----------------------------------------------------------------------------------

const (
	ipswBatch   = 4 << 20 // downloaded at a time, by each worker
	ipswWorkers = 4
	ipswErrors  = 3 // batches that fail before the prefetch stops
)

// ipswWork is a batch: segments next to each other in the IPSW's order, and the ranges of files
// that begin in them.
type ipswWork struct {
	segs   []ipswSegment
	bytes  int64
	pieces []profilePiece
	uses   []span // of the IPSW: what the pieces are read from, segs and those of batches before
}

// batches puts the ranges in the order of the IPSW, so that each segment is downloaded once and
// all that is wanted of it is written then.
func (s *ipswSource) batches(ranges []profilePiece) ([]*ipswWork, error) {
	type placed struct {
		profilePiece
		segs []ipswSegment
	}
	var all []placed
	for _, r := range ranges {
		for at := r.off; at < r.off+r.n; at += 1 << 20 {
			p := profilePiece{r.name, at, min(1<<20, r.off+r.n-at)}
			segs, err := s.needs(p.name, p.off, p.n, false)
			if errors.Is(err, syscall.ENOENT) {
				break
			}
			if err != nil {
				return nil, fmt.Errorf("%s @%d: %w", p.name, p.off, err)
			}
			if len(segs) > 0 {
				all = append(all, placed{p, segs})
			}
		}
	}
	slices.SortStableFunc(all, func(a, b placed) int {
		if c := a.segs[0].image - b.segs[0].image; c != 0 {
			return c
		}
		return a.segs[0].index - b.segs[0].index
	})
	seen := map[ipswSegment]bool{}
	var out []*ipswWork
	for _, p := range all {
		if len(out) == 0 || out[len(out)-1].bytes >= ipswBatch {
			out = append(out, &ipswWork{})
		}
		w := out[len(out)-1]
		w.pieces = append(w.pieces, p.profilePiece)
		for _, g := range p.segs {
			at := s.source(g)
			w.uses = append(w.uses, at)
			if !seen[g] {
				seen[g] = true
				w.segs = append(w.segs, g)
				w.bytes += at.End - at.Start
			}
		}
	}
	for _, w := range out {
		w.segs = sortSegments(w.segs)
	}
	return out, nil
}

// prefetchIPSW fetches the profile's ranges; once all of it is there, the profile becomes
// PROFILE.done. It returns the last failure.
func (s *store) prefetchIPSW(profile string, ranges []profilePiece) error {
	if err := s.fetchIPSW(ranges); err != nil {
		return err
	}
	return os.Rename(profile, profile+".done")
}

// fetchIPSW fetches the ranges that are not in the root yet. The progress is in bytes of the
// download. While ikernel's requests are being fetched, only the first worker goes on, unless
// iOS waits for these ranges (urgent). It returns the last failure.
func (s *store) fetchIPSW(ranges []profilePiece) error {
	t0 := time.Now()
	var last atomic.Value
	fail := func(err error) {
		last.Store(&prefetchError{err})
		s.prefetchFailed()
		fmt.Fprintf(os.Stderr, "store: prefetch: %v\n", err)
	}
	work, err := s.ipsw.batches(s.absent(ranges))
	if err != nil {
		fail(err)
		return err
	}
	var total int64
	uses := map[int64]int{}
	for _, w := range work {
		total += w.bytes
		for _, u := range w.uses {
			uses[u.Start]++
		}
	}
	s.ipsw.file.hold(uses, s.keep)
	defer s.ipsw.file.hold(nil, s.keep)
	s.prog.total.Add(total) // at once: net-install takes the first total it sees
	var next, failed, fetched atomic.Int64
	var wg sync.WaitGroup
	for w := range ipswWorkers {
		wg.Add(1)
		go func() {
			defer wg.Done()
			for failed.Load() < ipswErrors {
				for w > 0 && s.needing.Load() > 0 && !s.urgent.Load() { // iOS's own requests go first
					time.Sleep(5 * time.Millisecond)
				}
				i := next.Add(1) - 1
				if i >= int64(len(work)) {
					return
				}
				w := work[i]
				var spans []span
				for _, g := range w.segs {
					spans = append(spans, s.ipsw.source(g))
				}
				var got int64
				if err := s.ipsw.file.ensure(spans, func(n int64) { got += n; s.prog.done.Add(n) }); err != nil {
					fail(err)
					failed.Add(1)
					continue
				}
				s.prog.done.Add(w.bytes - got) // what was there already
				for _, p := range w.pieces {
					n, err := s.fill(s.path(p.name), p.off, p.n, true)
					fetched.Add(n)
					if err != nil && !errors.Is(err, os.ErrNotExist) {
						fail(fmt.Errorf("%s @%d+%d: %w", p.name, p.off, p.n, err))
						failed.Add(1)
						break
					}
				}
				s.ipsw.file.used(w.uses)
			}
		}()
	}
	wg.Wait()
	fmt.Printf("store: prefetch: %d batches, %.1f MB downloaded for %.1f MB of files in %.0f s, %d failed\n", len(work),
		float64(s.ipsw.file.fetched.Load())/1e6, float64(fetched.Load())/1e6, time.Since(t0).Seconds(), failed.Load())
	if failed.Load() == 0 {
		return nil
	}
	return last.Load().(*prefetchError).error
}

type prefetchError struct{ error }

// absent are the ranges with a hole in the root, or whose file is not made yet.
func (s *store) absent(ranges []profilePiece) []profilePiece {
	var out []profilePiece
	var f *os.File
	open := ""
	for _, r := range ranges {
		if r.name != open || f == nil {
			if f != nil {
				f.Close()
			}
			f, _ = os.Open(s.path(r.name))
			open = r.name
		}
		if f == nil {
			if s.names != nil {
				out = append(out, r)
			}
			continue
		}
		if st, err := f.Stat(); err == nil && r.off < st.Size() && len(holes(int(f.Fd()), r.off, min(r.off+r.n, st.Size()))) > 0 {
			out = append(out, r)
		}
	}
	if f != nil {
		f.Close()
	}
	return out
}

// The dyld cache's files as Apple made them -----------------------------------------------

const cachePage = 16 << 10

func isCacheFile(name string) bool {
	return cacheFileName.MatchString(path.Base(name)) && path.Base(path.Dir(name)) == "com.apple.dyld"
}

// rawCache prepares pieces of one of the cache's files.
type rawCache struct {
	size int64
	read func(off, n int64) ([]byte, error)

	mu     sync.Mutex
	ready  bool
	slides []slidMapping
	code   []mapping
}

// slidMapping is a mapping with its slide information (version 5).
type slidMapping struct {
	mapping
	pageSize uint64
	add      uint64
	starts   []uint16
}

// tables reads the header, the mappings and their slide information, once.
func (c *rawCache) tables() error {
	c.mu.Lock()
	defer c.mu.Unlock()
	if c.ready {
		return nil
	}
	h, err := c.read(0, min(c.size, 4096))
	if err != nil {
		return err
	}
	if len(h) < 0x200 || string(h[:7]) != "dyld_v1" {
		return errors.New("no dyld cache header")
	}
	table := func(offAt, countAt int, entry uint32) ([]byte, error) {
		off, count := le.Uint32(h[offAt:]), le.Uint32(h[countAt:])
		if off == 0 || count == 0 {
			return nil, nil
		}
		if count > 1024 {
			return nil, fmt.Errorf("%d cache mappings", count)
		}
		return c.read(int64(off), int64(count*entry))
	}
	var slides []slidMapping
	b, err := table(0x138, 0x13c, 56)
	if err != nil {
		return err
	}
	for ; len(b) >= 56; b = b[56:] {
		m := slidMapping{mapping: mapping{addr: le.Uint64(b), size: le.Uint64(b[8:]), foff: le.Uint64(b[16:]),
			sfoff: le.Uint64(b[24:]), sfsize: le.Uint64(b[32:]), initp: le.Uint32(b[52:])}}
		if m.sfsize == 0 {
			continue
		}
		s, err := c.read(int64(m.sfoff), int64(m.sfsize))
		if err != nil {
			return err
		}
		if len(s) < 24 || le.Uint32(s) != 5 {
			return fmt.Errorf("slide info not handled (mapping at %#x)", m.addr)
		}
		count := uint64(le.Uint32(s[8:]))
		m.pageSize, m.add = uint64(le.Uint32(s[4:])), le.Uint64(s[16:])
		if m.pageSize != cachePage || m.foff%cachePage != 0 || 24+2*count > uint64(len(s)) {
			return fmt.Errorf("slide info out of range (mapping at %#x)", m.addr)
		}
		for i := uint64(0); i < count; i++ {
			m.starts = append(m.starts, le.Uint16(s[24+2*i:]))
		}
		slides = append(slides, m)
	}
	var code []mapping
	if b, err = table(0x10, 0x14, 32); err != nil {
		return err
	}
	for ; len(b) >= 32; b = b[32:] {
		m := mapping{addr: le.Uint64(b), size: le.Uint64(b[8:]), foff: le.Uint64(b[16:]), initp: le.Uint32(b[28:])}
		if m.initp&4 != 0 {
			code = append(code, m)
		}
	}
	c.slides, c.code, c.ready = slides, code, true
	return nil
}

// prepared gives [off, off+n), slid and with its reads of TPIDRRO_EL0 rewritten. A page's chain
// of pointers begins in the page, so whole pages are read.
func (c *rawCache) prepared(off, n int64) ([]byte, error) {
	if off < 0 || n < 0 || off > c.size || n > c.size-off {
		return nil, fmt.Errorf("[%d, +%d) of a cache file of %d bytes", off, n, c.size)
	}
	if err := c.tables(); err != nil {
		return nil, err
	}
	lo := off &^ (cachePage - 1)
	hi := min((off+n+cachePage-1)&^(cachePage-1), c.size)
	b, err := c.read(lo, hi-lo)
	if err != nil {
		return nil, err
	}
	for _, m := range c.slides {
		for at := max(uint64(lo), m.foff); at < min(uint64(hi), m.foff+m.size); at += cachePage {
			page := (at - m.foff) / cachePage
			if page >= uint64(len(m.starts)) || m.starts[page] == pageAttrNoRebase {
				continue
			}
			if err := slidePage(b[at-uint64(lo):min(at+cachePage, uint64(hi))-uint64(lo)], m.starts[page], m.add); err != nil {
				return nil, fmt.Errorf("page at %#x: %w", m.addr+at-m.foff, err)
			}
		}
	}
	for _, m := range c.code {
		from, to := max(uint64(lo), m.foff), min(uint64(hi), m.foff+m.size)
		if from < to {
			rewriteTpidrro(b, mapping{foff: from - uint64(lo), size: to - from})
		}
	}
	return b[off-lo:][:n], nil
}

// slidePage is applySlideV5 for one page.
func slidePage(b []byte, start uint16, add uint64) error {
	for loc := uint64(start); ; {
		if loc+8 > uint64(len(b)) {
			return errors.New("rebase chain leaves its page")
		}
		raw := le.Uint64(b[loc:])
		value := add + raw&(1<<34-1)
		if raw>>63 == 0 {
			value |= (raw >> 34 & 0xFF) << 56
		}
		le.PutUint64(b[loc:], value)
		next := raw >> 52 & 0x7FF
		if next == 0 {
			return nil
		}
		loc += next * 8
	}
}

// Planning --------------------------------------------------------------------------------

// planCmd says how much a phone downloads for a list of profiles:
//
//	fwprep plan -index INDEX -cache FILE [-keys DIR] PROFILE...
//
// It needs the images' segment tables (about 1 MB), and downloads them if FILE lacks them.
func planCmd(args []string) error {
	fl := flag.NewFlagSet("plan", flag.ExitOnError)
	index := fl.String("index", "", "the index (fwprep index)")
	url := fl.String("ipsw", "", "the IPSW's URL (default: the index's)")
	cache := fl.String("cache", "", "the file that keeps what is downloaded")
	keys := fl.String("keys", ".", "the folder for the images' keys")
	fl.Parse(args)
	if *index == "" || *cache == "" || fl.NArg() == 0 {
		usage()
	}
	s, err := openIPSWSource(*index, *url, *cache, *keys, 0)
	if err != nil {
		return err
	}
	defer s.file.Close()
	all := map[ipswSegment]bool{}
	var wanted int64
	for _, name := range fl.Args() {
		pieces, err := readProfile(name)
		if err != nil {
			return err
		}
		none := 0
		for _, p := range pieces {
			g, err := s.needs(p.name, p.off, p.n, true)
			if err != nil {
				none++
				continue
			}
			wanted += p.n
			for _, x := range g {
				all[x] = true
			}
		}
		fmt.Printf("%s: %d ranges, %d of files that are not in the IPSW\n", name, len(pieces), none)
	}
	segs := make([]int, len(s.images))
	bytes := make([]int64, len(s.images))
	var total, have int64
	for g := range all {
		p := s.source(g)
		segs[g.image]++
		bytes[g.image] += p.End - p.Start
		total += p.End - p.Start
		if len(s.file.missing(p)) == 0 {
			have += p.End - p.Start
		}
	}
	for i, im := range s.ix.images {
		fmt.Printf("%s: %d segments, %.1f MB\n", im.name, segs[i], float64(bytes[i])/1e6)
	}
	fmt.Printf("download: %.1f MB for %.1f MB of files; %.1f MB of it is there\n", float64(total)/1e6, float64(wanted)/1e6, float64(have)/1e6)
	return nil
}

// profilePiece is a range of a profile ("NAME\tOFFSET\tLENGTH", slim profile's lines).
type profilePiece struct {
	name   string // "root/..."
	off, n int64
}

func readProfile(name string) ([]profilePiece, error) {
	b, err := os.ReadFile(name)
	if err != nil {
		return nil, err
	}
	return parseProfile(string(b)), nil
}
