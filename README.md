# Dynamis

<div align="center">

[![Release](https://img.shields.io/github/v/release/sl2365/Dynamis?style=for-the-badge-square&logo=github&logoColor=white&color=826caa)](https://github.com/sl2365/Dynamis/releases/latest/download/Dynamis.rar)
[![Release Date](https://img.shields.io/github/release-date/sl2365/Dynamis?style=for-the-badge-square&logo=github&logoColor=white&color=yellow)](https://github.com/sl2365/Dynamis/releases)
[![Latest Asset Downloads](https://img.shields.io/github/downloads/sl2365/Dynamis/latest/Dynamis.rar?style=for-the-badge-square&logo=github&logoColor=white&label=downloads-latest&displayAssetName=false&color=blue)](https://github.com/sl2365/Dynamis/releases/latest)
[![Total Downloads](https://img.shields.io/github/downloads/sl2365/Dynamis/total?style=for-the-badge-square&logo=github&logoColor=white&label=downloads-total&color=blue)](https://github.com/sl2365/Dynamis/releases)

</div>

![Dynamis](Resources/Dynamis1.jpg)

![Dynamis](Resources/Dynamis2.jpg)

# Introduction

**Dynamis** is a Windows x64 VST3 dynamics plugin by Dead Channel Audio. It combines a compressor, three-band compressor, limiter and expander/noise gate in a single, flexible processing chain.

Shape transients, control peaks, balance frequency bands or reduce unwanted background noise. Independent effect power switches, parallel mixing, adjustable processing order and three 32-step sequencers make Dynamis suitable for both conventional mixing and creative dynamics processing.

Credits: Many thanks to Artvera for the logo and background graphics.

## Requirements

- Windows x64.
- A 64-bit VST3 host, such as PHI.
- A writable directory alongside the VST3 for portable presets and settings.

## Usage

### Getting started

1. Insert Dynamis on a track or bus.
2. Click an effect caption to open its page; click its cyan LED to enable or bypass that effect.
3. Adjust the threshold and other dynamics controls while observing the IN, GR and OUT meters.
4. Use MIX for parallel processing and OUT to adjust the output level.
5. Enable LMTR for final peak protection when needed.

INIT enables only COMP, with its threshold at 0 dB. It is transparent at ordinary input levels at or below 0 dBFS.

| Effect | Purpose |
| --- | --- |
| [COMP](#compressor-comp) | Full-band compression, transient control, saturation and parallel processing |
| [MBC](#multiband-compressor-mbc) | Independent low, mid and high-frequency dynamics |
| [LMTR](#limiter-lmtr) | Final peak limiting, lookahead and optional true-peak protection |
| [EXP](#expander-and-noise-gate-exp) | Downward expansion, noise reduction and audio-triggered gating |

MIX and OUT remain visible on every page. Disabled controls are greyed out but remain editable; automatic-release/makeup **A** buttons retain their selected state. Each instance remembers its open page across focus changes, editor reopening and host-project recall. Loading a sound preset does not change the displayed page.

### Signal flow

```mermaid
flowchart TD
    IN[Input] --> IG[Input Gate]
    IG --> E[EXP: Expander / Noise Gate]
    E --> C[COMP: Compressor / Character / Blend]
    C --> M[MBC: Multiband Compressor]
    M --> EG[Effect Gate] --> MIX[Global MIX]
    DRY[Dry signal] -.-> MIX
    MIX --> OUT[OUT gain] --> OG[Output Gate] --> L[LMTR: Final Limiter] --> O[Output]
```

The diagram shows the default order. Input, Effect and Output Gate are alternative positions of the independent sequencer Gate, not three separate gates.

**Reordering:** Drag the EXP, COMP or MBC caption onto another of those three slots to swap their positions. The chevrons indicate the signal direction; power LEDs stay with their respective effects. The limiter always remains last, after MIX, OUT and the output Gate.

Live reordering fades to the common input and back (10 ms each way) while keeping detector histories active. Order is saved in presets and host state, but is not an automation or sequencer target. Older presets use the default order.

### Global controls

| Control | Function | Range | INIT |
| --- | --- | --- | --- |
| Power | Internal bypass; crossfades to the original input | Off/On | — |
| MIX | Global dry/processed balance | −100% dry to 100% wet | 100% |
| OUT | Output gain before the final limiter | −24 to 12 dB | 0 dB |
| MIX LOCK | Retains MIX when loading presets | Off/On | — |
| Δ | Audition the difference between input and processed output | Off/On | Off |

### Compressor (COMP)

Reduces dynamic range above or below the threshold, or both. Use it to control levels, lift quiet detail, add character or shape the impact of drums, vocals and instruments.

#### Dynamics

| Control | Function | Range | INIT |
| --- | --- | --- | --- |
| THRESH | Level at which compression begins | −60 to 0 dB | 0 dB |
| Direction | Selects which signals are compressed | Both / Downward / Upward | Downward |
| RATIO | Compression ratio in the selected direction | 1:1–20:1 | 4:1 |
| KNEE | Width of the soft transition into compression | 0–24 dB | 0 dB |
| ATT | Gain-reduction attack time constant | 0.1–200 ms | 10 ms |
| REL | Gain-reduction release time constant | 5–2000 ms | 100 ms |
| A (beside REL) | Automatic Release | Off/On | Off |
| GAIN | Wet-path makeup gain | −12 to 24 dB | 0 dB |
| A (beside GAIN) | Automatic Makeup; GAIN becomes a manual trim | Off/On | Off |

#### Detector and character

| Control | Function | Range | INIT |
| --- | --- | --- | --- |
| PEAK / RMS | Instantaneous peak or 10 ms exponentially averaged RMS detection | Peak/RMS | Peak |
| LINK | Independent to fully linked stereo detection | 0–100% | 100% |
| SC HP | High-pass detector filter | 20 Hz–20 kHz + Off | Off (0 Hz) |
| SC LP | Low-pass detector filter | 20 Hz–20 kHz | Off (20 kHz) |
| EXT SC | Select the auxiliary host sidechain input | Off/On | Off |
| LISTEN | Temporarily audition the filtered detector signal | Off/On | Off |
| DRIVE | Analogue-style soft saturation after makeup | 0–24 dB | 0 dB |
| PUNCH | Transient-dependent relief of gain reduction | 0–100% | 0% |
| BLEND | Compressor-only dry/wet mix | 0–100% | 100% |

Down reduces peaks above THR; Up lifts quiet signals below THR; Both combines both curves. Upward compression uses the same soft knee, 24 dB maximum lift and silence-floor protection as MBC (lift fades out between −80 and −100 dBFS). ATT reduces lift as levels rise; REL gradually restores it as levels fall. Direction changes ramp over 10 ms. Older presets default to Down.

Automatic Makeup adds half the predicted static gain reduction at 0 dBFS, up to 18 dB, in Down and Both modes. Up uses manual gain only, retaining the stored automatic setting for when Down/Both is selected. Combined automatic and manual makeup is capped at 24 dB. It does not measure programme loudness.

Automatic Release varies recovery from approximately 0.35 to 3 times REL: short peaks recover faster, while sustained reduction recovers more slowly. ATT is unchanged. Automatic Makeup and Release operate independently, and switching release mode is smoothed without resetting gain reduction.

LINK at 100% uses the stronger detector channel for both channels; 0% allows independent compression. Mono stays linked, and independent detector histories remain available when linking changes.

**Try:** Start with THRESH at −24 dB and adjust RATIO, ATT and REL. Compensate with GAIN. For aggressive parallel compression, use a low threshold, high ratio and fast attack, then reduce BLEND. Increase PUNCH to retain rising transients or DRIVE for harmonic colour.

SC HP, SC LP, LINK, DRIVE, PUNCH and BLEND support automation, MIDI Learn and sequencer modulation. Direction, PEAK/RMS, both A buttons and EXT SC support automation and MIDI Learn. See [Sidechain and monitoring](#sidechain-and-monitoring) for external-key routing and LISTEN.

### Multiband compressor (MBC)

Splits the signal into three frequency bands, LOW, MID and HIGH, each with independent compression, makeup, mixing and gain-adjustment metering. It operates at its selected position in the processing chain, before global MIX.

#### Crossovers

| Control | Function | Range | INIT |
| --- | --- | --- | --- |
| LO/MID | Low-to-mid crossover frequency | 40–1000 Hz | 250 Hz |
| MID/HI | Mid-to-high crossover frequency | 1200–12000 Hz | 2500 Hz |
| Left slope | LO/MID slope | 6 / 12 / 24 dB/oct | 6 dB/oct |
| Right slope | MID/HI slope or follow left slope | LINK / 6 / 12 / 24 dB/oct | LINK |

| Slope | Characteristics |
| --- | --- |
| 6 dB/oct on both crossovers | First-order split; reconstructs the exact original waveform at unity gain. Best for phase-neutral global parallel mixing. |
| 12 or 24 dB/oct | Linkwitz–Riley splits with improved band isolation and phase compensation for flat summed magnitude across all nine slope combinations. |

Steeper splits rotate phase even when individual bands are disabled. They add no reported latency, but may cause cancellation when combined with the original dry signal through global MIX; audition them fully wet.

Each slope can be automated or MIDI-learned. Changes crossfade over 30 ms, and cutoff/makeup changes are smoothed. The graph shows requested frequency regions, not a spectrum analyser; effective frequencies stay below Nyquist. Older presets default to LINK for the right slope.

#### Per-band controls

Each band has its own compression and makeup controls with the same ranges as COMP, plus independent MIX and mode selections.

| Control | Function | Range |
| --- | --- | --- |
| THR | Compression threshold | −60 to 0 dB |
| RATIO | Compression ratio | 1:1–20:1 |
| KNEE | Soft-knee width | 0–24 dB |
| ATT | Response to rising signal levels | 0.1–200 ms |
| REL | Recovery as signal levels fall | 5–2000 ms |
| GAIN | Manual band makeup | −12 to 24 dB |
| MIX | Dry/processed balance within this band | −100% dry / 0% equal / 100% wet |
| Power LED | Enable compression and makeup within the band | Off/On |
| SOLO | Audition the selected band independently | Off/On |
| Direction | Select which signals are compressed | Both / Downward / Upward |
| RMS | Switch detector from Peak to 10 ms RMS | Off/On |
| A | Automatic Release | Off/On |
| Stereo Link | Blend independent and shared gain envelopes | 0 / 25 / 50 / 75 / 100% |

INIT leaves MBC off, all three band power LEDs on, SOLOS off, directions Downward, Peak detection, manual release, 100% stereo link and 100% band MIX.

#### Compression directions

| Mode | Behaviour |
| --- | --- |
| Downward | Reduces peaks above THR. |
| Upward | Lifts quiet detail below THR. |
| Both | Applies compression on both sides of THR. |

RATIO and KNEE shape both directions. Upward gain increases gradually with REL, is capped at 24 dB and fades to zero between −80 and −100 dBFS to avoid boosting numerical silence. A 1:1 ratio is neutral, apart from manual makeup.

RMS responds more to sustained energy than short peaks. With full stereo linking, the louder detector channel controls both. At 0% linking, gain envelopes are independent; intermediate link values blend their adjustments in dB.

Automatic Release adapts to each band's programme history from approximately 0.35 to 3 times REL. In Upward mode this affects the increase in quiet-detail gain as levels fall. Independent and linked histories stay active, including in manual release and Peak detection. Mode, direction and link changes ramp over 10 ms.

#### Band MIX, power and solo

```mermaid
flowchart LR
    I[MBC input] --> X[Crossover]
    X --> L[LOW band]
    X --> M[MID band]
    X --> H[HIGH band]
    L --> S[Sum]
    M --> S
    H --> S
    S --> O[MBC output]
```

Each band blends its own unprocessed crossover signal and compressed, makeup-adjusted signal. The two paths share the crossover phase response. MIX does not change other bands or the global MIX.

- **Power off:** bypasses the band's compression, makeup and blend without removing its frequencies.
- **SOLO on:** auditions only the selected band(s) in the MBC wet path, using compression, makeup and the selected band MIX even when that band's power LED is off.
- **SOLO off:** restores the band's stored power state. Turn off every SOLO to hear the complete mix.

Use global MIX fully wet for isolated auditioning; the global dry path remains unchanged. Band power, solo and MIX transitions use 10 ms ramps; gain envelopes stay warm even at fully dry band MIX. Band Bypass automation/MIDI Learn IDs retain their meaning (0 = Power On, 1 = Power Off).

**Try:** Disable COMP and LMTR, enable MBC and reduce LOW THR to −24 dB. Adjust its ratio and check the gain meter, then repeat for MID and HIGH. Upward compression can raise peaks, so check OUT or enable the limiter.

Band and crossover knobs support automation, MIDI Learn and sequencing. Band mode, power, solo, RMS, Automatic Release, Stereo Link and slope choices support automation and MIDI Learn. Older presets retain the original linked, peak, manual-release and fully processed band behaviour.

### Limiter (LMTR)

Controls final output peaks after all other effects, global MIX, OUT and the output Gate. With LOOK, OS and TP off, it is a zero-latency, instant-attack sample-peak limiter.

| Control | Function | Range | INIT |
| --- | --- | --- | --- |
| THRESH | Limiting threshold; drives audio relative to CEILING | −36 to 0 dB | 0 dB |
| CEILING | Maximum limited sample level | −24 to 0 dB | −0.1 dB |
| REL | Manual recovery time or Automatic Release reference | 5–2000 ms | 100 ms |
| HOLD | Pauses recovery after a peak without delaying attack on new peaks | 0–100 ms | 0 ms |
| LINK | Independent to linked stereo gain reduction | 0–100% | 100% |
| A | Programme-dependent Automatic Release | Off/On | Off |
| KNEE | Soft transition into limiting below the ceiling | 0–24 dB | 0 dB |
| REL SHAPE | Earlier fast to gentler initial recovery | −100% to 100% | 0% |
| TR SHAPE | Sharper to earlier/smoother lookahead attenuation | −100% to 100% | 0% |
| LOOK | Lookahead | Off / 1 / 2 / 5 / 10 ms | Off |
| OS | Oversampling | Off / 2x / 4x / 8x | Off |
| TP | Post-decimation inter-sample peak protection | Off/On | Off |

Automatic Release scales the REL time constant from approximately 0.35× for isolated peaks to 3× for sustained heavy limiting. LINK continuously blends independent and linked gain envelopes while preserving the sample ceiling at all settings.

**Try:** Disable COMP, enable LMTR, set CEILING to −1 dB and gradually lower THRESH. Adjust REL and HOLD while watching the waveform and GR. For stereo bus limiting, start with LINK at 100%.

#### Quality and latency

LOOK and OS are separate vertical radio columns; TP is independent. Current selections are retained and shown in grey when LMTR is disabled.

| Option | Processing | Added latency |
| --- | --- | --- |
| LOOK | Delays audio so gain reduction can anticipate peaks with a gradual pre-attack ramp. LINK, HOLD and recovery remain active. | Selected lookahead, rounded to samples |
| OS | Runs limiting, lookahead and envelope timing at 2x/4x/8x host rate; linear-phase windowed-sinc filters handle interpolation/decimation. A base-rate sample guard catches overshoot. | 32 host-rate samples |
| TP | Independent eight-phase inter-sample peak estimation, with conservative gain-variation bound and 0.2 dB reserve. Works with OS off as well. | 16 samples plus approximately 2 ms (at least 64 samples of anticipation) |

- **LOOK:** Start with 1–2 ms for short anticipation, or 5–10 ms for a gentler ramp. Longer values may soften attacks or extend recovery.
- **OS:** Start at 2x or 4x; 8x costs more CPU and may be useful for offline rendering. Filters roll off near Nyquist.
- **TP:** May apply extra attenuation close to the ceiling. GR includes its correction, including the strongest oversampled envelope within each sample group.

The three delays add together and apply to the entire signal, including limiter power off, MIX, LISTEN, internal and host bypass. The host receives the reported latency for compensation. Turn all three options Off to return to zero latency. Change quality settings with playback stopped where possible, since live delay changes can cause discontinuities or host compensation artefacts.

REL, LINK, HOLD, KNEE, REL SHAPE and TR SHAPE support automation, MIDI Learn and sequencing; A, LOOK, OS and TP support automation and MIDI Learn. Quality settings are saved; older presets default to Off for lookahead.

> **Ceiling protection:** The limiter enforces the sample ceiling in the normal processed path, including parallel mixing and OUT gain changes. Global bypass, Delta monitoring and brief limiter power crossfades are exceptions. TP is estimated true-peak protection, not a certified ITU-R measurement or a guarantee under arbitrary reconstruction filters or automated quality/ceiling transitions. Verify important masters with an independent true-peak meter.

#### Shaping and mastering monitoring

- **KNEE:** At zero the original limiter is unchanged. Raise it for gradual gain reduction before the hard ceiling, trading loudness for a smoother transition.
- **REL SHAPE:** Negative values recover faster initially and ease towards the end; positive values recover more gently initially. REL and Automatic Release remain the timing reference.
- **TR SHAPE:** Negative values retain a sharper onset; positive values begin gain reduction earlier. LOOK must be on. All shapes default to neutral and the existing sample guard remains active.
- **MATCH (= icon):** Temporary, linked attenuation-only RMS level matching using the latency-aligned, undriven input to LMTR and the normal limited output. It never boosts a quieter result. Toggle LMTR power for the unprocessed comparison; MATCH cancels on leaving LMTR, bypass, preset load, editor closure, LISTEN, Delta and offline rendering. Turn it off before recording.
- **RESET (circular arrow icon):** Clears mastering statistics. The display reports maximum estimated 4× true peak (dBTP), maximum gain reduction, reconstructed sample-interval counts exceeding 0 dBFS, and approximate integrated K-weighted gated loudness (LUFS). Measurements use normal audio before MATCH, pause when LMTR is disabled/hidden and exclude other audition modes and offline rendering. The 400 ms windows, 100 ms hops and bounded 0.1 LU histogram implement an approximate BS.1770-style measurement; verify delivery levels with an independent meter.

### Expander and Noise Gate (EXP)

Reduces quiet sounds below THRESH. Use downward expansion for natural background-noise reduction or GATE mode for stronger, fixed attenuation. It can operate independently of the compressor and is distinct from the sequencer Gate.

| Control | Function | Range | INIT |
| --- | --- | --- | --- |
| GATE | Use fixed RANGE attenuation instead of expansion | Off/On | Off |
| PEAK / RMS | Instantaneous peaks or 10 ms RMS detector | Peak/RMS | Peak |
| THRESH | Opening threshold | −60 to 0 dB | −40 dB |
| RATIO | Expansion below threshold; ignored in GATE mode | 1:1–20:1 | 2:1 |
| KNEE | Softens the below-threshold curve; ignored in GATE mode | Off / 3 / 6 / 12 dB | Off |
| RANGE | Maximum attenuation | 0–80 dB | 60 dB |
| ATT | Opening time (attenuation decreases) | 0.1–200 ms | 5 ms |
| HOLD | Delay before closing | 0–500 ms | 30 ms |
| REL | Closing time (attenuation increases) | 5–2000 ms | 100 ms |
| A | Programme-dependent Automatic Release | Off/On | Off |
| HYST | Difference between opening and closing thresholds | 0–12 dB | 3 dB |
| LINK | Independent to linked stereo gain envelopes | 0–100% | 100% |
| SC HP | High-pass detector filter | 20 Hz–20 kHz + Off | Off (0 Hz) |
| SC LP | Low-pass detector filter | 20 Hz–20 kHz | Off (20 kHz) |
| EXT SC | Select auxiliary host sidechain input | Off/On | Off |
| LISTEN | Temporarily audition the filtered key | Off/On | Off |

```mermaid
flowchart LR
    A[Signal reaches THRESH] --> B[Open over ATT]
    B --> C[Signal falls below THRESH minus HYST]
    C --> D[Wait HOLD]
    D --> E[Close over REL]
```

KNEE only softens attenuation directly below the threshold; at or above THRESH attenuation is zero. Farther below the knee, the original expansion curve applies. HOLD and HYST still control opening/closing.

Automatic Release adapts closing time from approximately 0.35 to 3 times REL: isolated hits close faster, sustained notes more gently. ATT, HOLD and HYST retain their normal functions.

LINK at 100% uses the louder detector for both channels. At 0% each channel has independent gain, hold, hysteresis and release history; intermediate values blend attenuation in dB. Mono remains linked, even with a stereo external key. Peak/RMS, A, KNEE and LINK changes are smoothed over up to 10 ms; histories remain active.

**Try:** Disable the other effects, enable EXP and adjust THRESH on a drum loop with quiet gaps. Increase HOLD or HYST to reduce chatter, or REL for gentler closing. Enable GATE for stronger attenuation.

All ten rotaries support automation, MIDI Learn and sequencing. Power, GATE, PEAK/RMS, A, KNEE and EXT SC support automation and MIDI Learn. Older presets default to Peak, manual release and 100% linking.

### Sidechain and monitoring

COMP and EXP have independent detector filters and external sidechain settings. SC HP/LP independently offer 6 (legacy/default), 12, 24, 48 and 72 dB/octave slopes, constrained below Nyquist; they affect the detector, not the audible signal.

To use external ducking or key-triggered gating:

1. Enable the auxiliary mono or stereo Sidechain bus in the host and route the desired key signal to it.
2. Enable EXT SC on COMP, EXP or both, as required.
3. Adjust SC HP and SC LP to focus detection on the desired frequencies.
4. Adjust THRESH and timing while listening to the processed output.

If the host bus is disabled, external detection falls back to internal detection. An enabled but silent sidechain is a valid silent key. The external key is never mixed into the normal output.

#### LISTEN and Δ (Delta Monitoring)

| Monitor | What you hear |
| --- | --- |
| LISTEN | The selected COMP or EXP key after its detector filters, before rectification/RMS and gain detection. |
| Δ | Latency-aligned original input minus the complete normal processed signal, including gain, global MIX, Gate and limiter changes. |

LISTEN temporarily replaces the normal output while the normal dynamics chain continues processing. It uses nominal −6 dB attenuation, OUT gain, mono fold-down when required and a ±1 sample cap before the still-active final limiter.

Δ operates after the limiter, at half amplitude (approximately −6 dB) with a ±1 sample cap. The normal ceiling/true-peak protection does not apply to this residual. OUT is already represented in the subtraction. Crossover phase changes and oversampling filters can also be audible; Δ is not an isolated gain-reduction meter.

Both monitors have 20 ms switching fades, are mutually exclusive and are temporary (not saved, automated or MIDI-learned).

| Cancellation | LISTEN | Δ |
| --- | --- | --- |
| Changing effect view | Yes | No |
| Opening preset browser, loading preset/state, hiding or closing editor | Yes | Yes |
| Disabling the effect being auditioned | Yes | — |
| Global bypass / host-marked offline processing | Yes | Yes |

Turn both off before recording or exporting, especially when rendering in real time.

### Displays and meters

Each effect page has a dedicated display. Disabled effect plots and reduction monitoring stop updating, while the shared IN and OUT meters continue showing the real signal.

| Display | What it represents |
| --- | --- |
| COMP | Static input/output transfer curve before makeup, mix and output gain. The vertical line marks THRESH; the shaded region is the soft knee. |
| MBC | Requested crossover regions and per-band gain adjustment. Not a spectrum analyser. |
| LMTR | Last 2.56 seconds of time-aligned driven input and limited output, with ceiling guides. Uses signed peaks across both channels; captures only when enabled, visible and not bypassed. |
| EXP | Static transfer curve with hysteresis and below-threshold knee shading; does not show hold or envelope timing. |

#### Stereo LED meters

| Meter | Reading |
| --- | --- |
| IN | Separate L/R sample peaks at the plugin input. |
| GR / UP | Selected COMP, EXP or LMTR gain-adjustment envelope, descending from 0 dB. COMP shows signed boost/reduction before PUNCH, DRIVE and BLEND, with separate peak holds; EXP uses a 36 dB scale, with deeper values possible in the readout. LMTR shows actual applied reduction, including TP. |
| OUT | Separate L/R sample peaks at the final output. |
| MBC band meter | Effective automatic adjustment after band MIX, excluding makeup: UP indicates boost and GR reduction. The larger absolute channel adjustment is displayed. |

Signal LEDs progress from green to yellow, with red indicating overload above 0 dBFS. Gain-reduction LEDs are amber. These are not loudness meters. L/R reduction can differ at partial LINK settings; mono mirrors both bars.

Each meter holds its maximum in a bright segment for 1.5 seconds and then falls at 24 dB per second. Higher peaks refresh the hold; held overloads remain red. Live bars and readouts are independent of the held marker. MBC maintains independent boost/reduction holds across both channels and displays the stronger held marker.

### Shared controls and presets

| Control | Operation |
| --- | --- |
| Logo | Open GUI Zoom (75–300%). Set as Default applies to new instances; projects remember instance zoom. |
| Randomise | Varies safe shaping parameters of the selected COMP, MBC, EXP or LMTR only; other effects, power, routing, global output, mix and modulation are retained. |
| Middle-click | Reset a parameter to its factory INIT value. |
| Left double-click | Restore the current saved preset value. |
| Shift-drag / scroll | Fine adjustment. Bipolar knobs have a centre detent at the exact neutral value; Shift-drag and scrolling can leave it by one legal increment. No endpoint snapping. |
| Preset browser | Browse folders, save, Save As, favourite, copy/paste or delete using the standard confirmation dialogs. |

Default/INIT is created if absent and is never automatically overwritten. Older Dynamis presets with missing or blank settings load those settings from factory defaults, not the current instance. Save or Save As writes all current settings; loading alone never modifies the file. Older or schema-less presets with unknown sequencer target indices default those assignments safely rather than guessing. Abbreviated control labels retain full parameter help and numerical units. Circular A buttons use gold outline and lettering with a muted yellow fill when active, grey when off/inactive. MIDI Learn highlighting follows their circular shape.

### Sequencers and Gate

Click SEQ to open the shared Template v0.1.91 modulation panel.

| Feature | Operation |
| --- | --- |
| Three sequencers | Independent on/off LEDs, 32 steps and 16 target slots per bank. |
| Targets | Drag parameter headings or power LEDs into a slot; new assignments start at 100% target depth, and moving targets between banks retains depth and phase. |
| Sequencer controls | Timing, Direction Mode, traversal direction, polarities, depth, offset, attack/release and waveform or user sequence. |
| Independent Gate | Uses bank 1 timing with Input / Effect / Output / Off routing, Short/Long lengths and separate GT ATT/REL smoothing (0–100 ms; 0 ms is immediate). |

The shared target engine uses mirrored step magnitude for eligible switch and radio choices, resolving the visible shaped step before target depth. Dynamis exposes rotary targets, global Power, COMP/MBC/EXP/LMTR power, the three MBC band power LEDs, and ENV controls/source/power. Drag the power LED itself; FX selector dragging still reorders the chain. Animate shows the effective switch state without writing it to the preset or host parameter. Compression direction selectors support automation and MIDI Learn rather than sequencer assignment. SQ ATT and SQ REL at zero remove additional generic parameter ramps for active targets; Step and Env Step hold exact step values. Intrinsic compressor, crossover and limiter timing is unchanged.

Direction Mode selects Normal (free run or host sync), Played (restart on a MIDI phrase, release to stop), Step (advance once per phrase), Env Played or Env Step (trigger from the Envelope Follower). Chords count as one phrase; all notes must release to rearm. ENV triggers at 50% and rearms at 45%; the envelope-driven clock responds on the following audio callback.

Click ENV beside SEQ 1 for the Envelope Follower. Enable its power independently and choose INT or EXT; EXT uses the existing sidechain input and contributes no modulation when that bus is unavailable. SENS, ATT, REL, HP, LP and bipolar DEPTH shape the detector, with a live graph and 16 independent ENV target slots. Drag effect or sequencer/Gate parameter headings or power LEDs to ENV TARGETS. Drop any valid target heading on SEQ 1/2/3 to assign it directly to that bank. ENV power defaults off; it applies after sequencer modulation and can modulate sequencer/Gate timing via the previous-block snapshot, but cannot directly feed back to its own controls. The main effect detector paths remain independent. The selected bank, ENV view and expanded panel are retained per host instance.

The master SEQ LED does not disable the Gate. The audio-triggered EXP noise gate is a separate effect.

### MIDI Learn

1. Click the MIDI socket.
2. Select a highlighted parameter.
3. Move the MIDI CC control routed by the host.
4. Right-click to clear a mapping.

Assignments work with the editor closed and are saved only in the individual DAW instance, never globally or in presets. STEPS and GATE nudge arrows use absolute CC differences. MIDI Learn during host bypass depends on whether the host forwards MIDI and invokes the bypass callback.

### Themes and appearance

THEME blends artwork into the gradient, while Hide Bar independently controls the colour bar. Click the gear to open the component Theme Editor.

| Customisable group | Elements |
| --- | --- |
| Display and plots | Panel background/outline, plot background, grid and text |
| Compressor / Expander | Transfer curves and threshold indications |
| Limiter | Input/output waveforms, ceiling, maximum true peak/GR, clips and integrated LUFS |
| Multiband | Frequency-region colours and crossover lines |
| Meters | Four LED colours, unlit background and peak-hold highlight |
| Envelope follower | Detector input and envelope trace/targets |

The factory Right Gradient Top / colour bar is `#51416F`. Existing themes retain their explicitly saved colours; reset the individual swatch to use the factory colour. Older themes missing display roles use the factory display palette.

All instances share the complete active theme, including THEME and Hide Bar, restored across sessions. Named themes remain independent; host projects and sound presets cannot override the active theme.

### Portable data

Dynamis creates `Dynamis_Data` alongside its VST3, containing:

| Folder | Contents |
| --- | --- |
| Settings | Portable settings and active theme storage |
| Presets | `.dynamispreset` sound presets |
| Sequences | `.dynamisseq` user sequences |
| Themes | `.xml` component themes |

Dynamis uses its own state schema and rejects Template presets and host data. Theme files and active theme storage are separate from sound state.

## Build

### Prerequisites

- Visual Studio Community 2026 x64 with the C++ desktop development workload.
- CMake 4.5.1.
- JUCE 9.0.4.
- Place `_Projects\Dynamis` alongside `_Projects\_Tools`.

The source archive intentionally excludes artwork. If setting up a fresh project, copy the placeholder Resources folder from Template. `Resources\logo.png` is required; `background.png` or `background.jpg` is optional. Keep existing Dynamis artwork in place and replace placeholders with final graphics when available.

### Build the plugin

1. Save your PHI session first: the build script closes PolyHostInterface.exe.
2. Double-click **`- Build.bat`**.
3. The Windows x64 build writes the plugin to `dist\Dynamis.vst3`.
4. Copy it to your VST3 location and scan it in the host. Nothing is installed automatically.

If the build fails, check or send `Results.log`.

## Testing

### Host verification

| Area | Checks |
| --- | --- |
| Basic operation | Build and scan; confirm transparent INIT at ordinary levels, internal bypass and independent FX power. |
| Routing | Test all six EXP/COMP/MBC orders, drag/drop while playing, invalid drops and preset recall. LMTR must remain last. |
| COMP | Check all three directions, signed metering, manual and automatic makeup/release independently, Peak/RMS, linking, saturation, transient relief and local BLEND. |
| MBC | Check all crossover-slope combinations, LOW/MID/HIGH separation, all compression directions, independent Peak/RMS, link and MIX, band power and solo override, and signed gain meters. |
| LMTR | Verify ceiling, waveform, LINK, HOLD, automatic release, all LOOK/OS choices and TP. Check reported latency/PDC, dry/bypass alignment and offline render timing. Compare true peaks with an independent meter. |
| EXP | Verify expansion and gate threshold, knee, hysteresis, hold, opening/closing timing, Peak/RMS, automatic release, linking and independent stereo GR holds. |
| Sidechain | Test both detector filters, independent COMP/EXP selection, mono/stereo keys, silent and inactive buses; no key leakage during normal playback. |
| Monitoring | Test Δ, LISTEN and MATCH levels, fades, mutual exclusion, latency alignment, cancellation, mono fold-down and offline export. Verify the mastering statistics and RESET. |
| Controls | Verify full units, knob travel near endpoints, grouped choice mapping, MIDI Learn highlights, inactive A styling, host automation, sequencer targets and Gate. |
| Interface | Confirm disabled displays stop updating, peak holds and L/R alignment, display swatches, theme recall, INIT, zoom and FX page retention after focus/reopen, preset and project recall. |
| Performance | Monitor CPU, including when effects are disabled and when limiter quality settings are enabled. |

### Standalone DSP tests

The source includes independent test suites:

| Test file | Coverage |
| --- | --- |
| `tests/CompressorTests.cpp` | Compressor and expander detector/envelope behaviour, transfer curves, character, sidechain monitoring, knob mapping, limiter timing and ceiling, multiband unity reconstruction, crossover combinations, compression directions, band linking/blending, solo and peak holds. |
| `tests/LimiterQualityTests.cpp` | Native/LOOK regression, OS/TP combinations, latency and bypass taps, DC/impulse response, ceiling bounds, independent 16-phase peak reconstruction, power wake-up and live quality switching. |
| `tests/CompressorDirectionTests.cpp` | Full-band direction, linked/independent/mono response, adaptive release, mode ramps and silence protection. |
| `tests/SequencerSelectorTests.cpp` | Shared selector thresholds, shaped steps, all polarities, target depth and continuous response (requires JUCE headers). |
| `tests/MasteringTests.cpp` | Soft knee, recovery and anticipation shapes, quality ceiling bounds, MATCH attenuation/fades, estimated peaks, loudness reference, clipping and reset. |
| `tests/RoutingTests.cpp` | All six processing orders, slot swaps and invalid drops, interrupted/reversed transitions, Delta polarity, nulling, fades, cap/reset and limiter alignment across LOOK/OS/TP combinations. |

Tests cover sample rates from 44.1–192 kHz. Windows compilation, host verification, listening checks and CPU/true-peak measurements remain required as noted in the supplied documentation.

See [Changelog.md](Changelog.md) for development history.

### OTT-style multiband controls and limiter link

In MBC, OTT opens independent UP and DOWN compression strength controls in the crossover display area. Both strengths default to 100% (existing behaviour). SET configures an aggressive three-band Both-mode starting point; the existing band controls remain independently adjustable. In LMTR, the circular link between THRESH and CEILING preserves their existing dB difference during direct knob drags, stopping at either range limit. MATCH is still available for auditioning.
