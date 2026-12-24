package campaign

import (
	"errors"
	"time"
)

// A point stays provisional until both pilots have observed it on disk.
type pointCapture struct {
	book         progress
	files        saveStamp
	salt         pointID
	proof        offlineCheck
	since, retry time.Time
	first        uint64
	candidate    pointID
	after        uint64
	code         uint32
}

// Both pilots are idle and report the same progress. Recheck a restored
// point first; only create a new one when no existing point still fits.
func (d *recoveryController) captureSharedPoint(q pointRequest, peer pointWire,
	r pointResponse, t time.Time) pointResponse {
	if code, done := d.recheck(q, peer, &r.Wire, t); done {
		d.resetCapture()
		r.Code = code
		return r
	}
	// A veto must also precede the existing-point shortcut. Otherwise
	// a surviving older row could replace Shared or Listed without a
	// new file. Do not echo the partner's veto as our own. Keep normal
	// review/restore actions available above, never write a player file.
	if peer.Flags&peerRetracted != 0 {
		d.resetCapture()
		d.listedBook = progress{}
		d.loadedUntil = time.Time{}
		r.Wire.Flags &^= peerList
		r.Code = pointsRetracted
		return r
	}
	if d.useExistingPoint(&r, q.Book, peer, t) {
		return r
	}
	r.Code = d.protect(&r, peer, t)
	if r.Code == pointsDamaged {
		// Withdraw this candidate. Send only a negative receipt; there
		// is no file name, checksum, account or local path in the frame.
		r.Wire.Salt = pointID{}
		r.Wire.Pending = pointID{}
		r.Wire.Flags |= peerDamaged
	} else if peer.Flags&peerDamaged != 0 && (r.Code == pointsSettling || r.Code == pointsSaving) {
		r.Code = pointsDamaged // the other pilot's failure is never echoed as our own
	}
	return r
}

// A recurring garage sample can describe an existing point. Sending it
// again is safe only as long as the current journal still matches.
func (d *recoveryController) useExistingPoint(r *pointResponse, book progress, peer pointWire, t time.Time) bool {
	if r.UI.Count == 0 {
		return false
	}
	recent, ok := d.db.find(r.UI.Rows[0].ID)
	if !ok || recent.Book != book {
		return false
	}
	d.resetCapture()
	listed := r.Wire.Flags&peerList != 0 && peer.Flags&peerList != 0
	if d.remember(recent, listed) != nil {
		r.Code = pointsUnavailable
		return true
	}
	d.park(recent.Book)
	if listed {
		r.UI.Listed = 1
	}
	r.Code = pointsSafe
	// The worker and the UI exchange latest-value mailboxes.
	// A single success sample can be replaced before the game
	// consumes it. Repeat only while this exact book is safe.
	if recent.ID == d.loadedID && t.Before(d.loadedUntil) {
		r.Code = pointsLoaded
	}
	r.UI.Flags |= protectedNow
	r.Wire.Flags |= peerSteady
	return true
}

// Capture a stable pair locally. The other pilot receives a receipt,
// never the contents of either file.
func (d *recoveryController) protect(r *pointResponse, p pointWire, t time.Time) uint32 {
	c, w := &d.capture, &r.Wire
	if d.unpublished != nil && !d.recordDeparture() {
		d.resetCapture()
		return pointsUnavailable
	}
	if t.Before(c.retry) {
		return c.code
	}
	fail := func(e error) uint32 {
		d.resetCapture()
		c.retry = t.Add(4 * time.Second)
		switch {
		case errors.Is(e, errBusy):
			c.code = pointsBusy
		case errors.Is(e, errProfile):
			c.code = pointsNoFile
		case errors.Is(e, errSaveIntegrity):
			c.code = pointsDamaged
		default:
			c.code = pointsUnavailable
		}
		return c.code
	}
	st, e := d.store.files()
	if e != nil {
		return fail(e)
	}
	if c.book != p.Book || !c.files.same(st) {
		proof, err := newCheck(d.host)
		if err != nil {
			return fail(err)
		}
		*c = pointCapture{book: p.Book, files: st, since: t, first: r.Serial, proof: proof, salt: proof.salt()}
		if c.salt.empty() {
			return fail(errRecovery)
		}
	}
	w.Salt = c.salt
	if t.Sub(c.since) < settleGarage || p.Echo < c.first || p.Salt.empty() {
		return pointsSettling
	}
	// A previous session may have stopped between two durable promotions.
	// Finish only for an identical live journal and the identical local bytes.
	pending := d.db.Pending
	if pending != nil && pending.Book == p.Book && p.has(pending.ID) && c.candidate.empty() {
		input, err := d.store.samplePair(st)
		if err != nil {
			return fail(err)
		}
		if input.files == pending.Files {
			c.candidate = pending.ID
			c.after = r.Serial
		}
	}
	if c.candidate.empty() {
		proof := c.proof
		proof.Other = p.Salt
		id := proof.receiptFor(d.store.content(), p.Book)
		if _, err := d.store.prepare(proof, p.Book, st, t); err != nil {
			return fail(err)
		}
		if err := d.reload(); err != nil {
			return fail(err)
		}
		// Wait for another reciprocal observation *after* the I/O before
		// announcing the pending snapshot. Never send bytes or digests.
		c.candidate = id
		c.after = r.Serial
		return pointsSaving
	}
	if p.Echo < c.after {
		return pointsSaving
	}
	if pending != nil && pending.ID == c.candidate {
		w.Pending = c.candidate
		if p.Pending == c.candidate || p.has(c.candidate) {
			if e := d.store.promote(*pending, st); e != nil {
				return fail(e)
			}
			if e := d.reload(); e != nil {
				return fail(e)
			}
			// Advertise the new history on the next sample. A point is
			// selectable only after two committed indexes intersect.
		} else {
			a, b := c.salt, p.Salt
			if !d.host {
				a, b = b, a
			}
			if pointKeyFor(d.store.content(), a, b, p.Book) != c.candidate {
				d.resetCapture()
			}
		}
	} else if !p.has(c.candidate) && p.Pending != c.candidate &&
		!p.Salt.empty() && t.Sub(c.since) > 8*time.Second {
		// A partner that crashed after our promotion may be missing the
		// pending record. Allow a fresh pair, preserving prior common ones.
		d.resetCapture()
	}
	return pointsSaving
}
