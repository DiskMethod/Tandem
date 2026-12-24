package campaign

import (
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"errors"
	"io"
	"os"
	"path/filepath"
	"runtime"
	"strconv"
	"strings"
)

// Shared local snapshot primitives. The active launcher only deals with
// its own co-op filename. No remote save bytes or vanilla import.
const (
	save      = "AC60000.tcoop"
	vaultName = "Tandem Profiles"
	saveSize  = 30819552
)

var (
	errProfile = errors.New("the local co-op profile is not ready")
	errBusy    = errors.New("AC6 is updating the co-op profile")
	errVault   = errors.New("cannot verify the protected co-op profile. Keep the Tandem Profiles folder intact")
)

type pairDigest struct{ Main, Backup string }
type vault struct {
	account, home, owner string
	size                 int64
	run                  *campaignRecord
}

func filenameFor(tag string) string { return "snapshot-" + tag + ".bin" }
func stamp(data []byte) string      { x := sha256.Sum256(data); return hex.EncodeToString(x[:]) }
func validDigest(s string) bool {
	if len(s) != 64 {
		return false
	}
	_, e := hex.DecodeString(s)
	return e == nil && s == strings.ToLower(s)
}

func (p pairDigest) valid() bool {
	return validDigest(p.Main) && (p.Backup == "" || validDigest(p.Backup))
}

func accountFolder(name string) bool {
	id, err := strconv.ParseUint(name, 10, 64)
	return err == nil && id > 0 && len(name) == 17 && strconv.FormatUint(id, 10) == name
}

func gameProfiles(p Paths) (string, error) {
	if runtime.GOOS == "windows" {
		folder, err := os.UserConfigDir()
		if err != nil || !filepath.IsAbs(folder) {
			return "", errProfile
		}
		return filepath.Join(folder, "ArmoredCore6"), nil
	}
	if !filepath.IsAbs(p.SteamRoot) || !filepath.IsAbs(p.GameExe) {
		return "", errProfile
	}
	// Match the loader's prefix choice, not the first profile that
	// contains a save. A fresh prefix on the game drive takes priority
	// even when only the primary Steam library has an older campaign.
	library := filepath.Join(filepath.Dir(p.GameExe), "..", "..", "..")
	installed := filepath.Join(library, "compatdata", "1888160")
	primary := filepath.Join(p.SteamRoot, "steamapps", "compatdata", "1888160")
	prefix := installed
	for _, base := range []string{installed, primary} {
		if _, err := os.Lstat(base); errors.Is(err, os.ErrNotExist) {
			continue
		} else if err != nil {
			return "", errProfile
		}
		real, err := filepath.EvalSymlinks(base)
		if err != nil || !folder(real) {
			return "", errProfile
		}
		prefix = real
		break
	}
	profile := filepath.Join(prefix, "pfx", "drive_c", "users", "steamuser",
		"AppData", "Roaming", "ArmoredCore6")
	if _, err := os.Lstat(profile); errors.Is(err, os.ErrNotExist) {
		return profile, nil // AC6 creates this directory on first launch.
	} else if err != nil {
		return "", errProfile
	}
	real, err := filepath.EvalSymlinks(profile)
	if err != nil || !folder(real) {
		return "", errProfile
	}
	return real, nil
}

func folder(path string) bool {
	info, e := os.Lstat(path)
	return e == nil && info.IsDir() && info.Mode()&os.ModeSymlink == 0
}

func exists(path string) bool { _, e := os.Lstat(path); return !os.IsNotExist(e) }
func localVault(root, name string, size int64) (vault, error) {
	p := filepath.Join(root, name)
	if !accountFolder(name) || !folder(root) || !folder(p) {
		return vault{}, errProfile
	}
	q := filepath.Join(p, vaultName)
	if exists(q) && !folder(q) {
		return vault{}, errVault
	}
	return vault{account: p, home: q, owner: stamp([]byte("personal:" + name)), size: size}, nil
}

func safeRead(path string, maximum int64) ([]byte, error) {
	st, err := os.Lstat(path)
	if err != nil {
		return nil, err
	}
	if !st.Mode().IsRegular() || st.Size() < 0 || st.Size() > maximum {
		return nil, errVault
	}
	f, err := os.Open(path)
	if err != nil {
		return nil, err
	}
	defer f.Close()
	live, err := f.Stat()
	if err != nil || !os.SameFile(st, live) {
		return nil, errBusy
	}
	// The exact size is already known. Avoid several reallocations and
	// copies of ~30 MB per member during a paired garage capture.
	buf := make([]byte, st.Size())
	if _, e := io.ReadFull(f, buf); e != nil {
		return nil, errBusy
	}
	after, e := f.Stat()
	last, pathErr := os.Lstat(path)
	if e != nil || pathErr != nil || !os.SameFile(after, last) ||
		!after.ModTime().Equal(st.ModTime()) || after.Size() != st.Size() ||
		!last.ModTime().Equal(st.ModTime()) || last.Size() != st.Size() {
		return nil, errBusy
	}
	return buf, nil
}

func atomicBytes(path string, data []byte) error {
	return atomicAfterStage(path, data, nil)
}

// A co-op restore stages a full save and flushes it before replacing the
// destination. Allow that caller to recheck the live pair *after* the I/O.
func atomicAfterStage(path string, data []byte, beforeRename func() error) error {
	if st, e := os.Lstat(path); e == nil {
		if !st.Mode().IsRegular() {
			return errVault
		}
	} else if !os.IsNotExist(e) {
		return e
	}
	dir := filepath.Dir(path)
	temp, err := os.CreateTemp(dir, ".tandem-stage-*")
	if err != nil {
		return err
	}
	defer os.Remove(temp.Name())
	_, e := temp.Write(data)
	err = errors.Join(e, temp.Sync(), temp.Close())
	if err != nil {
		return err
	}
	if beforeRename != nil {
		if err = beforeRename(); err != nil {
			return err
		}
	}
	if err = os.Rename(temp.Name(), path); err != nil {
		return err
	}
	if runtime.GOOS != "windows" {
		if h, e := os.Open(dir); e == nil {
			_ = h.Sync()
			_ = h.Close()
		}
	}
	return nil
}

func atomicRecord(path string, value any) error {
	b, e := json.Marshal(value)
	if e != nil {
		return e
	}
	return atomicBytes(path, b)
}

func (v vault) enter() error {
	if e := os.Mkdir(v.home, 0700); e != nil && !os.IsExist(e) {
		return errVault
	}
	if !folder(v.home) || !folder(v.account) {
		return errVault
	}
	return nil
}

func (v vault) object(tag string) ([]byte, error) {
	if !validDigest(tag) {
		return nil, errVault
	}
	b, e := safeRead(filepath.Join(v.home, filenameFor(tag)), v.size)
	if e != nil || int64(len(b)) != v.size || stamp(b) != tag {
		return nil, errVault
	}
	return b, nil
}

func (v vault) freeze(file string, optional bool) (string, error) {
	return v.freezeIndexed(file, optional, nil)
}

func (v vault) freezeIndexed(file string, optional bool, index *duoIndex) (string, error) {
	data, err := safeRead(filepath.Join(v.account, file), v.size)
	if optional && os.IsNotExist(err) {
		return "", nil
	}
	if err != nil || int64(len(data)) != v.size {
		return "", errProfile
	}
	if (file == v.filenames()[0] || file == v.filenames()[1]) && !v.intactMember(data) {
		return "", errSaveIntegrity
	}
	hash := stamp(data)
	dst := filepath.Join(v.home, filenameFor(hash))
	if !exists(dst) {
		if e := atomicBytes(dst, data); e != nil {
			return "", errVault
		}
	}
	if _, e := v.object(hash); e != nil {
		if index == nil || (hash != index.Latest.Main && hash != index.Latest.Backup &&
			hash != index.Previous.Main && hash != index.Previous.Backup) ||
			v.repairSnapshot(hash, data) != nil {
			return "", e
		}
		if _, err := v.object(hash); err != nil {
			return "", err
		}
	}
	return hash, nil
}

func allProfiles(root string, callback func(vault) error) error {
	dirs, e := os.ReadDir(root)
	if os.IsNotExist(e) {
		return nil
	}
	if e != nil {
		return errProfile
	}
	for _, d := range dirs {
		if !d.IsDir() || !accountFolder(d.Name()) {
			continue
		}
		v, e := localVault(root, d.Name(), saveSize)
		if e != nil {
			return errVault
		}
		if e = callback(v); e != nil {
			return e
		}
	}
	return nil
}
