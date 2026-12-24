package campaign

import "path/filepath"

// Personal garage edits need not create a new campaign point. Their
// primary can therefore be absent from *all* five historical digests.
// If AC6 reports a later clear before saving, those old bytes must not
// acquire the new label, even if the companion changed or we restarted.
// The exclusion has no object, vote, expiry or network representation.
type garagePrimary struct {
	Main string
	Book progress
}

func (db recoveryLog) conflicts(main string, book progress) bool {
	if g := db.Departure; g != nil && g.Main == main && g.Book != book {
		return true
	}
	for _, p := range db.Points {
		if p.Files.Main == main && p.Book != book {
			return true
		}
	}
	p := db.Pending
	return p != nil && p.Files.Main == main && p.Book != book
}

type parkedPrimary struct {
	file saveStamp
	book progress
}

// Only sample metadata while both records match a verified, committed
// point. The primary has its own lifetime, independent of .bak rotation.
func (d *recoveryController) park(book progress) {
	st, err := d.store.files()
	if err == nil {
		d.garage = parkedPrimary{saveStamp{st[0]}, book}
	}
}

func authoredLeg(leg uint32) bool {
	for _, last := range progressPassages {
		if leg == last {
			return true
		}
	}
	return false
}

// A return may be useful before GarageTop owns focus. Require a new
// local primary since a protected, pre-flight sample, not the presence
// of a .bak, an idle dispatcher or a peer saying "I won". This is an
// extra veto before the normal integrity, content conflict, settlement,
// mutual echo and two-store commit checks; it does not replace them.
func (d *recoveryController) returnedSave(q pointRequest) bool {
	prior := d.takeoff
	added := q.Book.Cleared &^ prior.book.Cleared
	if !d.flown || prior.file[0] == nil || !prior.book.valid() || prior.book.Cycle != q.Book.Cycle ||
		prior.book.Cleared&^q.Book.Cleared != 0 || added == 0 ||
		added&^q.Credited != 0 || d.db.Recheck != nil ||
		d.permit != nil || d.vote.ballot != 0 || q.Action != pointNone {
		return false
	}
	if q.Flags&afterChain != 0 {
		// Both launchers apply this independently. Equal journals alone
		// cannot prove consecutive play, and a static path is not a receipt.
		if q.Flags&afterClear == 0 || added != q.Credited || d.leg == 0 ||
			progressPassages[added] != d.leg || d.handoff[0] == nil {
			return false
		}
	} else if added&(added-1) != 0 {
		return false
	}
	st, err := d.store.files()
	return err == nil && st[0] != nil && !prior.file.same(saveStamp{st[0]}) &&
		(q.Flags&afterChain == 0 || !d.handoff.same(saveStamp{st[0]}))
}

func (d *recoveryController) depart() {
	prior := d.garage
	d.garage = parkedPrimary{}
	if prior.file[0] == nil {
		return
	}
	// The first away edge consumes the observation. No scanning on
	// repeated away frames, in combat or on the game update thread.
	matches := func() bool {
		st, err := d.store.files()
		return err == nil && prior.file.same(saveStamp{st[0]})
	}
	if !matches() {
		return
	}
	tag, err := d.store.currentMember(0)
	if err != nil || !validDigest(tag) || !matches() {
		return
	}
	// Authorize the narrower, passive return path only if the primary
	// was still the same when this departure was actually observed.
	d.takeoff = prior
	d.unpublished = &garagePrimary{tag, prior.book}
	d.recordDeparture()
}

func (d *recoveryController) recordDeparture() bool {
	g := d.unpublished
	db, err := d.store.read()
	if g == nil || err != nil || db.Recheck != nil || db.Shared == nil || exists(filepath.Join(d.store.base, repairRecord)) {
		return false
	}
	recent, ok := db.find(*db.Shared)
	if !ok || recent.Book != g.Book {
		return false
	}
	// Historical points are already checked. Don't rewrite the index
	// every time someone simply flies the same build.
	known := db.Departure != nil && db.Departure.Main == g.Main
	for _, p := range db.Points {
		known = known || p.Files.Main == g.Main
	}
	if !known {
		next := db
		next.Departure = g
		if d.store.update(db, next) != nil {
			return false
		}
		db = next
	}
	d.db = db
	d.unpublished = nil
	return true
}
