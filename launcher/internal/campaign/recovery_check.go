package campaign

import (
	"encoding/binary"
	"os"
	"path/filepath"
	"time"
)

// The same recovery point can be used repeatedly, even with the same
// story progress. A previous successful application is not approval for
// another one. During the live vote each side knows the two fresh ballot
// numbers. Preserve them with the cold transaction, not in a save. The
// ordering is local/partner, so swapping hosts after a reboot is harmless.
type restoreRound struct {
	Local, Partner uint64
}

func (a restoreRound) valid(pending bool) bool {
	return a.Local != 0 && a.Local != a.Partner && (pending || a.Partner != 0)
}

// A cold, independently confirmed offline restore has no live ballot.
// Persist a new local instance before the first proof. Only a pending
// receipt can bind an unknown partner, never a completed acknowledgement.
func coldRound() restoreRound {
	id := randomID()
	return restoreRound{Local: binary.LittleEndian.Uint64(id[:8])}
}

func (a *restoreRound) matches(p pointWire, pending bool) bool {
	b := p.Round
	return a != nil && a.valid(pending) && b.valid(p.Flags&peerRechecking != 0) &&
		a.Local != b.Local && (a.Partner == 0 || a.Partner == b.Local) &&
		(b.Partner == 0 || b.Partner == a.Local)
}

// Re-attest historical snapshots on opening a room. Examine at most one
// pair per observation, on the launcher's file worker. A cold room with
// five points must not monopolize a game update or block a friend reply.
type pointAudit struct {
	point recoveryPoint
	files saveStamp
	valid bool
}

func (s recoveryStore) evidence(p recoveryPoint) (saveStamp, bool) {
	var files saveStamp
	if !p.validFor(s.content()) || !s.usable() {
		return files, false
	}
	for index, tag := range [2]string{p.Files.Main, p.Files.Backup} {
		if tag == "" {
			continue
		}
		info, err := os.Lstat(filepath.Join(s.home, filenameFor(tag)))
		if err != nil || !info.Mode().IsRegular() || info.Size() != s.size {
			return files, false
		}
		files[index] = info
	}
	return files, true
}

func (d *recoveryController) history() (usable recoveryLog, checking bool, damaged bool) {
	usable = d.db
	usable.Points = nil
	next := make(map[pointID]pointAudit, len(d.db.Points))
	scanned := false
	for _, p := range d.db.Points {
		files, ok := d.store.evidence(p)
		a, cached := d.audits[p.ID]
		switch {
		case !ok:
			damaged = true
			continue
		case cached && a.point == p && a.files.same(files):
			// A full independent digest check is repeated before a vote
			// and again before starting a restore, even on a cache hit.
		case !scanned:
			scanned = true
			valid := d.store.verify(p.Files) == nil
			stable, still := d.store.evidence(p)
			if !still || !files.same(stable) {
				checking = true
				continue
			}
			a = pointAudit{p, files, valid}
		default:
			checking = true
			continue
		}
		next[p.ID] = a
		if !a.valid {
			damaged = true
			continue
		}
		usable.Points = append(usable.Points, p)
	}
	d.audits = next
	return
}

// A history entry is evidence of a backup, NOT a restore. The proof row
// refers to the sender's checked history in this exact frame. Recover the
// full id before comparing: pilots need not share row order or dates.
func (p pointWire) restoreProof() pointID {
	i := (p.Flags & proofMask) >> proofShift
	if i == 0 || i > recoverDepth {
		return pointID{}
	}
	return p.History[i-1]
}

func (p *pointWire) attest(id pointID) bool {
	for i, x := range p.History {
		if x == id && !x.empty() {
			p.Flags |= uint32(i+1) << proofShift
			return true
		}
	}
	return false
}

// A successful file transaction proves which bytes are on this machine,
// not that the game read the expected story or that the other pilot also
// applied this point. Reach this branch only with identical live books.
func (d *recoveryController) recheck(q pointRequest, p pointWire, out *pointWire, t time.Time) (uint32, bool) {
	if d.db.Recheck == nil {
		if p.Flags&peerRechecking != 0 {
			// The other launcher may have missed our last verifying frame
			// or crashed after local approval. Echo the durable, checked
			// receipt only until a subsequent promotion or a new restore.
			if id := d.db.Rejoined; id != nil && p.restoreProof() == *id &&
				d.db.Round.matches(p, false) && out.attest(*id) {
				out.Round = *d.db.Round
				if d.loadedID == *id && t.Before(d.loadedUntil) {
					return pointsLoaded, true
				}
				return pointsSettling, true
			}
			return pointsUnpaired, true
		}
		// Retire the acknowledgement once the other side has a normal,
		// checked point too. A future one-sided repeat of the same restore
		// must not reuse an old success just because the story didn't move.
		if id := d.db.Rejoined; id != nil && p.Flags&peerSteady != 0 && p.has(*id) {
			db, err := d.store.read()
			if err != nil || db.Recheck != nil || db.Rejoined == nil || *db.Rejoined != *id {
				return pointsUnavailable, true
			}
			next := db
			next.Rejoined = nil
			next.Round = nil
			if d.store.update(db, next) != nil {
				return pointsUnavailable, true
			}
			d.db = next
		}
		return 0, false
	}
	out.Flags |= peerRechecking
	id := *d.db.Recheck
	known, ok := d.db.find(id)
	if !ok || !d.audits[id].valid || !out.has(id) {
		d.checkedSince = time.Time{}
		return pointsBadCopy, true
	}
	if d.db.Round == nil {
		// Pre-6.4 index or interrupted legacy operation. Two pending
		// rechecks can still meet. An unbound old Rejoined cannot vouch
		// for a new application of this point.
		current, e := d.store.read()
		if e != nil || current.Recheck == nil || *current.Recheck != id || current.Round != nil {
			return pointsUnavailable, true
		}
		round := coldRound()
		next := current
		next.Round = &round
		if !round.valid(true) || d.store.update(current, next) != nil {
			return pointsUnavailable, true
		}
		d.db = next
	}
	exact := q.Book == known.Book
	added := q.Book.Cleared &^ known.Book.Cleared
	advanced := d.flown && q.Book.Cycle == known.Book.Cycle &&
		added != 0 && added&^q.Credited == 0 && q.Book.Cleared&known.Book.Cleared == known.Book.Cleared
	if (exact || advanced) && out.attest(id) {
		out.Round = *d.db.Round
	}
	if d.checkedBook != q.Book || d.checkedSince.IsZero() {
		d.checkedBook = q.Book
		d.checkedSince = t
		d.checkedSerial = q.Serial
		return pointsSettling, true
	}
	if t.Sub(d.checkedSince) < settleGarage || p.Echo < d.checkedSerial {
		return pointsSettling, true
	}
	if !exact && !advanced {
		return pointsRecheck, true
	}
	if p.restoreProof() != id || !d.db.Round.matches(p, true) {
		return pointsUnpaired, true
	}
	current, e := d.store.read()
	if e != nil || current.Recheck == nil || *current.Recheck != id || current.Round == nil ||
		*current.Round != *d.db.Round || d.store.confirmed(known) != nil {
		return pointsUnavailable, true
	}
	updated := current
	updated.Recheck = nil
	updated.Rejoined = &id
	updated.Round = &restoreRound{current.Round.Local, p.Round.Local}
	updated.Shared = &id
	// Keep the selected point at the head; don't silently discard the
	// later branch. A different book creates a new point in the usual way.
	updated.Points = []recoveryPoint{known}
	for _, item := range current.Points {
		if item.ID != id {
			updated.Points = append(updated.Points, item)
		}
	}
	if d.store.update(current, updated) != nil || d.reload() != nil {
		return pointsUnavailable, true
	}
	d.checkedSince = time.Time{}
	if exact {
		d.loadedID = id
		d.loadedUntil = t.Add(2100 * time.Millisecond)
		return pointsLoaded, true
	}
	return pointsAdvanced, true
}
