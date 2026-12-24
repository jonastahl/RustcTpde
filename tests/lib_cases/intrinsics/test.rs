// Drives the scalar intrinsics in `source.rs`. Every result is compared
// against the same operation compiled by the LLVM backend.

use std::convert::TryInto;

extern "Rust" {
  fn popcnt_u8(a: u8) -> u32;
  fn popcnt_u16(a: u16) -> u32;
  fn popcnt_u32(a: u32) -> u32;
  fn popcnt_u64(a: u64) -> u32;
  fn popcnt_u128(a: u128) -> u32;
  fn popcnt_i32(a: i32) -> u32;

  fn bswap_u16(a: u16) -> u16;
  fn bswap_u32(a: u32) -> u32;
  fn bswap_u64(a: u64) -> u64;
  fn bswap_u128(a: u128) -> u128;
  fn to_be_u32(a: u32) -> u32;

  fn bitrev_u8(a: u8) -> u8;
  fn bitrev_u16(a: u16) -> u16;
  fn bitrev_u32(a: u32) -> u32;
  fn bitrev_u64(a: u64) -> u64;
  fn bitrev_u128(a: u128) -> u128;

  fn sat_add_u8(a: u8, b: u8) -> u8;
  fn sat_sub_u8(a: u8, b: u8) -> u8;
  fn sat_add_i8(a: i8, b: i8) -> i8;
  fn sat_sub_i8(a: i8, b: i8) -> i8;
  fn sat_add_u16(a: u16, b: u16) -> u16;
  fn sat_sub_i16(a: i16, b: i16) -> i16;
  fn sat_add_u32(a: u32, b: u32) -> u32;
  fn sat_sub_u32(a: u32, b: u32) -> u32;
  fn sat_add_i32(a: i32, b: i32) -> i32;
  fn sat_sub_i32(a: i32, b: i32) -> i32;
  fn sat_add_u64(a: u64, b: u64) -> u64;
  fn sat_sub_i64(a: i64, b: i64) -> i64;
  fn sat_add_i64(a: i64, b: i64) -> i64;
  fn sat_add_u128(a: u128, b: u128) -> u128;
  fn sat_sub_i128(a: i128, b: i128) -> i128;

  fn black_box_u64(a: u64) -> u64;
  fn black_box_pair(a: (u32, u64)) -> (u32, u64);
  fn black_box_array(a: [u8; 32]) -> u32;
  fn statically_known_i32(a: i32) -> i32;
  fn statically_known_const() -> bool;
  fn pow_u32(a: u32, e: u32) -> u32;
  fn pow2_u64(e: u32) -> u64;

  fn raw_eq_u8x4(a: &[u8; 4], b: &[u8; 4]) -> bool;
  fn raw_eq_u8x16(a: &[u8; 16], b: &[u8; 16]) -> bool;
  fn raw_eq_u32x7(a: &[u32; 7], b: &[u32; 7]) -> bool;
  fn raw_eq_u8x100(a: &[u8; 100], b: &[u8; 100]) -> bool;
  fn array_eq_u16x8(a: [u16; 8], b: [u16; 8]) -> bool;
  fn compare_bytes_direct(a: &[u8], b: &[u8], n: usize) -> i32;
  fn cmp_slices(a: &[u8], b: &[u8]) -> i8;
  fn cmp_strs(a: &str, b: &str) -> bool;

  fn select_u32(c: bool, a: u32, b: u32) -> u32;
  fn select_f64(c: bool, a: f64, b: f64) -> f64;
  fn select_pair(c: bool, a: (u64, u8), b: (u64, u8)) -> (u64, u8);
  fn select_big(c: bool, a: [u64; 5], b: [u64; 5]) -> [u64; 5];
  fn select_ptr<'a>(c: bool, a: &'a u32, b: &'a u32) -> &'a u32;

  fn volatile_load_u8(p: *const u8) -> u8;
  fn volatile_load_u64(p: *const u64) -> u64;
  fn volatile_load_f32(p: *const f32) -> f32;
  fn volatile_load_pair(p: *const (u32, u32)) -> (u32, u32);
  fn volatile_load_array(p: *const [u16; 12]) -> [u16; 12];
  fn unaligned_volatile_load_u32(p: *const u32) -> u32;
  fn unaligned_volatile_load_u64(p: *const u64) -> u64;
  fn volatile_store_u16(p: *mut u16, v: u16);
  fn volatile_store_u64(p: *mut u64, v: u64);
  fn volatile_store_array(p: *mut [u16; 12], v: [u16; 12]);
  fn unaligned_volatile_store_u32(p: *mut u32, v: u32);
  fn volatile_twice(p: *const u32) -> u32;

  fn swap_u64(a: &mut u64, b: &mut u64);
  fn swap_pair(a: &mut (u8, u64), b: &mut (u8, u64));
  fn swap_big(a: &mut [u32; 33], b: &mut [u32; 33]);
  fn swap_f32(a: &mut f32, b: &mut f32);
  fn replace_string(a: &mut String, b: String) -> String;

  fn abort_if(c: bool) -> u32;
  fn process_abort_if(c: bool) -> u32;

  fn assume_nonzero(a: u32, b: u32) -> u32;
  fn likely_branch(a: u32) -> u32;
  fn unlikely_branch(a: u32) -> u32;
}

const U64S: [u64; 9] = [
  0, 1, 2, 0x80, 0xFF, 0x1234_5678_9ABC_DEF0, 0x8000_0000_0000_0000, 0xA5C3_1E78_9B4D_0F26, u64::MAX,
];

fn u128s() -> Vec<u128> {
  let mut v = vec![0u128, 1, 1 << 63, 1 << 64, 1 << 127, u128::MAX, 0x0123_4567_89AB_CDEF_FEDC_BA98_7654_3210];
  for &a in &U64S {
    v.push(a as u128);
    v.push((a as u128) << 64);
    v.push((a as u128) << 64 | (a.rotate_left(17) as u128));
  }
  v
}

fn bits() {
  for &a in &U64S {
    let (b, h, w) = (a as u8, a as u16, a as u32);
    unsafe {
      assert_eq!(popcnt_u8(b), b.count_ones(), "popcnt_u8({b:#x})");
      assert_eq!(popcnt_u16(h), h.count_ones(), "popcnt_u16({h:#x})");
      assert_eq!(popcnt_u32(w), w.count_ones(), "popcnt_u32({w:#x})");
      assert_eq!(popcnt_u64(a), a.count_ones(), "popcnt_u64({a:#x})");
      assert_eq!(popcnt_i32(w as i32), w.count_ones(), "popcnt_i32({w:#x})");

      assert_eq!(bswap_u16(h), h.swap_bytes(), "bswap_u16({h:#x})");
      assert_eq!(bswap_u32(w), w.swap_bytes(), "bswap_u32({w:#x})");
      assert_eq!(bswap_u64(a), a.swap_bytes(), "bswap_u64({a:#x})");
      assert_eq!(to_be_u32(w), w.to_be(), "to_be_u32({w:#x})");

      assert_eq!(bitrev_u8(b), b.reverse_bits(), "bitrev_u8({b:#x})");
      assert_eq!(bitrev_u16(h), h.reverse_bits(), "bitrev_u16({h:#x})");
      assert_eq!(bitrev_u32(w), w.reverse_bits(), "bitrev_u32({w:#x})");
      assert_eq!(bitrev_u64(a), a.reverse_bits(), "bitrev_u64({a:#x})");
    }
  }
  for a in u128s() {
    unsafe {
      assert_eq!(popcnt_u128(a), a.count_ones(), "popcnt_u128({a:#x})");
      assert_eq!(bswap_u128(a), a.swap_bytes(), "bswap_u128({a:#x})");
      assert_eq!(bitrev_u128(a), a.reverse_bits(), "bitrev_u128({a:#x})");
    }
  }
}

fn saturating() {
  let u8s = [0u8, 1, 2, 100, 127, 128, 200, 254, 255];
  for &a in &u8s {
    for &b in &u8s {
      let (sa, sb) = (a as i8, b as i8);
      unsafe {
        assert_eq!(sat_add_u8(a, b), a.saturating_add(b), "sat_add_u8({a}, {b})");
        assert_eq!(sat_sub_u8(a, b), a.saturating_sub(b), "sat_sub_u8({a}, {b})");
        assert_eq!(sat_add_i8(sa, sb), sa.saturating_add(sb), "sat_add_i8({sa}, {sb})");
        assert_eq!(sat_sub_i8(sa, sb), sa.saturating_sub(sb), "sat_sub_i8({sa}, {sb})");
      }
    }
  }
  let u16s = [0u16, 1, 0x7FFF, 0x8000, 0xFFFE, 0xFFFF, 1234];
  for &a in &u16s {
    for &b in &u16s {
      let (sa, sb) = (a as i16, b as i16);
      unsafe {
        assert_eq!(sat_add_u16(a, b), a.saturating_add(b), "sat_add_u16({a}, {b})");
        assert_eq!(sat_sub_i16(sa, sb), sa.saturating_sub(sb), "sat_sub_i16({sa}, {sb})");
      }
    }
  }
  let u32s = [0u32, 1, 2, 0x7FFF_FFFF, 0x8000_0000, 0x8000_0001, u32::MAX - 1, u32::MAX, 123_456_789];
  for &a in &u32s {
    for &b in &u32s {
      let (sa, sb) = (a as i32, b as i32);
      unsafe {
        assert_eq!(sat_add_u32(a, b), a.saturating_add(b), "sat_add_u32({a}, {b})");
        assert_eq!(sat_sub_u32(a, b), a.saturating_sub(b), "sat_sub_u32({a}, {b})");
        assert_eq!(sat_add_i32(sa, sb), sa.saturating_add(sb), "sat_add_i32({sa}, {sb})");
        assert_eq!(sat_sub_i32(sa, sb), sa.saturating_sub(sb), "sat_sub_i32({sa}, {sb})");
      }
    }
  }
  let u64s = [0u64, 1, i64::MAX as u64, i64::MIN as u64, u64::MAX, u64::MAX - 1, 0xA5C3_1E78_9B4D_0F26];
  for &a in &u64s {
    for &b in &u64s {
      let (sa, sb) = (a as i64, b as i64);
      unsafe {
        assert_eq!(sat_add_u64(a, b), a.saturating_add(b), "sat_add_u64({a}, {b})");
        assert_eq!(sat_add_i64(sa, sb), sa.saturating_add(sb), "sat_add_i64({sa}, {sb})");
        assert_eq!(sat_sub_i64(sa, sb), sa.saturating_sub(sb), "sat_sub_i64({sa}, {sb})");
      }
    }
  }
  let v128 = [0u128, 1, i128::MAX as u128, i128::MIN as u128, u128::MAX, u128::MAX - 1, 1 << 64, (1 << 64) - 1];
  for &a in &v128 {
    for &b in &v128 {
      let (sa, sb) = (a as i128, b as i128);
      unsafe {
        assert_eq!(sat_add_u128(a, b), a.saturating_add(b), "sat_add_u128({a}, {b})");
        assert_eq!(sat_sub_i128(sa, sb), sa.saturating_sub(sb), "sat_sub_i128({sa}, {sb})");
      }
    }
  }
}

fn hints() {
  unsafe {
    assert_eq!(black_box_u64(41), 42);
    assert_eq!(black_box_u64(u64::MAX), 0);
    assert_eq!(black_box_pair((7, u64::MAX - 3)), (7, u64::MAX - 3));
    let arr: [u8; 32] = std::array::from_fn(|i| (i * 7) as u8);
    assert_eq!(black_box_array(arr), arr.iter().map(|&x| x as u32).sum());
    for a in [0, 1, -1, 1000, i32::MAX / 2, i32::MIN / 2] {
      assert_eq!(statically_known_i32(a), a * 2, "statically_known_i32({a})");
    }
    // Either answer is allowed, the call only has to produce a valid bool.
    let _ = std::hint::black_box(statically_known_const());
    for a in [0u32, 1, 2, 3, 10, 0xFFFF] {
      for e in [0u32, 1, 2, 5, 16, 31, 32, 33] {
        assert_eq!(pow_u32(a, e), a.wrapping_pow(e), "pow_u32({a}, {e})");
      }
    }
    for e in 0..70 {
      assert_eq!(pow2_u64(e), 2u64.wrapping_pow(e), "pow2_u64({e})");
    }
    assert_eq!(assume_nonzero(100, 7), 14);
    assert_eq!(assume_nonzero(u32::MAX, 1), u32::MAX);
    for a in [0u32, 1, 10, 11, 100] {
      assert_eq!(likely_branch(a), if a > 10 { a - 10 } else { a + 10 }, "likely_branch({a})");
      assert_eq!(unlikely_branch(a), if a == 0 { 1 } else { a * 3 }, "unlikely_branch({a})");
    }
    assert_eq!(abort_if(false), 7);
    assert_eq!(process_abort_if(false), 9);
  }
}

fn comparisons() {
  unsafe {
    let a4 = [1u8, 2, 3, 4];
    assert!(raw_eq_u8x4(&a4, &[1, 2, 3, 4]));
    for i in 0..4 {
      let mut b = a4;
      b[i] ^= 0x80;
      assert!(!raw_eq_u8x4(&a4, &b), "raw_eq_u8x4 differs at {}", i);
    }
    let a16: [u8; 16] = std::array::from_fn(|i| i as u8 * 3);
    assert!(raw_eq_u8x16(&a16, &a16.clone()));
    for i in 0..16 {
      let mut b = a16;
      b[i] = b[i].wrapping_add(1);
      assert!(!raw_eq_u8x16(&a16, &b), "raw_eq_u8x16 differs at {}", i);
    }
    let a7: [u32; 7] = std::array::from_fn(|i| (i as u32).wrapping_mul(0x9E37_79B9));
    assert!(raw_eq_u32x7(&a7, &a7.clone()));
    for i in 0..7 {
      let mut b = a7;
      b[i] ^= 1 << 31;
      assert!(!raw_eq_u32x7(&a7, &b), "raw_eq_u32x7 differs at {}", i);
    }
    let a100: [u8; 100] = std::array::from_fn(|i| (i * 13) as u8);
    assert!(raw_eq_u8x100(&a100, &a100.clone()));
    for i in [0, 1, 50, 98, 99] {
      let mut b = a100;
      b[i] ^= 1;
      assert!(!raw_eq_u8x100(&a100, &b), "raw_eq_u8x100 differs at {}", i);
    }
    let h: [u16; 8] = [0, 1, 0xFFFF, 0x8000, 5, 6, 7, 8];
    assert!(array_eq_u16x8(h, h));
    for i in 0..8 {
      let mut b = h;
      b[i] ^= 0x100;
      assert!(!array_eq_u16x8(h, b), "array_eq_u16x8 differs at {}", i);
    }

    let x = b"hello world, this is a test";
    let y = b"hello world, this is a tesT";
    assert_eq!(compare_bytes_direct(x, y, 0), 0);
    assert_eq!(compare_bytes_direct(x, y, 26), 0);
    assert!(compare_bytes_direct(x, y, 27) > 0);
    assert!(compare_bytes_direct(y, x, 27) < 0);
    assert!(compare_bytes_direct(&[0x01], &[0xFF], 1) < 0, "compare_bytes must compare unsigned");

    let slices: [&[u8]; 8] = [b"", b"a", b"ab", b"abc", b"abd", b"b", &[0xFF], &[0x00, 0xFF]];
    for a in slices {
      for b in slices {
        assert_eq!(cmp_slices(a, b), a.cmp(b) as i8, "cmp_slices({a:?}, {b:?})");
      }
    }
    let strs = ["", "a", "aa", "ab", "b", "\u{e4}", "z"];
    for a in strs {
      for b in strs {
        assert_eq!(cmp_strs(a, b), a < b, "cmp_strs({a:?}, {b:?})");
      }
    }
  }
}

fn selects() {
  unsafe {
    for c in [false, true] {
      assert_eq!(select_u32(c, 1, 2), if c { 1 } else { 2 });
      assert_eq!(select_f64(c, 1.5, -2.5), if c { 1.5 } else { -2.5 });
      assert_eq!(select_pair(c, (u64::MAX, 1), (3, 255)), if c { (u64::MAX, 1) } else { (3, 255) });
      let a = [1, 2, 3, 4, u64::MAX];
      let b = [10, 20, 30, 40, 50];
      assert_eq!(select_big(c, a, b), if c { a } else { b });
      let (x, y) = (11u32, 22u32);
      assert_eq!(*select_ptr(c, &x, &y), if c { 11 } else { 22 });
    }
  }
}

fn volatile() {
  unsafe {
    let b = 0xABu8;
    assert_eq!(volatile_load_u8(&b), 0xAB);
    let q = 0x0123_4567_89AB_CDEFu64;
    assert_eq!(volatile_load_u64(&q), q);
    let f = -3.25f32;
    assert_eq!(volatile_load_f32(&f), f);
    let p = (5u32, 0xFFFF_FFFFu32);
    assert_eq!(volatile_load_pair(&p), p);
    let arr: [u16; 12] = std::array::from_fn(|i| (i as u16) * 1000 + 7);
    assert_eq!(volatile_load_array(&arr), arr);

    let mut bytes = [0u8; 24];
    for (i, b) in bytes.iter_mut().enumerate() {
      *b = (i as u8).wrapping_mul(37);
    }
    for off in 0..8 {
      let ptr = bytes.as_ptr().add(off);
      let exp32 = u32::from_le_bytes(bytes[off..off + 4].try_into().unwrap());
      let exp64 = u64::from_le_bytes(bytes[off..off + 8].try_into().unwrap());
      assert_eq!(unaligned_volatile_load_u32(ptr as *const u32), exp32, "unaligned load u32 at {off}");
      assert_eq!(unaligned_volatile_load_u64(ptr as *const u64), exp64, "unaligned load u64 at {off}");
    }
    for off in 0..4 {
      let mut buf = [0u8; 12];
      unaligned_volatile_store_u32(buf.as_mut_ptr().add(off) as *mut u32, 0xDEAD_BEEF);
      let mut exp = [0u8; 12];
      exp[off..off + 4].copy_from_slice(&0xDEAD_BEEFu32.to_le_bytes());
      assert_eq!(buf, exp, "unaligned store u32 at {off}");
    }

    let mut h = [0u16; 3];
    volatile_store_u16(&mut h[1], 0xBEEF);
    assert_eq!(h, [0, 0xBEEF, 0]);
    let mut w = [0u64; 3];
    volatile_store_u64(&mut w[1], u64::MAX - 5);
    assert_eq!(w, [0, u64::MAX - 5, 0]);
    let mut out = [0u16; 12];
    volatile_store_array(&mut out, arr);
    assert_eq!(out, arr);

    let v = 0x4000_0001u32;
    assert_eq!(volatile_twice(&v), 0x8000_0002);
  }
}

fn swaps() {
  unsafe {
    let (mut a, mut b) = (1u64, u64::MAX);
    swap_u64(&mut a, &mut b);
    assert_eq!((a, b), (u64::MAX, 1));
    let (mut a, mut b) = ((1u8, 2u64), (255u8, u64::MAX));
    swap_pair(&mut a, &mut b);
    assert_eq!((a, b), ((255, u64::MAX), (1, 2)));
    let mut a: [u32; 33] = std::array::from_fn(|i| i as u32);
    let mut b: [u32; 33] = std::array::from_fn(|i| 1000 + i as u32);
    let (oa, ob) = (a, b);
    swap_big(&mut a, &mut b);
    assert_eq!((a, b), (ob, oa));
    let (mut a, mut b) = (1.5f32, f32::NEG_INFINITY);
    swap_f32(&mut a, &mut b);
    assert_eq!((a, b), (f32::NEG_INFINITY, 1.5));
    let mut s = String::from("old");
    let old = replace_string(&mut s, String::from("new value"));
    assert_eq!((old.as_str(), s.as_str()), ("old", "new value"));
  }
}

fn main() {
  bits();
  saturating();
  hints();
  comparisons();
  selects();
  volatile();
  swaps();
}
