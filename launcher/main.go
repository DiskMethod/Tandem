// Command launcher starts a checked Tandem installation or opens recovery.
package main

import (
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"runtime"
	"time"

	"tandem/launcher/internal/campaign"
	"tandem/launcher/internal/mods"
)

// A desktop double click is not a second request to play. Own this kit
// from the first file check through every automatic profile restart. The
// session still locks its files and the user's saves independently.
func startOnce(root string, start func(string) error) error {
	home, err := filepath.EvalSymlinks(root)
	if err != nil || !filepath.IsAbs(home) {
		return errors.New("cannot locate Tandem")
	}
	release, err := claimStart(home)
	if err != nil {
		return fmt.Errorf("cannot check this Tandem installation: %w", err)
	}
	if release == nil {
		return nil // The first click is already being handled.
	}
	defer release()
	return start(home)
}

func version() string {
	label := campaign.Version
	if label != "dev" {
		label = "v" + label
	}
	return fmt.Sprintf("Tandem %s / build %s", label, campaign.BuildID)
}

func main() {
	started := time.Now()
	if len(os.Args) == 2 && os.Args[1] == "--version" {
		fmt.Println(version())
		return
	}
	if len(os.Args) == 2 && os.Args[1] == "--content" {
		fmt.Println(version())
		if campaign.GameplayID == campaign.LegacyGameplayID {
			fmt.Println("Base game: AC6 App Ver. 90, Regulation 1.09.1")
		}
		fmt.Printf("Gameplay: %s\nRegistry: %s\n", campaign.GameplayID, campaign.RegistryID)
		for id := mods.Armoury; id < mods.Count; id++ {
			fmt.Printf("Supported: %s (%s)\n", mods.Label(id), mods.Identity(id))
		}
		return
	}
	prepare := len(os.Args) == 2 && os.Args[1] == "--prepare-mods"
	check := prepare || len(os.Args) == 2 && os.Args[1] == "--check"
	cold := len(os.Args) == 2 && os.Args[1] == "--recover"
	if len(os.Args) > 1 && !check && !cold {
		fmt.Fprintln(os.Stderr, "Supported options: --version, --content, --check, --prepare-mods or --recover.")
		os.Exit(2)
	}
	exe, err := os.Executable()
	if err == nil {
		exe, err = filepath.EvalSymlinks(exe)
	}
	home, helper := kitLocation(exe)
	recovering := !check && (cold || helper)
	if err == nil && recovering {
		err = campaign.Recover(home)
	} else if err == nil && !check {
		err = startOnce(home, func(home string) error {
			plan, err := preflight(home, runtime.GOOS)
			if err != nil {
				return err
			}
			return execute(plan, started)
		})
	} else if err == nil {
		var p launchPlan
		p, err = preflight(home, runtime.GOOS)
		if err == nil {
			err = checkLaunchers(p.home, runtime.GOOS)
		}
		if err == nil && prepare {
			err = campaign.PrepareMods(p.support, p.files)
		}
		if err == nil {
			for id := uint32(0); id < mods.Count; id++ {
				if p.files.Has(id) {
					fmt.Println("Available:", mods.Label(id))
				}
			}
		}
	}
	if err != nil {
		if !check {
			title := "Tandem"
			if recovering {
				title = campaign.RecoveryTitle
			}
			notify(title, err.Error())
		}
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	if check {
		fmt.Println(version())
		fmt.Println("Game, profile, loader and campaign module verified. No game started.")
	}
}

// Both entry points belong to one installation, regardless of the
// working directory or where a shortcut was created.
func kitLocation(exe string) (home string, helper bool) {
	home = filepath.Dir(exe)
	if campaign.IsRecoveryEntry(exe) {
		return filepath.Dir(home), true
	}
	return home, false
}
