package campaign

import (
	"crypto/sha256"
	"encoding/binary"
	"encoding/hex"
	"errors"
	"os"
	"path/filepath"
	"sort"
	"time"
)

// The existing launcher poll is the sole writer of both local services.
// Recovery cannot race a switch or observe a half-activated campaign.
type libraryService struct {
	serial   uint64
	last     libraryResponse
	selected pointID // reserved, not permission to play or restore
	bound    pointID // native title read and independent file observation
	visited  map[pointID]vault
}

// Selecting a campaign in the list is not enough: AC6 must have
// acknowledged the same slot before its recovery history can be used.
func (s *libraryService) active(id pointID) bool {
	return !id.empty() && s.selected == id && s.bound == id
}

func (v vault) hasPrimary() bool {
	f, e := os.Lstat(filepath.Join(v.account, v.filenames()[0]))
	return e == nil && f.Mode().IsRegular() && f.Size() == v.size
}

func (b *saveWorker) pilot(owner [32]byte) (vault, error) {
	if owner == [32]byte{} || b.owner != [32]byte{} && b.owner != owner {
		return vault{}, errRoster
	}
	dirs, e := os.ReadDir(b.root)
	if e != nil {
		return vault{}, errProfile
	}
	for _, d := range dirs {
		if !d.IsDir() || !accountFolder(d.Name()) {
			continue
		}
		if sha256.Sum256(append(b.key[:16:16], d.Name()...)) != owner {
			continue
		}
		size := int64(saveSize)
		if b.profileSize > 0 {
			size = b.profileSize
		}
		v, e := localVault(b.root, d.Name(), size)
		if e != nil {
			return vault{}, e
		}
		b.owner = owner
		return v, nil
	}
	return vault{}, errProfile
}

func (b *saveWorker) clearSelection() {
	b.controller = recoveryController{}
	b.partner = [32]byte{}
	b.library.selected = pointID{}
	b.library.bound = pointID{}
}

// Reading the list, reserving a slot, and confirming that the game actually
// loaded it are different events. Only the last one can authorize recovery.
func (b *saveWorker) libraryAction(q libraryRequest, reply *libraryResponse, now time.Time) error {
	if !q.valid(b.key) {
		return errLibrary
	}
	pilot, err := b.pilot(q.Owner)
	if err != nil {
		return err
	}
	library, err := readLibrary(pilot)
	if err != nil {
		return err
	}
	switch q.Op {
	case lcSources:
		original := pilotLibrary{root: pilot}
		for _, c := range library.cards {
			if c.canCopy() && cardFor(pilot, c).Flags&lcNoFile == 0 {
				original.cards = append(original.cards, c)
			}
		}
		reply.present(original, q.Page)
		b.describe(original, reply)
		return nil
	case lcList:
		reply.present(library, q.Page)
		b.describe(library, reply)
		return nil
	case lcSwitch:
		if err := b.requestChange(library, q.change()); err != nil {
			return err
		}
		reply.present(library, 0)
		b.describe(library, reply)
		return nil
	case lcRelease:
		if b.controller.permit != nil {
			return errBusy
		}
		if q.ID != b.library.selected {
			return errRoster
		}
		b.clearSelection()
		reply.present(library, 0)
		b.describe(library, reply)
		return nil
	}

	card, found := library.byID(q.ID)
	if found && (!card.compatible() || (q.Op != lcRename && q.Op != lcDelete && card.gameplay() != b.play.Active)) {
		return errContent
	}
	if q.Op == lcPrior && !q.Proof.empty() {
		return b.previewCopy(library, q, reply)
	}
	if (q.Op == lcPrior || q.Op == lcLink) && (!pilot.compatible() || b.play.Active != 0) {
		return errContent
	}
	switch q.Op {
	case lcPrior:
		return library.previewLink(q, card, reply)
	case lcRename, lcDelete:
		if !found {
			return errSlot
		}
		return b.manageCampaign(pilot, card, q, reply)
	case lcCreate, lcLink, lcSelect:
		return b.selectCampaign(library, q, card, reply, now)
	}

	if !found || q.ID != b.library.selected {
		return errSlot
	}
	slot, err := pilot.scope(card)
	if err != nil {
		return err
	}
	switch q.Op {
	case lcBound:
		err = b.library.bindSlot(slot, q.Page == 1)
	case lcEntered, lcAdvance:
		if b.library.bound != q.ID || !card.Initialized || !slot.hasPrimary() {
			return errSlot
		}
		err = library.recordProgress(slot, q, now)
		if err == nil && q.Op == lcEntered && b.support != "" {
			// Preference only; the slot was already verified and entered.
			_ = atomicBytes(filepath.Join(b.support, lastGameplay), []byte(card.content()))
		}
	default:
		return errLibrary
	}
	if err == nil {
		reply.Selected = cardFor(pilot, *slot.run)
	}
	return err
}

func (b *saveWorker) selectCampaign(library pilotLibrary, q libraryRequest,
	card campaignRecord, reply *libraryResponse, now time.Time) error {
	// A pending restore belongs to the current run, not the next selection.
	if b.controller.permit != nil {
		return errBusy
	}
	b.clearSelection()
	if q.Op == lcSelect {
		if card.ID.empty() {
			return errSlot
		}
	} else {
		reserved, err := b.reserveOrResume(library, q, card, now)
		if err != nil {
			return err
		}
		card = reserved
	}

	slot, err := library.root.scope(card)
	if err != nil {
		return err
	}
	fresh, err := slot.activation()
	if err != nil {
		return err
	}
	if !fresh && b.log != nil {
		b.log.log("backup.before", 1)
	}
	b.library.selected = card.ID
	reply.Selected = cardFor(library.root, card)
	if fresh {
		reply.Selected.Flags |= lcNewFile
	} else if q.Op == lcSelect && slot.canOpenGarage() {
		reply.Selected.Flags |= lcGarageReady
	}
	return nil
}

// A cold restore can have finished writing the files while both pilots
// still need to verify the restored progress in game. Inspect an existing
// index without creating a recovery tree or requiring a previous backup.
func (v vault) settledRecovery() (recoveryLog, bool) {
	if v.run == nil || exists(v.journalPath()) {
		return recoveryLog{}, false
	}
	base := filepath.Join(v.home, "Duo")
	store := recoveryStore{vault: v, base: base, partner: v.run.Partner}
	store.home = filepath.Join(base, "Recovery", store.partner)
	if !exists(store.home) {
		return recoveryLog{}, true
	}
	db, err := store.read()
	return db, err == nil && db.Recheck == nil && db.Rejoined == nil && db.Round == nil
}

// Decide after verifying this pilot's files, not while listing every campaign.
// Mission is a historical label, not AC6's next destination. In a new
// cycle the garage can already be open with no clears in the new journal.
func (v vault) canOpenGarage() bool {
	c := v.run
	if c == nil || !c.Started || !c.Paired || !c.Initialized || !c.Book.valid() ||
		c.Book.Available == 0 || (c.Book.Cycle == 1 && c.Book.Cleared == 0) ||
		(c.Place != placeUnknown && c.Place != placeGarage) {
		return false
	}
	db, settled := v.settledRecovery()
	if !settled || db.Pending != nil {
		return false
	}
	if c.Place == placeGarage {
		return true
	}
	// Older cards have no destination. Only infer a garage from the
	// latest shared garage journal, never from a clear count alone.
	// Local purchases can change save bytes without changing that journal.
	return len(db.Points) > 0 && db.Shared != nil && db.Points[0].ID == *db.Shared &&
		db.Points[0].Book == c.Book && (db.Departure == nil || db.Departure.Book != c.Book)
}

// A lost reply can repeat a create request. Resume just that unfinished
// reservation, never a different campaign with the same display name.
func (b *saveWorker) reserveOrResume(l pilotLibrary, q libraryRequest, card campaignRecord, now time.Time) (campaignRecord, error) {
	partner := hex.EncodeToString(q.Partner[:])
	peer := hex.EncodeToString(q.Mate[:])
	legacy := q.Op == lcLink
	name := zeroString(q.Name[:])
	if !card.ID.empty() {
		if card.Name != name || card.Legacy != legacy || !card.matches(peer, partner) ||
			card.Paired || card.Entered != 0 {
			return campaignRecord{}, errRoster
		}
		if !legacy && !q.Proof.empty() {
			return b.fork(l, q, card, true)
		}
		if !card.Origin.empty() {
			return campaignRecord{}, errOriginal
		}
		return card, nil
	}

	members := []string{l.root.owner, peer}
	sort.Strings(members)
	record := campaignRecord{
		Version: libraryVersion, Profile: gameplayID(b.play.Active), ID: q.ID,
		Owner: l.root.owner, Members: members, Partner: partner,
		Name: name, Wing: wingCaption(zeroString(q.Wing[:])), Created: now.UnixMilli(),
		Legacy: legacy, Initialized: legacy, Started: legacy,
	}
	if !legacy && !q.Proof.empty() {
		return b.fork(l, q, record, false)
	}
	slot, err := l.reserve(record)
	if err != nil {
		return campaignRecord{}, err
	}
	if legacy {
		if err := l.linkOld(slot, q.Proof); err != nil {
			return campaignRecord{}, err
		}
	}
	if err := slot.writeCard(); err != nil {
		return campaignRecord{}, err
	}
	return *slot.run, nil
}

// File size alone doesn't tell us if a story exists. The title screen
// must recognize an occupied slot before we resume a started campaign.
func (s *libraryService) bindSlot(slot vault, occupied bool) error {
	card := slot.run
	if card.Started && !occupied || !slot.hasPrimary() {
		return errSlot
	}
	if !card.Paired || !card.Initialized || (!card.Started && occupied) {
		card.Paired = true
		card.Initialized = true
		card.Started = card.Started || occupied
		if err := slot.writeCard(); err != nil {
			return err
		}
	}
	s.bound = card.ID
	if s.visited == nil {
		s.visited = make(map[pointID]vault)
	}
	s.visited[card.ID] = slot
	return nil
}

func (l pilotLibrary) recordProgress(slot vault, q libraryRequest, now time.Time) error {
	card := slot.run
	if q.Op == lcEntered {
		card.Started = true
		card.Entered = now.UnixMilli()
		// A backwards system clock must not make Continue choose another
		// campaign. Only entering a run changes this local ordering.
		if len(l.cards) > 0 && l.cards[0].Entered >= card.Entered {
			card.Entered = l.cards[0].Entered + 1
		}
	} else if !card.Started {
		return errSlot
	}
	if q.Book.valid() {
		card.Book = q.Book
	}
	if q.Page != placeUnknown {
		card.Place = q.Page
	}
	if q.Mission > 0 {
		card.Mission = q.Mission
	}
	return slot.writeCard()
}

func (b *saveWorker) libraryPoll() {
	var q libraryRequest
	data, e := safeRead(filepath.Join(b.support, libraryInbox), libraryRequestBytes)
	if e != nil || len(data) != libraryRequestBytes {
		return
	}
	s := &b.library
	if _, e = binary.Decode(data, binary.LittleEndian, &q); e != nil || !q.valid(b.key) || q.Serial <= s.serial {
		return
	}
	r := libraryResponse{Magic: libraryMagic, Session: b.key, Serial: q.Serial}
	if s.last.Serial == q.Serial {
		r = s.last
	} else {
		e = b.libraryAction(q, &r, time.Now())
		switch {
		case e == nil:
		case errors.Is(e, errOriginal):
			r.Code = lcOriginal
		case errors.Is(e, errContent):
			r.Code = lcDifferent
		case errors.Is(e, errRoster):
			r.Code = lcWrongPilot
		case errors.Is(e, errProfile):
			r.Code = lcNoAccount
		case errors.Is(e, errPrior):
			r.Code = lcNoLegacy
		case errors.Is(e, errSlot):
			r.Code = lcNoSave
		case errors.Is(e, errSaveIntegrity):
			r.Code = lcDamaged
		case errors.Is(e, errBusy):
			r.Code = lcPending
		default:
			r.Code = lcUnavailable
		}
		s.last = r
		if b.log != nil {
			b.log.log("campaign.request", int(q.Op*100+r.Code))
		}
	}
	data, e = binary.Append(nil, binary.LittleEndian, r)
	if e != nil || len(data) != libraryResponseBytes {
		return
	}
	if atomicBytes(filepath.Join(b.support, libraryOutbox), data) == nil {
		s.serial = q.Serial
	}
}

func (b *saveWorker) backupVisitedCampaigns() error {
	// Only slots selected in this launch. In particular an unrelated
	// dormant campaign never delays boot or borrows another pilot's files.
	var err error
	for _, v := range b.library.visited {
		if !v.libraryFolders() || !v.hasPrimary() {
			err = errors.Join(err, errSlot)
			continue
		}
		err = errors.Join(err, v.backup())
	}
	// A list of visited campaigns isn't a count of successful backups.
	// The caller reports any error as backup.refused instead.
	if b.log != nil && err == nil {
		b.log.log("backup.after", len(b.library.visited))
	}
	return err
}
