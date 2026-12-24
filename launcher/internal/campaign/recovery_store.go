package campaign

import (
	"bytes"
	"encoding/hex"
	"encoding/json"
	"errors"
	"os"
	"path/filepath"
)

// Recovery points are not the rolling launch backups. Each one names a
// *pairing* and a bilateral, random receipt. Each PC stores only its own
// opaque AC6 bytes. A production filename never comes from the network.

const (
	recoverSchema  = 1 // Existing cold-repair journal only. Point catalogs use contentSchema.
	recoverDepth   = 5
	recoverHistory = "points.json"
	recoverSpare   = "points-spare.json"
	repairRecord   = "restore-in-progress.json"
)

var errRecovery = errors.New("could not verify a co-op recovery point. Keep Tandem Profiles intact; your next restore needs review")

// Opaque random IDs travel on the private connection. They are neither
// filename suffixes nor save hashes nor Steam IDs.
type pointID [16]byte
type progress struct {
	Cleared, Locked, Available uint64
	Chapter                    uint32 // Raw journal field. Not the chapter number shown to players.
	Cycle                      uint32 // 1 + AC6's raw playthrough count. Zero is unknown.
}

func (p progress) valid() bool {
	return p.validFor(GameplayID)
}

// Foreign cards are visible but not interpretable. Check their wire width
// and mutually exclusive states without projecting onto a shorter journal.
func (p progress) validFor(profile string) bool {
	var mask uint64 = 1<<63 - 1
	switch {
	case profile == LegacyGameplayID:
		mask = 1<<v1Bits - 1
	case profile == GameplayID || profile == gameplayID(1) || profile == gameplayID(2):
		mask = progressMask
	}
	return (p.Cleared|p.Locked|p.Available)&^mask == 0 && p.Cycle > 0 && p.Cycle <= 10000 &&
		(p.Cleared|p.Available) != 0 && p.Available&(p.Cleared|p.Locked) == 0
}

type recoveryPoint struct {
	ID      pointID
	Created int64
	Book    progress
	Files   pairDigest
	Check   offlineCheck
}

func (p recoveryPoint) valid() bool { return p.validFor(GameplayID) }

func (p recoveryPoint) validFor(content string) bool {
	return !p.ID.empty() && p.ID == p.Check.receiptFor(content, p.Book) && p.Created > 0 && p.Book.valid() && p.Files.valid()
}

// Pending can be visible to the partner, but never displaces a previously
// agreed point just because one of the writers finished first.
type recoveryLog struct {
	Schema         int
	Profile        string `json:",omitempty"`
	Owner, Partner string
	Pending        *recoveryPoint `json:",omitempty"`
	Points         []recoveryPoint
	Before         []pairDigest   `json:",omitempty"` // two local pre-restore generations
	Recheck        *pointID       `json:",omitempty"` // verify actual loaded campaign, not just bytes
	Rejoined       *pointID       `json:",omitempty"` // echo after this side verifies, including after a cold restart
	Round          *restoreRound  `json:",omitempty"` // scoped to this application, not to this point's age
	Shared         *pointID       `json:",omitempty"` // latest point seen in both committed histories
	Listed         *pointID       `json:",omitempty"` // last point with two positive mission-list observations
	Departure      *garagePrimary `json:",omitempty"` // negative evidence only, never a recovery object
}

type recoveryStore struct {
	vault
	base, partner string
}

func pairedStore(v vault, partner string) (recoveryStore, error) {
	if !v.allowedPartner(partner) || !validDigest(partner) || !validDigest(v.owner) || exists(filepath.Join(v.home, "return-home.json")) {
		return recoveryStore{}, errRecovery
	}
	base := filepath.Join(v.home, "Duo")
	for _, path := range []string{v.home, base, filepath.Join(base, "Recovery"), filepath.Join(base, "Recovery", partner)} {
		v.home = path
		if e := v.enter(); e != nil {
			return recoveryStore{}, e
		}
	}
	return recoveryStore{v, base, partner}, nil
}

func (s recoveryStore) usable() bool {
	return s.allowedPartner(s.partner) && s.libraryFolders() &&
		folder(s.base) && folder(filepath.Join(s.base, "Recovery")) && folder(s.home) &&
		!exists(filepath.Join(s.account, vaultName, "return-home.json"))
}

type recoveryEnvelope struct {
	Data   json.RawMessage
	SHA256 string
}

func writeData(path string, v any) error {
	data, e := json.Marshal(v)
	if e != nil {
		return e
	}
	if e = atomicRecord(path, recoveryEnvelope{data, stamp(data)}); e != nil {
		return e
	}
	read, e := checkedData(path)
	if e != nil || !bytes.Equal(read, data) {
		return errRecovery
	}
	return nil
}

func checkedData(path string) ([]byte, error) {
	b, e := safeRead(path, 32<<10)
	if e != nil {
		return nil, e
	}
	var rec recoveryEnvelope
	if json.Unmarshal(b, &rec) != nil || stamp(rec.Data) != rec.SHA256 {
		return nil, errRecovery
	}
	return rec.Data, nil
}

func (s recoveryStore) read() (recoveryLog, error) {
	return s.readIndex(false)
}

func (s recoveryStore) readIndex(spare bool) (recoveryLog, error) {
	if !s.usable() {
		return recoveryLog{}, errRecovery
	}
	name := recoverHistory
	if spare {
		name = recoverSpare
	}
	b, e := checkedData(filepath.Join(s.home, name))
	if !spare && os.IsNotExist(e) && !exists(filepath.Join(s.home, recoverSpare)) {
		return recoveryLog{Schema: contentSchema, Profile: s.content(), Owner: s.owner, Partner: s.partner}, nil
	}
	var db recoveryLog
	if e != nil || json.Unmarshal(b, &db) != nil {
		return recoveryLog{}, errRecovery
	}
	if storedContent(db.Schema, db.Profile) != s.content() {
		// An intact but different index is not a damaged one. Never
		// "fix" it from an older spare or adopt it as our own.
		return recoveryLog{}, errContent
	}
	if !s.accepts(db) || len(db.Points) > recoverDepth || len(db.Before) > 2 {
		return recoveryLog{}, errRecovery
	}
	seen := make(map[pointID]bool)
	for _, p := range db.Points {
		if !p.validFor(s.content()) || seen[p.ID] {
			return recoveryLog{}, errRecovery
		}
		seen[p.ID] = true
	}
	if db.Pending != nil && (!db.Pending.validFor(s.content()) || seen[db.Pending.ID]) {
		return recoveryLog{}, errRecovery
	}
	if db.Recheck != nil && db.Rejoined != nil {
		return recoveryLog{}, errRecovery
	}
	if db.Round != nil && (db.Recheck == nil && db.Rejoined == nil || !db.Round.valid(db.Recheck != nil)) {
		return recoveryLog{}, errRecovery
	}
	if db.Departure != nil && (!validDigest(db.Departure.Main) || !db.Departure.Book.valid()) {
		return recoveryLog{}, errRecovery
	}
	for _, marker := range []*pointID{db.Recheck, db.Rejoined, db.Shared, db.Listed} {
		if marker != nil && !seen[*marker] {
			return recoveryLog{}, errRecovery
		}
	}
	for _, pair := range db.Before {
		if !priorValid(pair) {
			return recoveryLog{}, errRecovery
		}
	}
	return db, nil
}

func (db recoveryLog) objects() map[string]bool {
	tags := make(map[string]bool)
	add := func(p pairDigest) {
		if p.Main != "" {
			tags[p.Main] = true
		}
		if p.Backup != "" {
			tags[p.Backup] = true
		}
	}
	for _, point := range db.Points {
		add(point.Files)
	}
	if db.Pending != nil {
		add(db.Pending.Files)
	}
	for _, pair := range db.Before {
		add(pair)
	}
	return tags
}

func (s recoveryStore) update(old, next recoveryLog) error {
	if !s.usable() {
		return errRecovery
	}
	if !s.accepts(next) || (old.Schema != 0 && !s.accepts(old)) {
		return errContent
	}
	if e := s.checkBindings(); e != nil {
		return e
	}
	next.Schema, next.Profile = contentSchema, s.content()
	if e := writeData(filepath.Join(s.home, recoverHistory), next); e != nil {
		return errRecovery
	}
	// A damaged list used to hide every intact recovery point. Keep a
	// separate index, not a second set of save bytes. The verified main
	// index is authoritative. If updating the spare failed, do not delete
	// objects that only that older index might still reference.
	if writeData(filepath.Join(s.home, recoverSpare), next) != nil {
		return nil
	}
	// Only remove known, intact old objects after durable publication.
	// Never collect unrelated files or a transaction's rollback copy.
	if exists(filepath.Join(s.base, repairRecord)) {
		return nil
	}
	keep := next.objects()
	for tag := range old.objects() {
		if !keep[tag] {
			if s.intact(tag) {
				_ = os.Remove(filepath.Join(s.home, filenameFor(tag)))
			}
		}
	}
	return nil
}

func (s recoveryStore) verify(files pairDigest) error {
	if !s.usable() || !files.valid() {
		return errRecovery
	}
	for _, tag := range []string{files.Main, files.Backup} {
		if tag != "" {
			if _, e := s.object(tag); e != nil {
				return errRecovery
			}
		}
	}
	return nil
}

func (db recoveryLog) find(id pointID) (recoveryPoint, bool) {
	for _, point := range db.Points {
		if point.ID == id {
			return point, true
		}
	}
	return recoveryPoint{}, false
}

func (s recoveryStore) confirmed(p recoveryPoint) error {
	return s.confirmedIn(p, false)
}

func (s recoveryStore) confirmedIn(p recoveryPoint, spare bool) error {
	db, e := s.readIndex(spare)
	if e != nil {
		return e
	}
	point, ok := db.find(p.ID)
	if !ok || point != p {
		return errRecovery
	}
	return s.verify(p.Files)
}

// A shared point and a point known to have a common playable mission
// can differ. Keep both until a newer receipt fulfills each role.
func (d *recoveryController) remember(p recoveryPoint, listed bool) error {
	matched := d.db.Shared != nil && *d.db.Shared == p.ID
	witnessed := d.db.Listed != nil && *d.db.Listed == p.ID
	if matched && (!listed || witnessed) {
		return nil
	}
	// Only the local worker writes the protected index. Re-read the
	// selected files independently before moving either retention pin.
	if exists(filepath.Join(d.store.base, repairRecord)) || d.store.confirmed(p) != nil {
		return errRecovery
	}
	db, e := d.store.read()
	if e != nil || db.Recheck != nil {
		return errRecovery
	}
	next := db
	next.Shared = &p.ID
	if listed {
		next.Listed = &p.ID
	}
	if e = d.store.update(db, next); e != nil {
		return e
	}
	d.db = next
	return nil
}

func (p pointID) code() string { return hex.EncodeToString(p[:4]) }
