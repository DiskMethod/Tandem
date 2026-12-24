package campaign

import (
	"bufio"
	"encoding/json"
	"errors"
	"os"
	"path/filepath"
	"runtime"
	"time"
)

// Reports stay on this computer. The game writes the flight trace; the
// launcher records its own activity and the outcome of local backups.
const trace = "tandem-events.ndjson"

// Version and BuildID are shared by the command line and local reports.
var Version = "dev"
var BuildID = "local"

type report struct {
	support string
	dir     string
	start   time.Time
	file    *os.File
}

type stepRecord struct {
	Version  string `json:"build"`
	Identity string `json:"source_id"`
	Platform string `json:"platform"`
	Name     string `json:"step"`
	Millis   int64  `json:"ms"`
	Code     int    `json:"code"`
}

func (r report) log(step string, code int) {
	_ = json.NewEncoder(r.file).Encode(stepRecord{Version, BuildID, runtime.GOOS, step, time.Since(r.start).Milliseconds(), code})
	_ = r.file.Sync()
}

func collect(support, target string) (bool, error) {
	path := filepath.Join(support, trace)
	st, err := os.Lstat(path)
	if errors.Is(err, os.ErrNotExist) {
		return false, nil
	}
	if err != nil || !st.Mode().IsRegular() {
		return false, errors.New("unexpected file in the campaign trace folder")
	}
	if err = archiveTrace(path, target); err != nil {
		return false, errors.New("cannot archive a game report. Close AC6 and check the Tandem folder")
	}
	return true, nil
}

func openReport(home, support string) (*report, error) {
	reports := filepath.Join(home, "Reports")
	if err := os.Mkdir(reports, 0700); err != nil && !os.IsExist(err) {
		return nil, errors.New("the Tandem folder needs to be writable")
	}
	st, e := os.Lstat(reports)
	if e != nil || !st.IsDir() {
		return nil, errors.New("unexpected Reports folder")
	}
	started := time.Now()
	path, err := os.MkdirTemp(reports, "Campaign-"+started.Format("20060102-150405")+"-")
	if err != nil {
		return nil, errors.New("cannot start a flight report")
	}
	interrupted, err := collect(support, filepath.Join(path, "previous-interrupted.ndjson"))
	if err != nil {
		return nil, err
	}
	f, err := os.OpenFile(filepath.Join(path, "launcher.ndjson"), os.O_WRONLY|os.O_CREATE|os.O_EXCL, 0600)
	if err != nil {
		return nil, errors.New("cannot write the flight report")
	}
	r := &report{support, path, started, f}
	r.log("verified", 0)
	if interrupted {
		// A leftover trace proves only that the previous session did not
		// finish collecting its reports. It does not diagnose a damaged save.
		r.log("previous.unfinished", 1)
	}
	return r, nil
}

// Measure launcher-to-module delay without extending the launch. The
// caller joins this short-lived goroutine before closing the report.
func (r report) watchBoot() func() {
	quit, done := make(chan struct{}), make(chan struct{})
	go func() {
		defer close(done)
		check := time.NewTicker(250 * time.Millisecond)
		defer check.Stop()
		limit := time.NewTimer(3 * time.Minute)
		defer limit.Stop()
		for {
			select {
			case <-quit:
				return
			case <-limit.C:
				r.log("module.pending", 1)
				return
			case <-check.C:
				st, e := os.Lstat(filepath.Join(r.support, trace))
				if e == nil && st.Mode().IsRegular() && st.Size() > 0 {
					r.log("module.first-log", 0)
					return
				}
			}
		}
	}()
	return func() { close(quit); <-done }
}

func (r report) finish() error {
	defer r.file.Close()
	dest := filepath.Join(r.dir, "flight.ndjson")
	ok, err := collect(r.support, dest)
	if err != nil {
		return err
	}
	if !ok {
		r.log("module.missing", 1)
		return errors.New("AC6 closed before the campaign module started. Check Steam and the latest folder in Reports")
	}
	f, err := os.Open(dest)
	if err != nil {
		return errors.New("cannot review the campaign startup record")
	}
	defer f.Close()
	s := bufio.NewScanner(f)
	var live, field, draw bool
	for s.Scan() {
		var event struct {
			Event   string
			A, B, C int64
		}
		if json.Unmarshal(s.Bytes(), &event) != nil {
			continue
		}
		if event.Event == "runtime.bind" && event.A == 63 {
			live = true
		}
		if event.Event == "field.ready" && event.A == 1 {
			field = true
		}
		// F2 is optional. An accepted menu binding counts, not merely
		// installing the UI hooks or seeing the stock toast controller.
		if (event.Event == "runtime.ui" && event.A > 0) ||
			(event.Event == "ui.lists" && (event.A > 0 || event.B > 0 || event.C > 0)) {
			draw = true
		}
		if live && draw && field {
			r.log("module.active", 0)
			return nil
		}
	}
	if !live || !field {
		r.log("module.incomplete", 1)
		return errors.New("not all campaign interfaces loaded. Keep the latest folder in Reports for diagnosis")
	}
	r.log("module.unseen", 1)
	return errors.New("neither a co-op command nor the F2 panel was detected. Keep the latest folder in Reports for diagnosis")
}
