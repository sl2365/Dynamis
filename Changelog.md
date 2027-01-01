# Dynamis — Changelog

## v1.31.6 — 2027-01-01

- Add OTT-style MBC setup and independent upward/downward strengths, preserving the existing compressor topology and defaults.
- Link limiter threshold and ceiling during knob drags, preserving their dB difference.
- Extend both COMP and EXP sidechain filter ranges and add independent 6/12/24/48/72 dB/octave slopes. Legacy defaults retained.
- Randomise only the selected effect, leaving global and inactive FX parameters intact.
- Allow ENV targets to include sequencer/Gate controls and allow direct drops onto SEQ bank selectors. Evaluate cross-modulator timing through the previous-block snapshot.
- Append two MBC targets (schema 4) without changing existing indices.

## v1.31.5 — 2026-12-31

- Port Template v0.1.91 sequencer, true-zero Gate timing, ENV follower, Direction Mode and unclipped LED halo implementation. Preserve Dynamis controls and tuned existing rotary travel, with the shared smooth GUI mapping for new ENV/skewed rotaries.
- Add draggable and animated global Power, COMP, MBC, EXP, LMTR and MBC band Power targets. Inverted stored Bypass meanings remain unchanged; the sequencer evaluates power magnitude before target depth.
- ENV uses the existing optional sidechain, 16 independent destinations, detector graph, bipolar depth, SENS/ATT/REL/HP/LP controls, power and INT/EXT. Add theme roles and instance-only lower-panel recall.
- Five Direction Modes: Normal, Played, Step, Env Played, Env Step. Legacy Played choice is migrated while retaining its original automation index. MIDI chords advance once; ENV uses shared threshold/hysteresis and previous-block edge summary.
- SQ ATT/REL at zero or Step modes bypass generic target ramps; GT ATT/REL independently support 0–100 ms in 0.1 ms increments, default 2 ms. Intrinsic dynamics/limiter transitions remain intact.
- Schema 3 retains verified schema 1 (74) and 2 (77) target choices; appends 16 new choices without moving existing assignments. Tolerant preset defaults and centre detents retained.
- Standalone regression and Template 0.1.91 integration tests pass; Windows VST3 build and host/GUI verification remain required.

## v1.31.4 — 2026-12-30

- Use Template v0.1.86's exact circular Start/End Link icon, with the separate centre stroke visible when linked, matching circular hit area, themed states and MIDI Learn outline. Preserve the existing 18 × 18 position, tooltip and linkage functionality.
- Audit LED and radio halo geometry: the 3 px glow expansion fits the existing design-space component bounds, including the compact Gate radio rows. No unrelated LED changes or DSP changes.

## v1.31.3 — 2026-12-30

- Integrate exact Template v0.1.85 selector response, target type/count cache and target assignment depth behaviour. Discrete targets use the shaped step magnitude before target depth in all polarities; continuous rotary modulation and Dynamis' current rotary-only catalogue remain unchanged.
- Verify the existing preset completion and centre-detent headers are byte-identical to v0.1.85; retain continuous endpoint travel and existing factory defaults.
- Add COMP mode choice (Both / Down / Up, alphabetically sorted with stable MBC-style choice IDs). Down remains default and preserves the established DSP; Up and Both share MBC's soft-knee lift, 24 dB cap and silence-floor protection through the existing full-band detector, with 10 ms direction ramps. Auto makeup is inactive in Up while manual gain remains available. Update transfer curve and signed boost/reduction peak-hold meters. Mode supports automation and MIDI Learn.
- Existing schema 2 and sequencer target indices unchanged. New parameter appended; older presets load Down automatically and explicit save includes it. Standalone regression tests cover COMP modes and shared selector math; full Windows VST3 compilation and in-host checks remain required.

## v1.31.2 — 2026-12-28

- Shift LMTR MATCH and RESET nine design pixels left so RESET aligns precisely with the waveform right edge. Shift GR and integrated LUFS four pixels left, retaining the TP/CLIP positions, original text font, button size and gap. No functional changes.

## v1.31.1 — 2026-12-28

- Enlarge the LMTR waveform from 150 × 91 to 171 × 115 design pixels, using the former button row and spare left/bottom space without moving the meters or other panels.
- Replace the MATCH and RESET captions with equal-sign and circular-arrow icons on 22 × 22 square buttons beside the two-row mastering statistics. Retain the full control names, tooltips, active state and existing audition/reset behaviour. Keep the original statistics font and allocate the wider column to TP and the clip counter.
- No DSP, parameter, preset schema, knob travel or other FX layout changes.

## v1.31.0 — 2026-12-28

- Fix the Windows mastering-statistics build failure (C2589): use JUCE's macro-safe minimum helper instead of `std::min` after Windows.h.
- Port Template v0.1.83 tolerant preset completion verbatim. Missing or blank parameter values restore immutable factory defaults; accept missing and older schema identifiers for valid Dynamis state. Unverified historical target catalogues default to unassigned choices; verified schema 1/2 indices remain intact. Save/Save As completes presets without rewriting them on load.
- Port the Template shared bipolar centre-detent implementation, including COMP/MBC gain, LMTR shape controls, sequencer bipolar controls, OUT and all displayed bipolar MIX controls. Preserve fine movement, resets, automation, legal increments and continuous endpoint travel. No detents on unipolar knobs, and no new endpoint snapping.
- Preserve the existing mastering controls, DSP, parameter IDs, layout, tooltips and schema 2. Windows VST3 build and host interaction verification remain required.

## v1.30.11 — 2026-12-28

- Add neutral-default LMTR KNEE (0–24 dB), REL SHAPE and TR SHAPE (−100–100%); smooth changes, preserve the sample guard and retain the existing release, hold, stereo link, OS and TP paths. TR SHAPE requires LOOK. Layout uses two four-column knob rows and vertical quality radios, with no window or knob size increase.
- Add temporary, attenuation-only RMS MATCH audition of latency-aligned limiter input/output, mutually exclusive with Delta and LISTEN. Cancel on bypass, power off, leaving LMTR, preset/host restore, editor closure and offline render.
- Add pre-audition maximum estimated 4× true peak, maximum GR, clipping interval count and approximate K-weighted gated integrated LUFS, with RESET; collect only in the visible enabled LMTR view. Use a 400 ms window, 100 ms hops and bounded energy histogram; not certified.
- Append three sequencer targets without moving existing IDs; schema 2 accepts schema 1 with its original target range. New parameters support automation, MIDI Learn and sequencer modulation. Preserve the redesigned README. Standalone tests at 44.1–192 kHz; Windows build and host listening/visual checks remain required.

## v1.30.10 — 2026-12-26

- Make the Delta button 26 × 26 design pixels to match the Theme button, retaining its centre and glyph size.

## v1.30.9 — 2026-12-26

- Move the logo, fallback text and matching zoom hit area eight design pixels left; preserve logo dimensions and all button positions.

## v1.30.8 — 2026-12-24

- Correct the MBC band gain tooltip to “MAKEUP GAIN | Gain applied to this band after compression.” Rename the COMP MAKEUP header to GAIN and match its tooltip title to MAKEUP GAIN, preserving the original description. Keep automatic makeup behaviour, parameters, layout grid and other tooltips unchanged.

## v1.30.7 — 2026-12-24

- Centre the EXP KNEE radio column on the sixth COMP-grid position. In each MBC band, rename MAKEUP to GAIN with full help “MAKE UP GAIN | Gain applied to this band after compression.” Align ATT below THR, REL below RATIO and GAIN below MIX; retain the full release readout width using space beneath KNEE. No DSP, parameter ID, MIDI Learn or other tooltip changes.

## v1.30.6 — 2026-12-24

- Align all ten EXP knobs with the COMP grid, including the original knob size and row/column pitches. Match PEAK/RMS and EXT SC positions to COMP, and put GATE directly to their right. Replace the KNEE dropdown with a vertical Off / 3 / 6 / 12 dB radio column on the right, dimmed when EXP is off or GATE is active. Preserve choice indices, full tooltips, automation, MIDI Learn, preset compatibility and DSP.

## v1.30.5 — 2026-12-24

- Arrange LMTR THRESH and CEILING in the upper grid row, with REL, LINK and HOLD in the lower row. Shift the complete limiter controls 20 design pixels right, retaining the established knob size and grid spacing, vertical radio geometry and the REL Automatic Release button alignment. Reduce True Peak button width from 65 to 34 px. No changes to DSP, parameters, MIDI Learn or tooltips.

## v1.30.4 — 2026-12-24

- Arrange LMTR Lookahead and Oversampling as two independent vertical radio columns, using the shared compact radio row heights and heading alignment. Position the five full-size limiter knobs on two rows of the original Compressor grid and keep True Peak beneath Oversampling. No change to parameter bindings, MIDI Learn, tooltips, selector states or DSP.
- Record the permanent vertical-only radio layout standard in AGENTS.md.

## v1.30.3 — 2026-12-24

- Remove the redundant INTERNAL/EXTERNAL SIDECHAIN status labels from COMP and EXP. Retain EXT SC, LISTEN and the existing internal fallback behaviour; explicitly describe the fallback in Expander button help.
- Replace Limiter LOOK and OS dropdowns with separate, aligned exclusive radio rows below the existing five full-sized knobs. Keep every original choice index, attachment parameter ID, preset and host/MIDI mapping; True Peak remains an independent switch beside OS. Display the selected radio in grey when LMTR is inactive without changing the saved setting or locking the control.
- Render all seven automatic-function A buttons with grey fill, borders and glyphs when visually disabled, including Auto Makeup, the six Automatic Release controls and inactive or unsoloed MBC bands. Preserve selected/unselected states, normal active colours, tooltips and existing MIDI Learn mappings. Draw circular MIDI Learn outlines centred on the actual A buttons.
- No change to DSP, latency handling, preset schema or audio routing. Windows VST3 build and visual/MIDI interaction checks remain required.

## v1.30.2 — 2026-12-24

- Remove the ORDER menu; the top-bar EXP, COMP and MBC selectors now reflect the saved signal order. Drag one caption onto another slot to swap both positions, retaining power LED state, selection and parameter bindings. Fixed rightmost LMTR is never draggable. Chevron gaps mark left-to-right signal flow; a drag preview and valid-slot outline give feedback. Releasing outside the three movable slots cancels the gesture. The existing six-order parameter and fade transitions are unchanged.
- Move Delta Monitoring to the left of the FX selector strip and enlarge its centred glyph to 17 px. Keep the complete tooltip, diagnostic sound path and monitor cancellation behaviour unchanged. Reclaim bottom-row space for contextual help.
- Exhaustive standalone slot-swap tests cover all six permutations, reversal, same-slot and invalid/fixed-limiter drops. Windows compilation and visual/gesture checks in the host remain required.

## v1.30.1 — 2026-12-24

- Add global Δ (Delta Monitoring), a temporary latency-aligned dry-minus-final-processed audition, with 20 ms fades, half-amplitude output and bounded samples. Mutually exclusive with LISTEN; cancels on bypass, preset/state load, browser, hidden/closed editor and offline processing. Not stored. Normal ceiling protection does not apply to this post-limiter diagnostic monitor.
- Add ORDER menu with all six serial arrangements of EXP, COMP and MBC; final limiter remains after global MIX, OUT and output Gate. A 10 ms fade to chain input and 10 ms fade back protects live order transitions, including interrupted requests, without duplicate processing or extra latency. New non-automatable preset/host choice defaults to historical order; prior parameter IDs and sequencer indices unchanged.
- Disable inactive FX transfer/crossover plots and reduction display updates; capture limiter waveform only when enabled, visible and not bypassed. Shared IN/OUT meters stay live. Reset sleeping FX once rather than repeatedly and skip sleeping compressor configuration. Preserve limiter delay and existing enable fades/warm histories.
- Existing compressor and limiter quality suites and new standalone routing/Delta suite pass at 44.1–192 kHz. Windows build, host integration, actual CPU measurement and visual verification remain required.

## v1.30.0 — 2026-12-24

- Replace AUTO MK with a circular A button positioned immediately beside MAKEUP; use the same measured-caption spacing, central alignment, 12 px diameter and 19 px hit area as the six Automatic Release controls. All seven have gold active borders and letters, muted yellow fills and no glow; inactive appearance and full tooltips are unchanged. Close the vacated COMP button space without moving the knob grid.
- Final DSP optimisation: MBC shares identical static downward/upward targets between linked and independent gain envelopes, avoiding redundant level-to-dB and curve calculations; Expander shares closed-state attenuation targets after updating each separate latch. Preserve individual release histories, hold timers, detection, interpolation and metering, with no extra latency, allocations or parameter changes.
- Compressor and limiter quality suites pass at 44.1–192 kHz. Sample-exact comparison with v0.1.29 over 1,474,560 stereo frames confirms equivalent MBC/Expander gains, meters and Expander filtered keys across live parameter and mode changes. Windows VST3 build and host/visual verification remain required.

## v0.1.29 — 2026-12-24

- Standardised all six Automatic Release switches (COMP, three MBC bands, LMTR and EXP) as the same 12 px amber A LED with the full 19 px glow bounds and glyph-centred letter. Placement uses the measured REL caption width, immediately to its right and on its centre line. Removed the separate COMP/LMTR/EXP Automatic Release buttons, centred remaining limiter quality switches and closed the empty compressor button space. REL remains adjustable; knob geometry, readouts, automation IDs, preset and MIDI Learn mappings are unchanged.
- Removed redundant EXPANDER prefixes from EXP rotary and control help titles while retaining complete descriptive names and tooltips; unchanged host parameter names.
- Added Expander KNEE dropdown (Off / 3 / 6 / 12 dB) in the freed upper button row. Monotone cubic below-threshold transition joins the hard curve with matching slopes at both ends, preserves unity above threshold and original deep attenuation and range. Gate mode ignores KNEE; hold, hysteresis, Peak/RMS, LINK, AUTO REL and external detection remain independent. Transfer graph shows the selected knee. Width changes ramp over up to 10 ms; Off is the factory and legacy default. Saved, automatable and MIDI-learnable; no latency or additional sequencer target.
- Standalone DSP tests at 44.1–192 kHz cover soft-knee continuity, monotonicity, endpoints, independent channels, key isolation, live changes, gate, hold and hysteresis. Compared Off and Gate audio, filtered keys and GR sample-for-sample against v0.1.28 with live changes, continued passing compressor and limiter quality tests. Windows compilation, host and visual verification remain required.

## v0.1.28 — 2026-12-24

- Fixed MBC Automatic Release A LED glow clipping by enlarging only its drawing bounds from 19×13 to 19×19 design pixels with the same centre as REL. Added a soft radial fade and centred the visible A glyph outline on the LED centre. Existing button diameter, knob grid, readouts, parameter IDs and full tooltips retained.
- Confirmed that automatic release in all four effects uses REL as the base time, not as an overridden setting. REL remains visible and editable in every automatic mode.
- Added continuous 0–100% Expander Stereo Link on the spare lower-row knob position; 100% is the factory/legacy default. Independent and linked envelopes, hold timers, hysteresis and programme histories run concurrently; partial linking blends gain in dB and ramps over 10 ms. Supports Peak/RMS, Expander/Noise Gate, internal/external keys and AUTO REL. Mono remains fully linked, including external stereo keys. No added latency.
- Added separate Expander left/right GR and peak-hold readings; host automation, MIDI Learn and appended sequencer target 74. Existing target IDs/indices retained.
- Standalone DSP tests cover independent and linked endpoints, partial links, dual-channel reference, warmed mode changes and mono at 44.1–192 kHz. Full-link audio, GR and filtered key compared sample-for-sample against v0.1.27 through live changes in both gate and expander modes. Windows compilation, host/PDC and visual verification remain required.

## v0.1.27 — 2026-12-24

- Added independent Expander PEAK/RMS and AUTO REL switches, aligned with the COMP button row alongside GATE and EXT SC. Both apply to Expander and Noise Gate modes with the existing linked stereo filtered key; full parameter names and tooltips, preset recall, host automation and MIDI Learn. Existing presets default to Peak/manual with unchanged response.
- RMS uses independent 10 ms channel mean-square histories and louder-channel linking. Automatic release follows the duration of active signal, interpolating closing coefficients between approximately 0.35 and 3 times REL; attack, hold, hysteresis and range remain independent. Both options ramp over 10 ms and keep histories warm while enabled in manual/Peak mode. No added latency.
- Replaced each MBC rectangular A switch with a circular amber-active LED containing A to the right of the REL heading, using the existing lettered status LED renderer. Parameter bindings, full tooltips, knob geometry and readouts retained.
- Extended standalone tests for filtered Peak/RMS reference, short and sustained closing, hold, hysteresis, opening, external key, warm transitions and rapid mode changes at 44.1–192 kHz. Compared Peak/manual audio and GR against v0.1.26. Windows compilation, host and visual checks remain required.

## v0.1.26 — 2026-12-24

- Added independent automatic release for LOW, MID and HIGH. Each has an amber-active A toggle beside its REL caption, retaining existing knob centres, readout sizes, meter placement and tooltips. Full Automatic Release names and descriptions, saved parameters, host automation and MIDI Learn; Off is the default for new and legacy presets.
- Adaptive release uses programme demand to interpolate between faster and slower coefficients (approximately 0.35–3 times REL) with 80/250 ms programme history timing. Linked and individual channel histories remain warm in manual mode; upward and downward processing track independent demands. Automatic release switches ramp over 10 ms, without changing attack timing or adding latency.
- Extended standalone DSP tests for short and sustained compression, upward/Both response, stereo, RMS, warm mode changes, independent band settings, automation and powered-off solo override at 44.1–192 kHz. Manual audio and meters matched v0.1.25 exactly during live changes. Existing compressor and limiter-quality tests passed. Windows compilation, host and visual checks remain required.

## v0.1.25 — 2026-12-24

- Retain the selected COMP/MBC/LMTR/EXP view in processor instance state instead of only the disposable editor. Restore it when the editor is recreated, and save it in host project state. Live host-state recall synchronises an open editor; invalid/missing view metadata leaves the current selection unchanged. Sound presets cannot change the selection; new instances open on COMP.
- Added independent band MIX rotaries: -100% dry, 0% balanced, 100% wet (factory and legacy default). Parallel processing blends the crossover band's unprocessed signal with its compression and makeup; 10 ms ramps and warm detector envelopes. Band power and solo behaviour retained, with solo overriding power but honouring the band's MIX. Gain adjustment meters reflect the local blend, excluding makeup.
- Added three appended automation/MIDI Learn parameters and sequencer targets (71–73); existing parameter and target indices retained. Upper MBC row arranged into four evenly spaced rotaries, lower row retains wide timing/makeup readouts. Only the MBC visible threshold caption becomes THR; full tooltip, value precision, knob diameter, font and other FX layouts retained.
- Extended standalone DSP tests for dry/partial/wet endpoints, band isolation, makeup, directions, slopes, link/detector combinations, signed meters, solo/bypass, mix automation and warm transitions at 44.1–192 kHz. Compared fully wet audio and meters sample-for-sample against v0.1.24. Windows compilation, focus/host-state behaviour and visual verification remain required.

## v0.1.24 — 2026-12-24

- Added Limiter OS (Off / 2x / 4x / 8x) and independent TP switch in the existing AUTO/LOOK row, retaining all rotary dimensions and spacing. Both are saved, automatable and MIDI-learnable; full names and descriptions retained. Off defaults preserve older preset response.
- Limiter oversampling uses linear-phase windowed-sinc interpolation, high-rate gain reduction and lookahead, and anti-alias decimation with a linked base-rate sample guard. Adds 32 host-rate samples. Timing remains in milliseconds; inactive high-rate processing sleeps and wakes through a time-aligned guarded fade.
- TP adds post-decimation eight-phase reconstructed-peak protection with a conservative gain-variation bound, 0.2 dB reserve and smooth pre-attack/recovery. Additional delay is 16 samples plus approximately 2 ms (minimum 64 samples). Meters include the additional gain reduction; waveform/bypass/dry paths stay aligned. This is not certified true-peak measurement; independently verify important masters.
- LOOK, OS and TP latency is additive and reported even with the limiter off or bypassed. Live quality changes may cause a discontinuity or host PDC artefacts; change with playback stopped. Preallocated all DSP storage.
- Added dedicated standalone quality tests at 44.1–192 kHz: exact native and lookahead regression, all quality choices, delay and impulse/DC response, aligned dry and bypass paths, wake-up fade, sample ceiling, independent 16-phase reference and interrupted quality switching. Windows build, host PDC, GUI, CPU and listening checks remain required.

## v0.1.23 — 2026-12-24

- Added optional Limiter LOOK selector (Off / 1 / 2 / 5 / 10 ms) beside AUTO, retaining the existing knob sizes and spacing. Full control name and tooltip, saved parameter, automation and MIDI Learn. Off is the factory/legacy default and preserves the zero-latency instant-attack path.
- Added pre-peak gain ramp using a sliding minimum and moving average of the linked/independent limiter gain envelopes. Retains HOLD and AUTO release, with a final sample-peak guard and actual applied GR/peak holds; waveform input and output are aligned. Preallocated delay and amortised constant-time envelope processing.
- Selected lookahead is reported to the host in samples and remains active even when limiter power is off, or internal/host bypass is engaged; only LOOK Off restores zero latency. All output paths share the delay. Delay selection uses warm audio history, but changing delay during playback may cause a discontinuity or host compensation artefacts; prefer stopped playback. No true-peak or oversampling yet.
- Extended standalone tests at 44.1–192 kHz: direct sliding-window reference, pre-attack shape, all delay choices, exact Off response, stereo link, independent channel behaviour, aligned dry/processed taps, warm delay changes, ceiling automation and reset. Windows build, host PDC and GUI verification remain required.

## v0.1.22 — 2026-12-24

- Added independent five-position stereo linking (0, 25, 50, 75 and 100%) for LOW, MID and HIGH, with 100% preserving the original fully linked response and older preset behaviour. Each new parameter supports host automation and MIDI Learn. Linked and independent envelopes run concurrently, with 10 ms changes and gain interpolation in dB for all compression directions and Peak/RMS.
- Added the percentage selector in the existing lower button row of each band; shortened visible direction captions to Both, Down and Up without shortening full names or tooltips. Band knobs, meters, power LEDs and solo override are unchanged.
- Live band meters report the larger absolute left/right gain adjustment; boost and reduction holds capture both channels independently.
- Extended standalone tests for all directions, detector modes, link settings, mono equivalence, link automation, isolated band settings, simultaneous opposite gain directions and bypassed solos at 44.1–192 kHz; compared the fully linked response against v0.1.21. Windows host and visual verification remain required.

## v0.1.21 — 2026-12-21

- Set all 22 factory display/meter role values from the supplied sl23 theme; eight differed from the previous defaults (compressor curve/threshold, expander curve/threshold, limiter output/ceiling, crossover lines and peak-hold highlight). Unrelated colour roles, Right Gradient Top, bottom gradient, THEME position and Hide Bar defaults remain unchanged. Existing saved themes are not overwritten.
- Added independent Low/Mid and Mid/High slope dropdowns in the existing MBC crossover panel. Upper LINK follows the lower slope by default; independent choices are 6, 12 and 24 dB/octave. Full control names and units retained in tooltips/host parameters. Existing mbSlope ID and raw choice indices are preserved as the lower slope; the appended upper parameter defaults to LINK, retaining previous preset and automation behaviour.
- Generalised three-band phase compensation to all nine slope pairs with separate filter histories and 30 ms crossfades. The legacy 6/6 split and linked slope responses remain sample-exact, and steeper choices retain the documented minimum-phase parallel-mixing caveat. No new knob layout, DSP in other effects or added sample latency.
- Extended standalone tests for all nine combinations, independent slope selectivity, interrupted transitions, bypassed solos and return to legacy reconstruction at 44.1–192 kHz. Compared matched-slope DSP with v0.1.20 under live changes and verified all supplied theme role values.

## v0.1.20 — 2026-12-21

- Added dedicated Theme Editor roles for display panels, backgrounds, grids and text; independent Compressor/Expander curves and thresholds, Limiter input/output waveform and ceiling, MBC low/mid/high regions and crossover lines, meter background and peak-hold highlight. Existing LED colour roles retained; display and meter roles are excluded from generic control colour remapping. Older theme files missing these roles use factory defaults.
- Changed only the factory Right Gradient Top / colour-bar colour to #51416F; bottom gradient and all other existing role defaults retained. Existing saved theme values are not overwritten.
- Left-aligned L/R numerical readouts to the first LED column of each IN/GR/OUT stereo meter pair, preserving font, values and geometry.
- Added temporary LISTEN above each COMP/EXP transfer display to audition its actual filtered sidechain signal. 20 ms crossfades, OUT adjustment, nominal -6 dB monitoring attenuation, mono fold-down and a sample cap before final limiting. Normal DSP continues in the background; no new saved parameters or MIDI Learn mapping for this temporary monitor. Cancels on page changes, preset/host state recall, bypass, hidden/closed editor and host-signalled offline rendering.
- Extended standalone tests for identical filtered keys, isolation when off, source changes, monitor level, mono fold-down, rapid toggles and reset at 44.1–192 kHz; checked all 64 theme-role bindings. Windows host and visual tests remain required.

## v0.1.19 — 2026-12-21

- Added Compressor AUTO REL: programme-dependent recovery based on the depth and duration of detector gain-reduction demand, ranging between approximately 0.35× and 3× REL. Attack timing, threshold, ratio and knee are unchanged. Stereo link retains shared history when fully linked and separate histories when independent.
- Automatic release works with Peak/RMS and internal/external sidechain detection. The history remains warm in manual mode and transitions are smoothed; manual release stays exact and is the default for INIT and previous presets.
- Renamed the visible Compressor automatic makeup caption to AUTO MK to distinguish it from AUTO REL; retained its full tooltip, parameter ID and functionality. Both switches fit in the existing Compressor header row without changing rotary dimensions, other views or editor size. New appended parameter supports host automation, MIDI Learn and saved state.
- Extended standalone tests for brief/sustained release behaviour, unaltered attack, stereo/mono linkage, live mode switches and bounded recovery at 44.1–192 kHz; compared manual-mode gain sample-for-sample with v0.1.18 under Peak/RMS and stereo-link automation.

## v0.1.18 — 2026-12-21

- Added an independent RMS switch to each LOW, MID and HIGH band. Off retains the exact existing Peak detector; On uses the main compressor’s 10 ms exponentially averaged mean-square detector response. Both channels maintain separate histories, and the greater detector level drives the stereo-linked gain.
- Applied the detector selection to downward, upward and combined compression. RMS histories remain warm in Peak mode; detector changes ramp over 10 ms without resetting attack/release state. Existing band power, solo override, slopes, signed adjustment metering and other FX DSP remain unchanged.
- Placed RMS alongside SOLO in each band’s bottom row, retaining the 96 px compression-direction dropdown, all knob dimensions, full tooltips and green band power LEDs. Added three appended automation/MIDI Learn parameters, defaulting to Peak in INIT and previous presets.
- Extended standalone DSP tests for comparison against the full-band RMS detector, independent band selection, all compression directions, stereo linkage, ratio-neutral response, warm detector transitions and solo override at 44.1–192 kHz.

## v0.1.17 — 2026-12-21

- Replaced each MBC BYP button with a green 8 px Power LED to the left of its band heading, using the shared SEQ colour and circular hit area. Power On means band compression and makeup enabled. Power Off retains the band frequencies; solo temporarily overrides Off and clearing solo restores it. Retained the original inverted Bypass parameter IDs, host automation and MIDI Learn mappings for compatibility.
- Centred the remaining SOLO button and widened compression-direction dropdown on each band; preserved existing knob layouts, values, full tooltip names and the cyan MBC master power indicator.
- Added a shared MBC crossover slope dropdown: original phase-neutral 6 dB/oct (default), 12 dB/oct LR2 or 24 dB/oct LR4, with phase compensation across the three bands, 30 ms order transitions and existing smoothed frequencies. Steeper slopes reconstruct flat magnitude but rotate phase; use the original slope for phase-neutral parallel mixing.
- Added slope automation, MIDI Learn and saved state; extended standalone tests for exact legacy reconstruction, LR flat magnitude, selectivity, solo override and interrupted slope transitions at 44.1–192 kHz.

## v0.1.16 — 2026-12-21

- Added independent Downward, Upward and Both modes to each multiband compressor via compact alphabetically sorted dropdowns. Downward remains the exact original default; existing parameters and saved choice IDs are retained.
- Upward compression uses the shared threshold, ratio, knee and timing controls, with a 24 dB automatic boost cap, a low-level fade and 10 ms mode transitions. Both combines upward and downward gain around the same threshold.
- MBC segmented meters now identify automatic boost and attenuation with the existing signal/reduction theme colours and independent timed peak holds. Existing bypass/solo precedence, control sizes, full tooltips and other FX views remain unchanged.
- Added automation and MIDI Learn for the three mode choices, plus standalone tests of upward curves, combined response, exact downward regression, live mode changes, signed metering and solo/bypass interaction at 44.1–192 kHz.

## v0.1.15 — 2026-12-21

- Added independent peak-hold markers on every stereo IN/GR/OUT meter and each multiband GR meter; hold for 1.5 seconds then fall at 24 dB/s. Higher peaks refresh the marker, held overloads retain red indication and GR captures intra-block maxima. Existing live bars, numeric readouts and meter geometry remain unchanged.
- Fixed MBC solo precedence: a soloed band temporarily ignores its bypass setting, enabling its compression and makeup while excluding unsoloed bands. Clearing solo restores the unchanged bypass state; existing 10 ms transitions retained.
- Extended standalone tests for timed holds, all solo combinations, bypass override/restoration and routing transitions at 44.1–192 kHz.

## v0.1.14 — 2026-12-21

- Added independent BYP and SOLO controls for LOW, MID and HIGH bands: bypass retains the band signal without compression/makeup, and multiple solos can audition their combined crossover outputs. The controls default to Off and preserve the existing multiband response.
- Added 10 ms smoothed band routing transitions, neutral exact reconstruction and gain reduction metering that reflects band bypass/solo states. Global MIX and the remaining processing chain are unchanged.
- Added automation, MIDI Learn and preset/host state for all six buttons; retained full tooltip names and existing knob sizes/readouts, crossover display and meter dimensions.
- Added standalone tests for bypass, all eight solo combinations, per-band makeup, routing transitions and unity restoration at 44.1–192 kHz.

## v0.1.13 — 2026-12-21

- Added independent Expander/Noise Gate detector highpass, lowpass and external sidechain selection using the existing host bus. Detector filtering is independent of the Compressor and does not filter the audible signal. Both filters and external selection are neutral/off by default.
- Added the two continuous detector targets at the end of the sequencer list and host automation/MIDI Learn for all three new parameters. A silent active external key remains valid; a disabled bus falls back to internal detection.
- Arranged Expander controls in two rows with 88 px value fields, header GATE/EXT SC buttons and source status. Kept all four main selectors, full tooltip names and other FX layouts unchanged.
- Extended standalone tests for neutral response, both detector filters, separate key and main input, gate/expansion response and parameter transitions at 44.1–192 kHz.

## v0.1.12 — 2026-12-21

- Restored full FX selector help names independently of abbreviated captions; each selector and its embedded power LED share the same full module name and audio-function description. No DSP, layout or control behaviour changes.

## v0.1.11 — 2026-12-21

- Reduced all four FX selector buttons to equal 60 × 26 px dimensions with 4 px gaps; shortened captions to COMP, MBC, LMTR and EXP. Independent cyan power LEDs and existing view behaviour retained.
- Added limiter LINK (0–100%), HOLD (0–100 ms) and AUTO adaptive release, with matched rotary size and spacing. Default values retain the original zero-latency, linked manual limiter.
- Maintained independent and linked gain envelopes to support smoothed link automation while preserving the sample-peak ceiling; stereo GR meters now show each channel’s applied reduction. AUTO transitions are smoothed, and HOLD never prevents gain reduction from increasing on a new peak.
- Added automation/MIDI Learn and appended LINK/HOLD sequencer target IDs without changing earlier IDs.
- Standalone tests cover original limiter regression, independent and intermediate link, mono, hold timing, adaptive release, changing parameters and ceiling safety at 44.1–192 kHz.

## v0.1.10 — 2026-12-21

- Reorganised the editor into four independent top-row FX selectors (COMPRESSOR, MBC, LIMITER, EXPANDER), each with its own clickable cyan enable LED. Only the selected effect controls are visible; MIX/OUT stay in place and routing is unchanged.
- Removed the Compressor ADV and display sub-tabs; the Compressor view now holds all controls on two rows. The Limiter always shows its waveform and the Expander its own curve.
- Widened knob readout fields, particularly the Expander, with unchanged font and units and no horizontal fitting/ellipsis. Limiter uses the same rotary size and spacing as Compressor.
- Added compressor-only DRIVE, PUNCH and BLEND: soft saturation, transient-dependent reduction relief and local parallel compression. Neutral-by-default, smoothed, and independently automatable with MIDI Learn/sequencer targets appended after existing choices.
- Added standalone tests for neutral character, transient relief, continuous saturation and parallel blend at 44.1–192 kHz.

## v0.1.9 — 2026-12-21

- Fixed MSVC C2589 errors in both compressor automatic makeup gain cap calculations by using JUCE’s macro-safe minimum helper. No DSP or GUI behaviour changes.

## v0.1.8 — 2026-12-21

- Added ADV controls for the main compressor: Peak/RMS detection, detector-only highpass/lowpass filtering, continuous stereo linking, automatic makeup, and an optional mono/stereo external sidechain input bus.
- Retained the original peak compressor response at the default settings; the multiband compressor and expander DSP are unchanged. New options default to Peak, fully linked, internal detection, both filters Off and automatic makeup Off.
- Compressor GR meters now report independent left/right reductions when stereo link is reduced; mono signals are linked. Smoothed detector/filter controls and makeup; manual makeup remains a trim with a total 24 dB cap.
- Added three continuous modulation/MIDI Learn targets and automation/MIDI Learn for the three option buttons. Existing parameter and sequencer target indices retained.
- Shared the compressor and limiter rotary size and 77 × 73 px grid pitch; aligned limiter THRESH, CEILING and REL in two columns.
- Extended standalone tests for neutral-setting regression, RMS, linking, filters, key-driven detection and automatic makeup; host sidechain routing and GUI testing remain required.

## v0.1.7 — 2026-12-21

- Removed magnetic detents from all continuous rotaries, including MIX, OUT, browser MIX and sequencer DEPTH/OFFSET. Neutral-origin arcs remain visual only.
- Replaced aggressive GUI skew for compressor, multiband and limiter timing, ratio and crossover controls with smooth offset-logarithmic travel; original host normalisation, stored values, parameter resolution and existing sequencer target IDs are unchanged.
- Added stereo-linked downward expansion and audio-triggered noise gate, with Threshold, Ratio, Range, Attack, Hold, Release and Hysteresis, independent cyan power LED and a Gate mode switch.
- Shared the main Dynamics control panel between compressor and expander, keeping both power LEDs accessible and both stages independently active. Curve and GR follow the edited processor, waveform remains linked to limiter.
- Added seven continuous automation/MIDI Learn/sequencer targets and MIDI Learn for enable and Gate mode. Expander disabled in INIT; no changes to Template sequencer Gate.
- Added standalone tests for smooth inverse knob travel, expansion curves, linked detector, gate range, attack, release, hold and hysteresis. Sidechain filtering is planned for the advanced compressor/detector stage.

## v0.1.6 — 2026-12-21

- Replaced continuous stereo IN/GR/OUT bars with aligned discrete LED segments, green-to-yellow signal levels, a red top overload segment and amber gain reduction descending from zero.
- Matched the three horizontal multiband reduction indicators to the LED style; retained the original dB ranges, numerical readouts and meter response.
- Added independent signal, warning, overload and reduction LED colour roles in the global Theme Editor.
- Retained the existing dimensions, tabs, signal processing and preset parameters.

## v0.1.5 — 2026-12-20

- Restored the original 926 × 276 collapsed and 926 × 530 expanded dimensions, with COMP / LIMIT and MULTI-BAND view tabs. MIX and OUT are shared, and effect processing remains independent of tab selection.
- Matched multiband rotary size to the Gate/sequencer controls, retained header/value font sizes and widened slider/readout bounds. Abbreviated THRESH, ATT, REL and crossover captions without changing full help or parameter IDs.
- Added dB, ms and ratio formatting to dynamics/output readouts; retained Hz/kHz and percent. Reused Gate disabled palette for all effect knobs and headers, without disabling editing.
- Added a dedicated FX power LED theme role with factory colour #42D6FF, leaving sequencer, radio and global power colours unchanged.
- No DSP, preset/state schema or sequencer processing changes.

## v0.1.4 — 2026-12-20

- Added a dedicated three-band multiband compressor with independent stereo-linked threshold, ratio, knee, attack, release and makeup per band.
- Added adjustable 40–1000 Hz and 1200–12000 Hz complementary first-order crossovers, with zero-latency unity reconstruction and smoothed cutoff/makeup changes.
- Added a single-page second control row, MULTIBAND power LED, crossover frequency regions and individual band GR indicators. Existing main compressor, limiter, stereo meters and sequencer remain accessible.
- Multiband is disabled in INIT; added 20 continuous sequencer targets, automation and MIDI Learn. Existing parameter IDs and target indices retained.
- Extended standalone DSP tests for unity reconstruction, frequency selectivity, linking, compression and reset. Steeper crossover options and further band monitoring remain possible refinements.

## v0.1.3 — 2026-12-19

- Replaced the boxed Compressor and Limiter enable buttons with plain section headings and adjacent 8 px amber status LEDs.
- Reused the shared circular LED hit test and MIDI Learn outline. Existing enable parameters, automation, sound and remaining layout are unchanged.

## v0.1.2 — 2026-12-19

- IN, GR and OUT now contain paired L/R meters, separate input/output readings and linked gain reduction.
- Added independent compressor and limiter enable buttons and compact single-page controls.
- Added a stereo-linked zero-latency sample-peak limiter with threshold, ceiling and release, after MIX, OUT and Output Gate. Disabled in INIT.
- Added CURVE/WAVEFORM display selection, live limiter input/output history and ceiling guides, with capture suspended when hidden. GR follows the selected view.
- Added limiter automation, MIDI Learn and sequencer targets; preserved existing Template controls and state.
- Extended standalone DSP tests. Lookahead, true-peak and multiband compression remain future work.

## v0.1.1 — 2026-12-19

- Added aligned IN, GR and OUT meters to the right of the compression curve, with individual dB readouts and scales.
- IN and OUT show the loudest sample peak across channels before processing and after the final output, respectively, with a smooth meter release and overload indication. GR retains the compressor's existing gain-reduction envelope.
- Slightly narrowed the curve to accommodate the meters without moving compressor, sequencer or global controls. No changes to sound processing or parameter state.

## v0.1.0 — 2026-12-19

- Initial independent fork of Template v0.1.81: Dynamis, `sl23` / `dyn1`, `com.sl23.dynamis`, separate portable data and new preset/state identity.
- Replaced placeholder distortion and dual-filter controls with stereo-linked peak compression, threshold, ratio, knee, attack, release and makeup.
- Added compressor transfer curve, knee shading and live gain-reduction meter in a single-page layout with MIX and OUT.
- Added all six compressor parameters to MIDI Learn, automation and the existing three-bank sequencer target catalogue.
- Retained Template's global theme, INIT, presets, GUI zoom, independent Gate and sequencer mechanisms. Set a provisional violet factory gradient.
- Added independent C++ compressor DSP tests. Windows/host build and visual testing pending.
- Multiband compression, separate limiter and limiter waveform display are planned, not implemented in this version.
