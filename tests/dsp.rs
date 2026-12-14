use kick::{Params, Source, Voice};
fn source() -> Source {
    let x: Vec<_> = (0..480).map(|i| (i as f32 * 0.074).sin()).collect();
    Source::new(&x, 48000, 0., 1.).unwrap()
}
#[test]
fn blocks_and_limits() {
    let s = source();
    let mut full = vec![0.; 19200];
    Voice::trigger(&s, Params::default())
        .unwrap()
        .render(&mut full);
    let mut split = vec![1.; 19300];
    let mut v = Voice::trigger(&s, Params::default()).unwrap();
    for b in split.chunks_mut(73) {
        v.render(b)
    }
    assert_eq!(&split[..19200], full);
    assert!(split[19199..].iter().all(|&x| x == 0.));
    assert_eq!(full[0], 0.);
    assert!(full.iter().all(|x| x.abs() < 0.941));
    assert!(full.iter().any(|x| x.abs() > 0.5));
}
#[test]
fn fundamental() {
    let s = source();
    let mut buf = vec![0.; 19200];
    Voice::trigger(
        &s,
        Params {
            end: 50.,
            ..Default::default()
        },
    )
    .unwrap()
    .render(&mut buf);
    let crossings: Vec<_> = buf
        .windows(2)
        .enumerate()
        .skip(4800)
        .filter(|(_, w)| w[0] < 0. && w[1] >= 0.)
        .map(|(i, _)| i)
        .collect();
    assert!(crossings.len() >= 14);
    assert!(
        crossings
            .windows(2)
            .all(|p| (p[1] - p[0]).abs_diff(960) <= 1)
    );
}
#[test]
fn invalid_inputs() {
    assert!(Source::new(&[0.; 100], 48000, 0., 1.).is_err());
    assert!(Source::new(&[f32::NAN; 100], 48000, 0., 1.).is_err());
    assert!(
        Voice::trigger(
            &source(),
            Params {
                end: -1.,
                ..Default::default()
            }
        )
        .is_err()
    );
}
#[test]
fn seed_and_file_protection() {
    use std::{fs, process::Command};
    let dir = std::env::temp_dir().join(format!("kick-test-{}", std::process::id()));
    fs::create_dir(&dir).unwrap();
    let input = dir.join("input.wav");
    let mut w = hound::WavWriter::create(
        &input,
        hound::WavSpec {
            channels: 1,
            sample_rate: 44100,
            bits_per_sample: 16,
            sample_format: hound::SampleFormat::Int,
        },
    )
    .unwrap();
    for i in 0..500 {
        w.write_sample((i * 50) as i16).unwrap()
    }
    w.finalize().unwrap();
    let generate = |d: &str| {
        Command::new(env!("CARGO_BIN_EXE_kick"))
            .arg("generate")
            .arg(&input)
            .args(["--seed", "42", "--count", "2", "-o"])
            .arg(dir.join(d))
            .output()
            .unwrap()
            .status
            .success()
    };
    assert!(generate("a") && generate("b"));
    assert!(!generate("a"));
    let read = |name: &str| fs::read(dir.join(name)).unwrap();
    assert_eq!(read("a/kick-001.wav"), read("b/kick-001.wav"));
    assert_ne!(read("a/kick-001.wav"), read("a/kick-002.wav"));
    fs::remove_dir_all(dir).unwrap();
}

fn processed(fx: kick::Effects, chunk: usize) -> Vec<f32> {
    let s = source();
    let mut v = Voice::trigger(
        &s,
        Params {
            sync: Some((155., 0.9)),
            effects: fx,
            drive_db: 14.,
            ..Default::default()
        },
    )
    .unwrap();
    assert_eq!(v.remaining(), 16723);
    let mut buf = vec![0.; v.remaining() + 5];
    for block in buf.chunks_mut(chunk) {
        v.render(block)
    }
    assert_eq!(buf[0], 0.);
    assert!(buf[16722..].iter().all(|&x| x == 0.));
    assert!(buf.iter().all(|x| x.abs() <= 0.991));
    assert!(buf.iter().any(|x| x.abs() > 0.3));
    buf
}
#[test]
fn fx_block_invariance() {
    for oversample in [1, 2, 4] {
        let fx = kick::Effects {
            sub_drive_db: Some(2.),
            crossover: 150.,
            asymmetry: 0.4,
            rumble: 0.5,
            transient_db: 4.,
            oversample,
        };
        assert_eq!(processed(fx, 73), processed(fx, 20000));
    }
}
#[test]
fn controls_change_audio() {
    let base = kick::Effects {
        oversample: 2,
        ..Default::default()
    };
    let original = processed(base, 128);
    for fx in [
        kick::Effects {
            sub_drive_db: Some(1.),
            ..base
        },
        kick::Effects {
            rumble: 0.6,
            ..base
        },
        kick::Effects {
            asymmetry: -0.7,
            ..base
        },
        kick::Effects {
            transient_db: 5.,
            ..base
        },
        kick::Effects {
            oversample: 4,
            ..base
        },
    ] {
        assert_ne!(original, processed(fx, 128));
    }
}
#[test]
fn invalid_fx() {
    let s = source();
    for effects in [
        kick::Effects {
            oversample: 3,
            ..Default::default()
        },
        kick::Effects {
            rumble: f32::NAN,
            ..Default::default()
        },
        kick::Effects {
            asymmetry: -1.1,
            ..Default::default()
        },
    ] {
        assert!(
            Voice::trigger(
                &s,
                Params {
                    effects,
                    ..Default::default()
                }
            )
            .is_err()
        );
    }
    assert!(
        Voice::trigger(
            &s,
            Params {
                sync: Some((0., 1.)),
                ..Default::default()
            }
        )
        .is_err()
    );
}

#[test]
fn dnb_controls() {
    use kick::Pitch;
    let mut s = source();
    let render = |src: &Source, p: Params, n| {
        let mut v = Voice::trigger(src, p).unwrap();
        let mut buf = vec![0.; v.remaining() + 3];
        for b in buf.chunks_mut(n) {
            v.render(b)
        }
        assert!(buf.iter().all(|v| v.abs() < 1.));
        assert_eq!(buf[0], 0.);
        assert!(buf[buf.len() - 4..].iter().all(|v| *v == 0.));
        buf
    };
    let p = Params {
        pitch: Pitch::new(&[(0., 320.), (5., 120.), (17., 85.), (38., 50.)]).unwrap(),
        click: 0.,
        ..Default::default()
    };
    let raw = render(&s, p, 128);
    // Exclude the final fade to silence from the pitch measurement.
    let crossings: Vec<_> = raw[..18720]
        .windows(2)
        .enumerate()
        .skip(2400)
        .filter(|(_, w)| w[0] < 0. && w[1] >= 0.)
        .map(|(i, _)| i)
        .collect();
    assert!(
        crossings.len() > 12
            && crossings
                .windows(2)
                .all(|x| (x[1] - x[0]).abs_diff(960) <= 1)
    );
    for q in [
        Params {
            phase_deg: 90.,
            ..p
        },
        Params { body_db: 5., ..p },
        Params::default(),
    ] {
        assert_ne!(raw, render(&s, q, 128));
    }
    let cut = render(
        &s,
        Params {
            bass_cut_ms: Some(90.),
            ..p
        },
        128,
    );
    let power = |x: &[f32]| x[4800..9600].iter().map(|x| x * x).sum::<f32>();
    assert!(power(&cut) < 0.2 * power(&raw));
    s.set_layer(&[0.5; 2000], 44100, 0.6, 20.).unwrap();
    let mixed = render(&s, p, 128);
    assert_ne!(raw, mixed);
    assert_eq!(raw[960..], mixed[960..]);
    for oversample in [1, 2, 4] {
        let q = Params {
            phase_deg: 315.,
            body_db: 4.,
            bass_cut_ms: Some(130.),
            effects: kick::Effects {
                oversample,
                ..Default::default()
            },
            ..p
        };
        assert_eq!(render(&s, q, 57), render(&s, q, 20000));
    }
}
#[test]
fn reject_invalid_dnb_settings() {
    use kick::Pitch;
    for points in [
        &[(1., 200.), (5., 50.)],
        &[(0., 200.), (0., 50.)],
        &[(0., 200.), (1., f32::NAN)],
    ] {
        assert!(Pitch::new(points).is_err());
    }
    let mut s = source();
    assert!(s.set_layer(&[0.; 200], 48000, 1., 15.).is_err());
    for p in [
        Params {
            phase_deg: 361.,
            ..Default::default()
        },
        Params {
            body_db: 20.,
            ..Default::default()
        },
        Params {
            bass_cut_ms: Some(-1.),
            ..Default::default()
        },
    ] {
        assert!(Voice::trigger(&s, p).is_err());
    }
}

#[test]
fn no_input_cli() {
    use std::{fs, process::Command};
    let dir = std::env::temp_dir().join(format!("kick-sine-{}", std::process::id()));
    fs::create_dir(&dir).unwrap();
    let run = |args: &[&str]| {
        Command::new(env!("CARGO_BIN_EXE_kick"))
            .current_dir(&dir)
            .args(args)
            .output()
            .unwrap()
            .status
            .success()
    };
    assert!(run(&["synth"]));
    let mut wav = hound::WavReader::open(dir.join("kick.wav")).unwrap();
    assert_eq!(wav.spec().sample_rate, 48000);
    assert_eq!(wav.duration(), 19200);
    let x: Vec<_> = wav.samples::<f32>().map(Result::unwrap).collect();
    assert!(x.iter().all(|v| v.abs() < 1.) && x.iter().any(|v| v.abs() > 0.5));
    assert!(run(&["synth", "--click", "0", "-o", "dry.wav"]));
    let y: Vec<_> = hound::WavReader::open(dir.join("dry.wav"))
        .unwrap()
        .samples::<f32>()
        .map(Result::unwrap)
        .collect();
    assert_ne!(x, y);
    assert_eq!(x[576..], y[576..]);
    assert!(run(&["generate", "--rate", "44100", "--count", "2"]));
    assert_eq!(
        hound::WavReader::open(dir.join("kicks/kick-002.wav"))
            .unwrap()
            .spec()
            .sample_rate,
        44100
    );
    assert!(run(&["bench", "--count", "2"]));
    assert!(!run(&["synth", "--rate", "0", "-o", "bad.wav"]));
    assert!(!run(&["synth", "--dna", "0", "-o", "bad.wav"]));
    assert!(!run(&["synth", "missing.wav", "-o", "bad.wav"]));
    fs::remove_dir_all(dir).unwrap();
}
