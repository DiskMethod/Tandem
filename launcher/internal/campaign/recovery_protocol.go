package campaign

import (
	"crypto/rand"
	"crypto/sha256"
	"encoding/binary"
	"math/bits"
	"time"
)

// See src/recovery/protocol.h. All structs are encoded little-endian
// field by field, without Go padding. Only pointWire crosses Steam. No
// launcher commands, paths, account IDs or hashes of player data in it.
const (
	pointsMagic         = 0x38504454 // TDP8: distinguish a missing prior clear from disagreement
	pointsWireBytes     = 224
	pointsRequestBytes  = 416
	pointsResponseBytes = 520
	pointsPeriod        = 110 * time.Millisecond
	pointsLapse         = 2600 * time.Millisecond
	settleGarage        = 1900 * time.Millisecond
	maxVoteAge          = 90 * time.Second
	maxPermitAge        = 10 * time.Minute
)
const (
	// Local facts reported by the AC6 module.
	atRest uint32 = 1 << iota // title or garage; no active sortie
	atGarage
	sameBooks // both present and equal in fresh story snapshots
	leading
	leftGarage // invalidate votes/candidates on a new attempt
	writerBusy // no idle writer evidence or outstanding queued work
	storyList  // both AC6 story lists showed at least one common eligible row
	cappedTurn // positive local ending and new book at the saturated cycle counter
	afterClear // passive post-result observation; never a manual restore or list witness
	afterChain // exact itinerary in Credited, not the session's cumulative claims
)
const (
	peerRest uint32 = 1 << iota
	peerGarage
	peerCapture
	peerLocked
	peerReady
	peerAway
	peerList
	peerDamaged
	peerRechecking
)
const (
	proofShift           = 9
	proofMask     uint32 = 7 << proofShift // 1-based position in this frame's own history
	peerSteady    uint32 = 1 << 12         // positive checked, ordinary point after any restore handshake
	peerRetracted uint32 = 1 << 13         // missing shared clear or earlier cycle, no capture
)
const (
	pointNone uint32 = iota
	pointVote
	pointCancel
)
const (
	pointsWaiting uint32 = iota
	pointsTitle
	pointsSettling
	pointsSaving
	pointsSafe
	pointsDifferent
	pointsNoFile
	pointsUnavailable
	pointsVote
	pointsInvited
	pointsConflict
	pointsLock
	pointsExit
	pointsBadCopy
	pointsBusy
	pointsNoJournal
	pointsChanged
	pointsRecheck
	pointsLoaded
	pointsAdvanced
	pointsDamaged
	pointsUnpaired
	pointsRetracted
)
const (
	mayChoose uint32 = 1 << iota
	mayCancel
	protectedNow
	canQuit
	currentKnown
)

type pointWire struct {
	Room, Serial, Echo uint64
	Book               progress
	Salt, Pending      pointID
	History            [recoverDepth]pointID
	Choice             pointID
	Ballot, Ack        uint64
	Magic, Flags       uint32
	Round              restoreRound
}

type pointRequest struct {
	Magic, Flags          uint32
	Session               pointID
	Owner, Partner        [32]byte
	Room, Serial, Command uint64
	Action, Leg           uint32 // Leg is local admission, not a peer command
	Target                pointID
	Book                  progress
	Peer                  pointWire
	Credited              uint64  // local-only admitted first claims that now read back as clear
	Campaign              pointID // local only: selected library identity, never a path
}

type pointRow struct {
	ID    pointID
	Count uint32
	When  [16]byte // 15 visible characters and NUL
	Cycle uint16
	Last  uint8 // 1-based mission bit, only after an unambiguous forward change
	Pad   uint8
}

type pointDisplay struct {
	Flags, Count, Current, Listed uint32
	Mine, Other                   pointID
	Rows                          [recoverDepth]pointRow
}

type pointResponse struct {
	Magic, Code           uint32
	Session               pointID
	Room, Serial, Command uint64
	Wire                  pointWire
	UI                    pointDisplay
}

// All replies, including a refusal, echo the session, room and serial.
// A normal observation acknowledges a command only after checking the vote.
func (q *pointRequest) reply() pointResponse {
	return pointResponse{
		Magic: pointsMagic, Session: q.Session, Room: q.Room, Serial: q.Serial,
		Wire: pointWire{Magic: pointsMagic, Room: q.Room, Serial: q.Serial, Echo: q.Peer.Serial},
	}
}

func (q *pointRequest) refusal(code uint32) pointResponse {
	reply := q.reply()
	reply.Code = code
	reply.Command = q.Command
	return reply
}

func randomID() (id pointID) {
	if _, e := rand.Read(id[:]); e != nil {
		return pointID{}
	}
	return
}

func pointKey(host, wing pointID, book progress) pointID {
	return pointKeyFor(GameplayID, host, wing, book)
}

func pointKeyFor(profile string, host, wing pointID, book progress) pointID {
	// Bind independent random contributions to the complete, agreed
	// progress, not a session count, wall time, or a similarly named map.
	h := sha256.New()
	if profile == LegacyGameplayID {
		h.Write([]byte("Tandem.Duo.Point.v1"))
	} else {
		h.Write([]byte("Tandem.Duo.Point.v2:" + profile))
	}
	h.Write(host[:])
	h.Write(wing[:])
	_ = binary.Write(h, binary.LittleEndian, book)
	return pointID(h.Sum(nil)[:16])
}

func (p pointID) empty() bool { return p == pointID{} }
func (p pointWire) has(id pointID) bool {
	if id.empty() {
		return false
	}
	for _, item := range p.History {
		if item == id {
			return true
		}
	}
	return false
}

func (p pointWire) valid(room uint64) bool {
	row := (p.Flags & proofMask) >> proofShift
	if row == 0 && p.Round != (restoreRound{}) ||
		row != 0 && !p.Round.valid(p.Flags&peerRechecking != 0) {
		return false
	}
	if p.Flags&peerSteady != 0 && (row != 0 || p.Flags&peerRechecking != 0 || p.History[0].empty()) {
		return false
	}
	if (row != 0 || p.Flags&(peerRechecking|peerSteady) != 0) && (p.Flags&peerCapture == 0 ||
		p.Flags&peerDamaged != 0 || !p.Salt.empty() || !p.Pending.empty() || !p.Choice.empty() ||
		row > recoverDepth || row != 0 && p.History[row-1].empty()) {
		return false
	}
	if p.Flags&peerRetracted != 0 && (p.Flags != peerRest|peerGarage|peerCapture|peerRetracted ||
		!p.Salt.empty() || !p.Pending.empty() || !p.Choice.empty()) {
		return false
	}
	if p.Magic != pointsMagic || room == 0 || p.Room != room || p.Serial == 0 ||
		p.Flags & ^uint32(peerRest|peerGarage|peerCapture|peerLocked|peerReady|peerAway|peerList|peerDamaged|peerRechecking|proofMask|peerSteady|peerRetracted) != 0 ||
		p.Flags&peerDamaged != 0 && (p.Flags&peerCapture == 0 || !p.Salt.empty() ||
			!p.Pending.empty() || !p.Choice.empty()) ||
		p.Flags&peerList != 0 && (p.Flags&peerCapture == 0 || p.Book.Available == 0) ||
		p.Flags&peerAway != 0 && p.Flags&peerRest != 0 {
		return false
	}
	if p.Flags&peerGarage != 0 {
		if p.Flags&peerRest == 0 || !p.Book.valid() {
			return false
		}
	} else if p.Book != (progress{}) {
		return false
	}
	if p.Flags&peerCapture != 0 && p.Flags&peerGarage == 0 || !p.Salt.empty() && p.Flags&peerCapture == 0 {
		return false
	}
	if p.Flags&peerReady != 0 && p.Flags&peerLocked == 0 || p.Flags&peerLocked != 0 && p.Ack == 0 {
		return false
	}
	if p.Choice.empty() {
		if p.Ballot|p.Ack != 0 {
			return false
		}
	} else if p.Ballot == 0 || p.Flags&peerRest == 0 || !p.has(p.Choice) {
		return false
	}
	for i, id := range p.History {
		if id.empty() {
			continue
		}
		if id == p.Pending {
			return false
		}
		for _, other := range p.History[:i] {
			if other == id {
				return false
			}
		}
	}
	return true
}

func (q pointRequest) valid(key pointID) bool {
	if q.Credited != 0 && (q.Flags&sameBooks == 0 || q.Credited&^q.Book.Cleared != 0) {
		return false
	}
	if key.empty() || q.Session != key || q.Magic != pointsMagic || q.Serial == 0 || q.Room == 0 ||
		q.Owner == [32]byte{} || q.Partner == [32]byte{} ||
		q.Leg != 0 && (q.Flags&^leading != leftGarage || !authoredLeg(q.Leg)) ||
		q.Flags & ^uint32(atRest|atGarage|sameBooks|leading|leftGarage|writerBusy|storyList|cappedTurn|afterClear|afterChain) != 0 ||
		q.Flags&afterChain != 0 && (q.Flags&afterClear == 0 || progressPassages[q.Credited] == 0) ||
		q.Flags&afterClear != 0 && (q.Flags&^(leading|afterChain) != atRest|atGarage|sameBooks|afterClear ||
			q.Action != pointNone || q.Credited == 0) ||
		q.Flags&cappedTurn != 0 && (q.Flags&sameBooks == 0 || q.Book.Cycle != 10000 || q.Book.Available == 0) ||
		q.Flags&storyList != 0 && (q.Flags&sameBooks == 0 || q.Book.Available == 0) ||
		q.Flags&leftGarage != 0 && (q.Flags&atRest != 0 || q.Action != 0) ||
		q.Flags&writerBusy != 0 && q.Flags&(atGarage|sameBooks) != atGarage {
		return false
	}
	if q.Flags&atGarage != 0 {
		if q.Flags&atRest == 0 || !q.Book.valid() {
			return false
		}
	} else if q.Book != (progress{}) || q.Flags&sameBooks != 0 {
		return false
	}
	if q.Action > pointCancel || q.Action == pointVote && q.Target.empty() ||
		q.Action != pointVote && !q.Target.empty() || (q.Action != pointNone) != (q.Command != 0) {
		return false
	}
	return q.Peer == (pointWire{}) || q.Peer.valid(q.Room)
}

func (r *pointResponse) present(db recoveryLog, other pointWire) {
	r.UI.Other = pointID{}
	for i, p := range db.Points {
		r.Wire.History[i] = p.ID
		if !other.has(p.ID) {
			continue
		}
		slot := &r.UI.Rows[r.UI.Count]
		slot.ID = p.ID
		slot.Count = uint32(bits.OnesCount64(p.Book.Cleared))
		slot.Cycle = uint16(p.Book.Cycle)
		// Use the preceding *local* capture, not the next point that
		// happens to intersect the partner's history. A list opening,
		// identical chapter or larger count doesn't identify a mission.
		if i+1 < len(db.Points) {
			prev := db.Points[i+1]
			added := p.Book.Cleared &^ prev.Book.Cleared
			if prev.Created <= p.Created && p.Book.Cycle == prev.Book.Cycle &&
				prev.Book.Cleared&^p.Book.Cleared == 0 && bits.OnesCount64(added) == 1 {
				slot.Last = uint8(1 + bits.TrailingZeros64(added))
			}
		}
		copy(slot.When[:], time.Unix(p.Created, 0).Format("02 Jan 06 15:04"))
		r.UI.Count++
		if db.Listed != nil && *db.Listed == p.ID {
			r.UI.Listed = r.UI.Count
		}
		if p.ID == other.Choice {
			r.UI.Other = other.Choice
		}
	}
	if !r.Wire.Book.valid() {
		return
	}
	r.UI.Current = uint32(bits.OnesCount64(r.Wire.Book.Cleared))
	r.UI.Flags |= currentKnown
}
