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
	"time"
)

const (
	inspectMaxFiles    = 512
	inspectMaxDirectoryEntries = 2048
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
// A pinned os.Root confines every file open to the selected installed root.
// Reject file symlinks, even those resolving within it, and reject a rename race.
func openInspectFile(dir *os.Root, name string) (*inspectFile, error) {
    before, err := dir.Lstat(name)
    if err != nil || !before.Mode().IsRegular() || before.Mode()&os.ModeSymlink != 0 {
        return nil, fmt.Errorf("unsafe-cache-file")
    }
    f, err := dir.Open(name) // os.Root opens read-only and forbids escaping the root.
    if err != nil { return nil, fmt.Errorf("unreadable-cache-file") }
    closeOnError := func(e error) (*inspectFile, error) { f.Close(); return nil, e }
    st, err := f.Stat()
    if err != nil || !st.Mode().IsRegular() || !os.SameFile(before, st) || st.Size() < 0x200 {
        return closeOnError(fmt.Errorf("invalid cache header file"))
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
    return &inspectFile{strings.TrimPrefix(name, "dyld_shared_cache_arm64e"),
        f, size, hex.EncodeToString(hdr[0x58:0x68]), maps}, nil
}
func inspectCacheDir(root string) string {
	return filepath.Join(root, "private/preboot/Cryptexes/OS/System/Library/Caches/com.apple.dyld")
}
func inspectImageAddress(main *inspectFile) (uint64, error) {
    hdr, err := readAtBounded(main.file, 0, 0x200, main.size)
    if err != nil { return 0, err }
    off, count := le.Uint32(hdr[0x1c0:]), le.Uint32(hdr[0x1c4:])
    // Match the pinned cache.go::imageAddresses rule; never fall back on
    // malformed-but-nonzero modern image tables.
    if count == 0 {
        off, count = le.Uint32(hdr[0x18:]), le.Uint32(hdr[0x1c:])
    }
    if count == 0 || count > inspectMaxImages ||
        uint64(off)+uint64(count)*32 > main.size {
        return 0, fmt.Errorf("unrecognized-image-index")
    }
    rows, err := readAtBounded(main.file, uint64(off), uint64(count)*32, main.size)
    if err != nil { return 0, fmt.Errorf("unrecognized-image-index") }
    var address uint64
    matches := 0
    for i := uint32(0); i < count; i++ {
        row := rows[i*32:]
        pathOff := uint64(le.Uint32(row[24:]))
        if pathOff >= main.size { continue }
        length := uint64(1024)
        if length > main.size-pathOff { length = main.size-pathOff }
        name, err := readAtBounded(main.file, pathOff, length, main.size)
        if err != nil { continue }
        if end := bytes.IndexByte(name, 0); end >= 0 && string(name[:end]) == inspectImageName {
            matches++
            address = le.Uint64(row)
        }
    }
    if matches != 1 { return 0, fmt.Errorf("ambiguous-image") }
    return address, nil
}

// Apple's dyld_cache_header uses 0x188/0x18c for its subcache directory.
// The modern entries carry a suffix; earlier entries use the 1-based index.
func inspectSubcacheCatalog(main *inspectFile) (map[string]string, error) {
    hdr, err := readAtBounded(main.file, 0, 0x200, main.size)
    if err != nil { return nil, err }
    count := le.Uint32(hdr[0x18c:])
    catalog := make(map[string]string)
    if count == 0 { return catalog, nil }
    if count > inspectMaxFiles { return nil, fmt.Errorf("too-many-catalog-entries") }
    stride := uint64(24)
    named := le.Uint32(hdr[0x10:]) > 0x1c8
    if named { stride = 56 }
    offset := uint64(le.Uint32(hdr[0x188:]))
    if offset < 0x200 || offset+uint64(count)*stride > main.size {
        return nil, fmt.Errorf("invalid-subcache-catalog")
    }
    table, err := readAtBounded(main.file, offset, uint64(count)*stride, main.size)
    if err != nil { return nil, fmt.Errorf("invalid-subcache-catalog") }
    for i := uint32(0); i < count; i++ {
        row := table[uint64(i)*stride:]
        suffix := fmt.Sprintf(".%d", i+1)
        if named {
            field := row[24:56]
            end := bytes.IndexByte(field, 0)
            if end < 0 { return nil, fmt.Errorf("invalid-subcache-catalog") }
            suffix = string(field[:end])
        }
        name := "dyld_shared_cache_arm64e" + suffix
        if suffix == "" || !cacheFileName.MatchString(name) || catalog[name] != "" {
            return nil, fmt.Errorf("invalid-subcache-catalog")
        }
        catalog[name] = hex.EncodeToString(row[:16])
    }
    return catalog, nil
}

func inspectTextTarget(file *inspectFile, m inspectMapping, imageAddr uint64) (uint64, uint64, error) {
    start, ok := mappedOffset(m, imageAddr, 32)
    if !ok { return 0, 0, fmt.Errorf("unmapped-image") }
    hdr, err := readAtBounded(file.file, start, 32, file.size)
    if err != nil || le.Uint32(hdr) != machMagic64 || le.Uint32(hdr[4:]) != cpuTypeArm64 {
        return 0, 0, fmt.Errorf("invalid-image-header")
    }
    ncmds, cmdBytes := le.Uint32(hdr[16:]), le.Uint32(hdr[20:])
    if ncmds == 0 || ncmds > 256 || cmdBytes < 8 || cmdBytes > inspectMaxCmdBytes {
        return 0, 0, fmt.Errorf("invalid-image-commands")
    }
    if imageAddr > ^uint64(0)-32 { return 0, 0, fmt.Errorf("invalid-image-commands") }
    cmdOff, ok := mappedOffset(m, imageAddr+32, uint64(cmdBytes))
    if !ok { return 0, 0, fmt.Errorf("unmapped-image-commands") }
    commands, err := readAtBounded(file.file, cmdOff, uint64(cmdBytes), file.size)
    if err != nil { return 0, 0, err }
    var id string
    var textAddr, textSize uint64
    for i, p := uint32(0), 0; i < ncmds; i++ {
        if p+8 > len(commands) { return 0, 0, fmt.Errorf("truncated-image-commands") }
        code, size := le.Uint32(commands[p:]), int(le.Uint32(commands[p+4:]))
        if size < 8 || size > len(commands)-p { return 0, 0, fmt.Errorf("invalid-image-commands") }
        if code == lcIDDylib && size >= 24 {
            nameAt := int(le.Uint32(commands[p+8:]))
            if nameAt >= 24 && nameAt < size {
                value := commands[p+nameAt:p+size]
                if end := bytes.IndexByte(value, 0); end >= 0 { id = string(value[:end]) }
            }
        }
        if code == lcSegment64 && size >= 72 {
            nsects := le.Uint32(commands[p+64:])
            if nsects > 64 || uint64(72)+uint64(nsects)*80 > uint64(size) {
                return 0, 0, fmt.Errorf("invalid-image-sections")
            }
            for j := uint32(0); j < nsects; j++ {
                pos := p+72+int(j)*80
                sect := commands[pos:pos+80]
                if string(bytes.TrimRight(sect[:16], "\x00")) == "__text" &&
                    string(bytes.TrimRight(sect[16:32], "\x00")) == "__TEXT" &&
                    le.Uint32(sect[64:])&(sectInstrPure|sectInstrSome) != 0 {
                    if textSize != 0 { return 0, 0, fmt.Errorf("ambiguous-text") }
                    textAddr, textSize = le.Uint64(sect[32:]), le.Uint64(sect[40:])
                }
            }
        }
        p += size
    }
    if id != inspectImageName || textSize < 32 || textSize > inspectMaxSection ||
        textAddr > ^uint64(0)-textSize {
        return 0, 0, fmt.Errorf("invalid-text")
    }
    return textAddr, textSize, nil
}

func inspectDirectoryNames(dir *os.Root) ([]string, error) {
    d, err := dir.Open(".")
    if err != nil { return nil, fmt.Errorf("unreadable-directory") }
    defer d.Close()
    entries, err := d.ReadDir(inspectMaxDirectoryEntries+1)
    if err != nil && err != io.EOF { return nil, fmt.Errorf("unreadable-directory") }
    if len(entries) > inspectMaxDirectoryEntries {
        return nil, fmt.Errorf("too-many-directory-entries")
    }
    names := []string{"dyld_shared_cache_arm64e"}
    for _, e := range entries {
        if e.Name() != "dyld_shared_cache_arm64e" && cacheFileName.MatchString(e.Name()) {
            names = append(names, e.Name())
        }
    }
    if len(names) > inspectMaxFiles { return nil, fmt.Errorf("too-many-cache-files") }
    sort.Strings(names[1:])
    return names, nil
}

// Open at most ONE subcache descriptor at a time; two short header scans
// find the Mach-O and (possibly different) executable __text backing.
func findGuardCode(dir *os.Root, main *inspectFile, names []string, deadline time.Time) ([]byte, string, error) {
    imageAddr, err := inspectImageAddress(main)
    if err != nil { return nil, "", err }
    catalog, err := inspectSubcacheCatalog(main)
    if err != nil { return nil, "", err }
    openNamed := func(name string) (*inspectFile, error) {
        if name == "dyld_shared_cache_arm64e" { return main, nil }
        expected := catalog[name]
        if expected == "" { return nil, fmt.Errorf("unrecognized-subcache") }
        file, err := openInspectFile(dir, name)
        if err != nil { return nil, err }
        if file.uuid != expected {
            file.file.Close()
            return nil, fmt.Errorf("subcache-uuid-mismatch")
        }
        return file, nil
    }
    closeNamed := func(name string, file *inspectFile) {
        if name != "dyld_shared_cache_arm64e" && file != nil { file.file.Close() }
    }
    var textAddr, textSize uint64
    headerMatches := 0
    for _, name := range names {
        if time.Now().After(deadline) { return nil, "", fmt.Errorf("inspection-time-budget") }
        file, err := openNamed(name)
        if err != nil { return nil, "", err }
        for _, m := range file.maps {
            if m.prot&4 == 0 { continue }
            if _, ok := mappedOffset(m, imageAddr, 32); !ok { continue }
            headerMatches++
            if headerMatches > 1 {
                closeNamed(name, file)
                return nil, "", fmt.Errorf("ambiguous-image")
            }
            textAddr, textSize, err = inspectTextTarget(file, m, imageAddr)
            if err != nil {
                closeNamed(name, file)
                return nil, "", err
            }
        }
        closeNamed(name, file)
    }
    if headerMatches != 1 { return nil, "", fmt.Errorf("unmapped-image") }
    var section []byte
    selected := ""
    matches := 0
    for _, name := range names {
        if time.Now().After(deadline) { return nil, "", fmt.Errorf("inspection-time-budget") }
        file, err := openNamed(name)
        if err != nil { return nil, "", err }
        for _, m := range file.maps {
            if m.prot&4 == 0 { continue }
            off, ok := mappedOffset(m, textAddr, textSize)
            if !ok { continue }
            matches++
            if matches > 1 {
                closeNamed(name, file)
                return nil, "", fmt.Errorf("ambiguous-text")
            }
            section, err = readAtBounded(file.file, off, textSize, file.size)
            if err != nil {
                closeNamed(name, file)
                return nil, "", err
            }
            selected = file.name
        }
        closeNamed(name, file)
    }
    if matches != 1 { return nil, "", fmt.Errorf("unmapped-code") }
    return section, selected, nil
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
    prefix := fmt.Sprintf("cache-guard v1 capability=%s lse2=%s ", status, cap)
    installed, err := os.OpenRoot(root)
    if err != nil { return prefix + "state=unknown reason=unreadable-root" }
    defer installed.Close()
    rel := "private/preboot/Cryptexes/OS/System/Library/Caches/com.apple.dyld"
    dir, err := installed.OpenRoot(rel)
    if err != nil {
        // iOS firmware without an OS cryptex uses the system volume.
        dir, err = installed.OpenRoot("System/Library/Caches/com.apple.dyld")
        if err != nil { return prefix + "state=unknown reason=unreadable-directory" }
    }
    defer dir.Close()
    main, err := openInspectFile(dir, "dyld_shared_cache_arm64e")
    if err != nil { return prefix + "state=unknown reason=unreadable-main" }
    defer main.file.Close()
    prefix += "uuid=" + main.uuid + " "
    if main.uuid != phoneCacheUUID && main.uuid != padCacheUUID {
        return prefix + "state=unknown reason=unrecognized-firmware"
    }
    names, err := inspectDirectoryNames(dir)
    if err != nil { return prefix + "state=unknown reason=" + errorsToReason(err) }
    code, fileName, err := findGuardCode(dir, main, names, time.Now().Add(6*time.Second))
    if err != nil {
        return prefix + "state=unknown reason=" + errorsToReason(err)
    }
    n := inspectGuardWords(code)
    classification := "unknown"
    if n.ranges > 0 && n.unexpected == 0 {
        if n.eligible > 0 && n.guarded == 0 {
            classification = "eligible-unpatched"
        } else if n.guarded > 0 && n.eligible == 0 {
            classification = "guarded"
        } // Mixed original/guarded state is not an intact guard.
    } else if n.unexpected > 0 {
        classification = "unexpected"
    }
    return fmt.Sprintf("%sstate=%s file=%s ranges=%d guarded=%d eligible-unpatched=%d unexpected=%d inspected-code-bytes=%d",
        prefix, classification, fileName, n.ranges, n.guarded, n.eligible, n.unexpected, len(code))
}
func errorsToReason(err error) string {
    if err == nil { return "none" }
    for _, reason := range []string{
        "unsafe-cache-file", "unreadable-cache-file", "unreadable-directory",
        "too-many-catalog-entries", "invalid-subcache-catalog",
        "too-many-directory-entries", "too-many-cache-files",
        "unrecognized-subcache", "subcache-uuid-mismatch",
        "inspection-time-budget", "unrecognized-image-index", "ambiguous-image",
        "unmapped-image", "unmapped-code", "ambiguous-text", "invalid-text",
        "invalid-image-header", "invalid-image-commands", "invalid-image-sections",
    } {
        if strings.Contains(err.Error(), reason) { return reason }
    }
    return "invalid-image"
}
func inspectObjcCmd(args []string) error {
	fl := flag.NewFlagSet("inspect-objc", flag.ContinueOnError)
	root := fl.String("root", "", "existing installed root (read-only)")
	if err := fl.Parse(args); err != nil { return err }
	if fl.NArg() != 0 || *root == "" { return fmt.Errorf("inspect-objc requires -root DIR") }
	fmt.Println(inspectInstalledObjc(*root))
	return nil
}
