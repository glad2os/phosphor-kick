use hound::{SampleFormat, WavReader, WavSpec, WavWriter};
use kick::{Params, Source, Voice};
use std::{error::Error, fs::File, hint::black_box, io::BufWriter, path::PathBuf, time::Instant};
type Result<T> = std::result::Result<T, Box<dyn Error>>;
const HELP: &str = "kick synth [INPUT.wav] [-o kick.wav]
kick generate [INPUT.wav] [-o DIRECTORY] [--count 16] [--seed 42]
kick bench [INPUT.wav] [--count 5000]
Without INPUT.wav: sine + synthetic click, --rate 48000 (8000..384000 Hz).
--dna and --position require INPUT.wav. --click 0 disables the click.
Options (numeric): --start-freq 230 --end-freq 48 --pitch-decay 55ms
  --decay 400ms --click 0.35 --drive 3db --dna 1 --position 0
  --sub-drive 0..30 (enables split, --drive controls upper band)
  --crossover 60..500 (Hz, default 140, requires --sub-drive)
  --asymmetry -1..1 --rumble 0..1 --transient -18..18 (dB)
  --oversample 1|2|4 --bpm 30..400 [--beats 0.125..2, default 1]
  --bpm replaces --decay and keeps generated lengths fixed.
  --pitch 0:300,8:125,32:55 (2..8 ms:Hz points, replaces frequency/sweep flags)
  --phase 0..360 (degrees) --body-db -18..18 [--body-hz 40..400]
  --layer FILE.wav [--layer-gain 0..2] [--layer-ms 1..150]
  --bass-cut 1..5000 (ms) [--bass-hz 50..500]
Generate keeps custom pitch points fixed. Otherwise it varies pitch, sweep, length and click around these settings.
Output is mono float WAV at source rate. Existing files are protected.";
fn read(path: &str) -> Result<(Vec<f32>, u32)> {
    let mut reader = WavReader::open(path)?;
    let s = reader.spec();
    if s.channels == 0 || s.bits_per_sample == 0 || s.bits_per_sample > 32 {
        return Err("unsupported WAV".into());
    }
    let mut mono = Vec::new();
    let mut push = |i: usize, v: f32| {
        if i.is_multiple_of(s.channels as usize) {
            mono.push(0.)
        }
        *mono.last_mut().unwrap() += v / s.channels as f32;
    };
    match s.sample_format {
        SampleFormat::Float => {
            for (i, v) in reader.samples::<f32>().enumerate() {
                push(i, v?)
            }
        }
        SampleFormat::Int => {
            for (i, v) in reader.samples::<i32>().enumerate() {
                push(i, v? as f32)
            }
        }
    }
    Ok((mono, s.sample_rate))
}
fn run() -> Result<()> {
    let mut args = std::env::args().skip(1);
    let cmd = args.next().unwrap_or_default();
    if matches!(cmd.as_str(), "" | "-h" | "--help") {
        println!("{HELP}");
        return Ok(());
    }
    let mut count: usize = match cmd.as_str() {
        "synth" => 1,
        "generate" => 16,
        "bench" => 5000,
        _ => return Err(HELP.into()),
    };
    let mut args = args.peekable();
    let path = args.next_if(|v| !v.starts_with('-'));
    let mut synth_rate: Option<u32> = None;
    let mut analysis = false;
    let mut out = PathBuf::from(if cmd == "generate" {
        "kicks"
    } else {
        "kick.wav"
    });
    let mut p = Params::default();
    let (mut seed, mut dna, mut pos) = (42u64, 1., 0.);
    let (mut bpm, mut beats) = (None, None);
    let mut decay = false;
    let mut crossover = false;
    let mut simple = false;
    let (mut layer, mut layer_gain, mut layer_ms) = (None, None, None);
    let (mut body_hz, mut bass_hz) = (false, false);
    while let Some(key) = args.next() {
        let v = args.next().ok_or("missing value")?;
        simple |= matches!(
            key.as_str(),
            "--start-freq" | "--end-freq" | "--pitch-decay"
        );
        analysis |= matches!(key.as_str(), "--dna" | "--position");
        match key.as_str() {
            "--rate" => synth_rate = Some(v.parse()?),
            "--pitch" => {
                let pts = v
                    .split(',')
                    .map(|pair| -> Result<_> {
                        let (t, h) = pair.split_once(':').ok_or("expected ms:Hz")?;
                        Ok((t.parse()?, h.parse()?))
                    })
                    .collect::<Result<Vec<_>>>()?;
                p.pitch = kick::Pitch::new(&pts)?;
            }
            "--phase" => p.phase_deg = v.parse()?,
            "--layer" => layer = Some(v),
            "--layer-gain" => layer_gain = Some(v.parse()?),
            "--layer-ms" => layer_ms = Some(v.trim_end_matches("ms").parse()?),
            "--body-db" => p.body_db = v.trim_end_matches("db").parse()?,
            "--body-hz" => {
                body_hz = true;
                p.body_hz = v.parse()?
            }
            "--bass-cut" => p.bass_cut_ms = Some(v.trim_end_matches("ms").parse()?),
            "--bass-hz" => {
                bass_hz = true;
                p.bass_hz = v.parse()?
            }
            "-o" if cmd != "bench" => out = v.into(),
            "--count" if cmd != "synth" => count = v.parse()?,
            "--seed" if cmd == "generate" => seed = v.parse()?,
            "--dna" => dna = v.parse()?,
            "--position" => pos = v.parse()?,
            "--start-freq" => p.start = v.parse()?,
            "--end-freq" => p.end = v.parse()?,
            "--pitch-decay" => p.sweep_ms = v.trim_end_matches("ms").parse()?,
            "--decay" => {
                decay = true;
                p.decay_ms = v.trim_end_matches("ms").parse()?
            }
            "--bpm" => bpm = Some(v.parse()?),
            "--beats" => beats = Some(v.parse()?),
            "--sub-drive" => p.effects.sub_drive_db = Some(v.trim_end_matches("db").parse()?),
            "--crossover" => {
                crossover = true;
                p.effects.crossover = v.parse()?
            }
            "--asymmetry" => p.effects.asymmetry = v.parse()?,
            "--rumble" => p.effects.rumble = v.parse()?,
            "--transient" => p.effects.transient_db = v.trim_end_matches("db").parse()?,
            "--oversample" => p.effects.oversample = v.parse()?,
            "--drive" => p.drive_db = v.trim_end_matches("db").parse()?,
            "--click" => p.click = v.parse()?,
            _ => return Err(format!("unknown option {key}").into()),
        }
    }
    if simple && p.pitch.end().is_some() {
        return Err("--pitch replaces --start-freq, --end-freq and --pitch-decay".into());
    }
    if layer.is_none() && (layer_gain.is_some() || layer_ms.is_some()) {
        return Err("layer options require --layer".into());
    }
    if body_hz && p.body_db == 0. {
        return Err("--body-hz requires nonzero --body-db".into());
    }
    if bass_hz && p.bass_cut_ms.is_none() {
        return Err("--bass-hz requires --bass-cut".into());
    }
    if crossover && p.effects.sub_drive_db.is_none() {
        return Err("--crossover requires --sub-drive".into());
    }
    if beats.is_some() && bpm.is_none() {
        return Err("--beats requires --bpm".into());
    }
    if decay && bpm.is_some() {
        return Err("choose --decay or --bpm".into());
    }
    p.sync = bpm.map(|v| (v, beats.unwrap_or(1.)));
    if !(1..=100000).contains(&count) {
        return Err("count must be 1..100000".into());
    }
    if path.is_none() && analysis {
        return Err("--dna and --position require an input WAV".into());
    }
    if path.is_some() && synth_rate.is_some() {
        return Err("--rate is for synthesis without an input WAV".into());
    }
    let input = path.as_deref().map(read).transpose()?;
    let rate = input
        .as_ref()
        .map_or(synth_rate.unwrap_or(48000), |(_, r)| *r);
    let layer_data = layer.as_deref().map(read).transpose()?;
    let start = Instant::now();
    let mut src = match &input {
        Some((samples, _)) => Source::new(samples, rate, pos, dna)?,
        None => Source::sine(rate)?,
    };
    if let Some((x, r)) = &layer_data {
        src.set_layer(x, *r, layer_gain.unwrap_or(0.5), layer_ms.unwrap_or(24.))?;
    }
    let prep = start.elapsed();
    let length = Voice::trigger(&src, p)?.remaining();
    if cmd == "bench" {
        let mut block = [0.; 128];
        let start = Instant::now();
        for _ in 0..count {
            let mut voice = Voice::trigger(&src, black_box(p))?;
            while voice.remaining() > 0 {
                voice.render(&mut block);
                black_box(&block);
            }
        }
        let secs = start.elapsed().as_secs_f64();
        let audio = length as f64 * count as f64 / rate as f64;
        println!(
            "prepare {prep:?}, {count} hits at {rate} Hz in {secs:.4}s, {:.2} us/hit, {:.0}x realtime, {:.3}% of one core (wall time estimate)",
            secs * 1e6 / count as f64,
            audio / secs,
            100. * secs / audio
        );
        return Ok(());
    }
    let mut random = || {
        seed = seed
            .wrapping_mul(6364136223846793005)
            .wrapping_add(1442695040888963407);
        (seed >> 40) as f32 / 8388608. - 1.
    };
    if cmd == "generate" {
        std::fs::create_dir_all(&out)?
    }
    let spec = WavSpec {
        channels: 1,
        sample_rate: rate,
        bits_per_sample: 32,
        sample_format: SampleFormat::Float,
    };
    let mut block = [0.; 512];
    for i in 1..=count {
        let mut q = p;
        let file = if cmd == "generate" {
            q.end = (p.end * (1. + 0.15 * random())).clamp(20., 200.);
            q.start = (p.start * (1. + 0.32 * random()))
                .clamp(q.end, 800f32.min(rate as f32 / 32. - 0.01));
            q.sweep_ms = (p.sweep_ms * (1. + 0.55 * random())).clamp(1., 1000.);
            q.decay_ms = (p.decay_ms * (1. + 0.35 * random())).clamp(20., 5000.);
            q.click = (p.click * (1. + 0.65 * random())).min(2.);
            out.join(format!("kick-{i:03}.wav"))
        } else {
            out.clone()
        };
        let mut voice = Voice::trigger(&src, q)?;
        let duration = voice.remaining() as f32 * 1000. / rate as f32;
        let handle = File::create_new(&file).map_err(|e| format!("{}: {e}", file.display()))?;
        let mut writer = WavWriter::new(BufWriter::new(handle), spec)?;
        while voice.remaining() > 0 {
            let n = block.len().min(voice.remaining());
            voice.render(&mut block[..n]);
            for &v in &block[..n] {
                writer.write_sample(v)?
            }
        }
        writer.finalize()?;
        println!(
            "{}  {:.1} Hz  {:.0} ms",
            file.display(),
            q.pitch.end().unwrap_or(q.end),
            duration
        );
    }
    Ok(())
}
fn main() {
    if let Err(e) = run() {
        eprintln!("kick: {e}");
        std::process::exit(1)
    }
}
