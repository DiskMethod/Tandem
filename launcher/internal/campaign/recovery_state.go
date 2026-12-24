package campaign

import "time"

// The save worker owns this state for one room and role. All elapsed
// times are local; peer serials and echoes establish message freshness.
type recoveryController struct {
	store                           recoveryStore
	db                              recoveryLog
	room                            uint64
	host                            bool
	loaded                          bool
	capture                         pointCapture
	vote                            mutualVote
	permit                          *restorePermit
	newest, echo, command, declined uint64
	last, heard, returned           time.Time
	issue                           uint32
	issueUntil                      time.Time
	audits                          map[pointID]pointAudit
	checkedSince, lastCatalog       time.Time
	checkedSerial                   uint64
	checkedBook                     progress
	loadedID                        pointID
	loadedUntil                     time.Time
	listedBook                      progress
	flown, away                     bool
	garage, takeoff                 parkedPrimary
	leg                             uint32
	handoff                         saveStamp
	unpublished                     *garagePrimary
}

func (d *recoveryController) resetCapture() { d.capture = pointCapture{} }

func (d *recoveryController) reject(code uint32, t time.Time) {
	d.vote = mutualVote{}
	d.permit = nil
	d.issue, d.issueUntil = code, t.Add(4*time.Second)
}

func (d *recoveryController) reload() error {
	db, err := d.store.read()
	d.loaded = err == nil
	if err == nil {
		d.db = db
	}
	return err
}

func (d *recoveryController) fresh(t time.Time, q *pointRequest) bool {
	p := q.Peer
	if p.Serial == 0 || p.Serial < d.newest || p.Echo >= q.Serial {
		return false
	}
	if p.Serial > d.newest {
		d.newest = p.Serial
		d.heard = t
		if p.Echo > d.echo {
			d.echo = p.Echo
			d.returned = t
		}
	}
	return !d.returned.IsZero() && t.Sub(d.heard) < pointsLapse && t.Sub(d.returned) < pointsLapse
}

// Agreement with the other live journal is not continuity with our last
// jointly committed point. Compare sets, not counts: two new clears cannot
// hide the disappearance of one old one. Never use a unilateral pending
// point, a list pin from a different run or a personal inventory change.
// A verified intentional restore has already replaced Shared in recheck.
func (d *recoveryController) retracted(q pointRequest) bool {
	if d.db.Shared == nil {
		return false
	}
	saved, ok := d.db.find(*d.db.Shared)
	if !ok || q.Book.Cycle > saved.Book.Cycle {
		return false
	}
	if q.Book.Cycle < saved.Book.Cycle {
		return true
	}
	if saved.Book.Cleared&^q.Book.Cleared == 0 {
		return false
	}
	// At the counter cap an ending can legitimately keep the same
	// number. Only allow the locally witnessed transition to an earlier
	// chapter, never a menu reload, clock expiry, or the peer's claim.
	return !(q.Flags&cappedTurn != 0 && q.Book.Cycle == 10000 && q.Book.Chapter < saved.Book.Chapter)
}

func (d *recoveryController) leaveGarage(leg uint32) {
	// A later deployment must not inherit an earlier takeoff stamp,
	// even when we flew again before parking the returning primary.
	if !d.away {
		d.takeoff = parkedPrimary{}
		d.leg, d.handoff = 0, saveStamp{}
		d.depart()
	}
	if leg != 0 && leg != d.leg {
		// Metadata only, on the launcher worker. Missing evidence
		// falls back to the ordinary interactive garage path.
		d.leg, d.handoff = leg, saveStamp{}
		if st, err := d.store.files(); err == nil {
			d.handoff = saveStamp{st[0]}
		}
	}
	d.away = true
	d.loadedUntil = time.Time{}
	d.listedBook = progress{}
	d.vote = mutualVote{}
	d.permit = nil
	d.resetCapture()
	d.flown = true
	d.checkedSince = time.Time{}
}

// Both the peer's sample and its echo of our own sample must advance.
// Resuming a paused worker cannot make an old observation current again.
func (d *recoveryController) currentPeer(q *pointRequest, t time.Time) (pointWire, bool) {
	if !d.last.IsZero() && t.Sub(d.last) > pointsLapse {
		d.resetCapture()
		d.checkedSince = time.Time{}
		if d.permit == nil {
			d.vote = mutualVote{}
		}
		d.returned = time.Time{}
	}
	d.last = t
	if !d.fresh(t, q) {
		return pointWire{}, false
	}
	return q.Peer, true
}

// Advertise only what the local garage can prove. A passive sample
// without a confirmed save must also be excluded from our own decisions.
func (d *recoveryController) describeGarage(q *pointRequest, wire *pointWire) {
	if q.Flags&atRest != 0 {
		wire.Flags = peerRest
	}
	if q.Flags&atGarage != 0 {
		wire.Book = q.Book
		wire.Flags |= peerGarage
	}
	if q.Flags&sameBooks != 0 {
		wire.Flags |= peerCapture
	}
	// An unloaded interval during a checkpoint retry also advertises
	// atRest. Only a garage observation marks the end of the trip.
	if q.Flags&atGarage != 0 {
		d.away = false
	}
	if q.Flags&afterClear != 0 && !d.returnedSave(*q) {
		// Do not announce capture or run recheck on the strength of a
		// passive menu sample. Rest alone never proves the new save exists.
		q.Flags &= atRest | leading
		q.Book, q.Credited = progress{}, 0
		wire.Flags, wire.Book = peerRest, progress{}
	}
	if q.Flags&storyList != 0 {
		d.listedBook = q.Book
	}
	if q.Flags&sameBooks != 0 && q.Book == d.listedBook && q.Book.valid() {
		wire.Flags |= peerList
	}
}

// observe handles one module request. A pilot's recovery vote takes
// precedence over automatic capture. Both paths use the same journal.
func (d *recoveryController) observe(q pointRequest, t time.Time) pointResponse {
	r := q.reply()
	host := q.Flags&leading != 0
	if q.Room != d.room || host != d.host {
		*d = recoveryController{store: d.store, room: q.Room, host: host}
	}
	if q.Flags&leftGarage != 0 {
		d.leaveGarage(q.Leg)
		r.Wire.Flags = peerAway
		return r
	}
	d.describeGarage(&q, &r.Wire)
	if !d.loaded || t.Sub(d.lastCatalog) >= 2*time.Second {
		if d.reload() != nil {
			r.Wire.Flags &^= peerCapture | peerList
			d.reject(pointsUnavailable, t)
			r.Code = pointsUnavailable
			return r
		}
		d.lastCatalog = t
	}
	// Advertise a pending application from the first garage packet,
	// not just once our own echo and full catalog scan have completed.
	// Otherwise the faster endpoint can briefly promise a safe pair
	// while its partner is still waiting for this very recheck.
	if d.db.Recheck != nil && r.Wire.Flags&peerCapture != 0 {
		r.Wire.Flags |= peerRechecking
	}
	peer, fresh := d.currentPeer(&q, t)
	usable, checking, damaged := d.history()
	r.present(usable, peer)
	bothAtRest := fresh && q.Flags&atRest != 0 && peer.Flags&peerRest != 0
	if bothAtRest && r.UI.Count > 0 {
		r.UI.Flags |= mayChoose
	}
	if !bothAtRest || q.Flags&sameBooks == 0 || peer.Flags&peerCapture == 0 || q.Book != peer.Book {
		d.checkedSince = time.Time{}
	}
	if d.reconcileVote(&r, &q, peer, bothAtRest, t) {
		return r
	}
	// Advertise the local veto on the *first* matching garage sample,
	// not after a round trip or the entire catalog scan. An older peer
	// catalog may already have verified the only remaining common row.
	// A pending authorized rollback checks its own target instead.
	retracted := d.db.Recheck == nil && r.Wire.Flags&peerCapture != 0 && d.retracted(q)
	if retracted {
		d.resetCapture()
		d.listedBook = progress{}
		d.loadedUntil = time.Time{}
		r.Wire.Flags &^= peerList
		r.Wire.Flags |= peerRetracted
	}
	if t.Before(d.issueUntil) {
		r.Code = d.issue
		return r
	}
	if checking {
		r.Code = pointsSettling
		return r
	}
	if damaged && r.UI.Count == 0 && (!bothAtRest || q.Flags&sameBooks == 0 || peer.Flags&peerCapture == 0) {
		r.Code = pointsBadCopy
		return r
	}
	if bothAtRest && !r.UI.Other.empty() && peer.Ballot != d.declined {
		r.Code = pointsInvited
		d.resetCapture()
		return r
	}
	if !bothAtRest || !q.Book.valid() || !peer.Book.valid() || q.Book != peer.Book ||
		q.Flags&sameBooks == 0 || peer.Flags&peerCapture == 0 {
		d.resetCapture()
		switch {
		case !bothAtRest:
			r.Code = pointsWaiting
		case q.Book.valid() && peer.Book.valid() && q.Book != peer.Book:
			r.Code = pointsDifferent
		case q.Flags&writerBusy != 0:
			r.Code = pointsBusy
		case q.Flags&atGarage != 0 && peer.Flags&peerGarage != 0:
			r.Code = pointsNoJournal
		default:
			r.Code = pointsTitle
		}
		return r
	}
	if retracted {
		r.Code = pointsRetracted
		return r
	}
	return d.captureSharedPoint(q, peer, r, t)
}
