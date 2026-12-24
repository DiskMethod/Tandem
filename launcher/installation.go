package main

import (
	"crypto/sha256"
	"encoding/hex"
	"errors"
	"fmt"
	"io"
	"os"
	"path/filepath"

	"tandem/launcher/internal/campaign"
	"tandem/launcher/internal/mods"
	"tandem/launcher/internal/steamlocate"
)

// Pinned ME3 and AC6 inputs. The DLL digest is computed when the launcher
// is built, so a mismatched pair cannot reach the game.
var moduleSHA, armourySHA, infernoSHA string

const (
	armouryProfileSHA = "74294af2b480cd3e0dcdfa24614805d6692a5fe9643c3e02e635be8bb6a577eb"
	infernoProfileSHA = "cbd2f13204607d5da085f3b77b79f5a68c622b20ccf371b69c70bdf903c89a5b"
	profileSHA        = "3336adc12a7ea7af22ba125bc89f3a58c1e015565a120c6cbd85a024e564686f"
	windowsSHA        = "203a726ab40ecac6ee9deaba1aa96f741d87e12def549cdeb48f99e5fe16d52d"
	linuxSHA          = "33813a5642cd2a1ad0e88484b71e153747227cc00f8ca073bc7a7439fc64d185"
	helperSHA         = "4195535ac8448d20e620bc911772a18fc75462e4c36668968164842d787d0011"
	hostSHA           = "e08af3dd9d7be2655e2f245fa2bfc316aa8c6af74a3f2dc7cb0598f96c769317"
)

const (
	gameSHA       = "e003771e5548bca91882c1d7dfe2df3de97cee05c2c989d0c0e34b036ea610d6"
	regulationSHA = "1ee3d3451bd524f571f606b5e3f869c230f7a14b17392e97d507ad9403013fa7"
	archive0SHA   = "35c8fd511e78caf6998a553a54b30649af2e1c24ea4594ba5d027161d751ac05"
	archive2SHA   = "13cfbb52dbb3c70dc349565762cbbdfb656d924ea20e86912026ffb509013430"
	mapSpanSHA    = "b0edea8384f0039e9e1c22413139f7a7bdc077aa2fb7918fc18f80fb431c54b2"
	mapStart      = 19488086089
	mapLength     = 2642768
)

// The placement directory is a single bounded span. Verify those bytes
// (not just the archive size) without reading the entire asset pack.
func checkMapArchive(game string) error {
	return checkMapSpan(filepath.Join(game, "Data2.bdt"), mapStart)
}

func checkMapSpan(path string, offset int64) error {
	bad := errors.New("AC6 map data does not match this Tandem build. Check Data2.bdt in your Steam installation")
	st, e := os.Lstat(path)
	if e != nil || !st.Mode().IsRegular() || offset < 0 || st.Size()-mapLength < offset {
		return bad
	}
	f, e := os.Open(path)
	if e != nil {
		return bad
	}
	defer f.Close()
	h := sha256.New()
	if n, e := io.Copy(h, io.NewSectionReader(f, offset, mapLength)); e != nil ||
		n != mapLength || hex.EncodeToString(h.Sum(nil)) != mapSpanSHA {
		return bad
	}
	return nil
}

type launchPlan struct {
	home, support, gameExe, loader string
	args                           []string
	proton                         *steamlocate.ProtonPlan
	files                          mods.Library
}

func checkFile(name, digest string) error {
	info, err := os.Lstat(name)
	if err != nil || !info.Mode().IsRegular() {
		return fmt.Errorf("missing or unexpected file: %s", filepath.Base(name))
	}
	f, err := os.Open(name)
	if err != nil {
		return fmt.Errorf("cannot open %s", filepath.Base(name))
	}
	defer f.Close()
	h := sha256.New()
	if _, err = io.Copy(h, f); err != nil || hex.EncodeToString(h.Sum(nil)) != digest {
		return fmt.Errorf("%s is not the supported version", filepath.Base(name))
	}
	return nil
}

// Preflight has no startup or save side effects. A launch plan is usable
// only after checking the local installation, the game and any Proton mapping.
func preflight(root, system string) (launchPlan, error) {
	var p launchPlan
	raw, err := hex.DecodeString(moduleSHA)
	if err != nil || len(raw) != sha256.Size {
		return p, errors.New("this launcher was built without a matching campaign module")
	}
	p.home, err = filepath.EvalSymlinks(root)
	if err != nil || !filepath.IsAbs(p.home) {
		return p, errors.New("cannot locate Tandem")
	}
	p.support = filepath.Join(p.home, "Tandem Files")

	if err := p.checkKit(system); err != nil {
		return launchPlan{}, err
	}
	dir, err := gameDirectory(p.home)
	if err != nil {
		return launchPlan{}, err
	}
	if err = verifyGame(dir); err != nil {
		return launchPlan{}, err
	}
	p.gameExe = filepath.Join(dir, "armoredcore6.exe")
	if system == "linux" {
		cfg, e := steamlocate.Proton(p.gameExe)
		if e != nil {
			return launchPlan{}, e
		}
		p.proton = &cfg
	}
	p.files, err = mods.Inspect(p.home)
	return p, err
}

type requiredFile struct{ path, digest string }

// The two entry points are the same binary. Installation checks should
// catch a partial update even if the game module itself is current.
// Normal play and emergency recovery do not depend on each other.
func checkLaunchers(home, system string) error {
	suffix := ""
	if system == "windows" {
		suffix = ".exe"
	}
	start := filepath.Join(home, "Start Tandem"+suffix)
	recover := filepath.Join(home, "Tandem Files", "Recover Campaign"+suffix)
	info, err := os.Lstat(start)
	if err != nil || !info.Mode().IsRegular() || info.Size() < 1 {
		return errors.New("Start Tandem is missing or incomplete")
	}
	f, err := os.Open(start)
	if err != nil {
		return err
	}
	defer f.Close()
	hash := sha256.New()
	if _, err = io.Copy(hash, f); err != nil {
		return err
	}
	if err := checkFile(recover, hex.EncodeToString(hash.Sum(nil))); err != nil {
		return fmt.Errorf("launcher check: %w. Install both launchers from the same release", err)
	}
	return nil
}

func checkFiles(root string, files []requiredFile) error {
	for _, file := range files {
		if err := checkFile(filepath.Join(root, filepath.FromSlash(file.path)), file.digest); err != nil {
			return err
		}
	}
	return nil
}

// The SteamOS loader runs locally but uses the Windows helper and host inside Proton.
func (p *launchPlan) checkKit(system string) error {
	windows := system == "windows"
	if !windows && system != "linux" {
		return errors.New("use Windows or SteamOS on x86-64")
	}
	sub, loader, stamp := "bin", "bin/me3.exe", windowsSHA
	if !windows {
		sub, loader, stamp = "bin/win64", "bin/me3", linuxSHA
		p.args = []string{"--windows-binaries-dir", filepath.Join(p.support, "bin", "win64")}
	}
	for _, dir := range []string{p.support, filepath.Join(p.support, "bin"), filepath.Join(p.support, sub)} {
		st, e := os.Lstat(dir)
		if e != nil || !st.IsDir() {
			return errors.New("incomplete Tandem Files folder. Extract the whole kit before starting")
		}
	}
	// Stable order makes a partial installation report the same missing file each time.
	files := []requiredFile{
		{"tandem.dll", moduleSHA},
		{"tandem.me3", profileSHA},
		{"tandem-armoury.dll", armourySHA},
		{"tandem-armoury.me3", armouryProfileSHA},
		{"tandem-inferno.dll", infernoSHA},
		{"tandem-inferno.me3", infernoProfileSHA},
		{loader, stamp},
		{sub + "/me3-launcher.exe", helperSHA},
		{sub + "/me3_mod_host.dll", hostSHA},
	}
	if err := checkFiles(p.support, files); err != nil {
		return fmt.Errorf("kit check: %w. Expected a complete matching release", err)
	}
	p.loader = filepath.Join(p.support, filepath.FromSlash(loader))
	if !windows {
		if st, e := os.Lstat(p.loader); e != nil || st.Mode().Perm()&0111 == 0 {
			return errors.New("the Linux loader is not executable. Extract the SteamOS archive into your home folder")
		}
	}
	for _, name := range []string{"me3.toml", "config/me3.toml", "bin/me3.toml"} {
		if _, e := os.Lstat(filepath.Join(p.support, name)); !errors.Is(e, os.ErrNotExist) {
			return errors.New("unexpected local loader configuration. Extract the campaign kit to a fresh folder")
		}
	}

	return nil
}

func gameDirectory(home string) (string, error) {
	games, err := steamlocate.Discover()
	if err != nil || len(games) == 0 {
		return "", errors.New("AC6 was not found. Open Steam and check the game installation")
	}
	if len(games) != 1 {
		return "", errors.New("more than one AC6 installation was found. Cannot verify which copy will start")
	}
	dir, err := filepath.EvalSymlinks(games[0])
	if err != nil || !filepath.IsAbs(dir) {
		return "", errors.New("Steam's AC6 game folder is unavailable")
	}
	if rel, e := filepath.Rel(filepath.Dir(dir), home); e == nil && filepath.IsLocal(rel) {
		return "", errors.New("install Tandem outside the game folder")
	}

	return dir, nil
}

func verifyGame(dir string) error {
	files := []requiredFile{
		{"armoredcore6.exe", gameSHA}, {"regulation.bin", regulationSHA},
		{"Data0.bhd", archive0SHA}, {"Data2.bhd", archive2SHA},
	}
	if err := checkFiles(dir, files); err != nil {
		return fmt.Errorf("AC6 check: %w. This build requires App Ver. 90 and Regulation Ver. 1.09.1", err)
	}
	return checkMapArchive(dir)
}

// The profile file, gameplay DLL, package and title suffix are one choice.
// None of these arguments can come from campaign metadata or a network packet.
func (p *launchPlan) selectGameplay(play campaign.Gameplay) error {
	if !p.files.Has(play.Active) {
		return errors.New("this gameplay package is not installed")
	}
	if err := p.files.Prepare(play.Active, nil); err != nil {
		return err
	}
	profile := [mods.Count]string{"tandem.me3", "tandem-armoury.me3", "tandem-inferno.me3"}
	p.args = append(p.args, "launch", "--profile", filepath.Join(p.support, profile[play.Active]), "--online=false", "--savefile", play.Title())
	return nil
}
