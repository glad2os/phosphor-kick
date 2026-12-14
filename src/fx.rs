use std::f32::consts::TAU;

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Effects {
    /// Some enables the crossover. Main drive then controls the upper band.
    pub sub_drive_db: Option<f32>,
    pub crossover: f32,
    pub asymmetry: f32,
    pub rumble: f32,
    pub transient_db: f32,
    pub oversample: usize,
}
impl Default for Effects {
    fn default() -> Self {
        Self {
            sub_drive_db: None,
            crossover: 140.,
            asymmetry: 0.,
            rumble: 0.,
            transient_db: 0.,
            oversample: 1,
        }
    }
}

pub(crate) fn db(x: f32) -> f32 {
    10f32.powf(x / 20.)
}
fn clip(x: f32) -> f32 {
    let x = x.clamp(-3., 3.);
    x * (27. + x * x) / (27. + 9. * x * x)
}

// Symmetric Blackman-windowed halfband FIR. Store the two phases separately.
// One phase has only its centre tap, the other has seven symmetric pairs.
#[derive(Default)]
struct Halfband {
    even: [f32; 14],
    odd: [f32; 7],
}
impl Halfband {
    fn pair(&mut self, a: f32, b: f32) -> f32 {
        self.even.copy_within(..13, 1);
        self.even[0] = a;
        let mut y = self.odd[6] * 0.5;
        self.odd.copy_within(..6, 1);
        self.odd[0] = b;
        for (i, c) in [
            0.31263623,
            -0.09010776,
            0.04010779,
            -0.017917197,
            0.007100923,
            -0.0022303062,
            0.0004103267,
        ]
        .iter()
        .enumerate()
        {
            y += c * (self.even[6 - i] + self.even[7 + i]);
        }
        y
    }
}

pub(crate) struct Rack {
    pub factor: usize,
    filters: [Halfband; 2],
    split: f32,
    low: [f32; 3],
    sub: Option<f32>,
    bias: f32,
    offset: f32,
    dc: f32,
    dc_coeff: f32,
    attack: f32,
    attack_decay: f32,
    rumble: f32,
}
impl Rack {
    pub fn new(f: Effects, rate: f32) -> Result<Self, &'static str> {
        if !matches!(f.oversample, 1 | 2 | 4)
            || !(-1.0..=1.).contains(&f.asymmetry)
            || !(0.0..=1.).contains(&f.rumble)
            || !(-18.0..=18.).contains(&f.transient_db)
            || !(60.0..=500.).contains(&f.crossover)
            || f.sub_drive_db.is_some_and(|v| !(0.0..=30.).contains(&v))
        {
            return Err("invalid FX parameters: see kick --help");
        }
        let r = rate * f.oversample as f32;
        let bias = f.asymmetry * 0.8;
        Ok(Self {
            factor: f.oversample,
            filters: Default::default(),
            split: 1. - (-TAU * f.crossover / r).exp(),
            low: [0.; 3],
            sub: f.sub_drive_db.map(db),
            bias,
            offset: clip(bias),
            dc: 0.,
            dc_coeff: 1. - (-TAU * 12. / r).exp(),
            attack: db(f.transient_db) - 1.,
            attack_decay: (-1. / (0.012 * r)).exp(),
            rumble: f.rumble,
        })
    }
    pub fn rumble(&self) -> f32 {
        self.rumble
    }
    pub fn process(&mut self, x: f32, gain: f32, tail: f32) -> f32 {
        let mut y = if let Some(sub) = self.sub {
            // Two high-pass stages before saturation reduce sub leakage.
            self.low[0] += self.split * (x - self.low[0]);
            let residual = x - self.low[0];
            self.low[1] += self.split * (residual - self.low[1]);
            let high = residual - self.low[1];
            let grit = clip(high * gain + self.bias) - self.offset;
            self.low[2] += self.split * (grit - self.low[2]);
            clip((x - high) * sub) + grit - self.low[2]
        } else {
            clip(x * gain + self.bias) - self.offset
        };
        self.dc += self.dc_coeff * (y - self.dc);
        y = (y - self.dc) * (1. + self.attack) + tail;
        self.attack *= self.attack_decay;
        if self.attack.abs() < 1e-20 {
            self.attack = 0.
        }
        // Reserve headroom for the decimator and soften combined peaks.
        if y.abs() > 0.65 {
            y.signum() * (0.65 + 0.29 * clip((y.abs() - 0.65) / 0.29))
        } else {
            y
        }
    }
    pub fn down(&mut self, x: [f32; 4]) -> f32 {
        match self.factor {
            4 => {
                let a = self.filters[0].pair(x[0], x[1]);
                let b = self.filters[0].pair(x[2], x[3]);
                self.filters[1].pair(a, b)
            }
            2 => self.filters[0].pair(x[0], x[1]),
            _ => x[0],
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn halfband_keeps_dc_and_rejects_stopband() {
        let mut f = Halfband::default();
        let mut g = Halfband::default();
        for i in 0..100 {
            let y = f.pair(1., 1.);
            let tone = |j| (TAU * 0.375 * (2 * i + j) as f32).sin();
            let z = g.pair(tone(0), tone(1));
            if i > 20 {
                assert!((y - 1.).abs() < 1e-5);
                assert!(z.abs() < 0.001);
            }
        }
    }
}
