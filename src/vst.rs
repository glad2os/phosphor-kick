//! Private C ABI for the JUCE wrapper. Each handle is single-threaded.
//! Only construction/destruction (including sample decoding) may allocate.
use super::{Effects, Params, Pitch, Source, SourceRef, Voice};
use std::{io::Cursor, slice, sync::Arc};

struct Engine {
    source: Arc<Source>,
    voice: Option<Voice<'static>>,
    gain: f32,
    last: f32,
    carry: f32,
    fade: f32,
}

fn wav(bytes: &[u8], rate: u32) -> Option<Vec<f32>> {
    let mut r = hound::WavReader::new(Cursor::new(bytes)).ok()?;
    let spec = r.spec();
    let n = spec.channels as usize;
    if !(1..=16).contains(&n) || !(8000..=384000).contains(&spec.sample_rate) {
        return None;
    }
    let mut mono = Vec::new();
    let mut push = |i: usize, x: f32| {
        if i.is_multiple_of(n) {
            mono.push(0.)
        }
        *mono.last_mut().unwrap() += x / n as f32;
    };
    match spec.sample_format {
        hound::SampleFormat::Float => {
            for (i, x) in r.samples::<f32>().enumerate() {
                push(i, x.ok()?)
            }
        }
        hound::SampleFormat::Int => {
            for (i, x) in r.samples::<i32>().enumerate() {
                push(i, x.ok()? as f32)
            }
        }
    }
    if spec.sample_rate == rate {
        return Some(mono);
    }
    let ratio = spec.sample_rate as f64 / rate as f64;
    let len = ((mono.len() as f64 / ratio) as usize).min(rate as usize * 30);
    Some(
        (0..len)
            .map(|i| {
                let pos = i as f64 * ratio;
                let j = pos as usize;
                let a = mono[j];
                a + (mono.get(j + 1).copied().unwrap_or(a) - a) * pos.fract() as f32
            })
            .collect(),
    )
}
fn make(rate: u32, main: &[u8], layer: &[u8]) -> Option<Engine> {
    if !(8000..=384000).contains(&rate) {
        return None;
    }
    let mut src = if main.is_empty() {
        Source::sine(rate).ok()?
    } else {
        Source::new(&wav(main, rate)?, rate, 0., 1.).ok()?
    };
    if !layer.is_empty() {
        src.set_layer(&wav(layer, rate)?, rate, 0.55, 24.).ok()?;
    }
    Some(Engine {
        source: Arc::new(src),
        voice: None,
        gain: 0.,
        last: 0.,
        carry: 0.,
        fade: 0.,
    })
}
#[unsafe(no_mangle)]
unsafe extern "C" fn pk_new(
    rate: u32,
    a: *const u8,
    n: usize,
    b: *const u8,
    m: usize,
) -> *mut Engine {
    // The host keeps both byte arrays alive for the duration of this call.
    let bytes = |p, len| {
        if len == 0 {
            &[][..]
        } else {
            unsafe { slice::from_raw_parts(p, len) }
        }
    };
    std::panic::catch_unwind(|| make(rate, bytes(a, n), bytes(b, m)))
        .ok()
        .flatten()
        .map_or(std::ptr::null_mut(), |e| Box::into_raw(Box::new(e)))
}
#[unsafe(no_mangle)]
unsafe extern "C" fn pk_free(e: *mut Engine) {
    if !e.is_null() {
        drop(unsafe { Box::from_raw(e) })
    }
}
#[unsafe(no_mangle)]
extern "C" fn pk_reset(e: &mut Engine) {
    e.voice = None;
    e.last = 0.;
    e.fade = 0.;
}
#[unsafe(no_mangle)]
extern "C" fn pk_hit(e: &mut Engine, v: &[f32; 24], bpm: f32, velocity: f32) -> usize {
    // Order matches the three parameter pages in Plugin.cpp.
    let hz = |x: f32| x.min(e.source.rate / 32. - 0.1);
    let Ok(pitch) = Pitch::new(&[
        (0., hz(v[0])),
        (v[4] * v[14] / 100., hz(v[1])),
        (v[4] * v[15] / 100., hz(v[2])),
        (v[4], v[3]),
    ]) else {
        return 0;
    };
    let p = Params {
        pitch,
        decay_ms: v[5],
        click: v[6],
        phase_deg: v[8],
        body_hz: v[9],
        body_db: v[10],
        bass_cut_ms: (v[11] > 0.).then_some(v[11]),
        bass_hz: v[12],
        drive_db: v[17],
        sync: (v[22] > 0.5).then_some((bpm.clamp(30., 400.), v[23])),
        effects: Effects {
            sub_drive_db: Some(v[16]),
            crossover: v[18],
            asymmetry: v[19],
            rumble: v[20],
            transient_db: v[13],
            oversample: match v[21] as i32 {
                0 => 1,
                1 => 2,
                _ => 4,
            },
        },
        ..Default::default()
    };
    e.voice = Voice::start(SourceRef::Shared(e.source.clone()), p).ok();
    e.carry = e.last;
    e.fade = 1.;
    e.gain = velocity * super::fx::db(v[7]);
    e.voice.as_ref().map_or(0, Voice::remaining)
}
#[unsafe(no_mangle)]
unsafe extern "C" fn pk_render(e: &mut Engine, out: *mut f32, len: usize) {
    let out = unsafe { slice::from_raw_parts_mut(out, len) };
    let Some(voice) = &mut e.voice else {
        out.fill(0.);
        return;
    };
    voice.render(out);
    for v in out {
        *v = (*v * e.gain + e.carry * e.fade).clamp(-1., 1.);
        e.fade = (e.fade - 1000. / e.source.rate).max(0.);
        e.last = *v;
    }
    if voice.remaining() == 0 {
        e.voice = None;
    }
}
