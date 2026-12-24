package campaign

// The two binaries exchange table ordinals, not names. GameplayID names
// the save-compatible content; RegistryID also binds the order of its rows.
const (
	GameplayID       = "0495eea0e14e12d54db8b42975eef8f4f651872d33254256f5ada80e910218ad"
	RegistryID       = "ff5b2d17c667cb5b07c9e8566b5fcf75adde8ab81a3a8062c3a1121d054b1bd3"
	LegacyGameplayID = "0495eea0e14e12d54db8b42975eef8f4f651872d33254256f5ada80e910218ad"
	progressBits     = 59
	progressMask     = 0x07ffffffffffffff
	v1Bits           = 59
)

// Contiguous authored follow paths in the persistent campaign vocabulary.
var progressPassages = map[uint64]uint32{
	0x0000002200000000: 4200,
}
