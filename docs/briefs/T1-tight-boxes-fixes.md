/caveman

# T1-tight-boxes — review fixes (round 1)

Sonnet review of `5780807..3761dc4` (branch `worktree-agent-a03a54f50cf7b5696`). Same ownership and
rules as `docs/briefs/T1-tight-boxes.md`. Security rule first: a box must never leave a matched
glyph's ink uncovered; covering one extra neighbour glyph is acceptable.

Fix in this order, one commit per group, each with a regression test in `test_tight_boxes`
(or `test_analysis`) that fails before the fix:

1. **Inward snap can skip the span's first/last glyph** (`src/detect/Refine.cpp` ~252-257,
   266-270). When an edge lands in a gap, do not jump inward to the nearest ink unless the
   estimate is trusted. Rule: if a cluster lies OUTSIDE the edge within ~0.5 × avg char width,
   include it (move outward). Inward snapping to the nearest ink is allowed only when the edge
   comes from complete `charCenters` with a trusted shift, and never past more than the gap
   itself. Test: estimates shifted 1-3 px and 0.5 char inward (ratio estimate, no charCenters)
   must still cover the first and last glyph.
2. **Sliver rule drops a glyph that is mostly inside the span** (~241, 247-250, 261-264). Allow the
   sliver snap-back only with complete `charCenters` and a trusted shift; otherwise extend outward
   to cover the glyph. Test with wide glyphs (`m`, `w`) at the span edges.
3. **`recognizerShift` can be spurious** (~114-145). Require at least 6 boundaries and a score
   clearly better than shift 0 (best > score(0) + 1); else shift = 0 and mark untrusted. The shift
   must never move an edge inward: left edge = min(est, est + shift), right = max(...).
4. **Vertical band cuts i/j dots, accents, umlauts** (~175-182). Use the extreme ink rows inside
   the line rect, and use band splitting only to exclude another line's ink (tolerance scaled with
   the line height, e.g. max(2, height / 4) blank rows). Test: large font (≥ 32 px) with `ïjé`,
   and accents above capitals, with a close line above.
5. **AI region shrink loses non-text content** (~296-316). The OCR-word union may only tighten
   text; the result must be the union of the words' refined boxes AND the ink bbox of everything
   in the region outside those words (face, logo, signature, barcode, word < 50 % inside). Test:
   region with a word and a filled blob.
6. **`finalizeBoxes` truncates fractional edges** (~376-377, 426-429). Use floor for x0/y0 and
   ceil for x1/y1 before clamping, everywhere a double edge becomes an int in Refine.cpp. Test with
   fractional input boxes.
7. **Smaller items:** clear `Session::image` in `dropSession` (`AnalysisController.cpp`); skip the
   RGB32 conversion when the image already is RGB32/ARGB32; `BackgroundHistogram` with int32
   counters, reused instead of one 128 KB allocation per box; `finalizeBoxes` ring loop walks only
   the four ring strips; comment that `InkRefiner` is single-thread and keyed by pointers into
   `Detection::lines` (must not be reallocated after construction).

Acceptance: `tools/build.ps1 -Test .` 16/16 pass, 0 warnings; `py -3.13
python/compare_detection.py` PARITY OK; the mean box heights for the 3 samples (tight) in the
report. Report at most 15 lines: commits, tests, numbers, open issues.

# Round 2 (second Sonnet review of 3761dc4..f4df23e, merged as 42342e6)

Bugs 5 and 6 are confirmed fixed. Trusted inward snapping still has holes (narrow end glyph
skipped when a wider neighbour is nearer; 60 % shift-0 trust passes wrong offsets on sparse text;
`wholeLine()` sliver with no centers). Decision (orchestrator): drop the trust machinery for
horizontal edges and use one rule that is safe by construction:

1. Horizontal edge rule, for every estimate (trusted or not, with or without charCenters):
   - edge inside an ink cluster: extend outward to that cluster's outer edge;
   - edge in a gap: if a cluster lies outside within halfChar, extend outward to cover it; else
     trim inward only through blank columns to the first ink.
   - No sliver snap-back anywhere: an edge never crosses ink inward. `recognizerShift` may only
     widen (min/max), or be removed if it no longer helps.
2. Vertical: `owned()` ignores other lines whose y-range overlaps this line's box or whose center
   is within 0.5 × this line's height, so dots/accents are not given to an overlapping line.
3. Tests: narrow end glyphs (`i`, `l`, `.`, `,`, `'`) next to wide neighbours with estimates
   offset ±1..5 px and charCenters offset 4-5 px; `wholeLine()` with a detector box that cuts a
   sliver of the first/last glyph; assert in the test that the font really is the requested
   family (`QFontInfo`), fail with a clear message if not.
