// Drives the vector functions in `source.rs`. Every result is compared
// against a lane-by-lane scalar reference computed here.

use std::convert::TryInto;
use std::fmt::Debug;

extern "Rust" {
  fn fma_f32x4(a: [f32; 4], b: [f32; 4], c: [f32; 4]) -> [f32; 4];
  fn fma_f64x2(a: [f64; 2], b: [f64; 2], c: [f64; 2]) -> [f64; 2];
  fn fma_f32x8(a: [f32; 8], b: [f32; 8], c: [f32; 8]) -> [f32; 8];
  fn sqrt_f32x4(a: [f32; 4]) -> [f32; 4];
  fn sqrt_f64x4(a: [f64; 4]) -> [f64; 4];
  fn abs_f64x2(a: [f64; 2]) -> [f64; 2];
  fn copysign_f32x4(a: [f32; 4], b: [f32; 4]) -> [f32; 4];
  fn min_f64x2(a: [f64; 2], b: [f64; 2]) -> [f64; 2];
  fn max_f64x2(a: [f64; 2], b: [f64; 2]) -> [f64; 2];
  fn neg_f64x2(a: [f64; 2]) -> [f64; 2];
  fn neg_i8x16(a: [i8; 16]) -> [i8; 16];

  fn reduce_product_f32x4(a: [f32; 4]) -> f32;
  fn reduce_sum_f64x4(a: [f64; 4]) -> f64;
  fn reduce_min_f64x2(a: [f64; 2]) -> f64;
  fn reduce_max_i64x2(a: [i64; 2]) -> i64;
  fn reduce_product_i32x4(a: [i32; 4]) -> i32;

  fn extract_const_u32x4(a: [u32; 4]) -> u32;
  fn insert_const_u32x4(a: [u32; 4], x: u32) -> [u32; 4];
  fn extract_dyn_u16x8(a: [u16; 8], i: u32) -> u16;
  fn insert_dyn_u16x8(a: [u16; 8], i: u32, x: u16) -> [u16; 8];
  fn extract_f64x2(a: [f64; 2], i: u32) -> f64;

  fn select_bitmask_i32x4(m: u8, a: [i32; 4], b: [i32; 4]) -> [i32; 4];
  fn select_bitmask_u16x8(m: u8, a: [u16; 8], b: [u16; 8]) -> [u16; 8];
  fn select_f32x4(m: [bool; 4], a: [f32; 4], b: [f32; 4]) -> [f32; 4];

  fn masked_load_i32x4(s: &[i32], or: [i32; 4]) -> [i32; 4];
  fn masked_store_i32x4(s: &mut [i32], v: [i32; 4]);
  fn masked_store_sel_f32x4(s: &mut [f32], v: [f32; 4], m: [bool; 4]);
  fn masked_store_ptr_u16x8(p: *mut u16, v: [u16; 8], m: [bool; 8]);

  fn ptr_offset(base: *const u64, offs: [isize; 2]) -> [usize; 2];
  fn ptr_add_mut(base: *mut u32, offs: [usize; 4]) -> [usize; 4];
  fn ptr_cast(base: *const u64) -> [usize; 2];
  fn ptr_expose(base: *const u8) -> [usize; 2];
  fn ptr_from_exposed(a: [usize; 2]) -> [usize; 2];

  fn cast_f64x2_to_f32(a: [f64; 2]) -> [f32; 2];
  fn cast_f64x2_to_i64(a: [f64; 2]) -> [i64; 2];
  fn cast_f32x4_to_u32(a: [f32; 4]) -> [u32; 4];
  fn cast_f32x4_to_u8(a: [f32; 4]) -> [u8; 4];
  fn cast_u32x4_to_f64(a: [u32; 4]) -> [f64; 4];
  fn cast_i64x2_to_f64(a: [i64; 2]) -> [f64; 2];
  fn cast_u16x8_to_i64(a: [u16; 8]) -> [i64; 8];
  fn cast_i8x16_to_u16(a: [i8; 16]) -> [u16; 16];
  fn cast_unchecked_f32x4(a: [f32; 4]) -> [i32; 4];
  fn from_bits_f32x4(a: [u32; 4]) -> [f32; 4];
  fn abs_diff_i32x4(a: [i32; 4], b: [i32; 4]) -> [u32; 4];
  fn signum_i32x4(a: [i32; 4]) -> [i32; 4];
}

trait Bits: Copy + Debug {
  fn same(self, o: Self) -> bool;
}
macro_rules! int_bits { ($($t:ty),*) => { $(impl Bits for $t { fn same(self, o: Self) -> bool { self == o } })* } }
int_bits!(u8, u16, u32, i8, i32, i64, usize);
impl Bits for f32 {
  fn same(self, o: Self) -> bool { (self.is_nan() && o.is_nan()) || self.to_bits() == o.to_bits() }
}
impl Bits for f64 {
  fn same(self, o: Self) -> bool { (self.is_nan() && o.is_nan()) || self.to_bits() == o.to_bits() }
}

fn check<T: Bits, const N: usize>(name: &str, got: [T; N], exp: [T; N]) {
  assert!(got.iter().zip(&exp).all(|(g, e)| g.same(*e)), "{}: got {:?}, expected {:?}", name, got, exp);
}

fn lanes<T: Copy, const N: usize>(src: &[T], start: usize) -> [T; N] {
  std::array::from_fn(|i| src[(start + i * 3) % src.len()])
}

const F32S: [f32; 14] = [0.0, -0.0, 1.0, -1.0, 0.5, 2.25, -3.75, 1e20, -1e-20, 100.0, 16.0, f32::INFINITY, f32::NEG_INFINITY, f32::NAN];
const F64S: [f64; 13] = [0.0, -0.0, 1.0, -1.0, 0.5, 2.25, -3.75, 1e200, -1e-200, 1e10, f64::INFINITY, f64::NEG_INFINITY, f64::NAN];

fn float_ops() {
  for s in 0..F32S.len() {
    let (a, b, c): ([f32; 4], [f32; 4], [f32; 4]) = (lanes(&F32S, s), lanes(&F32S, s + 1), lanes(&F32S, s + 5));
    let a8: [f32; 8] = lanes(&F32S, s + 2);
    let b8: [f32; 8] = lanes(&F32S, s + 4);
    let c8: [f32; 8] = lanes(&F32S, s + 7);
    unsafe {
      check("fma_f32x4", fma_f32x4(a, b, c), std::array::from_fn(|i| a[i].mul_add(b[i], c[i])));
      check("fma_f32x8", fma_f32x8(a8, b8, c8), std::array::from_fn(|i| a8[i].mul_add(b8[i], c8[i])));
      check("sqrt_f32x4", sqrt_f32x4(a), a.map(f32::sqrt));
      check("copysign_f32x4", copysign_f32x4(a, b), std::array::from_fn(|i| a[i].copysign(b[i])));
      check("select_f32x4", select_f32x4([true, false, false, true], a, b), [a[0], b[1], b[2], a[3]]);
      let fin = a.map(|x| if x.is_finite() { x.clamp(-1e6, 1e6) } else { 1.0 });
      check("reduce_product_f32x4", [reduce_product_f32x4(fin)], [fin[0] * fin[1] * fin[2] * fin[3]]);
      // Saturating conversions with `as` semantics.
      check("cast_f32x4_to_u32", cast_f32x4_to_u32(a), a.map(|x| x as u32));
      check("cast_f32x4_to_u8", cast_f32x4_to_u8(a), a.map(|x| x as u8));
      check("from_bits_f32x4", from_bits_f32x4(a.map(f32::to_bits)), a);
    }
  }
  for s in 0..F64S.len() {
    let (a, b, c): ([f64; 2], [f64; 2], [f64; 2]) = (lanes(&F64S, s), lanes(&F64S, s + 1), lanes(&F64S, s + 5));
    let a4: [f64; 4] = lanes(&F64S, s + 2);
    unsafe {
      check("fma_f64x2", fma_f64x2(a, b, c), std::array::from_fn(|i| a[i].mul_add(b[i], c[i])));
      check("sqrt_f64x4", sqrt_f64x4(a4), a4.map(f64::sqrt));
      check("abs_f64x2", abs_f64x2(a), a.map(f64::abs));
      check("neg_f64x2", neg_f64x2(a), a.map(|x| -x));
      // simd_min/max: NaN loses against a number, the sign of zero is unspecified.
      for (name, got, f) in [
        ("min_f64x2", min_f64x2(a, b), f64::min as fn(f64, f64) -> f64),
        ("max_f64x2", max_f64x2(a, b), f64::max),
      ] {
        for i in 0..2 {
          let e = f(a[i], b[i]);
          assert!(got[i].same(e) || (got[i] == 0.0 && e == 0.0), "{}: got {:?} for {:?}, {:?}", name, got, a, b);
        }
      }
      check("reduce_sum_f64x4", [reduce_sum_f64x4(a4)], [((a4[0] + a4[1]) + a4[2]) + a4[3]]);
      let m = reduce_min_f64x2(a);
      let e = a[0].min(a[1]);
      assert!(m.same(e) || (m == 0.0 && e == 0.0), "reduce_min_f64x2({:?}) = {:?}", a, m);
      for i in 0..2 {
        check("extract_f64x2", [extract_f64x2(a, i as u32)], [a[i]]);
      }
      check("cast_f64x2_to_f32", cast_f64x2_to_f32(a), a.map(|x| x as f32));
      check("cast_f64x2_to_i64", cast_f64x2_to_i64(a), a.map(|x| x as i64));
    }
  }
}

fn int_ops() {
  let i8s: [i8; 16] = [0, 1, -1, 127, -128, 5, -77, 64, -64, 2, 3, 100, -100, 9, 10, -11];
  let i32s = [0i32, 1, -1, i32::MAX, i32::MIN, 12345, -6789, 1 << 20, -(1 << 20)];
  let i64s = [0i64, 1, -1, i64::MAX, i64::MIN, 1 << 40, -(1 << 40)];
  let u32s = [0u32, 1, u32::MAX, 1 << 31, 123_456_789, 1 << 24, (1 << 24) + 1];
  let u16s: [u16; 8] = [0, 1, u16::MAX, 0x8000, 1234, 0x7FFF, 42, 0xFF00];
  unsafe {
    check("neg_i8x16", neg_i8x16(i8s), i8s.map(|x| x.wrapping_neg()));
    check("cast_i8x16_to_u16", cast_i8x16_to_u16(i8s), i8s.map(|x| x as u16));
    check("cast_u16x8_to_i64", cast_u16x8_to_i64(u16s), u16s.map(|x| x as i64));
    for s in 0..i32s.len() {
      let (a, b): ([i32; 4], [i32; 4]) = (lanes(&i32s, s), lanes(&i32s, s + 2));
      check("reduce_product_i32x4", [reduce_product_i32x4(a)], [a.iter().fold(1i32, |x, &y| x.wrapping_mul(y))]);
      check("abs_diff_i32x4", abs_diff_i32x4(a, b), std::array::from_fn(|i| a[i].abs_diff(b[i])));
      check("signum_i32x4", signum_i32x4(a), a.map(i32::signum));
      for m in 0..16u8 {
        check("select_bitmask_i32x4", select_bitmask_i32x4(m, a, b), std::array::from_fn(|i| if m >> i & 1 == 1 { a[i] } else { b[i] }));
      }
    }
    for s in 0..i64s.len() {
      let a: [i64; 2] = lanes(&i64s, s);
      check("reduce_max_i64x2", [reduce_max_i64x2(a)], [a[0].max(a[1])]);
      check("cast_i64x2_to_f64", cast_i64x2_to_f64(a), a.map(|x| x as f64));
    }
    for s in 0..u32s.len() {
      let a: [u32; 4] = lanes(&u32s, s);
      check("cast_u32x4_to_f64", cast_u32x4_to_f64(a), a.map(|x| x as f64));
      check("extract_const_u32x4", [extract_const_u32x4(a)], [a[2]]);
      check("insert_const_u32x4", insert_const_u32x4(a, 0xDEAD), [a[0], a[1], a[2], 0xDEAD]);
    }
    for i in 0..8 {
      check("extract_dyn_u16x8", [extract_dyn_u16x8(u16s, i as u32)], [u16s[i]]);
      let mut e = u16s;
      e[i] = 0xBEEF;
      check("insert_dyn_u16x8", insert_dyn_u16x8(u16s, i as u32, 0xBEEF), e);
    }
    for m in [0u8, 1, 0x80, 0x55, 0xAA, 0xFF, 0x3C] {
      let b = u16s.map(|x| !x);
      check("select_bitmask_u16x8", select_bitmask_u16x8(m, u16s, b), std::array::from_fn(|i| if m >> i & 1 == 1 { u16s[i] } else { b[i] }));
    }
    let f = [1.5f32, -2.75, 100.0, -0.0];
    check("cast_unchecked_f32x4", cast_unchecked_f32x4(f), f.map(|x| x as i32));
  }
}

fn memory() {
  unsafe {
    let src = [10, 20, 30, 40, 50, 60];
    for len in 0..=6 {
      let exp: [i32; 4] = std::array::from_fn(|i| if i < len { src[i] } else { -1 });
      check("masked_load_i32x4", masked_load_i32x4(&src[..len], [-1; 4]), exp);
    }
    for len in 0..=6 {
      let mut buf = [0i32; 6];
      masked_store_i32x4(&mut buf[..len], [1, 2, 3, 4]);
      let exp: [i32; 6] = std::array::from_fn(|i| if i < len.min(4) { i as i32 + 1 } else { 0 });
      check("masked_store_i32x4", buf, exp);
    }
    for mbits in 0..16u8 {
      let m: [bool; 4] = std::array::from_fn(|i| mbits >> i & 1 == 1);
      let mut buf = [9.0f32; 3];
      masked_store_sel_f32x4(&mut buf, [1.0, 2.0, 3.0, 4.0], m);
      let exp: [f32; 3] = std::array::from_fn(|i| if m[i] { i as f32 + 1.0 } else { 9.0 });
      check("masked_store_sel_f32x4", buf, exp);
    }
    for mbits in [0u8, 1, 0x80, 0x55, 0xF0, 0xFF] {
      let m: [bool; 8] = std::array::from_fn(|i| mbits >> i & 1 == 1);
      let mut buf = [7u16; 10];
      let v: [u16; 8] = std::array::from_fn(|i| 100 + i as u16);
      masked_store_ptr_u16x8(buf.as_mut_ptr().add(1), v, m);
      let exp: [u16; 10] = std::array::from_fn(|i| if (1..9).contains(&i) && m[i - 1] { v[i - 1] } else { 7 });
      check("masked_store_ptr_u16x8", buf, exp);
    }

    let data = [0u64; 8];
    let base = data.as_ptr();
    let b = base as usize;
    check("ptr_offset", ptr_offset(base, [0, 3]), [b, b + 24]);
    check("ptr_offset neg", ptr_offset(base.add(4), [-1, -4]), [b + 24, b]);
    let mut d32 = [0u32; 8];
    let m = d32.as_mut_ptr();
    check("ptr_add_mut", ptr_add_mut(m, [0, 1, 2, 7]), [m as usize, m as usize + 4, m as usize + 8, m as usize + 28]);
    check("ptr_cast", ptr_cast(base), [b + 1, b + 3]);
    let bytes = [1u8, 2];
    let p = bytes.as_ptr();
    check("ptr_expose", ptr_expose(p), [p as usize, p as usize]);
    check("ptr_from_exposed", ptr_from_exposed([p as usize, p as usize + 1]), [p as usize, p as usize + 1]);
    let _: [u8; 2] = bytes[..].try_into().unwrap();
  }
}

fn main() {
  float_ops();
  int_ops();
  memory();
}
