package main

import (
	"errors"
	"os/exec"
	"runtime"
	"time"

	"tandem/launcher/internal/campaign"
)

// The bundled Windows/Proton carrier is the only shipping adapter.
type bundledCarrier struct {
	plan launchPlan
	play campaign.Gameplay
	cmd  *exec.Cmd
	tail loaderOutput
}

func (b *bundledCarrier) Prepare() (func(), error) {
	p := b.plan
	if err := p.selectGameplay(b.play); err != nil {
		return nil, err
	}
	var cleanup func()
	if p.proton != nil {
		dir, clean, err := p.proton.View(p.support)
		if err != nil {
			return nil, errors.New("cannot prepare the local AC6 Proton runtime. Check the kit permissions")
		}
		cleanup = clean
		p.args = append([]string{"--steam-dir", dir}, p.args...)
	}
	b.cmd = exec.Command(p.loader, p.args...)
	b.cmd.Dir = p.support
	platformOptions(b.cmd)
	b.cmd.Stdout = &b.tail
	b.cmd.Stderr = &b.tail
	b.cmd.WaitDelay = 2 * time.Second
	return cleanup, nil
}

func (b *bundledCarrier) Start() error {
	if b.cmd.Start() != nil {
		return errors.New("cannot start the bundled loader. Check the kit and its permissions")
	}
	return nil
}

func (b *bundledCarrier) Wait() campaign.Exit {
	err := b.cmd.Wait()
	exit := campaign.Exit{Code: b.cmd.ProcessState.ExitCode()}
	if err != nil {
		exit.InheritedOutput = errors.Is(err, exec.ErrWaitDelay) && b.cmd.ProcessState.Success()
		exit.Err = errors.New(b.tail.explain())
	}
	return exit
}

func execute(p launchPlan, started time.Time) error {
	play := campaign.FirstGameplay(p.support, p.files.Installed)
	for {
		paths := campaign.Paths{Home: p.home, Support: p.support, GameExe: p.gameExe, Gameplay: &play}
		if p.proton != nil {
			paths.SteamRoot = p.proton.Root
		}
		reopen, err := campaign.Run(paths, &bundledCarrier{plan: p, play: play}, started)
		if err != nil || !reopen {
			return err
		}
		// The old game and worker are gone. Recheck the same installation
		// and prepare a new session, including a fresh Proton view.
		started = time.Now()
		p, err = preflight(p.home, runtime.GOOS)
		if err != nil {
			return err
		}
		play, err = play.Next(p.files.Installed)
		if err != nil {
			return err
		}
	}
}
