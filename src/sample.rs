//! Offline preparation only. No filter design or analysis on MIDI hits.
use std::{error::Error, f64::consts::PI, io::Read};

pub fn read_mono(input: impl Read) -> Result<(Vec<f32>, u32), Box<dyn Error>> {
    let mut r = hound::WavReader::new(input)?;
    let spec = r.spec();
    let channels = spec.channels as usize;
    if !(1..=16).contains(&channels)
        || !(8000..=384000).contains(&spec.sample_rate)
        || !(1..=32).contains(&spec.bits_per_sample)
    {
        return Err("unsupported WAV".into());
    }
    let mut mono = Vec::new();
    let mut push = |i: usize, x: f32| {
        if i.is_multiple_of(channels) {
            mono.push(0.);
        }
        *mono.last_mut().unwrap() += x / channels as f32;
    };
    match spec.sample_format {
        hound::SampleFormat::Float => {
            for (i, x) in r.samples::<f32>().enumerate() {
                push(i, x?);
            }
        }
        hound::SampleFormat::Int => {
            for (i, x) in r.samples::<i32>().enumerate() {
                push(i, x? as f32);
            }
        }
    }
    if mono.iter().any(|x| !x.is_finite()) {
        return Err("non-finite sample".into());
    }
    Ok((mono, spec.sample_rate))
}

// Blackman-windowed sinc, centred at each output time. Cache fractional
// kernels lazily and widen the low pass in time when downsampling.
pub(super) fn resample(x: &[f32], from: u32, to: u32, limit: usize) -> Vec<f32> {
    let n = ((x.len() as u64 * to as u64 / from as u64) as usize).min(limit);
    if from == to {
        return x[..n].to_vec();
    }
    const PHASES: usize = 512;
    let cutoff = (to as f64 / from as f64).min(1.) * 0.94;
    let radius = (24. / cutoff).ceil() as usize;
    let mut kernels = vec![Vec::new(); PHASES + 1];
    (0..n)
        .map(|i| {
            let pos = i as f64 * from as f64 / to as f64;
            let center = pos as usize;
            let phase = (pos.fract() * PHASES as f64).round() as usize;
            let taps = &mut kernels[phase];
            if taps.is_empty() {
                for j in 0..2 * radius {
                    let t = (j + 1) as f64 - radius as f64 - phase as f64 / PHASES as f64;
                    let w = PI * t / radius as f64;
                    let s = PI * t * cutoff;
                    let sinc = if s == 0. { 1. } else { s.sin() / s };
                    taps.push(
                        (cutoff * sinc * (0.42 + 0.5 * w.cos() + 0.08 * (2. * w).cos())) as f32,
                    );
                }
            }
            let start = (center + 1).saturating_sub(radius);
            let skip = radius.saturating_sub(center + 1);
            x[start..]
                .iter()
                .zip(&taps[skip..])
                .map(|(v, c)| v * c)
                .sum()
        })
        .collect()
}

// Search 30..500 Hz after the click. Use the first strong local peak to
// avoid octave drops. Short or noisy recordings retain the spectral fallback.
pub(super) fn cycle(x: &[f32], rate: usize) -> Option<(usize, usize)> {
    let start = rate / 50;
    let tail = x.get(start..)?;
    let step = (rate / 8000).max(1);
    let max_lag = (rate / 30).min(tail.len() / 2) / step;
    let min_lag = rate / 500 / step;
    if max_lag <= min_lag + 1 {
        return None;
    }
    let n = (tail.len() / step - max_lag).min(rate / 25 / step);
    let y: Vec<f64> = tail
        .chunks_exact(step)
        .take(n + max_lag)
        .map(|v| v.iter().map(|&a| a as f64).sum::<f64>())
        .collect();
    let mean = y.iter().sum::<f64>() / y.len() as f64;
    let corr: Vec<_> = (0..=max_lag)
        .map(|lag| {
            let (mut aa, mut ab, mut bb) = (0., 0., 0.);
            for i in 0..n {
                let a = y[i] - mean;
                let b = y[i + lag] - mean;
                aa += a * a;
                ab += a * b;
                bb += b * b;
            }
            ab / (aa * bb).sqrt().max(1e-18)
        })
        .collect();
    let peak = corr[min_lag..].iter().copied().fold(0., f64::max);
    let i = (min_lag..max_lag).find(|&i| {
        corr[i] >= (peak * 0.96).max(0.75) && corr[i] > corr[i - 1] && corr[i] >= corr[i + 1]
    })?;
    let offset = 0.5 * (corr[i - 1] - corr[i + 1]) / (corr[i - 1] - 2. * corr[i] + corr[i + 1]);
    Some((start, ((i as f64 + offset) * step as f64).round() as usize))
}

#[cfg(test)]
mod tests {
    use super::*;
    fn tone(hz: f64) -> Vec<f32> {
        (0..9600)
            .map(|i| (2. * PI * hz * i as f64 / 96000.).sin() as f32)
            .collect()
    }
    #[test]
    fn rejects_foldover() {
        for (freq, pass) in [(1000., true), (30000., false)] {
            let out = resample(&tone(freq), 96000, 44100, 5000);
            let peak = super::super::peak(&out[100..4300]);
            assert!(if pass { peak > 0.99 } else { peak < 0.001 });
        }
    }
    #[test]
    fn detects_bass() {
        for hz in [50., 73., 180.] {
            assert!(
                cycle(&tone(hz), 96000)
                    .unwrap()
                    .1
                    .abs_diff((96000. / hz).round() as usize)
                    <= 1
            );
        }
        assert_eq!(cycle(&[0.; 5000], 48000), None);
    }
}
