// Package campaign manages a pilot's own co-op saves. Session lifetime
// spans both the loader and AC6: the loader may finish before the game.
package campaign

import (
	"errors"
	"os"
	"time"
)

func supportError(err error) error {
	switch {
	case errors.Is(err, os.ErrNotExist):
		return errors.New("Tandem Files is missing. Extract the whole kit before starting")
	case errors.Is(err, os.ErrPermission):
		return errors.New("access denied to Tandem Files. Use a writable installation folder")
	case errors.Is(err, os.ErrExist), lockBusy(err):
		return errors.New("Tandem Files is busy. Wait for the current launch or mod preparation to finish")
	default:
		return errors.New("cannot lock Tandem Files. Check the installation folder")
	}
}

var errWorkerStopped = errors.New("the campaign service stopped unexpectedly. No restore was applied and no exit backup was confirmed")

// Paths are local to this installation. A peer can never choose a directory.
type Paths struct {
	Home, Support string
	GameExe       string
	SteamRoot     string // Proton only
	Gameplay      *Gameplay
}

// Carrier is supplied by the verified launcher, not negotiated by the
// network or selected by a co-op file. It cannot override the profile,
// request a restore or decide that the game's files can be written.
type Carrier interface {
	// Prepare runs under the support lock. On success cleanup is called
	// after the worker and report close, including startup failure.
	Prepare() (cleanup func(), err error)
	// A start error means there is no game to wait on.
	Start() error
	// Wait for termination or a handoff to a running game. Returning success
	// before either one would start the exit backup too early.
	Wait() Exit
}

// Exit describes the loader result, not necessarily the game result.
type Exit struct {
	Code int
	Err  error
	// Inherited output can outlive a successful carrier. Only the
	// independent running-game check may excuse this particular failure.
	InheritedOutput bool
}

// Run owns the campaign locks until AC6 exits and the save worker has stopped.
// Reopen only after an agreed restore or an explicit local gameplay switch.
func Run(paths Paths, carrier Carrier, started time.Time) (bool, error) {
	session := campaignSession{
		home:     paths.Home,
		support:  paths.Support,
		profiles: func() (string, error) { return gameProfiles(paths) },
		running:  gameOpen,
		pause:    time.Sleep,
		notice:   recoveryNotice,
		play:     paths.Gameplay,
	}
	err := session.run(carrier, started)
	return (session.restored || session.switching) && err == nil, err
}

// Campaign lifetime, independent of the command line, PE/Proton process
// creation, or how a trusted front end assembled its effective files.
type campaignSession struct {
	home, support string
	profiles      func() (string, error)
	running       func() bool
	pause         func(time.Duration)
	restored      bool
	switching     bool
	play          *Gameplay
	notice        func(string)
}

func (s *campaignSession) run(carrier Carrier, started time.Time) (err error) {
	s.restored = false
	s.switching = false
	lock, err := lockLaunch(s.support)
	if err != nil {
		return supportError(err)
	}
	defer lock.Close()
	if s.running() {
		return errors.New("AC6 is running. Exit the game before starting Tandem")
	}
	clean, err := carrier.Prepare()
	if err != nil {
		return err
	}
	if clean != nil {
		defer clean()
	}

	out, err := openReport(s.home, s.support)
	if err != nil {
		return err
	}
	out.start = started
	out.log("prepared", 0)
	launched := false
	defer func() {
		if !launched || errors.Is(err, errRunning) {
			// Never label a pre-launch error as a missing game module.
			// Nor collect a trace that a newly started game may be writing.
			err = errors.Join(err, out.file.Close())
			return
		}
		err = errors.Join(err, out.finish())
	}()
	root, e := s.profiles()
	if e != nil {
		out.log("backup.location", 1)
		return e
	}
	// The app and profile locks are distinct. Two installs can share
	// a pilot. On first boot the game may not have made the root yet.
	if exists(root) {
		if !folder(root) {
			return errProfile
		}
		profiles, e := lockLaunch(root)
		if e != nil {
			return errors.New("another Tandem launcher is using these campaign profiles")
		}
		defer profiles.Close()
	}
	if e = repairProfiles(root, s.running); e != nil {
		out.log("recovery.interrupted", 1)
		return e
	}
	var play Gameplay
	if s.play != nil {
		play = *s.play
		if !play.has(play.Active) {
			return errContent
		}
	}
	out.log("gameplay", int(play.Active))
	if e = checkFoyer(root, play.Title()); e != nil {
		return e
	}
	if s.running() {
		return errRunning
	}

	// Publish the per-launch mailbox before control can enter AC6.
	// No new campaign is ever seeded by starting the front end.
	worker, e := startWorker(s.support, root, out, play)
	if e != nil {
		return e
	}
	if e = carrier.Start(); e != nil {
		worker.finish()
		out.log("launch.failed", -1)
		return e
	}
	launched = true
	out.log("launch.started", 0)
	stop := out.watchBoot()
	defer stop()
	exit := carrier.Wait()
	out.log("launch.exit", exit.Code)
	if s.running() {
		out.log("game.handoff", 0)
		for s.running() {
			s.pause(850 * time.Millisecond)
		}
		out.log("game.closed", 0)
		if exit.Code == 0 && exit.InheritedOutput {
			exit.Err = nil
		}
	}
	// Join the worker before looking at its permit or last visited set.
	permit := worker.finish()
	if exit.Code != 0 && exit.Err == nil {
		exit.Err = errors.New("the loader exited unexpectedly")
	}
	return s.afterGame(out, worker, permit, exit.Err)
}

func (s *campaignSession) afterGame(out *report, worker *saveWorker, permit *restorePermit, failed error) error {
	if s.running() {
		return errRunning
	}
	// A loader's successful exit says nothing about the save worker. Its
	// visited slots and outstanding restore are not trustworthy after a fault.
	if worker.failed {
		return errors.Join(failed, errWorkerStopped)
	}
	if failed != nil {
		return failed
	}
	if permit != nil {
		if worker.restart.Op != 0 {
			return errBusy
		}
		if err := worker.applyAgreement(permit, s.running); err != nil {
			out.log("recovery.refused", 1)
			return err
		}
		out.log("recovery.applied", 1)
		s.restored = true
	}
	if s.running() {
		return errRunning
	}
	if err := worker.backupVisitedCampaigns(); err != nil {
		out.log("backup.refused", 2)
		if errors.Is(err, errSaveIntegrity) {
			s.notice("The co-op save failed its internal checks. No recovery was applied. Keep Tandem Profiles and use Recover Campaign together.")
		}
		return err
	}
	if s.play != nil {
		s.play.next = worker.restart
		s.play.owner = worker.play.owner
		if worker.restart.Op != 0 {
			out.log("gameplay.restart", int(worker.restart.Target))
			s.switching = true
		}
	}
	return nil
}
