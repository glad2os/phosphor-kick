use std::f32::consts::PI;

#[derive(Clone, Copy, Debug, Default)]
pub struct Pitch {
    points: [(f32, f32); 8],
    count: usize,
}
impl Pitch {
    /// Absolute (milliseconds, Hz). The last frequency is held.
    pub fn new(points: &[(f32, f32)]) -> Result<Self, &'static str> {
        if !(2..=8).contains(&points.len())
            || points[0].0 != 0.
            || points.windows(2).any(|p| p[1].0 <= p[0].0)
            || points
                .iter()
                .any(|&(t, h)| !(0.0..=5000.).contains(&t) || !(20.0..=800.).contains(&h))
        {
            return Err("pitch requires 2..8 ascending times from 0 to 5000 ms, 20..800 Hz");
        }
        let mut result = Self::default();
        result.points[..points.len()].copy_from_slice(points);
        result.count = points.len();
        Ok(result)
    }
    pub fn end(&self) -> Option<f32> {
        self.count.checked_sub(1).map(|i| self.points[i].1)
    }
}
#[derive(Default)]
pub(crate) struct Sweep {
    segments: [(usize, f32, f32); 8],
    next: usize,
    count: usize,
}
impl Sweep {
    pub fn new(p: Pitch, rate: f32, factor: f32, unit: f32) -> Result<Self, &'static str> {
        let mut s = Self {
            count: p.count,
            ..Default::default()
        };
        for (i, &(t, h)) in p.points[..p.count].iter().enumerate() {
            let index = (t * rate * factor / 1000.).round() as usize;
            if h * super::H as f32 >= rate * 0.5 {
                return Err("pitch must be below sample rate / 32");
            }
            if i > 0 {
                let last = &mut s.segments[i - 1];
                if index <= last.0 {
                    return Err("pitch points too close for sample rate");
                }
                last.2 = (h * unit - last.1) / (index - last.0) as f32;
            }
            s.segments[i] = (index, h * unit, 0.);
        }
        Ok(s)
    }
    #[inline]
    pub fn advance(&mut self, index: usize, default: f32) -> f32 {
        if self.count == 0 {
            return default;
        }
        if self.next < self.count && index == self.segments[self.next].0 {
            self.next += 1;
        }
        let (start, step, slope) = self.segments[self.next - 1];
        step + slope * (index - start) as f32
    }
}

// Peaking EQ using a topology-preserving state variable filter, Q = 1.
pub(crate) struct Body {
    g: f32,
    k: f32,
    a: f32,
    mix: f32,
    s1: f32,
    s2: f32,
}
impl Body {
    pub fn new(hz: f32, db: f32, rate: f32) -> Self {
        let gain = 10f32.powf(db / 40.);
        let g = (PI * hz / rate).tan();
        let k = 1. / gain;
        Self {
            g,
            k,
            a: 1. / (1. + g * (g + k)),
            mix: gain - k,
            s1: 0.,
            s2: 0.,
        }
    }
    pub fn process(&mut self, x: f32) -> f32 {
        let hp = (x - (self.g + self.k) * self.s1 - self.s2) * self.a;
        let bp = self.s1 + self.g * hp;
        self.s1 = bp + self.g * hp;
        self.s2 += 2. * self.g * bp;
        x + self.mix * bp
    }
}

// Fade from full range to a two-pole high-pass in the last 20 ms of bass.
pub(crate) struct Cut {
    end: f32,
    speed: f32,
    coeff: f32,
    states: [f32; 2],
}
impl Cut {
    pub fn new(ms: f32, hz: f32, rate: f32) -> Self {
        Self {
            end: ms * rate / 1000.,
            speed: 1000. / (rate * ms.min(20.)),
            coeff: 1. - (-2. * PI * hz / rate).exp(),
            states: [0.; 2],
        }
    }
    pub fn process(&mut self, x: f32, index: usize) -> f32 {
        let mut high = x;
        for state in &mut self.states {
            *state += self.coeff * (high - *state);
            high -= *state;
        }
        let wet = 1. - ((self.end - index as f32) * self.speed).clamp(0., 1.);
        x + (high - x) * wet
    }
}
