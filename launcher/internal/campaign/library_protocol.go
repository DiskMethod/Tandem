package campaign

// This is a launcher-local mailbox, not the Steam protocol. Names are
// display text, not paths. Slot numbers only ever travel FROM the launcher.
// See src/library/protocol.h for the matching portable ABI.
import (
	"bytes"
	"encoding/hex"
	"math/bits"
	"strings"
	"time"
)

const (
	libraryMagic         = 0x314c4354 // TCL1
	libraryPage          = 5
	libraryRequestBytes  = 256
	libraryResponseBytes = 1288
	libraryInbox         = ".campaign-local"
	libraryOutbox        = ".campaign-display"
)
const (
	lcList uint32 = 1 + iota
	lcPrior
	lcCreate
	lcLink
	lcSelect
	lcBound
	lcEntered
	lcAdvance
	lcRelease
	lcRename
	lcDelete
	lcSwitch
	lcSources
)
const (
	lcOK uint32 = iota
	lcUnavailable
	lcNoAccount
	lcWrongPilot
	lcNoLegacy
	lcNoSave
	lcDamaged
	lcPending
	lcDifferent
	lcOriginal
)
const (
	lcLegacy uint32 = 1 << iota
	lcInitialized
	lcStarted
	lcNewFile
	lcNoFile
	lcCurrent
	lcUnfinished
	lcRepeated
	lcPartial
	lcForeign
	lcGarageReady // select response only; never permission for a story sortie
	lcSwitching   // list: a local restart is pending
)

// Entered and Advance use the otherwise unused Page field to report
// the last observed destination. A loading screen is not an observation.
const (
	placeUnknown uint32 = iota
	placeGarage
	placeStory
)

const (
	lcCanCopy        = 1 << 17
	lcGameplayShift  = 12 // card profile
	lcActiveShift    = 12 // launch profile (in list flags)
	lcInstalledShift = 14
)

type libraryRequest struct {
	Magic, Op     uint32
	Session       pointID
	Serial        uint64
	Owner         [32]byte
	ID            pointID
	Mate, Partner [32]byte
	Name          [nameBytes]byte
	Wing          [wingBytes]byte
	Padding       [3]byte
	Page, Mission uint32
	Book          progress
	Proof         pointID
}

type libraryCard struct {
	ID                                  pointID
	Mate                                [32]byte
	Slot, Flags, Cycle, Clears, Mission uint32
	Name                                [nameBytes]byte
	Wing                                [wingBytes]byte
	When                                [12]byte
	Padding                             [3]byte
	Origin                              pointID
}

type libraryResponse struct {
	Magic, Code               uint32
	Session                   pointID
	Serial                    uint64
	Flags, Page, Total, Count uint32
	Last                      pointID
	History                   [recoverDepth]pointID
	Selected                  libraryCard
	Cards                     [libraryPage]libraryCard
	Resume                    transition
	Start                     libraryCard
}

func zeroString(b []byte) string {
	n := bytes.IndexByte(b, 0)
	if n < 0 || !bytes.Equal(b[n:], make([]byte, len(b)-n)) {
		return ""
	}
	return string(b[:n])
}

func (q libraryRequest) valid(key pointID) bool {
	if q.Magic != libraryMagic || key.empty() || q.Session != key || q.Serial == 0 ||
		q.Owner == [32]byte{} || q.Padding != [3]byte{} || q.Op < lcList || q.Op > lcSources {
		return false
	}
	if !q.Proof.empty() && q.Op != lcLink && q.Op != lcPrior && q.Op != lcCreate {
		return false
	}
	if q.Op == lcSwitch {
		return q.Partner == [32]byte{} && q.Wing == [wingBytes]byte{} && q.Book == (progress{}) && q.change().valid()
	}
	if q.Op == lcList || q.Op == lcSources {
		return q.ID.empty() && q.Page <= lastSlot/libraryPage
	}
	if q.ID.empty() {
		return false
	}
	switch q.Op {
	case lcRename, lcDelete:
		if q.Page > lastSlot/libraryPage || q.Mission != 0 || q.Book != (progress{}) ||
			q.Mate != [32]byte{} || q.Partner != [32]byte{} || q.Wing != [wingBytes]byte{} {
			return false
		}
		if q.Op == lcRename {
			return validCallsign(zeroString(q.Name[:]))
		}
		return q.Name == [nameBytes]byte{}
	case lcBound:
		return q.Page <= 1
	case lcEntered, lcAdvance:
		if q.Page > placeStory {
			return false
		}
		// A solo garage has no joint story journal. A location change
		// must not clear or guess the previously agreed progression.
		return q.Book.valid() || (q.Book == (progress{}) && (q.Op == lcEntered || q.Page != placeUnknown))
	}
	if q.Page != 0 {
		return false
	}
	if q.Op == lcCreate || q.Op == lcLink || q.Op == lcPrior {
		if q.Mate == [32]byte{} || q.Partner == [32]byte{} {
			return false
		}
		if q.Op != lcPrior && !validCallsign(zeroString(q.Name[:])) {
			return false
		}
	}
	return true
}

func cardFor(v vault, c campaignRecord) libraryCard {
	x := libraryCard{ID: c.ID, Origin: c.Origin, Slot: c.Slot, Cycle: c.Book.Cycle, Clears: uint32(bits.OnesCount64(c.Book.Cleared)), Mission: c.Mission}
	if c.Legacy {
		x.Flags |= lcLegacy
	}
	if c.Initialized {
		x.Flags |= lcInitialized
	}
	if c.Started {
		x.Flags |= lcStarted
	}
	if !c.Paired && c.Entered == 0 {
		x.Flags |= lcUnfinished
	}
	if !c.compatible() {
		x.Flags |= lcForeign
		// Never project a foreign journal through our own catalog.
		x.Mission, x.Cycle, x.Clears = 0, 0, 0
	} else {
		x.Flags |= c.gameplay() << lcGameplayShift
	}
	if c.compatible() && c.Initialized {
		if sc, e := v.scope(c); e != nil || !sc.hasPrimary() {
			x.Flags |= lcNoFile
		}
	}
	if c.canCopy() && x.Flags&lcNoFile == 0 {
		x.Flags |= lcCanCopy
	}
	copy(x.Name[:], c.displayName())
	copy(x.Wing[:], c.Wing)
	_, _ = hex.Decode(x.Mate[:], []byte(c.mate()))
	stamp := c.Entered
	if stamp == 0 {
		stamp = c.Created
	}
	copy(x.When[:], strings.ToUpper(time.UnixMilli(stamp).Format("02 Jan 2006")))
	return x
}

func (r *libraryResponse) present(l pilotLibrary, page uint32) {
	if l.legacy {
		r.Flags |= lcLegacy
	}
	if l.damaged {
		r.Flags |= lcPartial
	}
	r.Total = uint32(len(l.cards))
	names := make(map[string]int, len(l.cards))
	for _, c := range l.cards {
		names[c.displayName()]++
		if c.canCopy() {
			r.Flags |= lcCanCopy
		}
	}
	describe := func(c campaignRecord) libraryCard {
		out := cardFor(l.root, c)
		if names[c.displayName()] > 1 {
			out.Flags |= lcRepeated
		}
		return out
	}
	r.Last = l.last()
	if !r.Last.empty() {
		card, _ := l.byID(r.Last)
		r.Selected = describe(card)
	}
	if page*libraryPage >= r.Total && r.Total > 0 {
		page = (r.Total - 1) / libraryPage
	}
	if r.Total == 0 {
		page = 0
	}
	r.Page = page
	for i := page * libraryPage; i < r.Total && r.Count < libraryPage; i++ {
		r.Cards[r.Count] = describe(l.cards[i])
		if r.Cards[r.Count].ID == r.Last {
			r.Cards[r.Count].Flags |= lcCurrent
		}
		r.Count++
	}
}
