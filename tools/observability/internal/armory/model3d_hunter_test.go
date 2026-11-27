package armory

import (
	"reflect"
	"testing"
)

func TestHunterRangedOnly(t *testing.T) {
	gear := func() [][2]uint32 { return [][2]uint32{{5, 100}, {21, 200}, {22, 300}, {26, 400}} }
	cases := []struct {
		name  string
		class uint8
		items [][2]uint32
		want  [][2]uint32
	}{
		{"hunter with a ranged weapon shows only it", 3, gear(), [][2]uint32{{5, 100}, {26, 400}}},
		{"hunter without a ranged weapon keeps melee", 3, [][2]uint32{{21, 200}, {22, 300}}, [][2]uint32{{21, 200}, {22, 300}}},
		{"other classes keep every weapon", 1, gear(), gear()},
	}
	for _, c := range cases {
		if got := hunterRangedOnly(c.class, c.items); !reflect.DeepEqual(got, c.want) {
			t.Errorf("%s: got %v, want %v", c.name, got, c.want)
		}
	}
}
