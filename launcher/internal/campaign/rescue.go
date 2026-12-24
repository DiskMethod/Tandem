package campaign

// Emergency route for an unreadable save or an AC6 title that won't
// load. It does not launch AC6, start a network service, or rely on
// game/loader compatibility. Only a previous Duo pair can have points.
import (
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"runtime"
	"sort"
	"strings"
	"time"

	"tandem/launcher/internal/steamlocate"
)

const (
	coldHelper       = "Recover Campaign"
	RecoveryTitle    = "Tandem: " + coldHelper
	coldInstructions = "Choose the same point on both computers. Times are local."
)

var (
	errNoSharedPoints   = errors.New("no verified recovery points found on this computer. Keep Tandem Profiles and any backups intact")
	errWrongPartnerCode = errors.New("that code doesn't match. Check that both point IDs match and enter your wingmate's code. Nothing was restored")
	errNoRecoveryUI     = errors.New("could not open campaign recovery. Nothing was restored")
)

type coldChoice struct {
	store recoveryStore
	point recoveryPoint
	spare bool
}

// Keep the point ID visible in the single-line picker. Show the full
// wingmate name when exchanging codes and before replacing a save.
func (v vault) campaignLabel(compact bool) string {
	if v.run == nil {
		return "Co-op campaign"
	}
	wing := v.run.Wing
	if compact {
		if name := []rune(wing); len(name) > 12 {
			wing = string(name[:11]) + "…"
		}
	}
	return v.run.displayName() + " (" + wing + ")"
}

func (p recoveryPoint) savedAt() string {
	return time.Unix(p.Created, 0).Format("02 Jan 2006, 15:04")
}

func (c coldChoice) label() string {
	return fmt.Sprintf("%s    %s    Point: %s", c.store.campaignLabel(true), c.point.savedAt(), strings.ToUpper(c.point.ID.code()))
}

func coldCandidates(root string) ([]coldChoice, error) {
	var items []coldChoice
	err := eachCampaign(root, false, func(v vault) error {
		base := filepath.Join(v.home, "Duo")
		top := filepath.Join(base, "Recovery")
		if !folder(v.home) || !folder(base) || !folder(top) {
			return nil
		}
		if exists(filepath.Join(base, repairRecord)) {
			return errInterrupted
		}
		dirs, e := os.ReadDir(top)
		if e != nil {
			return errRecovery
		}
		for _, dir := range dirs {
			if !dir.IsDir() || !validDigest(dir.Name()) || !v.allowedPartner(dir.Name()) {
				continue
			}
			// Discovery must not create a profile or invent a point.
			s := recoveryStore{vault: v, base: base, partner: dir.Name()}
			s.home = filepath.Join(top, dir.Name())
			db, spare, e := s.coldIndex()
			if e != nil {
				continue
			}
			for _, p := range db.Points {
				if s.verify(p.Files) == nil {
					items = append(items, coldChoice{store: s, point: p, spare: spare})
				}
			}
		}
		return nil
	})
	if err != nil {
		return nil, err
	}
	if len(items) == 0 {
		return nil, errNoSharedPoints
	}
	sort.SliceStable(items, func(i, j int) bool { return items[i].point.Created > items[j].point.Created })
	return items, nil
}

type coldUI struct {
	choose  func([]string) (int, error)
	code    func(string) (string, bool, error)
	confirm func(string) bool
	done    func(string)
}

func desktopRecovery() coldUI {
	return coldUI{pickColdPoint, readColdCode, confirmRecovery, recoveryNotice}
}

// The approved journal, before-images, source checks and durable repair
// are exactly the same ones used for a vote made in AC6. The pairing
// check prevents an accidental cross-branch/partner restore. It cannot
// silently approve this PC, or prove when the other PC will apply theirs.
func runColdRecovery(root string, running func() bool, ui coldUI) error {
	if running() {
		return errRunning
	}
	choices, e := coldCandidates(root)
	if e != nil {
		return e
	}
	labels := make([]string, len(choices))
	for i, c := range choices {
		labels[i] = c.label()
	}
	picked, e := ui.choose(labels)
	if e != nil || picked < 0 {
		return e
	}
	if picked >= len(choices) {
		return errRecovery
	}
	c := choices[picked]
	if running() {
		return errRunning
	}
	if c.store.confirmedIn(c.point, c.spare) != nil {
		return errRecovery
	}
	question := fmt.Sprintf("%s\nPoint: %s\n\nYour code: %s\n\nShare your code and enter your wingmate's code:",
		c.store.campaignLabel(false), strings.ToUpper(c.point.ID.code()), c.point.Check.display())
	entry, ok, e := ui.code(question)
	if e != nil || !ok {
		return e
	}
	if !c.point.Check.matches(entry) {
		return errWrongPartnerCode
	}
	permit := restorePermit{store: c.store, point: c.point, until: time.Now().Add(maxPermitAge)}
	applied, err := permit.applyFrom(running, ui.confirm, c.spare)
	if applied {
		ui.done(fmt.Sprintf("Restored %s on this computer. Check that your wingmate restored point %s too.",
			c.store.campaignLabel(false), strings.ToUpper(c.point.ID.code())))
	}
	return err
}

func coldRoot() (string, error) {
	if runtime.GOOS == "windows" {
		return gameProfiles(Paths{})
	}
	games, e := steamlocate.Discover()
	if e != nil || len(games) != 1 {
		return "", errors.New("cannot identify a single AC6 Steam library for recovery")
	}
	dir, e := filepath.EvalSymlinks(games[0])
	if e != nil || !filepath.IsAbs(dir) {
		return "", errProfile
	}
	exe := filepath.Join(dir, "armoredcore6.exe")
	cfg, e := steamlocate.Proton(exe)
	if e != nil {
		return "", errors.New("cannot identify the AC6 Proton profile for recovery")
	}
	return gameProfiles(Paths{GameExe: exe, SteamRoot: cfg.Root})
}

// Recover restores only previously confirmed local points, with the game closed.
func Recover() error {
	if gameOpen() {
		return errRunning
	}
	root, e := coldRoot()
	if e != nil {
		return e
	}
	if !folder(root) {
		return errNoSharedPoints
	}
	profiles, e := lockLaunch(root)
	if e != nil {
		return errors.New("close Start Tandem and AC6 before opening Recover Campaign")
	}
	defer profiles.Close()
	if e = repairProfiles(root, gameOpen); e != nil {
		return e
	}
	return runColdRecovery(root, gameOpen, desktopRecovery())
}

// IsRecoveryEntry distinguishes the recovery copy from the normal launcher.
func IsRecoveryEntry(exe string) bool {
	name := filepath.Base(exe)
	return (name == coldHelper || name == coldHelper+".exe") && filepath.Base(filepath.Dir(exe)) == "Tandem Files"
}
