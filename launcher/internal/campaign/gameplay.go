package campaign

import (
	"fmt"
	"path/filepath"

	"tandem/launcher/internal/mods"
)

// A profile is chosen before the game starts. Names, save files and
// package paths are never supplied by a remote pilot. A normal restart
// carries one local selection in memory, not a persistent launch queue.
type Gameplay struct {
	Active    uint32
	Installed uint32
	next      transition
	owner     string
}

func gameplayID(id uint32) string {
	if id == mods.Original {
		return GameplayID
	}
	return mods.Identity(id)
}

func (c campaignRecord) gameplay() uint32 {
	id := c.content()
	for i := uint32(0); i < mods.Count; i++ {
		if id == gameplayID(i) {
			return i
		}
	}
	return mods.Count
}

func (v vault) content() string {
	if v.run == nil {
		return LegacyGameplayID
	}
	return v.run.content()
}

func (g Gameplay) has(id uint32) bool {
	return id == mods.Original || (id < mods.Count && g.Installed&(1<<id) != 0)
}

func (g Gameplay) Title() string {
	switch g.Active {
	case mods.Armoury:
		return "AC60000.tarms"
	case mods.Inferno:
		return "AC60000.tfire"
	}
	return TitleSave
}

const lastGameplay = ".last-gameplay"

// The preference avoids a second boot when continuing. It neither opens
// a campaign nor changes a binding. A removed mod leaves the library usable.
func FirstGameplay(support string, installed uint32) Gameplay {
	g := Gameplay{Installed: installed | 1}
	last, err := safeRead(filepath.Join(support, lastGameplay), 64)
	if err == nil {
		for id := mods.Armoury; id < mods.Count; id++ {
			if g.has(id) && string(last) == gameplayID(id) {
				g.Active = id
				break
			}
		}
	}
	return g
}

func (g Gameplay) Next(installed uint32) (Gameplay, error) {
	next := g
	next.Installed = installed | 1
	if next.next.Op != 0 {
		next.Active = next.next.Target
	}
	if !next.has(next.Active) {
		return Gameplay{}, fmt.Errorf("restore the %s archive or extracted folder to Mods before resuming this campaign", mods.Label(next.Active))
	}
	return next, nil
}

// Preparing packages is also available without starting the game. The
// launcher and this operation hold the same lock; neither replaces any
// part of an active package or opens campaign saves.
func PrepareMods(support string, files mods.Library) error {
	lock, err := lockLaunch(support)
	if err != nil {
		return supportError(err)
	}
	defer lock.Close()
	if gameOpen() {
		return errRunning
	}
	for i := mods.Armoury; i < mods.Count; i++ {
		if files.Has(i) {
			if err := files.Prepare(i, nil); err != nil {
				return err
			}
		}
	}
	return nil
}

// Acquiring the new profile never reserves a slot. The same host or
// campaign must be chosen again by the title code after the game reopens.
const (
	resumeLoad uint32 = 1 + iota
	resumeHost
	resumeRecovery
	resumeReopen
	resumeNew
	resumeJoin
)

// Matches TlTransition. Mate is the opaque friend label already used by
// the library, not an invitation or permission to enter a room.
type transition struct {
	Target, Op uint32
	ID         pointID
	Mate       [32]byte
	Name       [nameBytes]byte
	Padding    [7]byte
}

func (q libraryRequest) change() transition {
	return transition{Target: q.Page, Op: q.Mission, ID: q.ID, Mate: q.Mate, Name: q.Name}
}

func (p transition) valid() bool {
	if p.Target >= mods.Count || p.Padding != [7]byte{} {
		return false
	}
	emptyName := p.Name == [nameBytes]byte{}
	noFriend := p.Mate == [32]byte{}
	switch p.Op {
	case 0:
		return p == (transition{})
	case resumeNew:
		return noFriend && (p.ID.empty() || canCopyTo(p.Target)) && validCallsign(zeroString(p.Name[:]))
	case resumeJoin:
		return !noFriend && !p.ID.empty() && emptyName
	case resumeLoad, resumeHost, resumeRecovery, resumeReopen:
		return noFriend && !p.ID.empty() && emptyName
	}
	return false
}

func (b *saveWorker) requestChange(l pilotLibrary, p transition) error {
	if b.controller.permit != nil || !b.library.selected.empty() || !b.library.bound.empty() {
		return errBusy
	}
	if !p.valid() {
		return errLibrary
	}
	if p.Op == 0 {
		b.restart = transition{}
		return nil
	}
	if !b.play.has(p.Target) || p.Target == b.play.Active {
		return errContent
	}
	if p.Op == resumeNew && !p.ID.empty() {
		c, ok := l.byID(p.ID)
		if !ok || !c.canCopy() {
			return errOriginal
		}
	} else if !p.ID.empty() && p.Op != resumeJoin {
		c, ok := l.byID(p.ID)
		if !ok || c.gameplay() != p.Target {
			return errContent
		}
		if p.Op == resumeRecovery && !c.Started || (p.Op == resumeReopen) != (!c.Paired && c.Entered == 0) {
			return errRoster
		}
	}
	b.restart = p
	b.play.owner = l.root.owner
	return nil
}

func (b *saveWorker) describe(l pilotLibrary, r *libraryResponse) {
	// Original is implicit even in a pre-overhaul test carrier.
	r.Flags |= (b.play.Installed&6)<<lcInstalledShift | b.play.Active<<lcActiveShift
	if b.play.Active != mods.Original {
		r.Flags &^= lcLegacy
	}
	if b.restart.Op != 0 {
		r.Flags |= lcSwitching
	}
	if b.play.next.Op == 0 || b.play.owner != l.root.owner || b.play.next.Target != b.play.Active {
		return
	}
	p := b.play.next
	if p.Op == resumeNew && !p.ID.empty() {
		c, ok := l.byID(p.ID)
		if !ok || !c.canCopy() {
			return
		}
		r.Start = cardFor(l.root, c)
	} else if !p.ID.empty() && p.Op != resumeJoin {
		card, found := l.byID(p.ID)
		if !found || card.gameplay() != p.Target {
			return
		}
		r.Start = cardFor(l.root, card)
	}
	r.Resume = p
}
