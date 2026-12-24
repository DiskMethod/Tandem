package campaign

// Campaigns belong to their pilots, not to a server or a Steam session.
// A local slot and a receipt have intentionally different lifetimes.
// A slot is never reused, even if a setup was interrupted. Neither its
// filename nor its number is a field in a Steam message.
import (
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"sort"
	"strconv"
	"strings"
	"unicode"
	"unicode/utf8"
)

const (
	TitleSave      = "AC60000.tmenu"
	libraryFolder  = "Campaigns"
	campaignIndex  = "campaign.json"
	campaignCopy   = "campaign-copy.json"
	libraryVersion = contentSchema
	lastSlot       = 9999
	campaignSeats  = 8 // data model. The flight adapter still requires two.
	campaignDuo    = 2
	nameBytes      = 17
	wingBytes      = 36
)

var (
	errLibrary = errors.New("the campaign directory needs attention. Keep Tandem Profiles intact")
	errRoster  = errors.New("the selected campaign belongs to different pilots")
	errPrior   = errors.New("cannot link this old Duo save with these pilots")
	errSlot    = errors.New("this campaign's local save is not available")
)

// One independently checked record per run. Members are stable account
// fingerprints, sorted without regard to the current host. The wingmate
// caption is only a local convenience. In particular, a rename cannot
// change membership. No raw account numbers in this catalogue or logs.
type campaignRecord struct {
	Version, Slot                uint32
	Owner, Partner               string
	ID                           pointID
	Members                      []string
	Name, Wing                   string
	Alias                        string `json:",omitempty"` // local only; Name is the original shared proposal
	Legacy, Initialized, Started bool
	Paired                       bool // both pilots recorded this identity before local activation
	Created, Entered             int64
	Book                         progress
	Mission                      uint32
	Place                        uint32  `json:",omitempty"`
	Origin                       pointID `json:",omitzero"`
	Profile                      string  `json:",omitempty"`
}

func (c campaignRecord) displayName() string {
	if c.Alias != "" {
		return c.Alias
	}
	return c.Name
}

func validCallsign(s string) bool {
	if len(s) == 0 || len(s) >= nameBytes || strings.TrimSpace(s) != s {
		return false
	}
	for i := range s {
		c := s[i]
		if !(c >= 'A' && c <= 'Z' || c >= '0' && c <= '9' || c == '-' || c == ' ') {
			return false
		}
	}
	return true
}

func wingCaption(input string) string {
	if !utf8.ValidString(input) {
		return "WINGMATE"
	}
	var s strings.Builder
	for _, r := range input {
		if !unicode.IsPrint(r) || unicode.Is(unicode.Cf, r) || strings.ContainsRune("<>%&{}", r) {
			continue
		}
		if s.Len()+utf8.RuneLen(r) >= wingBytes {
			break
		}
		s.WriteRune(r)
	}
	if label := strings.TrimSpace(s.String()); label != "" {
		return label
	}
	return "WINGMATE"
}

func (c campaignRecord) valid(v vault) bool {
	if !c.Origin.empty() && (!canCopyTo(c.gameplay()) || c.Origin == c.ID || !c.Initialized || !c.Started) {
		return false
	}
	if c.content() == "" || c.ID.empty() || c.Slot < 1 || c.Slot > lastSlot ||
		v.run != nil || c.Owner != v.owner || !validDigest(c.Owner) || !validDigest(c.Partner) ||
		len(c.Members) < 2 || len(c.Members) > campaignSeats || !validCallsign(c.Name) ||
		!validCallsign(c.displayName()) || c.Wing != wingCaption(c.Wing) ||
		c.Created <= 0 || c.Entered < 0 || (c.Entered > 0 && !c.Started) || (c.Started && !c.Initialized) ||
		(c.Legacy && (!c.Started || c.content() != LegacyGameplayID)) ||
		c.Book != (progress{}) && !c.Book.validFor(c.content()) {
		return false
	}
	have := false
	for i, t := range c.Members {
		if !validDigest(t) || i > 0 && t <= c.Members[i-1] {
			return false
		}
		if t == v.owner {
			have = true
		}
	}
	return have
}

func (c campaignRecord) mate() string {
	if len(c.Members) != campaignDuo {
		return ""
	}
	if c.Members[0] == c.Owner {
		return c.Members[1]
	}
	if c.Members[1] == c.Owner {
		return c.Members[0]
	}
	return ""
}

func (c campaignRecord) matches(peer, partner string) bool {
	return c.Partner == partner && c.mate() != "" && c.mate() == peer
}

func (v vault) campaignHome() string {
	root := filepath.Join(v.account, vaultName)
	if v.run != nil {
		return filepath.Join(root, libraryFolder, fmt.Sprintf("%04d", v.run.Slot))
	}
	return root
}

func (v vault) allowedPartner(partner string) bool {
	return v.compatible() && (v.run == nil || len(v.run.Members) == campaignDuo && v.run.Partner == partner)
}

func (v vault) libraryFolders() bool {
	if !folder(v.account) || !folder(filepath.Join(v.account, vaultName)) {
		return false
	}
	return v.run == nil || folder(filepath.Join(v.account, vaultName, libraryFolder)) && folder(v.campaignHome())
}

func (v vault) filenames() [2]string {
	if v.run == nil {
		return recoveryNames
	}
	main := fmt.Sprintf("AC60000.tc%04d", v.run.Slot)
	return [2]string{main, main + ".bak"}
}

func (v vault) scope(c campaignRecord) (vault, error) {
	if !c.valid(v) || len(c.Members) != campaignDuo {
		return vault{}, errRoster
	}
	if !c.compatible() {
		return vault{}, errContent
	}
	v.run = &c
	v.home = v.campaignHome()
	// The journal and recovery catalogs already require matching owner
	// keys. Give each campaign a different local owner as well as a path.
	v.owner = c.recoveryOwner()
	return v, nil
}

// Re-read the card around a cold restore. It may have been updated
// since the point controller opened the garage. Never replace a newer
// last-played timestamp or bind an old permit to a different run.
func (v vault) currentCampaign() (vault, error) {
	if v.run == nil {
		return v, nil
	}
	root, err := localVault(filepath.Dir(v.account), filepath.Base(v.account), v.size)
	if err != nil {
		return vault{}, err
	}
	l, err := readLibrary(root)
	if err != nil {
		return vault{}, err
	}
	card, ok := l.byID(v.run.ID)
	if !ok || !card.sameRun(*v.run) || !card.Initialized {
		return vault{}, errRoster
	}
	sc, err := root.scope(card)
	if err != nil || sc.owner != v.owner {
		return vault{}, errRoster
	}
	return sc, nil
}

func (v vault) writeCard() error {
	if v.run == nil || !v.libraryFolders() {
		return errLibrary
	}
	dir := v.campaignHome()
	if exists(filepath.Join(dir, deletedCard)) && !exists(filepath.Join(dir, campaignIndex)) && !exists(filepath.Join(dir, campaignCopy)) {
		return errSlot
	}
	root, e := localVault(filepath.Dir(v.account), filepath.Base(v.account), v.size)
	if e != nil || !v.run.valid(root) {
		return errLibrary
	}
	if !v.run.compatible() || v.owner != v.run.recoveryOwner() {
		return errContent
	}
	// Publish an explicit binding on the next ordinary write, never on
	// listing/installation. A v1 spare still refers to exactly this run.
	for _, name := range []string{campaignIndex, campaignCopy} {
		onDisk, ok := readCard(root, filepath.Join(v.campaignHome(), name), v.run.Slot)
		if onDisk.contradicts(*v.run) || (ok && !onDisk.sameRun(*v.run)) {
			return errContent
		}
	}
	record := *v.run
	record.Version, record.Profile = libraryVersion, record.content()
	if e = writeData(filepath.Join(v.campaignHome(), campaignIndex), record); e != nil {
		return e
	}
	// A separate, checked descriptor keeps an interrupted title update
	// from stranding an otherwise intact save. No save payload here.
	*v.run = record
	_ = writeData(filepath.Join(v.campaignHome(), campaignCopy), record)
	return nil
}

type pilotLibrary struct {
	root          vault
	cards         []campaignRecord
	deleted       map[pointID]bool
	retiredLegacy bool
	legacy        bool
	damaged       bool
	next          uint32
}

func (l pilotLibrary) folder() string { return filepath.Join(l.root.home, libraryFolder) }
func (l pilotLibrary) byID(id pointID) (campaignRecord, bool) {
	for _, c := range l.cards {
		if c.ID == id {
			return c, true
		}
	}
	return campaignRecord{}, false
}

func (l pilotLibrary) last() pointID {
	for _, c := range l.cards {
		if c.Entered > 0 && c.compatible() {
			return c.ID
		}
	}
	return pointID{}
}

func readCard(v vault, path string, slot uint32) (campaignRecord, bool) {
	var c campaignRecord
	raw, e := checkedData(path)
	ok := e == nil && json.Unmarshal(raw, &c) == nil && c.valid(v) && c.Slot == slot
	return c, ok
}

func (c campaignRecord) sameRun(b campaignRecord) bool {
	return c.content() != "" && c.content() == b.content() && c.ID == b.ID && c.Slot == b.Slot && c.Created == b.Created && c.Owner == b.Owner &&
		c.Name == b.Name && c.Origin == b.Origin && c.Legacy == b.Legacy && c.Partner == b.Partner &&
		len(c.Members) == len(b.Members) && strings.Join(c.Members, ":") == strings.Join(b.Members, ":")
}

func readLibrary(v vault) (pilotLibrary, error) {
	l := pilotLibrary{root: v, next: 1, deleted: make(map[pointID]bool)}
	if v.run != nil || !folder(v.account) || v.home != v.campaignHome() ||
		(exists(v.home) && !folder(v.home)) || exists(filepath.Join(v.home, "return-home.json")) {
		return l, errLibrary
	}
	if st, e := os.Lstat(filepath.Join(v.account, save)); e == nil && st.Mode().IsRegular() && st.Size() == v.size {
		l.legacy = v.compatible()
	}
	if !exists(l.folder()) {
		return l, nil
	}
	if !folder(l.folder()) {
		return l, errLibrary
	}
	entries, e := os.ReadDir(l.folder())
	if e != nil {
		return l, errLibrary
	}
	seen := map[pointID]bool{}
	adopted := false
	for _, entry := range entries {
		n, err := strconv.ParseUint(entry.Name(), 10, 32)
		if err != nil || n < 1 || n > lastSlot || fmt.Sprintf("%04d", n) != entry.Name() {
			continue
		}
		dir := filepath.Join(l.folder(), entry.Name())
		if !entry.IsDir() || !folder(dir) {
			return l, errLibrary
		}
		if uint32(n) >= l.next {
			l.next = uint32(n) + 1
		}
		path := filepath.Join(dir, campaignIndex)
		other := filepath.Join(dir, campaignCopy)
		if !exists(path) && !exists(other) {
			// A directory claimed before the last write of initial
			// setup is not a slot which can be given to another pilot.
			if exists(filepath.Join(dir, "Duo", repairRecord)) {
				return l, errLibrary
			}
			if e := l.readDeletion(dir, uint32(n)); e != nil {
				return l, e
			}
			continue
		}
		c, ok := readCard(v, path, uint32(n))
		backup, hasBackup := readCard(v, other, uint32(n))
		conflict := (ok && backup.contradicts(c)) || (hasBackup && c.contradicts(backup))
		if !ok && hasBackup {
			c = backup
		}
		if conflict || (!ok && !hasBackup) || ok && hasBackup && !c.sameRun(backup) {
			// Quarantine just this directory. It may be the old Duo;
			// never attempt a second import on that uncertainty.
			l.damaged = true
			l.legacy = false
			if exists(filepath.Join(dir, "Duo", repairRecord)) {
				return l, errLibrary
			}
			continue
		}
		if seen[c.ID] || l.deleted[c.ID] || c.Legacy && adopted {
			return l, errLibrary
		}
		if c.Legacy {
			adopted = true
			l.legacy = false
		}
		seen[c.ID] = true
		l.cards = append(l.cards, c)
	}
	// Only observed entries affect Continue. Proposals do not steal
	// focus from the last run, even after a crash on the title screen.
	sort.Slice(l.cards, func(i, j int) bool {
		a, b := l.cards[i], l.cards[j]
		if a.Entered != b.Entered {
			return a.Entered > b.Entered
		}
		return a.Slot > b.Slot
	})
	return l, nil
}

func (l pilotLibrary) reserve(c campaignRecord) (vault, error) {
	if _, found := l.byID(c.ID); found || l.deleted[c.ID] || c.Legacy && !l.legacy {
		return vault{}, errPrior
	}
	v := l.root
	if e := v.enter(); e != nil {
		return vault{}, e
	}
	v.home = l.folder()
	if e := v.enter(); e != nil {
		return vault{}, e
	}
	for n := l.next; n <= lastSlot; n++ {
		c.Slot = n
		sc, e := l.root.scope(c)
		if e != nil {
			return vault{}, e
		}
		files := sc.filenames()
		if exists(filepath.Join(v.account, files[0])) || exists(filepath.Join(v.account, files[1])) {
			continue
		}
		if e = os.Mkdir(sc.home, 0700); os.IsExist(e) {
			continue
		}
		if e != nil || !sc.libraryFolders() {
			return vault{}, errLibrary
		}
		return sc, nil
	}
	return vault{}, errSlot
}

// Cold recovery repairs are scoped by account *and* campaign. Never
// offer the same pre-link receipt twice in the recovery picker.
func eachCampaign(root string, includeRetired bool, fn func(vault) error) error {
	return allProfiles(root, func(v vault) error {
		l, e := readLibrary(v)
		if e != nil {
			return e
		}
		// Do not offer the old unlabelled recovery tree if a quarantined
		// descriptor might be its successor. Cold journal repair still runs.
		retired := l.damaged || l.retiredLegacy
		for _, c := range l.cards {
			if c.Legacy {
				retired = true
			}
			if !c.compatible() {
				// A different build owns this directory, including any
				// half-finished repair. Do not offer, retag or replay it.
				continue
			}
			sc, e := v.scope(c)
			if e != nil {
				return e
			}
			if e = fn(sc); e != nil {
				return e
			}
		}
		if v.compatible() && (!retired || includeRetired) {
			return fn(v)
		}
		return nil
	})
}

func checkTitleProfile(root string) error { return checkFoyer(root, TitleSave) }

func checkFoyer(root, title string) error {
	return allProfiles(root, func(v vault) error {
		for _, name := range []string{title, title + ".bak"} {
			st, e := os.Lstat(filepath.Join(v.account, name))
			if !os.IsNotExist(e) && (e != nil || !st.Mode().IsRegular() || st.Size() != v.size) {
				return errSlot
			}
		}
		return nil
	})
}
