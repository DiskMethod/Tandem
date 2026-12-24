package campaign

import (
	"os"
	"path/filepath"
)

// Only the closed-game helper or an already approved restore can use a
// duplicate index. In-flight votes, commits and pruning always require the
// real one. Neither orphaned save objects nor legacy rolling backups can be
// selected by guessing which backup belongs to the other pilot.
func (s recoveryStore) coldIndex() (recoveryLog, bool, error) {
	db, e := s.read()
	if e == nil || e == errContent {
		return db, false, e
	}
	damaged := filepath.Join(s.home, recoverHistory)
	if st, err := os.Lstat(damaged); !os.IsNotExist(err) && (err != nil || !st.Mode().IsRegular()) {
		return recoveryLog{}, false, errRecovery
	}
	db, e = s.readIndex(true)
	return db, true, e
}

func (s recoveryStore) rebuildIndex(p recoveryPoint, running func() bool) error {
	if running() || !s.usable() {
		return errRecovery
	}
	db, spare, e := s.coldIndex()
	if e != nil || !spare {
		return errRecovery
	}
	if v, ok := db.find(p.ID); !ok || v != p || s.verify(p.Files) != nil {
		return errRecovery
	}
	path := filepath.Join(s.home, recoverHistory)
	if exists(path) {
		id := randomID()
		if id.empty() || running() {
			return errRecovery
		}
		// The file might be an unexpected size. Rename without replacing
		// anything rather than guessing how many bytes need preserving.
		bad := filepath.Join(s.home, "points-damaged-"+id.code()+".json")
		st, e := os.Lstat(path)
		if e != nil || !st.Mode().IsRegular() || archiveTrace(path, bad) != nil {
			return errRecovery
		}
	}
	db.Schema, db.Profile = contentSchema, s.content()
	if running() || exists(path) || !s.usable() || writeData(path, db) != nil {
		return errRecovery
	}
	return s.confirmed(p)
}
