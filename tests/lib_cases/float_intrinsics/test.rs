// Drives the float intrinsics in `source.rs`. The reference is the same
// operation compiled by the LLVM backend, which calls the same libm, so
// results have to match bit for bit (NaNs only have to be NaN).

extern "Rust" {
  fn sqrt_f32(a: f32) -> f32;
  fn abs_f32(a: f32) -> f32;
  fn sin_f32(a: f32) -> f32;
  fn cos_f32(a: f32) -> f32;
  fn exp_f32(a: f32) -> f32;
  fn exp2_f32(a: f32) -> f32;
  fn ln_f32(a: f32) -> f32;
  fn log2_f32(a: f32) -> f32;
  fn log10_f32(a: f32) -> f32;
  fn ceil_f32(a: f32) -> f32;
  fn floor_f32(a: f32) -> f32;
  fn trunc_f32(a: f32) -> f32;
  fn round_f32(a: f32) -> f32;
  fn round_ties_even_f32(a: f32) -> f32;
  fn powf_f32(a: f32, b: f32) -> f32;
  fn powi_f32(a: f32, n: i32) -> f32;
  fn copysign_f32(a: f32, b: f32) -> f32;
  fn fma_f32(a: f32, b: f32, c: f32) -> f32;
  fn chain_f32(a: f32, b: f32) -> f32;
  fn sqrt_f64(a: f64) -> f64;
  fn abs_f64(a: f64) -> f64;
  fn sin_f64(a: f64) -> f64;
  fn cos_f64(a: f64) -> f64;
  fn exp_f64(a: f64) -> f64;
  fn exp2_f64(a: f64) -> f64;
  fn ln_f64(a: f64) -> f64;
  fn log2_f64(a: f64) -> f64;
  fn log10_f64(a: f64) -> f64;
  fn ceil_f64(a: f64) -> f64;
  fn floor_f64(a: f64) -> f64;
  fn trunc_f64(a: f64) -> f64;
  fn round_f64(a: f64) -> f64;
  fn round_ties_even_f64(a: f64) -> f64;
  fn powf_f64(a: f64, b: f64) -> f64;
  fn powi_f64(a: f64, n: i32) -> f64;
  fn copysign_f64(a: f64, b: f64) -> f64;
  fn fma_f64(a: f64, b: f64, c: f64) -> f64;
  fn chain_f64(a: f64, b: f64) -> f64;
}

macro_rules! same {
  ($t:ty, $got:expr, $exp:expr, $($msg:tt)*) => {{
    let (g, e): ($t, $t) = ($got, $exp);
    assert!((g.is_nan() && e.is_nan()) || g.to_bits() == e.to_bits(), "{}: got {:?}, expected {:?}", format!($($msg)*), g, e);
  }};
}

// powi may be expanded differently, allow a few ulp.
macro_rules! close {
  ($t:ty, $got:expr, $exp:expr, $($msg:tt)*) => {{
    let (g, e): ($t, $t) = ($got, $exp);
    let ok = (g.is_nan() && e.is_nan()) || g == e || ((g - e).abs() <= e.abs() * (8.0 * <$t>::EPSILON));
    assert!(ok, "{}: got {:?}, expected {:?}", format!($($msg)*), g, e);
  }};
}

fn check_f32() {
  let vals: [f32; 22] = [0.0, -0.0, 0.5, -0.5, 1.0, -1.0, 1.5, 2.5, -2.5, 3.7, -3.7, 10.0, 1e-30, 1e30, 123.456, -98765.4321,
    f32::MIN_POSITIVE, f32::MAX, f32::INFINITY, f32::NEG_INFINITY, f32::NAN, std::f32::consts::PI];
  for &a in &vals {
    unsafe {
      same!(f32, sqrt_f32(a), a.sqrt(), "sqrt_f32({:?})", a);
      same!(f32, abs_f32(a), a.abs(), "abs_f32({:?})", a);
      same!(f32, sin_f32(a), a.sin(), "sin_f32({:?})", a);
      same!(f32, cos_f32(a), a.cos(), "cos_f32({:?})", a);
      same!(f32, exp_f32(a), a.exp(), "exp_f32({:?})", a);
      same!(f32, exp2_f32(a), a.exp2(), "exp2_f32({:?})", a);
      same!(f32, ln_f32(a), a.ln(), "ln_f32({:?})", a);
      same!(f32, log2_f32(a), a.log2(), "log2_f32({:?})", a);
      same!(f32, log10_f32(a), a.log10(), "log10_f32({:?})", a);
      same!(f32, ceil_f32(a), a.ceil(), "ceil_f32({:?})", a);
      same!(f32, floor_f32(a), a.floor(), "floor_f32({:?})", a);
      same!(f32, trunc_f32(a), a.trunc(), "trunc_f32({:?})", a);
      same!(f32, round_f32(a), a.round(), "round_f32({:?})", a);
      same!(f32, round_ties_even_f32(a), a.round_ties_even(), "round_ties_even_f32({:?})", a);
      for &b in &vals {
        same!(f32, powf_f32(a, b), a.powf(b), "powf_f32({:?}, {:?})", a, b);
        same!(f32, copysign_f32(a, b), a.copysign(b), "copysign_f32({:?}, {:?})", a, b);
        same!(f32, chain_f32(a, b), a.sin() + b.cos() * (a.sin() * b.cos()).exp() + a.sqrt().floor(), "chain_f32({:?}, {:?})", a, b);
        for &c in &[0.0, -0.0, 1.0, -7.25, 1e-30] {
          same!(f32, fma_f32(a, b, c), a.mul_add(b, c), "fma_f32({:?}, {:?}, {:?})", a, b, c);
        }
      }
      for &n in &[0, 1, -1, 2, 3, -3, 7, 16, -16, 31, i32::MAX, i32::MIN] {
        close!(f32, powi_f32(a, n), a.powi(n), "powi_f32({:?}, {})", a, n);
      }
    }
  }
  // Sign bit handling of copysign / abs independent of libm.
  unsafe {
    assert_eq!(copysign_f32(3.0, -0.0).to_bits(), (-3.0 as f32).to_bits());
    assert_eq!(copysign_f32(-3.0, 0.0).to_bits(), (3.0 as f32).to_bits());
    assert!(copysign_f32(f32::NAN, -1.0).is_sign_negative());
    assert_eq!(abs_f32(-0.0).to_bits(), (0.0 as f32).to_bits());
    assert!(abs_f32(-f32::NAN).is_sign_positive());
    assert_eq!(round_ties_even_f32(2.5), 2.0);
    assert_eq!(round_ties_even_f32(3.5), 4.0);
    assert_eq!(round_f32(2.5), 3.0);
    assert_eq!(round_f32(-2.5), -3.0);
  }
}

fn check_f64() {
  let vals: [f64; 22] = [0.0, -0.0, 0.5, -0.5, 1.0, -1.0, 1.5, 2.5, -2.5, 3.7, -3.7, 10.0, 1e-30, 1e30, 123.456, -98765.4321,
    f64::MIN_POSITIVE, f64::MAX, f64::INFINITY, f64::NEG_INFINITY, f64::NAN, std::f64::consts::PI];
  for &a in &vals {
    unsafe {
      same!(f64, sqrt_f64(a), a.sqrt(), "sqrt_f64({:?})", a);
      same!(f64, abs_f64(a), a.abs(), "abs_f64({:?})", a);
      same!(f64, sin_f64(a), a.sin(), "sin_f64({:?})", a);
      same!(f64, cos_f64(a), a.cos(), "cos_f64({:?})", a);
      same!(f64, exp_f64(a), a.exp(), "exp_f64({:?})", a);
      same!(f64, exp2_f64(a), a.exp2(), "exp2_f64({:?})", a);
      same!(f64, ln_f64(a), a.ln(), "ln_f64({:?})", a);
      same!(f64, log2_f64(a), a.log2(), "log2_f64({:?})", a);
      same!(f64, log10_f64(a), a.log10(), "log10_f64({:?})", a);
      same!(f64, ceil_f64(a), a.ceil(), "ceil_f64({:?})", a);
      same!(f64, floor_f64(a), a.floor(), "floor_f64({:?})", a);
      same!(f64, trunc_f64(a), a.trunc(), "trunc_f64({:?})", a);
      same!(f64, round_f64(a), a.round(), "round_f64({:?})", a);
      same!(f64, round_ties_even_f64(a), a.round_ties_even(), "round_ties_even_f64({:?})", a);
      for &b in &vals {
        same!(f64, powf_f64(a, b), a.powf(b), "powf_f64({:?}, {:?})", a, b);
        same!(f64, copysign_f64(a, b), a.copysign(b), "copysign_f64({:?}, {:?})", a, b);
        same!(f64, chain_f64(a, b), a.sin() + b.cos() * (a.sin() * b.cos()).exp() + a.sqrt().floor(), "chain_f64({:?}, {:?})", a, b);
        for &c in &[0.0, -0.0, 1.0, -7.25, 1e-30] {
          same!(f64, fma_f64(a, b, c), a.mul_add(b, c), "fma_f64({:?}, {:?}, {:?})", a, b, c);
        }
      }
      for &n in &[0, 1, -1, 2, 3, -3, 7, 16, -16, 31, i32::MAX, i32::MIN] {
        close!(f64, powi_f64(a, n), a.powi(n), "powi_f64({:?}, {})", a, n);
      }
    }
  }
  // Sign bit handling of copysign / abs independent of libm.
  unsafe {
    assert_eq!(copysign_f64(3.0, -0.0).to_bits(), (-3.0 as f64).to_bits());
    assert_eq!(copysign_f64(-3.0, 0.0).to_bits(), (3.0 as f64).to_bits());
    assert!(copysign_f64(f64::NAN, -1.0).is_sign_negative());
    assert_eq!(abs_f64(-0.0).to_bits(), (0.0 as f64).to_bits());
    assert!(abs_f64(-f64::NAN).is_sign_positive());
    assert_eq!(round_ties_even_f64(2.5), 2.0);
    assert_eq!(round_ties_even_f64(3.5), 4.0);
    assert_eq!(round_f64(2.5), 3.0);
    assert_eq!(round_f64(-2.5), -3.0);
  }
}

fn main() {
  check_f32();
  check_f64();
}
