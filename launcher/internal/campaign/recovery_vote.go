package campaign

import (
	"crypto/rand"
	"encoding/binary"
	"time"
)

type mutualVote struct {
	point                                     recoveryPoint
	ballot, ack, ackSent, lockSent, readySent uint64
	started                                   time.Time
}

type restorePermit struct {
	store recoveryStore
	point recoveryPoint
	until time.Time
	round restoreRound
}

// reconcileVote returns true while a vote owns this response. A vote
// names a recovery point, not its position in either pilot's menu.
func (d *recoveryController) reconcileVote(r *pointResponse, q *pointRequest, peer pointWire, bothAtRest bool, t time.Time) bool {
	if (d.permit != nil || d.vote.ballot != 0) && (!r.Wire.has(d.vote.point.ID) || peer.Flags&peerAway != 0) {
		d.reject(pointsChanged, t)
	}
	if q.Command > d.command {
		d.loadedUntil = time.Time{}
		d.command = q.Command
		d.issueUntil = time.Time{}
		switch q.Action {
		case pointVote:
			if bothAtRest && d.permit == nil && peer.has(q.Target) && r.Wire.has(q.Target) {
				d.selectPoint(q.Target, t)
			} else if d.permit == nil {
				d.reject(pointsChanged, t)
			}
		case pointCancel:
			d.declined = peer.Ballot
			d.reject(pointsChanged, t)
		}
	}
	r.Command = d.command
	if d.permit != nil && (t.After(d.permit.until) ||
		bothAtRest && (peer.Choice != d.vote.point.ID || peer.Ballot != d.vote.ack)) {
		d.reject(pointsChanged, t)
	}
	if d.permit == nil && d.vote.ballot != 0 &&
		(!bothAtRest || t.Sub(d.vote.started) > maxVoteAge || !peer.has(d.vote.point.ID) ||
			d.vote.ack != 0 && (peer.Ballot != d.vote.ack || peer.Choice != d.vote.point.ID)) {
		d.reject(pointsChanged, t)
	}
	if d.permit != nil || d.vote.ballot != 0 {
		d.resetCapture()
		r.Wire.Flags &^= peerRechecking | peerCapture | peerList
		d.cast(r, peer, t)
		return true
	}
	return false
}

func (d *recoveryController) selectPoint(id pointID, t time.Time) {
	point, ok := d.db.find(id)
	if !ok || d.store.confirmed(point) != nil {
		d.reject(pointsBadCopy, t)
		return
	}
	var nonce [8]byte
	if _, e := rand.Read(nonce[:]); e != nil {
		d.reject(pointsUnavailable, t)
		return
	}
	n := binary.LittleEndian.Uint64(nonce[:])
	if n == 0 {
		d.reject(pointsUnavailable, t)
		return
	}
	d.vote = mutualVote{point: point, ballot: n, started: t}
	d.declined = 0
}

func (d *recoveryController) cast(r *pointResponse, p pointWire, t time.Time) {
	v := &d.vote
	r.UI.Mine = v.point.ID
	r.UI.Flags |= mayCancel
	r.UI.Flags &^= mayChoose
	if r.Wire.Flags&peerRest != 0 {
		r.Wire.Choice = v.point.ID
		r.Wire.Ballot = v.ballot
		r.Wire.Ack = v.ack
	}
	if d.permit != nil {
		if r.Wire.Ballot != 0 {
			r.Wire.Flags |= peerReady | peerLocked
		}
		r.UI.Flags |= canQuit
		r.Code = pointsExit
		return
	}
	if p.Ballot == 0 {
		r.Code = pointsVote
		return
	}
	if p.Choice != v.point.ID {
		r.Code = pointsConflict
		return
	}
	r.Code = pointsLock
	if v.ack == 0 {
		v.ack = p.Ballot
		v.ackSent = r.Serial
	}
	r.Wire.Ack = v.ack
	if p.Ack != v.ballot || p.Echo < v.ackSent {
		return
	}
	if v.lockSent == 0 {
		v.lockSent = r.Serial
	}
	r.Wire.Flags |= peerLocked
	if p.Flags&peerLocked == 0 || p.Echo < v.lockSent {
		return
	}
	if v.readySent == 0 {
		v.readySent = r.Serial
	}
	r.Wire.Flags |= peerReady
	if p.Flags&peerReady == 0 || p.Echo < v.readySent {
		return
	}
	// Both pilots selected this exact point. Retain the local agreement
	// only for this session; it can be withdrawn before the game exits.
	d.permit = &restorePermit{d.store, v.point, t.Add(maxPermitAge), restoreRound{v.ballot, v.ack}}
	r.UI.Flags |= canQuit
	r.Code = pointsExit
}
