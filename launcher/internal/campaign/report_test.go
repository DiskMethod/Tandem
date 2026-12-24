package campaign

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"
)

func makeFile(t *testing.T, name, contents string) {
	t.Helper()
	if err := os.MkdirAll(filepath.Dir(name), 0700); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(name, []byte(contents), 0600); err != nil {
		t.Fatal(err)
	}
}

func TestReport(t *testing.T) {
	const linked = `{"event":"field.ready","a":1}
{"event":"runtime.bind","a":63}
{"event":"runtime.ui","a":0}
`

	for _, tc := range []struct {
		data string
		ok   bool
	}{
		{"", false}, {"{\"event\":\"runtime.bind\",\"a\":63}\n", false},
		{"{\"event\":\"runtime.bind\",\"a\":31}\n{\"event\":\"runtime.ui\",\"a\":505}\n", false},
		{"{\"event\":\"runtime.bind\",\"a\":63}\n{\"event\":\"runtime.ui\",\"a\":505}\n", false},
		{"{\"event\":\"field.ready\",\"a\":1}\n{\"event\":\"runtime.bind\",\"a\":63}\n{\"event\":\"runtime.ui\",\"a\":505}\n", true},
		{linked + `{"event":"ui.lists","a":1,"b":0,"c":0}`, true},
		{linked + `{"event":"ui.lists","a":0,"b":1,"c":0}`, true},
		{linked + `{"event":"ui.lists","a":0,"b":0,"c":1}`, true},
		{linked + `{"event":"ui.lists","a":0,"b":0,"c":0}`, false},
		{linked + `{"event":"ui.native","a":3}`, false},
		{linked + `{"event":"ui.notice","a":2}`, false},
		{`{"event":"ui.lists","a":1}`, false},
	} {
		d := t.TempDir()
		p := Paths{Home: d, Support: filepath.Join(d, "Tandem Files")}
		name := filepath.Join(p.Support, trace)
		makeFile(t, name, "previous")
		lock, err := lockLaunch(p.Support)
		if err != nil {
			t.Fatal(err)
		}
		if a, e := lockLaunch(p.Support); e == nil {
			a.Close()
			t.Fatal("duplicate launch")
		}
		r, err := openReport(p.Home, p.Support)
		if err != nil {
			t.Fatal(err)
		}
		if buf, e := os.ReadFile(filepath.Join(r.dir, "previous-interrupted.ndjson")); e != nil || string(buf) != "previous" {
			t.Fatal("previous report lost")
		}
		data, e := os.ReadFile(filepath.Join(r.dir, "launcher.ndjson"))
		if e != nil || !strings.Contains(string(data), "previous.unfinished") || strings.Contains(string(data), "backup.after") {
			t.Fatal("previous session was not marked as interrupted")
		}
		if tc.data != "" {
			makeFile(t, name, tc.data)
		}
		if err := r.finish(); (err == nil) != tc.ok {
			t.Fatalf("finish(%q): %v", tc.data, err)
		}
		if _, err = os.Stat(name); !os.IsNotExist(err) {
			t.Fatalf("stale trace: %v", err)
		}
		if tc.data != "" {
			if buf, e := os.ReadFile(filepath.Join(r.dir, "flight.ndjson")); e != nil || string(buf) != tc.data {
				t.Fatal("current report lost")
			}
		}
		lock.Close()
	}
}

func TestBootWatch(t *testing.T) {
	d := t.TempDir()
	p := Paths{Home: d, Support: filepath.Join(d, "Tandem Files")}
	r, err := openReport(p.Home, p.Support)
	if err != nil {
		t.Fatal(err)
	}
	stop := r.watchBoot()
	makeFile(t, filepath.Join(p.Support, trace), "{\"event\":\"field.ready\",\"a\":1}\n{\"event\":\"runtime.bind\",\"a\":63}\n{\"event\":\"runtime.ui\",\"a\":1}\n")
	until := time.Now().Add(5 * time.Second)
	seen := false
	for time.Now().Before(until) {
		data, _ := os.ReadFile(filepath.Join(r.dir, "launcher.ndjson"))
		if strings.Contains(string(data), "module.first-log") {
			seen = true
			break
		}
		time.Sleep(15 * time.Millisecond)
	}
	stop()
	if err = r.finish(); err != nil || !seen {
		t.Fatalf("first trace not observed: %v", err)
	}
}
