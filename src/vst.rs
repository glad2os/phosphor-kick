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

// Generated from the same Parameters.def that defines Hit and specs in Kick.h.
include!(concat!(env!("OUT_DIR"), "/hit.rs"));
fn make(rate: u32, main: &[u8], layer: &[u8]) -> Option<Engine> {
    if !(8000..=384000).contains(&rate) {
        return None;
    }
    let mut src = if main.is_empty() {
        Source::sine(rate).ok()?
    } else {
        let (mono, sr) = super::read_mono(Cursor::new(main)).ok()?;
        let samples = if sr == rate {
            mono
        } else {
            super::resample(&mono, sr, rate, rate as usize * 30)
        };
        Source::new(&samples, rate, 0., 1.).ok()?
    };
    if !layer.is_empty() {
        let (mono, sr) = super::read_mono(Cursor::new(layer)).ok()?;
        src.set_layer(&mono, sr, 0.55, 24.).ok()?;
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
    e.carry = e.last;
    e.fade = if e.last == 0. { 0. } else { 1. };
}
#[unsafe(no_mangle)]
extern "C" fn pk_transfer(next: &mut Engine, old: &Engine) {
    next.last = old.last;
    pk_reset(next);
}
#[unsafe(no_mangle)]
extern "C" fn pk_hit(e: &mut Engine, v: &Hit, bpm: f32, velocity: f32, legacy_cut: bool) -> usize {
    let n = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        hit(e, v, bpm, velocity, legacy_cut)
    }))
    .unwrap_or(0);
    if n == 0 {
        pk_reset(e);
    }
    n
}
fn hit(e: &mut Engine, v: &Hit, bpm: f32, velocity: f32, legacy_cut: bool) -> usize {
    let hz = |x: f32| x.min(e.source.rate / 32. - 0.1);
    let Ok(pitch) = Pitch::new(&[
        (0., hz(v.start)),
        (v.sweep * v.point_a / 100., hz(v.punch)),
        (v.sweep * v.point_b / 100., hz(v.bend)),
        (v.sweep, v.end),
    ]) else {
        return 0;
    };
    let p = Params {
        pitch,
        decay_ms: v.length,
        click: v.click,
        phase_deg: v.phase,
        body_hz: v.body,
        body_db: v.boost,
        bass_cut_ms: (v.cut > 0.).then_some(v.cut),
        bass_hz: v.lowcut,
        drive_db: v.drive,
        sync: (v.sync > 0.5).then_some((bpm.clamp(30., 400.), v.beats)),
        effects: Effects {
            sub_drive_db: Some(v.sub),
            crossover: v.split,
            asymmetry: v.bias,
            rumble: v.rumble,
            transient_db: v.attack,
            oversample: match v.quality as i32 {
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
    if let Some(voice) = &mut e.voice {
        voice.legacy_cut = legacy_cut;
    }
    e.gain = velocity * super::fx::db(v.output);
    e.voice.as_ref().map_or(0, Voice::remaining)
}
#[unsafe(no_mangle)]
unsafe extern "C" fn pk_render(e: &mut Engine, out: *mut f32, len: usize) {
    let out = unsafe { slice::from_raw_parts_mut(out, len) };
    if std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| render(e, out))).is_err() {
        pk_reset(e);
        out.fill(0.);
    }
}
fn render(e: &mut Engine, out: &mut [f32]) {
    if let Some(voice) = &mut e.voice {
        voice.render(out);
        if voice.remaining() == 0 {
            e.voice = None;
        }
    } else {
        out.fill(0.);
        if e.fade == 0. {
            return;
        }
    }
    for v in out {
        *v = (*v * e.gain + e.carry * e.fade).clamp(-1., 1.);
        e.fade = (e.fade - 1000. / e.source.rate).max(0.);
        e.last = *v;
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn reset_transfer_and_failed_hit_fade_to_silence() {
        let mut old = make(48000, &[], &[]).unwrap();
        old.last = 0.75;
        for action in 0..3 {
            let mut e = make(48000, &[], &[]).unwrap();
            e.last = old.last;
            match action {
                0 => pk_reset(&mut e),
                1 => {
                    e.last = 0.;
                    pk_transfer(&mut e, &old);
                }
                _ => assert_eq!(pk_hit(&mut e, &Hit::default(), 120., 1., false), 0),
            }
            let mut out = [0.; 64];
            render(&mut e, &mut out[..16]);
            render(&mut e, &mut out[16..]);
            assert_eq!(out[0], 0.75);
            assert!(out.windows(2).all(|p| p[0] >= p[1] && p[0] - p[1] < 0.017));
            assert_eq!(out[49], 0.);
        }
    }
}
