package campaign

import (
	"bytes"
	"encoding/binary"
	"encoding/hex"
	"os/exec"
	"path/filepath"
	"runtime"
	"testing"
)

// A size check alone can't detect swapped fields or different enum values.
// This fixture reads Go's replies in C and sends requests in the other direction.
func TestModuleContract(t *testing.T) {
	cc, err := exec.LookPath("cc")
	if err != nil {
		t.Skip("a native C compiler is needed for the cross-language fixture")
	}
	root := filepath.Join("..", "..", "..")
	fixture := filepath.Join(t.TempDir(), "contract")
	if runtime.GOOS == "windows" {
		fixture += ".exe"
	}
	compile := exec.Command(cc, "-std=c17", "-I", filepath.Join(root, "src"),
		filepath.Join(root, "tests", "library", "launcher_contract.c"), "-o", fixture)
	if log, err := compile.CombinedOutput(); err != nil {
		t.Fatalf("compile module fixture: %v\n%s", err, log)
	}

	session, run, receipt := pointID{1, 2, 3}, pointID{4, 5, 6}, pointID{7, 8, 9}
	book := progress{Cleared: 5, Locked: 8, Available: 2, Chapter: 4, Cycle: 2}
	card := libraryCard{ID: run, Mate: [32]byte{8}, Slot: 42, Flags: lcInitialized | lcStarted, Cycle: 2, Clears: 2}
	copy(card.Name[:], "RAVENS")
	copy(card.Wing[:], "Pilot B")
	listing := libraryResponse{Magic: libraryMagic, Session: session, Serial: 17, Total: 1, Count: 1, Last: run, Selected: card}
	listing.Cards[0] = card
	backup := pointResponse{Magic: pointsMagic, Code: pointsSafe, Session: session, Serial: 31, Room: 13}
	backup.Wire = pointWire{Magic: pointsMagic, Room: 13, Serial: 31, Book: book,
		Flags: peerRest | peerGarage | peerCapture | peerList | peerSteady}
	backup.Wire.History[0] = receipt
	backup.UI = pointDisplay{Count: 1, Flags: currentKnown | protectedNow}
	backup.UI.Rows[0] = pointRow{ID: receipt, Count: 2, Cycle: 2}
	var replies, requests bytes.Buffer
	for _, reply := range []any{listing, backup} {
		if err := binary.Write(&replies, binary.LittleEndian, reply); err != nil {
			t.Fatal(err)
		}
	}
	peer := exec.Command(fixture)
	peer.Stdin, peer.Stdout = &replies, &requests
	if err := peer.Run(); err != nil {
		t.Fatalf("module rejected launcher replies: %v", err)
	}
	var stamp [64]byte
	var update, rename, remove libraryRequest
	var vote pointRequest
	for _, dest := range []any{&stamp, &update, &vote, &rename, &remove} {
		if err := binary.Read(&requests, binary.LittleEndian, dest); err != nil {
			t.Fatal(err)
		}
	}
	if requests.Len() != 0 || hex.EncodeToString(stamp[:]) != GameplayID+RegistryID {
		t.Fatal("module and launcher disagree on content or message sizes")
	}
	if !rename.valid(session) || rename.Op != lcRename || rename.ID != run || zeroString(rename.Name[:]) != "NIGHT SKY" ||
		!remove.valid(session) || remove.Op != lcDelete || remove.ID != run {
		t.Fatal("campaign management requests changed in transit")
	}
	if !update.valid(session) || update.Op != lcAdvance || update.Serial != 18 || update.ID != run || update.Mission != 4010 || update.Book != book {
		t.Fatal("campaign progress changed in transit")
	}
	if !vote.valid(session) || vote.Command != 19 || vote.Serial != 32 || vote.Action != pointVote || vote.Target != receipt ||
		vote.Campaign != run || vote.Credited != 4 || vote.Peer != backup.Wire || vote.Book != book {
		t.Fatal("recovery request changed in transit")
	}
}
