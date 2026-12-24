package campaign

import (
	"encoding/hex"
	"errors"
	"os"
	"path/filepath"

	"tandem/launcher/internal/mods"
)

var errOriginal = errors.New("choose a shared Original campaign with matching progress")

// This is a fork, not a restore. The two ACs and their purchases can be
// different. Both pilots agree on source ID, destination ID, overhaul
// and progress. Neither pilot receives the other's files or filenames.
type copyReview struct {
	origin, destination, receipt pointID
	file                         string // local-only fingerprint, never sent to a peer
}

// Copying is opt-in for each overhaul. Original can only be the source.
func canCopyTo(target uint32) bool {
	return target == mods.Armoury || target == mods.Inferno
}

func (c campaignRecord) canCopy() bool {
	return c.content() == LegacyGameplayID && c.Origin.empty() && c.Paired && c.Started &&
		c.Initialized && c.Entered > 0 && c.Book.valid() && len(c.Members) == campaignDuo
}

// Both preview and final publication resolve the source again. Read the
// primary from this pilot's numbered slot only. Never open a solo save,
// import an old backup or carry a pending restore into the new campaign.
func (l pilotLibrary) source(q libraryRequest, target uint32) (campaignRecord, []byte, copyReview, error) {
	c, ok := l.byID(q.Proof)
	if !canCopyTo(target) || !ok || !c.canCopy() || c.ID == q.ID {
		return campaignRecord{}, nil, copyReview{}, errOriginal
	}
	if !c.matches(hex.EncodeToString(q.Mate[:]), hex.EncodeToString(q.Partner[:])) {
		return campaignRecord{}, nil, copyReview{}, errRoster
	}
	v, err := l.root.scope(c)
	if err != nil || !v.libraryFolders() {
		return campaignRecord{}, nil, copyReview{}, errOriginal
	}
	if _, settled := v.settledRecovery(); !settled {
		return campaignRecord{}, nil, copyReview{}, errOriginal
	}
	path := filepath.Join(v.account, v.filenames()[0])
	before, err := os.Lstat(path)
	if err != nil || !before.Mode().IsRegular() || before.Size() != v.size {
		return campaignRecord{}, nil, copyReview{}, errSlot
	}
	data, err := safeRead(path, v.size)
	if err != nil || !v.intactMember(data) {
		return campaignRecord{}, nil, copyReview{}, errSaveIntegrity
	}
	after, err := os.Lstat(path)
	if err != nil || !os.SameFile(before, after) || !before.ModTime().Equal(after.ModTime()) || before.Size() != after.Size() {
		return campaignRecord{}, nil, copyReview{}, errBusy
	}
	receipt := pointKeyFor(gameplayID(target), c.ID, q.ID, c.Book)
	return c, data, copyReview{c.ID, q.ID, receipt, stamp(data)}, nil
}

func (b *saveWorker) previewCopy(l pilotLibrary, q libraryRequest, reply *libraryResponse) error {
	b.review = copyReview{}
	if !b.library.selected.empty() || b.controller.permit != nil {
		return errOriginal
	}
	card, _, review, err := l.source(q, b.play.Active)
	if err != nil {
		return err
	}
	if old, ok := l.byID(q.ID); ok && (old.gameplay() != b.play.Active || old.Origin != q.Proof ||
		old.Entered != 0 || old.Paired || old.Book != card.Book) {
		return errOriginal
	}
	reply.Selected = cardFor(l.root, card)
	reply.History[0] = review.receipt
	b.review = review
	return nil
}

func (b *saveWorker) fork(l pilotLibrary, q libraryRequest, record campaignRecord, existing bool) (campaignRecord, error) {
	if record.gameplay() != b.play.Active || b.review.destination != q.ID || b.review.origin != q.Proof {
		return campaignRecord{}, errOriginal
	}
	c, data, fresh, err := l.source(q, b.play.Active)
	if err != nil {
		return campaignRecord{}, err
	}
	if fresh != b.review {
		return campaignRecord{}, errOriginal
	}
	if existing {
		// A one-sided interruption can only finish the same unentered copy
		// while its input still matches. Never overwrite the prior reservation.
		slot, err := l.root.scope(record)
		if err != nil || record.Origin != c.ID || record.Book != c.Book {
			return campaignRecord{}, errOriginal
		}
		bytes, err := safeRead(filepath.Join(slot.account, slot.filenames()[0]), slot.size)
		if err != nil || stamp(bytes) != fresh.file {
			return campaignRecord{}, errOriginal
		}
		return record, nil
	}
	record.Origin = c.ID
	record.Initialized, record.Started = true, true
	record.Book, record.Mission, record.Place = c.Book, c.Mission, c.Place
	slot, err := l.reserve(record)
	if err != nil {
		return campaignRecord{}, err
	}
	if err = copyNewFile(filepath.Join(slot.account, slot.filenames()[0]), data); err != nil {
		return campaignRecord{}, err
	}
	// Publish after the new file has been synced and read back byte-for-byte.
	// No journal, backup, recovery approval or alias is inherited.
	if err = slot.writeCard(); err != nil {
		return campaignRecord{}, err
	}
	return *slot.run, nil
}
