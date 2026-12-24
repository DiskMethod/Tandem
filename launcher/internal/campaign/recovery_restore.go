package campaign

import (
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"time"
)

// The journal is created only after explicit agreement in the game or
// confirmation in the standalone recovery tool, and only with AC6 closed.
// No live game writes. Never roll both users back by copying one save.
type coldRepair struct {
	Schema         int
	Owner, Partner string
	Target         recoveryPoint
	Before         pairDigest
	Round          *restoreRound `json:",omitempty"`
}

var errInterrupted = errors.New("co-op recovery needs attention. Keep the campaign closed and preserve Tandem Profiles. " +
	"Relaunch this kit after AC6 has fully exited")
var errRunning = errors.New("close AC6 before applying co-op recovery")

func (v vault) journalPath() string { return filepath.Join(v.home, "Duo", repairRecord) }

// This unit is intentionally separate from the rolling backup store and
// any legacy visitor/export code. There is no download or import path.
func (s recoveryStore) authorize(p recoveryPoint, running func() bool) error {
	return s.authorizeRound(p, running, restoreRound{})
}

func (s recoveryStore) authorizeRound(p recoveryPoint, running func() bool, round restoreRound) error {
	if running() {
		return errRunning
	}
	if _, e := s.vault.currentCampaign(); e != nil {
		return errRoster
	}
	if round == (restoreRound{}) {
		round = coldRound()
	}
	if !round.valid(true) {
		return errRecovery
	}
	if exists(filepath.Join(s.base, repairRecord)) || s.confirmed(p) != nil {
		return errRecovery
	}
	before, e := s.preserveCurrent(running)
	if e != nil {
		return e
	}
	if running() {
		return errRunning
	}
	// If this process stops from this point on, finish on cold start.
	tx := coldRepair{recoverSchema, s.owner, s.partner, p, before, &round}
	if e = writeData(filepath.Join(s.base, repairRecord), tx); e != nil {
		return errInterrupted
	}
	return nil
}

// The only acceptable intermediate state is a combination of the original
// local bytes and the authorized replacement. A different file means the
// game or the owner may have changed the save: preserve it and stop.
func (v vault) repair(running func() bool) error {
	path := v.journalPath()
	if !exists(path) {
		return nil
	}
	if !folder(v.home) || !folder(filepath.Join(v.home, "Duo")) || running() {
		return errInterrupted
	}
	current, e := v.currentCampaign()
	if e != nil || current.home != v.home {
		return errInterrupted
	}
	v = current
	var tx coldRepair
	b, e := checkedData(path)
	if e != nil || json.Unmarshal(b, &tx) != nil || tx.Schema != recoverSchema || tx.Owner != v.owner ||
		!validDigest(tx.Partner) || !priorValid(tx.Before) || !tx.Target.validFor(v.content()) ||
		tx.Round != nil && !tx.Round.valid(true) {
		return errInterrupted
	}
	s, e := pairedStore(v, tx.Partner)
	if e != nil {
		return errInterrupted
	}
	db, spare, e := s.coldIndex()
	if e != nil || len(db.Before) == 0 || db.Before[0] != tx.Before ||
		s.confirmedIn(tx.Target, spare) != nil || !s.verifyBefore(tx.Before) {
		return errInterrupted
	}
	old := [2]string{tx.Before.Main, tx.Before.Backup}
	want := [2]string{tx.Target.Files.Main, tx.Target.Files.Backup}
	for i := range want {
		now, err := s.currentMember(i)
		if err != nil || now != old[i] && now != want[i] {
			return errInterrupted
		}
	}
	// An already approved transaction can use its duplicate catalog
	// only when the identical target and original pair are attested.
	if spare && s.rebuildIndex(tx.Target, running) != nil {
		return errInterrupted
	}
	// .bak before main. Both source and previous pair remain protected
	// independently from the journal even after a successful recovery.
	// The companion must already be exactly the selected one when we
	// publish the main. Recheck after staging, not just before reading it.
	unchanged := func(i int) error {
		if running() || !s.usable() {
			return errInterrupted
		}
		other, err := s.currentMember(1 - i)
		if err != nil || (i == 0 && other != want[1]) ||
			(i == 1 && other != old[0] && other != want[0]) {
			return errInterrupted
		}
		if now, err := s.currentMember(i); err != nil || now != old[i] || running() {
			return errInterrupted
		}
		return nil
	}
	for _, i := range []int{1, 0} {
		if running() || !s.usable() {
			return errInterrupted
		}
		now, err := s.currentMember(i)
		if err != nil {
			return errInterrupted
		}
		if now == want[i] {
			continue
		}
		if now != old[i] {
			return errInterrupted
		}
		target := filepath.Join(s.account, s.filenames()[i])
		if want[i] == "" {
			// A restored point without a .bak must not silently inherit
			// one from a later campaign. Its bytes were verified above.
			if i != 1 || unchanged(i) != nil || os.Remove(target) != nil {
				return errInterrupted
			}
		} else {
			data, err := s.object(want[i])
			if err != nil || running() {
				return errInterrupted
			}
			if err = atomicAfterStage(target, data, func() error { return unchanged(i) }); err != nil {
				return errInterrupted
			}
		}
	}
	for i, digest := range want {
		if tag, err := s.currentMember(i); err != nil || tag != digest {
			return errInterrupted
		}
	}
	// Compare the actual game journal on the next garage visit. Do not
	// silently relabel an older save with the current in-memory record.
	next := db
	next.Recheck = &tx.Target.ID
	next.Round = tx.Round
	next.Departure = nil
	next.Rejoined = nil
	next.Pending = nil
	if running() || s.update(db, next) != nil {
		return errInterrupted
	}
	// The menu may describe the selected historical progress, not
	// the discarded future. Loaded-book verification is still pending.
	if v.run != nil {
		v.run.Book = tx.Target.Book
		v.run.Mission = 0
		v.run.Place = placeUnknown
		if running() || v.writeCard() != nil {
			return errInterrupted
		}
	}
	if running() || os.Remove(path) != nil {
		return errInterrupted
	}
	return nil
}

func repairProfiles(root string, running func() bool) error {
	return eachCampaign(root, true, func(v vault) error { return v.repair(running) })
}

func (p restorePermit) apply(running func() bool, ask func(string) bool) (bool, error) {
	return p.applyFrom(running, ask, false)
}

// A partner's request alone cannot authorize a restore. Require the local
// selection and both acknowledgements from the worker that owned this slot.
// An offline code, a previous visit or a withdrawn vote cannot reopen AC6.
func (b *saveWorker) applyAgreement(p *restorePermit, running func() bool) error {
	d := &b.controller
	v := d.vote
	if p == nil || d.permit != p || b.failed || p.store.run == nil ||
		!b.library.active(p.store.run.ID) || p.store.home != d.store.home ||
		!p.round.valid(false) || p.round != (restoreRound{v.ballot, v.ack}) ||
		v.point.ID != p.point.ID || v.lockSent == 0 || v.readySent == 0 {
		return errRecovery
	}
	if running() {
		return errRunning
	}
	d.permit = nil
	return p.commit(running, false)
}

func (p restorePermit) applyFrom(running func() bool, ask func(string) bool, spare bool) (bool, error) {
	if running() {
		return false, errRunning
	}
	if time.Now().After(p.until) || p.store.confirmedIn(p.point, spare) != nil {
		return false, errRecovery
	}
	text := fmt.Sprintf("Restore %s?\nSaved: %s\nPoint: %s\n\n"+
		"This rolls back your progress, parts and purchases on this computer. Tandem keeps a copy of your current save.\n\n"+
		"Only confirm if your wingmate is restoring the same point.",
		p.store.campaignLabel(false), p.point.savedAt(), strings.ToUpper(p.point.ID.code()))
	if spare {
		text += "\n\nThe recovery list is missing or damaged. Tandem will restore it from a verified copy and keep the original if present."
	}
	if !ask(text) {
		return false, nil
	}
	err := p.commit(running, spare)
	return err == nil, err
}

func (p restorePermit) commit(running func() bool, spare bool) error {
	if running() {
		return errRunning
	}
	if time.Now().After(p.until) || p.store.confirmedIn(p.point, spare) != nil {
		return errRecovery
	}
	if spare {
		if e := p.store.rebuildIndex(p.point, running); e != nil {
			return e
		}
	}
	if e := p.store.authorizeRound(p.point, running, p.round); e != nil {
		return e
	}
	v := p.store.vault
	v.home = v.campaignHome()
	return v.repair(running)
}
