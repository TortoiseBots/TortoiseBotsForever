package armory

// SpecsFor names the talent specs of the given characters: guid -> non-empty
// spec. A bot without talent ranks or a failed query gives no entry, so the
// caller can leave the spec out of its row. Read-only.
func (s *Service) SpecsFor(guids []uint32) map[uint32]string {
	out := map[uint32]string{}
	if s == nil || s.db == nil || len(guids) == 0 {
		return out
	}
	chars, err := s.charactersByGUID(guids)
	if err != nil {
		return out
	}
	bots := make([]BotSummary, 0, len(chars))
	for guid, c := range chars {
		bots = append(bots, BotSummary{GUID: guid, Class: c.class})
	}
	s.resolveForeverSpecs(bots)
	for _, b := range bots {
		if b.Spec != "" {
			out[b.GUID] = b.Spec
		}
	}
	return out
}
