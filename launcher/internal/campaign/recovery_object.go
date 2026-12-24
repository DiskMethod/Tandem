package campaign

// An older good point must still be recoverable if the archive of the
// CURRENT pilot was damaged. This works only when a second, independently
// read copy has the *exact* indexed digest. Never infer a replacement
// from a mission count, timestamp, filename alone, or another PC.
import (
	"errors"
	"os"
	"path/filepath"
)

// Both moves are no-replace. If interrupted, the live original has not
// been touched and a displaced damaged object remains separate from the
// index. A partial write, read failure, link or stranger is not damage.
func (v vault) installCheckedCopy(stage, tag string, indexed bool) error {
	if !validDigest(tag) || !folder(v.home) || !folder(v.account) || filepath.Dir(stage) != v.home {
		return errVault
	}
	if got, err := streamMember(stage, nil); err != nil || got != tag {
		return errVault
	}
	dest := filepath.Join(v.home, filenameFor(tag))
	if exists(dest) {
		first, err := os.Lstat(dest)
		if !indexed || err != nil || !first.Mode().IsRegular() {
			return errVault
		}
		old, err := streamMember(dest, nil)
		if err != nil || !validDigest(old) {
			return errVault
		}
		if old == tag {
			return nil
		}
		id := randomID()
		if id.empty() {
			return errVault
		}
		bad := filepath.Join(v.home, "snapshot-damaged-"+id.code()+".bin")
		current, err := os.Lstat(dest)
		if err != nil || !os.SameFile(first, current) || first.Size() != current.Size() ||
			!first.ModTime().Equal(current.ModTime()) || !folder(v.home) ||
			archiveTrace(dest, bad) != nil {
			return errVault
		}
		if got, err := streamMember(bad, nil); err != nil || got != old {
			return errVault
		}
	}
	if !folder(v.home) || archiveTrace(stage, dest) != nil {
		return errVault
	}
	if got, err := streamMember(dest, nil); err != nil || got != tag {
		return errVault
	}
	return nil
}

// Unlike a before-image, repairs to usable point or rolling objects must
// also pass the game container check. Never use an unindexed collision.
func (v vault) repairSnapshot(tag string, data []byte) error {
	if !folder(v.home) || !validDigest(tag) || stamp(data) != tag || !v.intactMember(data) {
		return errVault
	}
	stage, err := os.CreateTemp(v.home, ".tandem-stage-*")
	if err != nil {
		return errVault
	}
	defer os.Remove(stage.Name())
	_, err = stage.Write(data)
	if errors.Join(err, stage.Sync(), stage.Close()) != nil {
		return errVault
	}
	return v.installCheckedCopy(stage.Name(), tag, true)
}
