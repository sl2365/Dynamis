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

**Dynamis** is a Windows x64 VST3 dynamics plugin by Dead Channel Audio. It provides a Peak/RMS compressor with variable stereo linking, automatic release, sidechain detection, analogue-style saturation, transient preservation and local parallel blend, downward expander with optional soft knee and audio-triggered noise gate with Peak/RMS detection, automatic release, variable stereo linking and independent sidechain selection, dynamics transfer curves, a three-band compressor with adjustable crossover slopes, independent Peak/RMS detection, automatic release, variable stereo linking, upward/downward compression, parallel band mix and band power/solo, a variable-link sample-peak limiter with optional lookahead, oversampling, true-peak protection, adaptive release, peak hold and live waveform display, stereo IN/GR/OUT meters, three 32-step sequencers and an independent Gate.

Credits: Many thanks to Artvera for the logo and background graphics.

## Signal flow and panel controls

Select **COMP**, **MBC**, **LMTR** or **EXP** in the top row to view one effect at a time. Click the cyan LED on any selector to enable or bypass that effect independently; click its caption to change view without affecting audio. Each plugin instance remembers its last selected FX view across focus changes, editor close/reopen and host-project recall. Loading a sound preset does not change the selected view. MIX and OUT remain visible on every FX page. Disabled effect controls are grey but remain editable. The circular A buttons retain their chosen state in grey when the relevant FX or MBC band is inactive; MIDI Learn highlights follow their circular shape. Abbreviated labels retain full parameter help and numerical readouts retain their full units.

Default: Input → Input Gate → Expander / Noise Gate → Compressor + Punch / Makeup / Drive / Blend → Multiband → Effect Gate → Dry/Wet Mix → Output Gain → Output Gate → Limiter (optional). Internal Power bypass crossfades to the original input.

**FX order:** Drag the EXP, COMP or MBC caption onto either of the other two slots to swap their positions. The > chevrons show the signal direction; the selectors always show the saved processing order. LMTR is fixed at the far right and cannot be dragged or swapped. Clicking a caption still selects that view; each power LED stays with its effect. The limiter remains after MIX, OUT and the output Gate in every arrangement, so normal ceiling protection is retained. The three reorderable stages briefly fade to their common input and back (10 ms each way) on a live change; their detector histories keep running. The FX order is stored in sound presets and host state, but is a structural choice rather than an automation or sequencer target. Older presets use the default order.

**Δ (Delta Monitoring)** (top bar, left of the FX selectors) auditions the latency-aligned input minus the complete normal processed signal, including gain, mix, Gate and limiter changes. This is a diagnostic residual, not an isolated gain-reduction meter: MBC crossover phase/OS filter response can also be audible. The monitor uses half amplitude (approximately -6 dB), a ±1 sample cap and 20 ms switching fades. It is after the limiter to include limiter differences, so normal CEILING/true-peak protection does not apply to the audition. OUT is already part of the processed signal in the subtraction. Use Δ to compare what the chain changes, or disable other FX to focus on one. It remains available across FX views, is mutually exclusive with LISTEN, and cancels on bypass, preset/state loading, browser opening, editor hiding/closing and host-marked offline rendering. It is not stored, automatable or MIDI-learnable. Turn it off before recording or exporting, especially in real-time renders.

| Control | Function | Range | INIT |
| --- | --- | --- | --- |
| COMPRESSOR LED | Enable the compressor | Off/On | On |
| THRESH | Level at which compression begins | -60 to 0 dB | 0 dB |
| RATIO | Compression ratio above threshold | 1:1–20:1 | 4:1 |
| KNEE | Width of the soft-knee transition | 0–24 dB | 0 dB |
| ATT | Gain reduction attack time constant | 0.1–200 ms | 10 ms |
| REL | Gain reduction release time constant | 5–2000 ms | 100 ms |
| GAIN | Wet-path gain after compression | -12–24 dB | 0 dB |
| LIMITER LED | Enable final sample-peak limiting | Off/On | Off |
| THRESH (Limiter) | Level at which limiting begins; drives the signal relative to CEILING | -36–0 dB | 0 dB |
| CEILING | Maximum limited sample level | -24–0 dB | -0.1 dB |
| REL (Limiter) | Gain recovery time; scales adaptive release when A is active | 5–2000 ms | 100 ms |
| LINK (Limiter) | Independent left/right to fully linked gain reduction | 0–100% | 100% |
| HOLD (Limiter) | Delay recovery after a peak | 0–100 ms | 0 ms |
| A (Limiter) | Programme-dependent automatic release | Off/On | Off |
| LOOK (Limiter) | Lookahead and matching plugin latency | Off / 1 / 2 / 5 / 10 ms | Off |
| OS (Limiter) | Audio oversampling for limiting | Off / 2x / 4x / 8x | Off |
| TP (Limiter) | Post-decimation inter-sample peak protection | Off/On | Off |
| MIX | Parallel dry/processed balance | -100% dry to 100% wet | 100% |
| OUT | Output gain before limiter | -24–12 dB | 0 dB |

The Compressor and Expander pages show their static input/output transfer curves before makeup, mix and output gain. For the expander, shaded regions indicate hysteresis and the optional below-threshold knee; the static curve does not represent hold or envelope timing. For the compressor, the shaded region is the soft knee; the vertical line marks threshold. The Limiter waveform shows the last 2.56 seconds of limiter input (driven signal), limited output and ceiling guides, using signed peak ranges across both channels. Capture runs only while LMTR is enabled, the plugin is not bypassed and that display is visible. Disabled FX plots and reduction monitoring stop updating; the shared IN and OUT meters still show the actual signal.

The segmented LED meters show green-to-yellow signal levels, a red top cell above 0 dBFS, and amber gain reduction. Their four LED colours, unlit background and peak-hold highlight are independently adjustable in the Theme Editor. A bright held segment marks the maximum on every IN, GR, OUT and multiband gain-adjustment meter for 1.5 seconds, then falls by 24 dB per second. Higher peaks refresh the hold; a held overload remains red. The live meter bars and numerical readouts remain independent of the held markers. IN and OUT display separate left and right sample peaks at the plugin input and final output, with a smooth release and overload indication above 0 dBFS. GR shows the compressor, expander or limiter gain-reduction envelope for the selected view, descending from zero at the top. Compressor GR measures detector reduction before PUNCH, DRIVE and BLEND. The Compressor, Expander and Limiter can show different left/right reduction values and peak holds when their respective LINK controls are below 100%; mono signals mirror the two bars. These are not loudness measurements.

With LOOK, OS and TP off, the limiter is the original zero-latency, instant-attack sample-peak stage. With the **A** button beside REL off, recovery uses the manual exponential release time. Automatic Release scales REL from approximately 0.35× for isolated peaks to 3× under sustained, heavy limiting. HOLD pauses recovery without delaying the attack on a new peak. LINK continuously blends independent and stereo-linked gain envelopes, preserving the sample-peak ceiling at all settings. For stereo bus limiting, start with LINK at 100%; lower it if independent channel control is preferred. LINK, HOLD and REL support host automation, MIDI Learn and sequencer modulation; the A button supports automation and MIDI Learn. MIX and OUT are upstream so the ceiling is enforced even when parallel compression or output gain is used. Global bypass, Delta audition and the brief limiter on/off crossfade are exceptions to the ceiling. RMS detection is available in the main compressor, expander and independently in each multiband compressor; the main compressor and expander have independent external sidechain switches and detector filters. INIT leaves the expander, multiband and limiter off and is transparent at ordinary input levels at or below 0 dBFS.

**LOOK** and **OS** use separate vertical radio columns beside the two-row limiter knob grid; choose the desired value directly. TP remains an independent switch below OS. The current selections are retained and shown in grey when LMTR is off.

**LOOK** anticipates transients by delaying audio and applying a gradual gain ramp before each peak. Start with 1–2 ms for a short pre-attack or 5–10 ms for gentler anticipation; longer times can extend recovery and soften transients. The gain envelope, HOLD, adaptive release and stereo LINK remain active; the final sample-peak guard enforces CEILING even when the ceiling changes. The host is notified of the exact rounded sample delay. The chosen delay applies to the entire signal, including limiter power off, internal and host bypass, global MIX and sidechain LISTEN. This avoids a latency change when switching limiter power. Select LOOK Off to remove lookahead latency; OS and TP add independent delays. Older presets default to Off. The waveform shows time-aligned limiter input/output, and GR measures actual applied limiter gain. LOOK is saved and available for host automation and MIDI Learn, but changing lookahead during playback can introduce a discontinuity or host compensation artefacts because the audio delay changes; change it with playback stopped where possible. 

**OS** runs the limiter and its lookahead, HOLD and recovery timing at 2, 4 or 8 times the host sample rate using linear-phase, windowed-sinc interpolation and anti-alias filtering before downsampling. It adds 32 host-rate samples of latency when enabled; the filters roll off near Nyquist. A final base-rate sample guard catches decimation overshoot. Start with 2x or 4x; 8x costs more CPU and may be useful for offline rendering. OS Off preserves the native-rate processing path.

**TP** adds an independent post-decimation protection stage, even if OS is Off. It estimates between-sample peaks using eight-phase reconstruction, with a conservative gain-variation bound and 0.2 dB reserve. It adds 16 samples plus approximately 2 ms of anticipation (at least 64 samples). This may provide additional attenuation close to the ceiling; GR includes its correction, with oversampled GR representing the strongest sub-sample envelope in the group. This is estimated true-peak protection, not a certified ITU-R measurement or a guarantee for arbitrary reconstruction filters, automated ceiling/quality transitions, bypass or power crossfades. Verify important masters with an independent true-peak meter.

LOOK, OS and TP delays add together; all dry/processed/host-bypass paths are aligned and latency remains selected while Limiter power is off. Only turning all three Off returns to zero latency. All three settings are saved, automatable and MIDI-learnable; select quality settings with playback stopped because hosts can differ in how they handle live latency changes. The controls remain available in the existing LMTR view.

For a first test, play a sustained signal or drum loop, reduce THRESH to -24 dB and adjust RATIO, ATT and REL. Compare with Power or MIX; use GAIN to compensate for lost level. For limiting, turn COMPRESSOR off, turn LIMITER on, select LMTR, lower its THRESH and set CEILING to -1 dB. Adjust REL while watching the waveform and GR.

### Compressor detector and character

All controls are on the COMP page. The circular A buttons beside REL and GAIN use a gold outline and letter with a muted yellow fill when active; the grey state is off.

| Control | Function | Range | INIT |
| --- | --- | --- | --- |
| SC HP | Detector highpass; 0 Hz is Off | 0–1000 Hz | Off |
| SC LP | Detector lowpass; 20 kHz is Off | 1–20 kHz | Off |
| LINK | Stereo linking | 0–100% | 100% |
| PEAK / RMS | Switch from instantaneous peak to 10 ms exponentially averaged RMS detection | Peak/RMS | Peak |
| A (Automatic Makeup) | Automatic makeup compensation, with manual GAIN as a trim | Off/On | Off |
| A (Automatic Release) | Programme-dependent automatic release, scaled by REL | Off/On | Off |
| EXT SC | Use an auxiliary host sidechain input | Off/On | Off |
| DRIVE | Analogue-style soft saturation after makeup | 0–24 dB | 0 dB |
| PUNCH | Transient-dependent relief of gain reduction | 0–100% | 0% |
| BLEND | Compressor-only dry/wet mix, before MBC and global MIX | 0–100% | 100% |

The 6 dB/octave filters shape only the detector, not the audible output; cutoff is constrained below Nyquist. LINK at 0% allows independent L/R compression, while 100% uses the stronger detector channel for both, with smoothed transitions. Mono audio remains linked. The **A** button beside GAIN enables Automatic Makeup, which adds half the static predicted reduction at 0 dBFS (maximum 18 dB automatic boost; total makeup capped at 24 dB) rather than measuring programme loudness. Watch OUT when using it.

The **A** button beside REL enables Automatic Release, which adapts recovery to the depth and duration of compression. It moves between approximately 0.35× and 3× the manual REL time constant: brief peaks recover faster, while sustained gain reduction recovers more slowly to reduce pumping. REL still determines the base recovery time, ATT is unchanged, and Automatic Makeup can be used independently. This works for Peak/RMS and internal/external key detection; the fully linked detector shares the recovery history, while independent left/right channels maintain their own. Switching A smooths the change without resetting gain reduction; Off preserves the original manual response.

For ducking, enable and route the host's mono or stereo Sidechain input bus, then enable EXT SC. With EXT SC selected but the bus disabled, the compressor falls back to internal detection; with the bus enabled, silence is a valid key signal. Sidechain audio is not mixed into the normal output; LISTEN is a temporary audition exception. The optional bus must be supported by the host.

**LISTEN** (above the Compressor and Expander curves) temporarily replaces the normal output with the selected sidechain after its detector filters and before rectification/RMS and the gain envelope. Turn on the relevant FX and click LISTEN to hear the filter and key selection directly. The normal dynamics chain continues running in the background, and the audition crossfades over 20 ms. The monitor uses a 6 dB nominal attenuation and OUT volume, a ±1 sample cap before the final limiter, and mono fold-down when required. The final limiter remains active if enabled. LISTEN is editor-only, not stored or automatable; changing FX views, opening the preset browser, loading state, hiding/closing the editor, or bypassing the selected FX cancels it. Hosts marking processing as offline also cancel audition immediately. Always switch LISTEN off before recording or exporting, especially in hosts that render in real time.

SC HP, SC LP, LINK, DRIVE, PUNCH and BLEND support automation, MIDI Learn and sequencer targets; all four parameter switches support automation and MIDI Learn; LISTEN is intentionally temporary. Default settings preserve the original compressor response. Other dynamics stages retain their own existing detectors.

For aggressive parallel compression, lower THRESH, increase RATIO, set a fast ATT, and reduce BLEND to mix the compressed signal with the compressor input. Add DRIVE for soft harmonic colour or increase PUNCH to preserve rising transients. DRIVE is neutral at 0 dB, PUNCH at 0%, and BLEND at 100% preserves the fully compressed path.

### Expander and Noise Gate

Select EXP in the top row, then enable its cyan LED. It acts before compression and can be used with or without the compressor. The GATE mode switch changes downward expansion into a noise gate; its controls are independent of the sequencer Gate.

| Control | Function | Range | INIT |
| --- | --- | --- | --- |
| EXPANDER LED | Enable the audio-triggered dynamics stage | Off/On | Off |
| GATE | Use fixed Range attenuation instead of expansion | Off/On | Off |
| PEAK / RMS | Detector mode | Peak / RMS | Peak |
| A (Automatic Release) | Programme-dependent closing speed | Off/On | Off |
| THRESH | Opening threshold | -60–0 dB | -40 dB |
| RATIO | Expansion below threshold; ignored in Gate mode | 1:1–20:1 | 2:1 |
| KNEE | Softens the below-threshold transfer curve; ignored in Gate mode | Off / 3 / 6 / 12 dB | Off |
| RANGE | Maximum attenuation | 0–80 dB | 60 dB |
| ATT | Time for attenuation to decrease (opening) | 0.1–200 ms | 5 ms |
| HOLD | Delay before closing | 0–500 ms | 30 ms |
| REL | Time for attenuation to increase (closing) | 5–2000 ms | 100 ms |
| HYST | Closing threshold lower than opening threshold | 0–12 dB | 3 dB |
| LINK | Independent / linked stereo gain envelopes | 0–100% | 100% |
| SC HP | Detector highpass; 0 Hz is Off | 0–1000 Hz | Off |
| SC LP | Detector lowpass; 20 kHz is Off | 1–20 kHz | Off |
| EXT SC | Use the auxiliary host sidechain input | Off/On | Off |

Peak responds to instantaneous signal level; RMS uses a 10 ms exponential mean-square average per filtered key channel. LINK controls how the two channels are processed in both modes. Increase HOLD or HYST to reduce chatter, and increase REL for softer closing. For a quick test, disable the compressor and limiter, enable EXP, and adjust THRESH while listening to a drum loop with quiet gaps. Enable GATE for more pronounced attenuation. The live GR meter uses the same 36 dB scale as compression; its numerical readout can show deeper attenuation. All ten rotaries support automation, MIDI Learn and sequencer targets. Power, GATE, PEAK/RMS, A, KNEE and EXT SC support automation and MIDI Learn. LISTEN auditions the Expander’s own selected and filtered sidechain, as described above.

The **A** button beside REL enables Automatic Release, which adapts closing speed to the duration of the active signal. After isolated hits it closes more quickly, while sustained notes lead to a gentler closing. REL remains the reference time (approximately 0.35–3 times its setting); ATT, HOLD and HYST retain their normal functions. Both PEAK/RMS and Automatic Release changes ramp over 10 ms, with detector and activity histories kept warm in manual mode. Peak/manual remain the factory and older-preset defaults.

**KNEE** is a vertical radio column on the right of EXP and softens attenuation immediately below THRESH. Off preserves the original hard knee; wider settings progressively soften the transition. Attenuation at and above THRESH remains zero; levels farther below threshold than the selected knee width retain the original curve. HOLD and HYST still govern opening and closing; GATE ignores KNEE. Its curve and shaded width appear in the transfer display, and changes are smoothed over up to 10 ms. KNEE is saved, automatable and MIDI-learnable.

**LINK** at 100% uses the louder detector channel for both gain envelopes, preserving the original stereo-linked response. At 0%, left and right have separate gain envelopes, hold timers, hysteresis and automatic release histories. Intermediate values blend independent and linked attenuation in dB; the envelopes run concurrently and LINK changes ramp over 10 ms. Mono remains fully linked, including when using an external stereo key. The GR meters and their peak holds show each channel separately. Older presets default to 100% LINK.

SC HP and SC LP filter only the detector, in both expansion and Gate modes. Use SC HP to reduce low-frequency triggering, or SC LP to reduce high-frequency triggering; the audible signal is not filtered. The 6 dB/octave filters have the same ranges as the main compressor but separate settings. EXT SC selects the existing host Sidechain input independently of the compressor. An enabled but silent sidechain is a valid key (it closes the gate); a disabled host bus falls back to internal detection. Key audio is never mixed into the main output.

### Multiband compressor

The MBC page has a dedicated power LED, crossover region display, and three independently configurable compressors, LOW, MID and HIGH. Each band has six compression controls with the same ranges as the main compressor, an independent MIX knob and its own horizontal segmented gain-adjustment meter. ATT, REL and GAIN sit beneath THR, RATIO and MIX respectively; GAIN adjusts band makeup gain. This is a serial wet-path stage before MIX; Drag the MBC selector to choose its position relative to EXP and COMP. The limiter remains last.

| Control | Range | INIT |
| --- | --- | --- |
| MULTIBAND LED | Off/On | Off |
| LO/MID | 40–1000 Hz | 250 Hz |
| MID/HI | 1200–12000 Hz | 2500 Hz |
| Band Power LED (each band) | Off/On | On |
| Low/Mid Crossover Slope | 6 / 12 / 24 dB/oct | 6 dB/oct |
| Mid/High Crossover Slope | LINK / 6 / 12 / 24 dB/oct | LINK |
| SOLO (each band) | Off/On | Off |
| Compression Direction (each band) | Both / Downward / Upward | Downward |
| RMS (each band) | Off (Peak) / On (RMS) | Off (Peak) |
| A (Automatic Release, each band) | Off / On | Off |
| Stereo Link (each band) | 0 / 25 / 50 / 75 / 100% | 100% |
| MIX (each band) | -100% dry / 0% balanced / 100% wet | 100% |

The left slope dropdown sets LO/MID; the right sets MID/HI. Set the right dropdown to LINK to follow the left slope, or select an independent slope. The compact captions show dB per octave. The original 6/6 dB/oct first-order split remains the default and reconstructs the exact original waveform at unity gain. The optional 12 and 24 dB/oct Linkwitz–Riley splits improve isolation and use phase compensation across all nine combinations for flat summed magnitude. They add no reported sample latency, but rotate phase even with the band power LEDs off while MBC is enabled. For phase-neutral parallel processing, set both slopes to 6 dB/oct; the steeper modes are best auditioned fully wet because mixing the phase-rotated and original signals can introduce cancellation. Slope changes crossfade over 30 ms; cutoff changes and band makeup gains are smoothed. The regions show the requested crossover frequencies, not a spectrum analyser; at low host sample rates, effective cutoffs are limited to below Nyquist. Both slope controls support automation and MIDI Learn. Older presets default to LINK, preserving their previous shared slope and automation ID.

Use the **RMS** button on any band to switch its detector from Peak to 10 ms exponentially averaged RMS. RMS responds more to sustained energy than short peaks; Peak retains the original fast response. At 100% stereo link, each band uses the louder of its two channel detector levels; the selected detector drives Downward, Upward and Both modes at every link setting. The detector histories stay warm in Peak mode and the switch ramps over 10 ms. The choices are independent, saved and available for host automation and MIDI Learn.

Click the circular **A** button to the right of a band's REL heading to enable **Automatic Release** for that band. REL remains the reference release time: the programme-dependent coefficient is blended between time constants of approximately 0.35 and 3 times the selected release. Brief gain demands recover more quickly than sustained ones. In Upward mode, this adaptation controls the rise of quiet-detail gain as the signal falls. Each band maintains separate downward and upward programme histories for its linked and individual channel envelopes, including while automatic release is off. Changes ramp over 10 ms, leaving ATT unchanged. Peak/RMS, Stereo Link, direction, MIX and band power/solo work as before. This switch is saved, automatable and MIDI-learnable; older presets default to manual release with identical audio behaviour.

Use the percentage dropdown in each band to set **Stereo Link**. At 100% both channels share the original gain envelope, preserving stereo balance. At 0% each channel is compressed independently; 25%, 50% and 75% blend the independent and linked gain adjustments in dB. The shared and independent envelopes stay warm, and changes ramp over 10 ms. Each band has its own saved setting with host automation and MIDI Learn; existing presets default to 100%.

Each **MIX** knob blends the unprocessed output of that crossover band with its compressed, makeup-adjusted signal. -100% passes the original band, 0% blends equal dry and wet levels, and 100% is fully processed (the original behaviour and default for older presets). Blending takes place after the crossover, so both paths share its phase response; it does not change the global MIX or the other bands. The 10 ms ramp avoids abrupt blend changes, and the gain envelopes stay warm at -100%. Band power off bypasses the blend and makeup; SOLO overrides power off but uses the band's selected MIX setting. All three MIX knobs support preset recall, automation, MIDI Learn and independent sequencer targets.

Choose **Downward** to reduce peaks above THRESH, **Upward** to lift quiet detail below THRESH, or **Both** for compression on either side of the same threshold. RATIO and KNEE shape both directions. ATT controls the response to rising signal levels, and REL controls recovery as levels fall; upward gain therefore increases gradually with REL. Upward lift is capped at 24 dB and fades to zero between -80 and -100 dBFS to avoid boosting numerical silence. Ratio 1:1 remains neutral apart from manual makeup. Direction changes use 10 ms ramps; each choice is saved and supports host automation and MIDI Learn. The horizontal meter reads the effective automatic gain adjustment after band MIX (UP in the signal colour, GR in the reduction colour), excluding makeup. When the channels differ, the live meter shows the larger absolute adjustment. Independent boost and reduction peak holds capture both channels and directions; the stronger held marker is displayed. Upward compression can increase output level, so check OUT and use the limiter if required.

To test, switch the main compressor and limiter off, enable MBC, then drop the LOW threshold to -24 dB. Adjust the ratio and watch LOW GR. Repeat for MID and HIGH. Each green band power LED switches compression and makeup on or off without removing the band's frequencies. The cyan MBC LED controls the whole effect. Enable SOLO on one or more bands to audition only the selected crossover outputs in the MBC wet path, with compression, makeup and the chosen band MIX active even if that band is powered off. SOLO temporarily overrides Power Off without changing the stored LED state; turning SOLO off resumes the saved power state. The host automation and MIDI Learn IDs for Band Bypass are unchanged (0 = Power On; 1 = Power Off). Turn all SOLO buttons off to hear the complete mix again. For isolated auditioning set global MIX to fully wet; the global dry path is intentionally unchanged. Band bypass and solo changes use short 10 ms audio ramps; their settings are saved and support host automation and MIDI Learn. The band knobs and crossover knobs support automation, MIDI Learn and sequencer targets.

## Requirements

- Windows x64 and a 64-bit VST3 host.
- Writable plugin data directory for portable presets and settings.

## Usage

- Logo: click for the 75–300% GUI Zoom menu. Set as Default applies to new instances; host projects remember instance zoom.
- Power: enable/bypass processing. MIX LOCK retains the current mix when loading another preset.
- Randomise: vary compressor threshold, ratio, knee and timing without changing makeup, output, mix or sequencing.
- Middle-click a parameter to reset it to factory INIT; left-double-click restores its current saved preset value. Shift-drag/scroll for finer adjustment. Continuous knobs have no magnetic snapping at endpoints or neutral; legal parameter increments remain unchanged.
- Preset browser: browse folders, save, Save As, favourite, copy/paste or delete with the standard confirmation dialogs. Default/INIT is created if absent and never overwritten automatically.
- THEME: blend artwork to the gradient. The colour bar has a separate Hide Bar option; the gear opens the component Theme Editor. All instances share the current complete theme, restored across sessions. Named themes are independent; DAW projects and sound presets cannot override the active theme.
  - Display panel background/outline, plot background/grid/text, Compressor and Expander curves and threshold indications, Limiter input/output waveforms and ceiling, MBC frequency-region colours and crossover lines, plus meter background, LEDs and peak-hold highlight all have dedicated swatches independent of the main controls.
  - Factory Right Gradient Top / colour bar is #51416F. The bottom gradient and other setting defaults are unchanged. Existing themes retain explicitly saved colours; reset the individual top-gradient swatch to use the new factory value. Older themes without display-specific roles use the factory colours, which match the supplied sl23 display palette. Existing named themes and THEME/Hide Bar settings remain independent.

### Sequencers and Gate

Click SEQ to display the Template v0.1.81 sequencer and Gate panel. Each of the three banks has its own enable LED, 32 steps, 16 target slots, timing, direction, polarities, depth, offset, attack/release and waveform or user sequence. Drag a parameter heading to a target slot; moving between banks retains its depth and phase. The shared Gate independently uses bank 1 timing, with Input/Effect/Output/Off routing, Short/Long lengths and separate GT ATT/REL smoothing. The master SEQ LED does not disable Gate. ONCE can be triggered by host MIDI notes.

### MIDI Learn

Click the MIDI socket, select a highlighted parameter and move a MIDI CC control routed by the host. Right-click to clear. Assignments remain active with the editor closed and are stored only in the DAW instance, never in a preset or globally. The STEPS and GATE nudge arrows use absolute CC differences. Host bypass support depends on the host continuing to forward MIDI and invoke the bypass callback.

### Portable data

The plugin creates `Dynamis_Data` beside its VST3, with Settings, Presets, Sequences and Themes subdirectories. Sound presets use `.dynamispreset`; user sequences use `.dynamisseq`; component themes use `.xml`. Dynamis uses a new state schema and rejects Template presets and host data. Theme files and active theme storage are separate from sound state.

## Build

Place the project at `_Projects\Dynamis` alongside `_Projects\_Tools`. Copy the placeholder `Resources` folder from the existing Template project into Dynamis (the source archive intentionally excludes artwork). The required file is `Resources\logo.png`; `background.png` or `background.jpg` is optional. Replace the artwork with the final Dynamis graphics when available.

Save your PHI session before building; the script closes PolyHostInterface.exe. Double-click `- Build.bat`. The script uses CMake 4.5.1, JUCE 9.0.4 and Visual Studio Community 2026 x64 and writes `dist\Dynamis.vst3`. Nothing is installed automatically. Send `Results.log` if the build fails.

## Testing

The independent compressor DSP tests in `tests/CompressorTests.cpp` cover compressor character, parallel blend, transient relief, advanced compressor default-setting regression, automatic release timing, stereo programme history and interrupted switching, Peak/RMS response, variable linking, detector filtering, exact filtered-key audition, monitor routing/level/fades/reset, automatic makeup and key-driven gain reduction, knob travel and its inverse, expander/gate curves, one-sided soft knee and exact Gate response, Peak/RMS reference and adaptive closing, variable stereo link and independent hold histories, independent sidechain selection and detector filtering, hysteresis, hold, envelope timing, static curves, knee transition, stereo linking, time constants, resets, finite gain and peak-meter release, limiter ceiling, linked/manual regression, variable link, adaptive release and hold, lookahead minimum/average reference, exact Off response, pre-attack, aligned delay taps, live delay/ceiling changes, waveform ring wrap/reset, multiband unity reconstruction, selectivity, individual bypass, solo override and routing transitions, upward and combined compression, exact downward regression, gain-direction ramps, signed band adjustment, independent crossover slope isolation, flat LR summed magnitude across all nine combinations, slope transitions, independent multiband Peak/RMS detection, reference response, warm mode switching, RMS solo override, independent band stereo link at all five settings, signed stereo gain, warm linkage transitions, linked-mode regression, independent band parallel blend including makeup, effective gain meters, warm mix ramps and solo override, and timed peak holds from 44.1–192 kHz. The dedicated `tests/LimiterQualityTests.cpp` verifies exact native/LOOK regression, all OS/TP combinations, latency and bypass taps, DC and impulse response, limiting bounds, power wake-up, an independent 16-phase reconstructed peak reference and live quality switching. The independent `tests/RoutingTests.cpp` covers all six FX orders, every slot swap and invalid drop, interrupted/reversed transitions, Delta polarity, nulling, fades, cap and reset, and aligned limiter dry taps for every LOOK/OS/TP combination at 44.1–192 kHz. Windows compilation and host verification are required: check FX order preset recall, all six routing orders, drag/drop and click/LED separation at every zoom, switching while playing, Δ audition and cancellation with latency, LISTEN exclusivity and disabled graphs, check default audio, audible compression, the Automatic Makeup and Automatic Release A buttons independently, the curve and IN/GR/OUT meters, limiter ceiling, waveform, LINK, HOLD and Automatic Release modes, all LOOK/OS radio choices and TP, MIDI Learn circles and grouped choice mapping, inactive A styling, CPU and true-peak response against an independent meter, reported latency/PDC, bypass alignment and offline render timing, multiband separation, per-band stereo link, independent MIX and gain meters, all three compression directions, independent and linked crossover slope combinations, independent band Peak/RMS, individual green band power LEDs and solo, expander/gate threshold, timing, hysteresis, Peak/RMS, Automatic Release, KNEE, LINK and stereo GR holds, both detector filters, independent external key, LISTEN fade/cancellation, mono fold-down and offline export, enable/mode and knob motion near both endpoints, mono and stereo external sidechain routing (no key leakage), fallback with an inactive bus, advanced option automation, parameter automation, MIDI Learn, sequencer targets, Gate, independent display swatches, theme recall, L/R meter readout alignment, INIT, zoom and per-instance FX view retention after focus changes, editor recreation, preset changes and host-project recall.

See `Changelog.md` for version history.
