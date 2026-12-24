package campaign

// Compatibility, not a mod loader. A save is paired with the effective
// gameplay data and the stable journal vocabulary. The registry fingerprint
// is a peer requirement only: shipping better sync evidence must not retire
// a campaign. Unlabelled v1 data ALWAYS means the original retail adapter.
import (
	"encoding/hex"
	"encoding/json"
	"errors"
	"os"
	"path/filepath"
	"strings"
	"tandem/launcher/internal/mods"
)

const contentSchema = 2

var errContent = errors.New("this campaign requires different game content; use its matching Tandem build")

func storedContent(version int, profile string) string {
	switch version {
	case 1:
		if profile == "" {
			return LegacyGameplayID
		}
	case contentSchema:
		if validDigest(profile) && profile != strings.Repeat("0", 64) {
			return profile
		}
	}
	return ""
}

func (c campaignRecord) content() string {
	return storedContent(int(c.Version), c.Profile)
}

// A readable record with an explicit, conflicting binding is not
// equivalent to missing or unreadable metadata. In particular it cannot
// be repaired by silently picking an older v1 copy.
func (c campaignRecord) contradicts(other campaignRecord) bool {
	if c.Version == 0 && c.Profile == "" {
		return false
	}
	return c.content() == "" || c.content() != other.content()
}

func (c campaignRecord) compatible() bool {
	return c.gameplay() < mods.Count
}

func (v vault) compatible() bool {
	if v.run == nil {
		// Pre-library Duo and its recovery folder have no profile field.
		return GameplayID == LegacyGameplayID
	}
	return v.run.compatible()
}

func (c campaignRecord) recoveryOwner() string {
	id := hex.EncodeToString(c.ID[:])
	if c.content() == LegacyGameplayID {
		// This byte sequence is part of the old on-disk recovery ABI.
		return stamp([]byte("tandem-run-v1:" + c.Owner + ":" + id))
	}
	return stamp([]byte("tandem-run-v2:" + c.content() + ":" + c.Owner + ":" + id))
}

// Recheck both small descriptors immediately before publication. A
// checked record from a different profile must never be overwritten by
// an earlier cached vote. The existing cold repair handles real damage.
func (s recoveryStore) checkBindings() error {
	for _, name := range []string{recoverHistory, recoverSpare} {
		p := filepath.Join(s.home, name)
		b, e := checkedData(p)
		if os.IsNotExist(e) && !exists(p) {
			continue
		}
		if e != nil {
			// A damaged spare may be replaced by the verified primary.
			if name == recoverSpare {
				continue
			}
			return errRecovery
		}
		var log recoveryLog
		if json.Unmarshal(b, &log) != nil || !s.accepts(log) {
			return errContent
		}
	}
	return nil
}

func (s recoveryStore) accepts(db recoveryLog) bool {
	return s.compatible() && storedContent(db.Schema, db.Profile) == s.content() &&
		db.Owner == s.owner && db.Partner == s.partner
}
