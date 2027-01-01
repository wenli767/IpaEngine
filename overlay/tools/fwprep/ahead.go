package main

import (
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"regexp"
	"syscall"
)

// aheadWorkers fetch such a profile. slim serve answers small ranges one by one.
const aheadWorkers = 8

var aheadName = regexp.MustCompile(`^[a-z]+$`)

// ahead starts fetching what NAME.profile beside the root lists and the root does not have yet,
// and answers at once. The app shows its progress like the first prefetch's. A profile that
// failed is fetched again the next time it is asked for. iOS's own requests go first, until
// a call says that iOS waits for the profile now. Profiles are fetched one after another; while
// iOS waits for one, the one before it is hurried too.
func (s *store) ahead(name string, now bool) error {
	if !aheadName.MatchString(name) {
		return syscall.EINVAL
	}
	s.aheadMu.Lock()
	defer s.aheadMu.Unlock()
	if running, asked := s.aheadOf[name]; asked {
		if running && now {
			s.aheadNow[name] = true
			s.urgent.Store(true)
		}
		return nil
	}
	ranges, err := readProfile(filepath.Join(filepath.Dir(s.roots[0]), name+".profile"))
	if errors.Is(err, os.ErrNotExist) {
		return syscall.ENOENT
	}
	if err != nil {
		return err
	}
	if s.aheadOf == nil {
		s.aheadOf = map[string]bool{}
		s.aheadNow = map[string]bool{}
	}
	s.aheadOf[name] = true
	if now {
		s.aheadNow[name] = true
		s.urgent.Store(true)
	}
	go func() {
		err := s.fetchAhead(name, ranges)
		s.aheadMu.Lock()
		defer s.aheadMu.Unlock()
		delete(s.aheadNow, name)
		s.urgent.Store(len(s.aheadNow) > 0)
		if err != nil {
			delete(s.aheadOf, name)
		} else {
			s.aheadOf[name] = false
		}
	}()
	return nil
}

// prefetchFailed tells the app of a failed prefetch, unless it is a profile that iOS does not
// wait for: that one is fetched again the next time it is asked for.
func (s *store) prefetchFailed() {
	if !s.extra.Load() || s.urgent.Load() {
		s.prog.failed()
	}
}

func (s *store) fetchAhead(name string, ranges []profilePiece) error {
	s.prefetchMu.Lock()
	defer s.prefetchMu.Unlock()
	ranges = s.absent(ranges)
	if len(ranges) == 0 {
		return nil
	}
	fmt.Printf("store: ahead: %s, %d ranges\n", name, len(ranges))
	s.extra.Store(true)
	defer s.extra.Store(false)
	s.prog.total.Store(0)
	s.prog.done.Store(0)
	s.prog.ended.Store(0)
	defer s.prog.ended.Store(1)
	if s.ipsw != nil {
		return s.fetchIPSW(ranges)
	}
	return s.fetchRanges(ranges, aheadWorkers)
}
