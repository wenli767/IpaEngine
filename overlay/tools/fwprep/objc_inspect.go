// SPDX-License-Identifier: GPL-3.0-or-later
package main

// A bounded read-only inspector of the *installed*, prepared libobjc code.
// Called only by Share Logs, never by boot, audio, WebKit or the crash handler.
import (
	"bytes"
	"encoding/hex"
	"flag"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"runtime"
	"sort"
	"strings"
)

const (
	inspectMaxFiles    = 64
	inspectMaxMappings = 64
	inspectMaxImages   = 20000
	inspectMaxCmdBytes = 65536
	inspectMaxSection  = 4 << 20
	inspectImageName   = "/usr/lib/libobjc.A.dylib"
)

type inspectMapping struct {
	address, size, offset uint64
	prot uint32
}
type inspectFile struct {
	name string
	file *os.File
	size uint64
	uuid string
	maps []inspectMapping
}
type guardCounts struct {
	guarded, eligible, unexpected, ranges int
}
func readAtBounded(f io.ReaderAt, start, length, size uint64) ([]byte, error) {
	if start > size || length > size-start || length > inspectMaxSection {
		return nil, fmt.Errorf("read past inspected file limits")
	}
	data := make([]byte, int(length))
	_, err := f.ReadAt(data, int64(start))
	return data, err
}
func mappedOffset(m inspectMapping, addr, length uint64) (uint64, bool) {
	if addr < m.address || length > m.size || addr-m.address > m.size-length {
		return 0, false
	}
	return m.offset + (addr - m.address), true
}
func openInspectFile(path, name string) (*inspectFile, error) {
	f, err := os.Open(path) // must remain O_RDONLY
	if err != nil { return nil, err }
	closeOnError := func(e error) (*inspectFile, error) { f.Close(); return nil, e }
	st, err := f.Stat()
	if err != nil || !st.Mode().IsRegular() || st.Size() < 0x200 {
		return closeOnError(fmt.Errorf("unreadable cache header"))
	}
	size := uint64(st.Size())
	hdr, err := readAtBounded(f, 0, 0x200, size)
	if err != nil || !bytes.HasPrefix(hdr, []byte("dyld_v1")) {
		return closeOnError(fmt.Errorf("unrecognized cache header"))
	}
	off, count := le.Uint32(hdr[0x10:]), le.Uint32(hdr[0x14:])
	if count == 0 || count > inspectMaxMappings || uint64(off)+uint64(count)*32 > size {
		return closeOnError(fmt.Errorf("invalid cache mapping table"))
	}
	tab, err := readAtBounded(f, uint64(off), uint64(count)*32, size)
	if err != nil { return closeOnError(err) }
	maps := make([]inspectMapping, 0, count)
	for i := uint32(0); i < count; i++ {
		p := tab[i*32:]
		m := inspectMapping{le.Uint64(p), le.Uint64(p[8:]), le.Uint64(p[16:]), le.Uint32(p[28:])}
		if m.size > size || m.offset > size-m.size || m.size > ^uint64(0)-m.address {
			return closeOnError(fmt.Errorf("invalid cache backing map"))
		}
		maps = append(maps, m)
	}
	return &inspectFile{name, f, size, hex.EncodeToString(hdr[0x58:0x68]), maps}, nil
}
func inspectCacheDir(root string) string {
	return filepath.Join(root, "private/preboot/Cryptexes/OS/System/Library/Caches/com.apple.dyld")
}
func findGuardCode(files []*inspectFile) ([]byte, string, error) {
	main := files[0]
	hdr, err := readAtBounded(main.file, 0, 0x200, main.size)
	if err != nil { return nil, "", err }
	// dyld_cache_header's legacy imageInfoOffset/count, as used by the pinned
	// crash reporter (base + 0x1c0); never scan an arbitrary cache range.
	infoOff, infoCount := le.Uint32(hdr[0x1c0:]), le.Uint32(hdr[0x1c4:])
	if infoOff == 0 || infoCount == 0 || infoCount > inspectMaxImages ||
		uint64(infoOff)+uint64(infoCount)*32 > main.size {
		return nil, "", fmt.Errorf("unknown cache image index")
	}
	infos, err := readAtBounded(main.file, uint64(infoOff), uint64(infoCount)*32, main.size)
	if err != nil { return nil, "", err }
	var imageAddr uint64
	hits := 0
	for i := uint32(0); i < infoCount; i++ {
		row := infos[i*32:]
		pathOff := uint64(le.Uint32(row[24:]))
		if pathOff >= main.size { continue }
		n := uint64(256)
		if n > main.size-pathOff { n = main.size-pathOff }
		name, err := readAtBounded(main.file, pathOff, n, main.size)
		if err != nil { continue }
		if nul := bytes.IndexByte(name, 0); nul >= 0 && string(name[:nul]) == inspectImageName {
			imageAddr, hits = le.Uint64(row), hits+1
		}
	}
	if hits != 1 { return nil, "", fmt.Errorf("unknown or ambiguous libobjc image") }
	for _, file := range files {
		for _, mapping := range file.maps {
			start, ok := mappedOffset(mapping, imageAddr, 32)
			if !ok || mapping.prot&4 == 0 { continue }
			hdr, err := readAtBounded(file.file, start, 32, file.size)
			if err != nil || le.Uint32(hdr) != machMagic64 || le.Uint32(hdr[4:]) != cpuTypeArm64 {
				continue
			}
			ncmds, cmdBytes := le.Uint32(hdr[16:]), le.Uint32(hdr[20:])
			if ncmds == 0 || ncmds > 256 || cmdBytes < 8 || cmdBytes > inspectMaxCmdBytes {
				return nil, "", fmt.Errorf("unrecognized libobjc load commands")
			}
			cmdOff, ok := mappedOffset(mapping, imageAddr+32, uint64(cmdBytes))
			if !ok { return nil, "", fmt.Errorf("unmapped libobjc commands") }
			commands, err := readAtBounded(file.file, cmdOff, uint64(cmdBytes), file.size)
			if err != nil { return nil, "", err }
			var id string
			var textAddr, textSize uint64
			for i, p := uint32(0), 0; i < ncmds; i++ {
				if p+8 > len(commands) { return nil, "", fmt.Errorf("truncated libobjc load commands") }
				code, size := le.Uint32(commands[p:]), int(le.Uint32(commands[p+4:]))
				if size < 8 || size > len(commands)-p { return nil, "", fmt.Errorf("malformed libobjc load command") }
				if code == lcIDDylib && size >= 24 {
					nameAt := int(le.Uint32(commands[p+8:]))
					if nameAt < size {
						value := commands[p+nameAt:p+size]
						if end := bytes.IndexByte(value, 0); end >= 0 { id = string(value[:end]) }
					}
				}
				if code == lcSegment64 && size >= 72 {
					nsect := le.Uint32(commands[p+64:])
					if nsect > 64 { return nil, "", fmt.Errorf("too many libobjc sections") }
					for j := uint32(0); j < nsect; j++ {
						pos := p+72+int(j)*80
						if pos+80 > p+size { return nil, "", fmt.Errorf("truncated libobjc section") }
						sect := commands[pos:pos+80]
						if string(bytes.TrimRight(sect[:16], "\x00")) == "__text" &&
							string(bytes.TrimRight(sect[16:32], "\x00")) == "__TEXT" &&
							le.Uint32(sect[64:])&(sectInstrPure|sectInstrSome) != 0 {
							if textSize != 0 { return nil, "", fmt.Errorf("ambiguous libobjc __text") }
							textAddr, textSize = le.Uint64(sect[32:]), le.Uint64(sect[40:])
						}
					}
				}
				p += size
			}
			if id != inspectImageName || textSize < 32 || textSize > inspectMaxSection {
				return nil, "", fmt.Errorf("unknown libobjc identity or code section")
			}
			sectionOffset, ok := mappedOffset(mapping, textAddr, textSize)
			if !ok { return nil, "", fmt.Errorf("libobjc text not within verified backing") }
			section, err := readAtBounded(file.file, sectionOffset, textSize, file.size)
			if err != nil { return nil, "", err }
			return section, file.name, nil
		}
	}
	return nil, "", fmt.Errorf("unmapped libobjc executable image")
}

// The only known upstream neighborhood: LDP X17/X9, CMP, B.NE to CBZ X9,
// EOR or CBZ X17, EOR X10/X16, BR X17, with validated miss in the same
// section. Exact expected CBZ depends on the actual branch's destination.
func inspectGuardWords(code []byte) guardCounts {
	var out guardCounts
	if len(code) < 32 || len(code)%4 != 0 { return out }
	word := func(i int) uint32 { return le.Uint32(code[i*4:]) }
	n := len(code)/4
	for i := 0; i+8 < n; i++ {
		if word(i) != bucketLoad || word(i+1) != bucketCompare { continue }
		bne := word(i+2)
		if bne&branchCondMask != branchNE { continue }
		j := i+2+int(int32(bne<<8)>>13)
		if j < 0 || j >= n || word(j)&branchCondMask != cbzX9 { continue }
		if word(i+4) != 0xCA10014A || word(i+5) != 0xD61F0220 { continue }
		cbz := word(j)
		miss := j + int(int32(cbz<<8)>>13)
		if miss < 0 || miss >= n { continue }
		out.ranges++
		expected := cbz64(uint64(i+3)*4, 17, uint64(miss)*4)
		switch word(i+3) {
		case bucketSign: out.eligible++
		case expected: out.guarded++
		default: out.unexpected++
		}
	}
	return out
}
func inspectInstalledObjc(root string) string {
	status, cap := "unknown", "unknown"
	if (runtime.GOOS == "linux" || runtime.GOOS == "android") && runtime.GOARCH == "arm64" {
		aux, err := os.ReadFile("/proc/self/auxv")
		if err == nil {
			if bits, parseErr := parseAuxvHWCAP(aux); parseErr == nil {
				status = "known"
				if bits&hwcapUSCAT != 0 { cap = "present" } else { cap = "absent" }
			}
		}
	}
	dir := inspectCacheDir(root)
	if _, err := os.Stat(dir); err != nil {
		// iOS firmware without an OS cryptex: system volume.
		dir = filepath.Join(root, "System/Library/Caches/com.apple.dyld")
	}
	prefix := fmt.Sprintf("cache-guard v1 capability=%s lse2=%s ", status, cap)
	main, err := openInspectFile(filepath.Join(dir, "dyld_shared_cache_arm64e"), "")
	if err != nil { return prefix + "state=unknown reason=unreadable-main" }
	files := []*inspectFile{main}
	defer func() { for _, f := range files { f.file.Close() } }()
	uuid := main.uuid
	prefix += "uuid=" + uuid + " "
	if uuid != phoneCacheUUID && uuid != padCacheUUID {
		return prefix + "state=unknown reason=unrecognized-firmware"
	}
	entries, err := os.ReadDir(dir)
	if err != nil { return prefix + "state=unknown reason=unreadable-directory" }
	names := []string{}
	for _, e := range entries {
		name := e.Name()
		if name != "dyld_shared_cache_arm64e" && cacheFileName.MatchString(name) {
			names = append(names, name)
		}
	}
	sort.Strings(names)
	if len(names)+1 > inspectMaxFiles { return prefix + "state=unknown reason=too-many-subcaches" }
	for _, name := range names {
		f, err := openInspectFile(filepath.Join(dir, name), name)
		if err != nil { return prefix + "state=unknown reason=unreadable-subcache" }
		files = append(files, f)
	}
	code, fileName, err := findGuardCode(files)
	if err != nil {
		return prefix + "state=unknown reason=" + errorsToReason(err)
	}
	n := inspectGuardWords(code)
	// A zero candidate count on an unexpected cache must never mean "guarded".
	classification := "unknown"
	if n.ranges > 0 && n.unexpected == 0 {
		switch {
		case n.eligible > 0: classification = "eligible-unpatched"
		case n.guarded > 0: classification = "guarded"
		}
	} else if n.unexpected > 0 {
		classification = "unexpected"
	}
	return fmt.Sprintf("%sstate=%s file=%s ranges=%d guarded=%d eligible-unpatched=%d unexpected=%d inspected-code-bytes=%d",
		prefix, classification, fileName, n.ranges, n.guarded, n.eligible, n.unexpected, len(code))
}
func errorsToReason(err error) string {
	switch {
	case err == nil: return "none"
	case strings.Contains(err.Error(), "index"): return "unrecognized-image-index"
	case strings.Contains(err.Error(), "ambiguous"): return "ambiguous-image"
	case strings.Contains(err.Error(), "unmapped"): return "unmapped-code"
	case strings.Contains(err.Error(), "text"): return "invalid-text"
	default: return "invalid-image"
	}
}
func inspectObjcCmd(args []string) error {
	fl := flag.NewFlagSet("inspect-objc", flag.ContinueOnError)
	root := fl.String("root", "", "existing installed root (read-only)")
	if err := fl.Parse(args); err != nil { return err }
	if fl.NArg() != 0 || *root == "" { return fmt.Errorf("inspect-objc requires -root DIR") }
	fmt.Println(inspectInstalledObjc(*root))
	return nil
}
