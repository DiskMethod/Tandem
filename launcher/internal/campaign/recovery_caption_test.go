package campaign

import (
	"strings"
	"testing"
)

// Historical facts only. The partner's rows need not be in local order.
func TestPointCaptions(t *testing.T) {
	var q pointResponse
	var other pointWire
	var db recoveryLog
	for j, cleared := range []uint64{15, 7, 1, 1} {
		id := pointID{byte(4 - j), 1, 2, 3}
		run := uint32(2)
		if j == 3 {
			run = 1
		}
		db.Points = append(db.Points, recoveryPoint{
			ID: id, Created: int64(1700000000 - 60*j), Book: progress{Cleared: cleared, Cycle: run},
		})
		other.History[3-j] = id
	}
	q.present(db, other)
	if q.UI.Count != 4 || q.UI.Rows[0].Last != 4 || q.UI.Rows[0].Count != 4 ||
		q.UI.Rows[1].Last != 0 || q.UI.Rows[2].Last != 0 || q.UI.Rows[3].Last != 0 ||
		q.UI.Rows[0].When[15] != 0 || q.UI.Rows[0].When[14] == 0 {
		t.Fatal("point metadata did not reflect local history")
	}
	c := coldChoice{point: db.Points[0]}
	if label := c.label(); !strings.HasPrefix(label, "Co-op campaign") || !strings.HasSuffix(label, "Point: 04010203") {
		t.Fatal("unnamed campaign lost its recovery point", label)
	}
	c.store.run = &campaignRecord{Name: "RAVENS", Wing: "Truslow"}
	label := c.label()
	if !strings.HasPrefix(label, "RAVENS (Truslow)") || !strings.Contains(label, "2023") ||
		!strings.HasSuffix(label, "Point: 04010203") || strings.Contains(label, "/") ||
		strings.Contains(label, "Run ") || strings.Contains(label, "cleared") {
		t.Fatal("unexpected recovery picker text", label)
	}
	c.store.run.Wing = "Wingmate-東京-1234"
	if !strings.Contains(c.label(), "Wingmate-東京…") || !strings.Contains(c.store.campaignLabel(false), c.store.run.Wing) {
		t.Fatal("long names should only be shortened in the picker", c.label())
	}
}
