//! Mono kick voice. Prepare Source off the audio thread, then reuse it.
mod dnb;
mod fx;
mod sample;
pub use sample::read_mono;
use sample::resample;
#[cfg(feature = "vst")]
mod vst;
pub use dnb::Pitch;
pub use fx::Effects;
use std::f32::consts::TAU;
const SIZE: usize = 2048;
const H: usize = 16;
pub struct Source {
    table: [f32; SIZE + 1],
    attack: Vec<f32>,
    layer: Vec<f32>,
    rate: f32,
}
fn peak(x: &[f32]) -> f32 {
    x.iter().fold(0., |p, v| p.max(v.abs()))
}
impl Source {
    /// Sine and a deterministic short chirp/noise transient. No input audio.
    pub fn sine(rate: u32) -> Result<Self, &'static str> {
        if !(8000..=384000).contains(&rate) {
            return Err("rate must be 8000..384000 Hz");
        }
        let rate = rate as f32;
        let mut table = [0.; SIZE + 1];
        for (i, x) in table[..SIZE].iter_mut().enumerate() {
            *x = (TAU * i as f32 / SIZE as f32).sin();
        }
        let n = (rate * 0.012).round() as usize;
        let mut attack = Vec::with_capacity(n);
        let mut state = 0x516abcdeu32;
        let mut phase = 0f32;
        let mut sweep = (rate * 0.4).min(3900.) - 480.;
        let fall = (-1. / (rate * 0.0016)).exp();
        let mut previous = 0.;
        for i in 0..n {
            state ^= state << 13;
            state ^= state >> 17;
            state ^= state << 5;
            let noise = state as i32 as f32 / 2147483648.;
            let env = (1. - i as f32 / (n - 1) as f32).powi(4);
            attack.push((0.58 * phase.sin() + 0.24 * (noise - previous)) * env);
            previous = noise;
            phase += TAU * (480. + sweep) / rate;
            sweep *= fall;
        }
        Ok(Self {
            table,
            attack,
            layer: Vec::new(),
            rate,
        })
    }

    /// Prepare a separate attack off the audio thread, with band-limited resampling.
    pub fn set_layer(
        &mut self,
        input: &[f32],
        rate: u32,
        gain: f32,
        ms: f32,
    ) -> Result<(), &'static str> {
        if !(8000..=384000).contains(&rate)
            || !(0.0..=2.).contains(&gain)
            || !(1.0..=150.).contains(&ms)
            || input.iter().any(|v| !v.is_finite())
        {
            return Err("invalid layer rate, samples, gain (0..2) or duration (1..150 ms)");
        }
        let p = peak(input);
        if p < 1e-12 {
            return Err("silent layer");
        }
        let x = &input[input.iter().position(|v| v.abs() >= p * 0.01).unwrap()..];
        let mut layer = resample(
            x,
            rate,
            self.rate as u32,
            (self.rate * ms / 1000.).round() as usize,
        );
        let n = layer.len();
        if n < 2 {
            return Err("layer too short");
        }
        for (i, v) in layer.iter_mut().enumerate() {
            *v = *v / p * gain * (1. - i as f32 / (n - 1) as f32).powi(2);
        }
        self.layer = layer;
        Ok(())
    }
    /// Position is a fraction of the audio after leading silence.
    pub fn new(input: &[f32], rate: u32, position: f32, dna: f32) -> Result<Self, &'static str> {
        if !(8000..=384000).contains(&rate)
            || !(0.0..=1.).contains(&position)
            || !(0.0..=1.).contains(&dna)
        {
            return Err("invalid rate (8000..384000), position or DNA (0..1)");
        }
        if input.iter().any(|v| !v.is_finite()) {
            return Err("non-finite sample");
        }
        let p = peak(input);
        if p < 1e-12 {
            return Err("silent input");
        }
        let x = &input[input.iter().position(|v| v.abs() >= p * 0.01).unwrap()..];
        let n = x.len().min(rate as usize / 100);
        if n < 4 {
            return Err("source too short");
        }
        let start = ((x.len() - n) as f64 * position as f64) as usize;
        let detected = sample::cycle(&x[start..], rate as usize);
        let (offset, n) = detected.unwrap_or((0, n));
        let window = &x[start + offset..start + offset + n];
        let scale = peak(window);
        if scale < 1e-12 {
            return Err("silent window: change --position");
        }
        // Analyse a full cycle, tapering only the unpitched fallback window.
        let mut bins = [(0f32, 0f32); H];
        for (i, &sample) in window.iter().enumerate() {
            let (s, c) = (TAU * i as f32 / n as f32).sin_cos();
            let y = sample / scale
                * if detected.is_some() {
                    1.
                } else {
                    0.6 - 0.4 * c
                };
            let (mut a, mut b) = (s, c);
            for (u, v) in &mut bins {
                *u += a * y;
                *v += b * y;
                (a, b) = (a * c + b * s, b * c - a * s);
            }
        }
        let mag = |(a, b): (f32, f32)| a.hypot(b);
        let best = (0..H)
            .max_by(|&i, &j| mag(bins[i]).total_cmp(&mag(bins[j])))
            .unwrap();
        if detected.is_none() || mag(bins[0]) < 0.05 * mag(bins[best]) {
            bins.swap(0, best);
        }
        let phase = bins[0].1.atan2(bins[0].0);
        for (k, (u, v)) in bins.iter_mut().enumerate().skip(1) {
            let (s, c) = (phase * (k + 1) as f32).sin_cos();
            (*u, *v) = (*u * c + *v * s, *v * c - *u * s);
        }
        let base = mag(bins[0]);
        if base < 1e-10 {
            return Err("weak spectrum: change --position");
        }
        let mut table = [0.; SIZE + 1];
        // Phase-align the fundamental; taper higher partials for a stable sub.
        for (i, t) in table[..SIZE].iter_mut().enumerate() {
            let (s, c) = (TAU * i as f32 / SIZE as f32).sin_cos();
            *t = s;
            let (mut a, mut b) = (s, c);
            for (k, &(u, v)) in bins.iter().enumerate().skip(1) {
                (a, b) = (a * c + b * s, b * c - a * s);
                *t += dna * (u * a + v * b) / (base * (k + 1) as f32);
            }
        }
        let norm = peak(&table);
        for t in &mut table {
            *t /= norm
        }
        table[SIZE] = table[0];
        let len = x.len().min(rate as usize / 50);
        let attack = x[..len]
            .iter()
            .enumerate()
            .map(|(i, v)| v / p * (1. - i as f32 / len as f32).powi(2))
            .collect();
        Ok(Self {
            table,
            attack,
            layer: Vec::new(),
            rate: rate as f32,
        })
    }
}
#[derive(Clone, Copy, Debug)]
pub struct Params {
    pub pitch: Pitch,
    pub phase_deg: f32,
    pub body_hz: f32,
    pub body_db: f32,
    pub bass_cut_ms: Option<f32>,
    pub bass_hz: f32,
    pub start: f32,
    pub end: f32,
    pub sweep_ms: f32,
    pub decay_ms: f32,
    pub click: f32,
    pub drive_db: f32,
    pub effects: Effects,
    /// Optional (beats per minute, number of quarter notes), overriding decay_ms.
    pub sync: Option<(f32, f32)>,
}
impl Default for Params {
    fn default() -> Self {
        Self {
            pitch: Pitch::default(),
            phase_deg: 0.,
            body_hz: 110.,
            body_db: 0.,
            bass_cut_ms: None,
            bass_hz: 125.,
            start: 230.,
            end: 48.,
            sweep_ms: 55.,
            decay_ms: 400.,
            click: 0.35,
            drive_db: 3.,
            effects: Effects::default(),
            sync: None,
        }
    }
}
enum SourceRef<'a> {
    Borrowed(&'a Source),
    #[cfg(feature = "vst")]
    Shared(std::sync::Arc<Source>),
}
impl std::ops::Deref for SourceRef<'_> {
    type Target = Source;
    fn deref(&self) -> &Source {
        match self {
            Self::Borrowed(s) => s,
            #[cfg(feature = "vst")]
            Self::Shared(s) => s,
        }
    }
}
pub struct Voice<'a> {
    sweep: dnb::Sweep,
    body: Option<dnb::Body>,
    cut: Option<dnb::Cut>,
    rack: Option<fx::Rack>,
    tail_phase: f32,
    tail_step: f32,
    src: SourceRef<'a>,
    phase: f32,
    step: f32,
    delta: f32,
    bend: f32,
    amp: f32,
    fall: f32,
    click: f32,
    gain: f32,
    index: usize,
    len: usize,
    legacy_cut: bool,
    fade: f32,
    rise: f32,
}
impl<'a> Voice<'a> {
    pub fn trigger(src: &'a Source, p: Params) -> Result<Self, &'static str> {
        Self::start(SourceRef::Borrowed(src), p)
    }
    fn start(src: SourceRef<'a>, p: Params) -> Result<Self, &'static str> {
        let r = src.rate;
        if !(20.0..=800.).contains(&p.start)
            || !(20.0..=200.).contains(&p.end)
            || p.start < p.end
            || p.start * H as f32 >= r * 0.5
        {
            return Err(
                "check frequencies: 20 <= end <= 200, end <= start <= 800, start < sample rate / 32",
            );
        }
        if !(1.0..=1000.).contains(&p.sweep_ms)
            || !(20.0..=5000.).contains(&p.decay_ms)
            || !(0.0..=2.).contains(&p.click)
            || !(0.0..=30.).contains(&p.drive_db)
        {
            return Err("invalid sweep, decay, click or drive");
        }
        let len = if let Some((bpm, beats)) = p.sync {
            if !(30.0..=400.).contains(&bpm) || !(0.125..=2.).contains(&beats) {
                return Err("BPM must be 30..400, beats 0.125..2");
            }
            (r as f64 * 60. * beats as f64 / bpm as f64).round() as usize
        } else {
            (r * p.decay_ms * 0.001).round() as usize
        };
        if !(0.0..=360.).contains(&p.phase_deg)
            || !(40.0..=400.).contains(&p.body_hz)
            || !(-18.0..=18.).contains(&p.body_db)
            || !(50.0..=500.).contains(&p.bass_hz)
            || p.bass_cut_ms.is_some_and(|v| !(1.0..=5000.).contains(&v))
        {
            return Err("check phase, body EQ and bass cut ranges in --help");
        }
        let rack = if p.effects == Effects::default() {
            None
        } else {
            Some(fx::Rack::new(p.effects, r)?)
        };
        let factor = p.effects.oversample as f32;
        let unit = SIZE as f32 / (r * factor);

        Ok(Self {
            sweep: dnb::Sweep::new(p.pitch, r, factor, unit)?,
            body: (p.body_db != 0.).then(|| dnb::Body::new(p.body_hz, p.body_db, r * factor)),
            cut: p.bass_cut_ms.map(|ms| dnb::Cut::new(ms, p.bass_hz, r)),
            src,
            rack,
            tail_phase: 0.,
            tail_step: p.pitch.end().unwrap_or(p.end) * unit * 0.973,
            phase: (p.phase_deg % 360.) * (SIZE as f32 / 360.),
            step: p.end * unit,
            delta: (p.start - p.end) * unit,
            bend: (-6907.755 / (p.sweep_ms * r * factor)).exp(),
            amp: 1.,
            fall: (-5.5262 / (len as f32 * factor)).exp(),
            click: p.click,
            gain: 10f32.powf(p.drive_db / 20.),
            index: 0,
            len,
            legacy_cut: false,
            fade: 100. / r,
            rise: 4000. / r,
        })
    }
    pub fn remaining(&self) -> usize {
        self.len - self.index
    }
    /// Overwrite a block and zero the unused tail. No allocations or locks.
    pub fn render(&mut self, out: &mut [f32]) {
        let count = out.len().min(self.remaining());
        let start = self.index;
        self.render_raw(&mut out[..count]);
        if let Some(cut) = &mut self.cut {
            for (i, y) in out[..count].iter_mut().enumerate() {
                let at = start + i;
                let fade = ((self.len - 1 - at) as f32 * self.fade).min(1.);
                *y = cut.process(*y, at).clamp(-0.99, 0.99) * fade;
            }
        }
        out[count..].fill(0.);
    }
    // Old VST snapshots also tapered the signal entering the Cut filter.
    fn pre_cut_fade(&self, left: usize) -> f32 {
        if self.cut.is_some() && !self.legacy_cut {
            1.
        } else {
            (left as f32 * self.fade).min(1.)
        }
    }
    fn render_raw(&mut self, out: &mut [f32]) {
        let count = out.len();
        if self.rack.is_some() {
            for y in &mut out[..count] {
                *y = self.render_fx();
            }
            return;
        }
        for y in &mut out[..count] {
            let i = self.phase as usize;
            let t = &self.src.table;
            let wave = t[i] + (self.phase - i as f32) * (t[i + 1] - t[i]);
            let click = self.src.attack.get(self.index).copied().unwrap_or(0.) * self.click;
            let env =
                (self.index as f32 * self.rise).min(1.) * self.pre_cut_fade(self.remaining() - 1);
            let dry =
                wave * self.amp + click + self.src.layer.get(self.index).copied().unwrap_or(0.);
            let x = self.body.as_mut().map_or(dry, |eq| eq.process(dry)) * self.gain * env;
            // Bounded rational approximation of tanh.
            let x = x.clamp(-3., 3.);
            *y = 0.94 * x * (27. + x * x) / (27. + 9. * x * x);
            self.phase += self.sweep.advance(self.index, self.step + self.delta);
            if self.phase >= SIZE as f32 {
                self.phase -= SIZE as f32
            }
            self.delta *= self.bend;
            if self.delta < 1e-20 {
                self.delta = 0.
            }
            self.amp *= self.fall;
            self.index += 1;
        }
    }

    fn render_fx(&mut self) -> f32 {
        let left = self.remaining() - 1;
        let fade = self.pre_cut_fade(left);
        let rack = self.rack.as_mut().unwrap();
        let factor = rack.factor;
        let t = &self.src.table;
        let lookup = |phase: f32| {
            let i = phase as usize;
            t[i] + (phase - i as f32) * (t[i + 1] - t[i])
        };
        let a = self.src.attack.get(self.index).copied().unwrap_or(0.);
        let b = self.src.attack.get(self.index + 1).copied().unwrap_or(0.);
        let l = self.src.layer.get(self.index).copied().unwrap_or(0.);
        let m = self.src.layer.get(self.index + 1).copied().unwrap_or(0.);
        let mut frame = [0.; 4];

        for (k, v) in frame[..factor].iter_mut().enumerate() {
            let frac = k as f32 / factor as f32;
            let elapsed = self.index as f32 + frac;
            let click = (a + (b - a) * frac) * self.click + l + (m - l) * frac;
            let dry = (lookup(self.phase) * self.amp + click) * (elapsed * self.rise).min(1.);
            // A slightly detuned copy of the source swells behind the attack.
            let mut tail = 0.;
            if rack.rumble() > 0. {
                let swell = ((elapsed / self.src.rate - 0.032) * 16.).clamp(0., 1.);
                let release = left as f32 / self.len as f32;
                tail = rack.rumble() * swell * release * lookup(self.tail_phase);
                self.tail_phase += self.tail_step;
                if self.tail_phase >= SIZE as f32 {
                    self.tail_phase -= SIZE as f32
                }
            }
            let dry = self.body.as_mut().map_or(dry, |eq| eq.process(dry));
            *v = rack.process(dry, self.gain, tail);
            self.phase += self
                .sweep
                .advance(self.index * factor + k, self.step + self.delta);
            if self.phase >= SIZE as f32 {
                self.phase -= SIZE as f32
            }
            self.delta *= self.bend;
            if self.delta < 1e-20 {
                self.delta = 0.
            }
            self.amp *= self.fall;
        }
        self.index += 1;
        rack.down(frame).clamp(-0.99, 0.99) * fade
    }
}
