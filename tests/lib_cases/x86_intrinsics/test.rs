// Drives the x86 intrinsics in `source.rs`. The reference is the same
// `std::arch` intrinsic compiled by the LLVM backend. Functions that need a
// target feature beyond SSE2 are only called if the CPU has it.

use std::arch::x86_64::*;
use std::convert::TryInto;
use std::mem::transmute;

type B16 = [u8; 16];
type W8 = [i16; 8];
type D4 = [i32; 4];
type Q2 = [u64; 2];
type F4 = [f32; 4];
type F2 = [f64; 2];

extern "Rust" {
  fn pause();
  fn rdtsc() -> u64;
  fn rdtscp() -> (u64, u32);
  fn xgetbv0() -> u64;

  fn addcarry_u32(c: u8, a: u32, b: u32) -> (u8, u32);
  fn addcarry_u64(c: u8, a: u64, b: u64) -> (u8, u64);
  fn subborrow_u32(c: u8, a: u32, b: u32) -> (u8, u32);
  fn subborrow_u64(c: u8, a: u64, b: u64) -> (u8, u64);
  fn add_u256(a: [u64; 4], b: [u64; 4]) -> ([u64; 4], u8);

  fn sad_epu8(a: B16, b: B16) -> Q2;
  fn madd_epi16(a: W8, b: W8) -> D4;
  fn sll_epi16(a: W8, n: Q2) -> W8;
  fn sll_epi32(a: D4, n: Q2) -> D4;
  fn sll_epi64(a: Q2, n: Q2) -> Q2;
  fn srl_epi16(a: W8, n: Q2) -> W8;
  fn srl_epi32(a: D4, n: Q2) -> D4;
  fn srl_epi64(a: Q2, n: Q2) -> Q2;
  fn sra_epi16(a: W8, n: Q2) -> W8;
  fn sra_epi32(a: D4, n: Q2) -> D4;

  fn min_ps(a: F4, b: F4) -> F4;
  fn max_ps(a: F4, b: F4) -> F4;
  fn min_pd(a: F2, b: F2) -> F2;
  fn max_pd(a: F2, b: F2) -> F2;
  fn min_ss(a: F4, b: F4) -> F4;
  fn max_ss(a: F4, b: F4) -> F4;
  fn min_sd(a: F2, b: F2) -> F2;
  fn max_sd(a: F2, b: F2) -> F2;
  fn rcp_ps(a: F4) -> F4;
  fn rsqrt_ps(a: F4) -> F4;
  fn rcp_ss(a: F4) -> F4;
  fn rsqrt_ss(a: F4) -> F4;
  fn cmpeq_ps(a: F4, b: F4) -> D4;
  fn cmplt_ps(a: F4, b: F4) -> D4;
  fn cmpunord_ps(a: F4, b: F4) -> D4;
  fn cmpnle_ps(a: F4, b: F4) -> D4;
  fn cmpneq_pd(a: F2, b: F2) -> Q2;
  fn cmpord_pd(a: F2, b: F2) -> Q2;
  fn cmple_ss(a: F4, b: F4) -> D4;
  fn cmplt_sd(a: F2, b: F2) -> Q2;
  fn cvtps_epi32(a: F4) -> D4;
  fn cvttps_epi32(a: F4) -> D4;

  fn lddqu(p: *const u8) -> B16;
  fn shuffle_epi8(a: B16, b: B16) -> B16;
  fn maddubs_epi16(a: B16, b: B16) -> W8;
  fn mulhrs_epi16(a: W8, b: W8) -> W8;

  fn crc32_u8(c: u32, v: u8) -> u32;
  fn crc32_u16(c: u32, v: u16) -> u32;
  fn crc32_u32(c: u32, v: u32) -> u32;
  fn crc32_u64(c: u64, v: u64) -> u64;
  fn crc32_bytes(data: &[u8]) -> u32;

  fn clmul_00(a: Q2, b: Q2) -> Q2;
  fn clmul_01(a: Q2, b: Q2) -> Q2;
  fn clmul_10(a: Q2, b: Q2) -> Q2;
  fn clmul_11(a: Q2, b: Q2) -> Q2;

  fn sha1msg1(a: D4, b: D4) -> D4;
  fn sha1msg2(a: D4, b: D4) -> D4;
  fn sha1nexte(a: D4, b: D4) -> D4;
  fn sha1rnds4_0(a: D4, b: D4) -> D4;
  fn sha1rnds4_3(a: D4, b: D4) -> D4;
  fn sha256msg1(a: D4, b: D4) -> D4;
  fn sha256msg2(a: D4, b: D4) -> D4;
  fn sha256rnds2(a: D4, b: D4, k: D4) -> D4;

  fn cvtps_ph_nearest(a: F4) -> W8;
  fn cvtps_ph_zero(a: F4) -> W8;
  fn cvtps_ph_256(a: [f32; 8]) -> W8;

  fn min_ps_256(a: [f32; 8], b: [f32; 8]) -> [f32; 8];
  fn max_pd_256(a: [f64; 4], b: [f64; 4]) -> [f64; 4];
  fn rcp_ps_256(a: [f32; 8]) -> [f32; 8];
  fn cvtps_epi32_256(a: [f32; 8]) -> [i32; 8];
  fn lddqu_256(p: *const u8) -> [u8; 32];
  fn shuffle_epi8_256(a: [u8; 32], b: [u8; 32]) -> [u8; 32];
  fn sad_epu8_256(a: [u8; 32], b: [u8; 32]) -> [u64; 4];
  fn madd_epi16_256(a: [i16; 16], b: [i16; 16]) -> [i32; 8];
  fn maddubs_epi16_256(a: [u8; 32], b: [u8; 32]) -> [i16; 16];
  fn mulhrs_epi16_256(a: [i16; 16], b: [i16; 16]) -> [i16; 16];
  fn sll_epi32_256(a: [i32; 8], n: Q2) -> [i32; 8];
  fn sra_epi16_256(a: [i16; 16], n: Q2) -> [i16; 16];
}

/// Deterministic pseudo random bytes.
fn bytes<const N: usize>(seed: u64) -> [u8; N] {
  let mut x = seed.wrapping_mul(0x9E37_79B9_7F4A_7C15) | 1;
  std::array::from_fn(|_| {
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    (x >> 24) as u8
  })
}

fn r<T: Copy, const N: usize>(seed: u64) -> T {
  assert_eq!(std::mem::size_of::<T>(), N);
  let b: [u8; N] = bytes(seed);
  unsafe { std::mem::transmute_copy(&b) }
}

/// Float inputs with the interesting special cases.
fn floats4(i: u64) -> F4 {
  const S: [f32; 12] = [0.0, -0.0, 1.0, -1.5, 2.5, -2.5, 3.5, 1e30, -1e-30, f32::INFINITY, f32::NEG_INFINITY, f32::NAN];
  let b: [u8; 4] = bytes(i);
  std::array::from_fn(|k| S[b[k] as usize % S.len()])
}

fn floats2(i: u64) -> F2 {
  const S: [f64; 10] = [0.0, -0.0, 1.0, -1.5, 2.5, 1e300, -1e-300, f64::INFINITY, f64::NEG_INFINITY, f64::NAN];
  let b: [u8; 2] = bytes(i);
  std::array::from_fn(|k| S[b[k] as usize % S.len()])
}

fn as_bytes<T>(v: &T) -> &[u8] {
  unsafe { std::slice::from_raw_parts(v as *const T as *const u8, std::mem::size_of::<T>()) }
}

// Bitwise comparison, so NaN results and the sign of zero have to match too.
macro_rules! check {
  ($name:literal, $got:expr, $exp:expr) => {{
    let (g, e) = ($got, $exp);
    assert!(as_bytes(&g) == as_bytes(&e), "{}: got {:?}, expected {:?}", $name, g, e);
  }};
}

fn misc() {
  unsafe {
    pause();
    let a = rdtsc();
    let (b, _) = rdtscp();
    let c = rdtsc();
    // The TSC is invariant on every CPU we run on; it must not go backwards.
    assert!(a <= b && b <= c, "tsc not monotonic: {} {} {}", a, b, c);
    if is_x86_feature_detected!("xsave") {
      assert_eq!(xgetbv0(), _xgetbv(0));
    }
  }
}

fn carries() {
  let vals32 = [0u32, 1, 2, 0x7FFF_FFFF, 0x8000_0000, u32::MAX - 1, u32::MAX];
  let vals64 = [0u64, 1, 2, i64::MAX as u64, 1 << 63, u64::MAX - 1, u64::MAX];
  for c in [0u8, 1, 2, 255] {
    for &a in &vals32 {
      for &b in &vals32 {
        let mut o = 0;
        let co = _addcarry_u32(c, a, b, &mut o);
        assert_eq!(unsafe { addcarry_u32(c, a, b) }, (co, o), "addcarry_u32({c}, {a}, {b})");
        let co = _subborrow_u32(c, a, b, &mut o);
        assert_eq!(unsafe { subborrow_u32(c, a, b) }, (co, o), "subborrow_u32({c}, {a}, {b})");
      }
    }
    for &a in &vals64 {
      for &b in &vals64 {
        let mut o = 0;
        let co = _addcarry_u64(c, a, b, &mut o);
        assert_eq!(unsafe { addcarry_u64(c, a, b) }, (co, o), "addcarry_u64({c}, {a}, {b})");
        let co = _subborrow_u64(c, a, b, &mut o);
        assert_eq!(unsafe { subborrow_u64(c, a, b) }, (co, o), "subborrow_u64({c}, {a}, {b})");
      }
    }
  }
  let m = u64::MAX;
  assert_eq!(unsafe { add_u256([m, m, m, m], [1, 0, 0, 0]) }, ([0, 0, 0, 0], 1));
  assert_eq!(unsafe { add_u256([m, 0, m, 5], [1, 0, 1, 1]) }, ([0, 1, 0, 7], 0));
}

fn sse2() {
  for i in 0..64u64 {
    unsafe {
      let (a8, b8): (B16, B16) = (r::<B16, 16>(i), r::<B16, 16>(i + 1000));
      let (a16, b16): (W8, W8) = (r::<W8, 16>(i + 2000), r::<W8, 16>(i + 3000));
      let a32: D4 = r::<D4, 16>(i + 4000);
      let a64: Q2 = r::<Q2, 16>(i + 5000);
      check!("sad_epu8", sad_epu8(a8, b8), transmute::<_, Q2>(_mm_sad_epu8(transmute(a8), transmute(b8))));
      check!("madd_epi16", madd_epi16(a16, b16), transmute::<_, D4>(_mm_madd_epi16(transmute(a16), transmute(b16))));
      // Counts below, at and above the element width, and counts with garbage in the high qword.
      for n in [0u64, 1, 7, 15, 16, 31, 32, 63, 64, 200] {
        let cnt: Q2 = [n, i.wrapping_mul(0x1234_5678_9ABC)];
        let c: __m128i = transmute(cnt);
        check!("sll_epi16", sll_epi16(a16, cnt), transmute::<_, W8>(_mm_sll_epi16(transmute(a16), c)));
        check!("sll_epi32", sll_epi32(a32, cnt), transmute::<_, D4>(_mm_sll_epi32(transmute(a32), c)));
        check!("sll_epi64", sll_epi64(a64, cnt), transmute::<_, Q2>(_mm_sll_epi64(transmute(a64), c)));
        check!("srl_epi16", srl_epi16(a16, cnt), transmute::<_, W8>(_mm_srl_epi16(transmute(a16), c)));
        check!("srl_epi32", srl_epi32(a32, cnt), transmute::<_, D4>(_mm_srl_epi32(transmute(a32), c)));
        check!("srl_epi64", srl_epi64(a64, cnt), transmute::<_, Q2>(_mm_srl_epi64(transmute(a64), c)));
        check!("sra_epi16", sra_epi16(a16, cnt), transmute::<_, W8>(_mm_sra_epi16(transmute(a16), c)));
        check!("sra_epi32", sra_epi32(a32, cnt), transmute::<_, D4>(_mm_sra_epi32(transmute(a32), c)));
      }

      let (fa, fb) = (floats4(i), floats4(i + 77));
      let (da, db) = (floats2(i), floats2(i + 77));
      let (ma, mb): (__m128, __m128) = (transmute(fa), transmute(fb));
      let (pa, pb): (__m128d, __m128d) = (transmute(da), transmute(db));
      // min/max are not commutative for NaN and +-0, the operand order must be kept.
      check!("min_ps", min_ps(fa, fb), transmute::<_, F4>(_mm_min_ps(ma, mb)));
      check!("max_ps", max_ps(fa, fb), transmute::<_, F4>(_mm_max_ps(ma, mb)));
      check!("min_pd", min_pd(da, db), transmute::<_, F2>(_mm_min_pd(pa, pb)));
      check!("max_pd", max_pd(da, db), transmute::<_, F2>(_mm_max_pd(pa, pb)));
      check!("min_ss", min_ss(fa, fb), transmute::<_, F4>(_mm_min_ss(ma, mb)));
      check!("max_ss", max_ss(fa, fb), transmute::<_, F4>(_mm_max_ss(ma, mb)));
      check!("min_sd", min_sd(da, db), transmute::<_, F2>(_mm_min_sd(pa, pb)));
      check!("max_sd", max_sd(da, db), transmute::<_, F2>(_mm_max_sd(pa, pb)));
      check!("rcp_ps", rcp_ps(fa), transmute::<_, F4>(_mm_rcp_ps(ma)));
      check!("rsqrt_ps", rsqrt_ps(fa), transmute::<_, F4>(_mm_rsqrt_ps(ma)));
      check!("rcp_ss", rcp_ss(fa), transmute::<_, F4>(_mm_rcp_ss(ma)));
      check!("rsqrt_ss", rsqrt_ss(fa), transmute::<_, F4>(_mm_rsqrt_ss(ma)));
      check!("cmpeq_ps", cmpeq_ps(fa, fb), transmute::<_, D4>(_mm_cmpeq_ps(ma, mb)));
      check!("cmplt_ps", cmplt_ps(fa, fb), transmute::<_, D4>(_mm_cmplt_ps(ma, mb)));
      check!("cmpunord_ps", cmpunord_ps(fa, fb), transmute::<_, D4>(_mm_cmpunord_ps(ma, mb)));
      check!("cmpnle_ps", cmpnle_ps(fa, fb), transmute::<_, D4>(_mm_cmpnle_ps(ma, mb)));
      check!("cmpneq_pd", cmpneq_pd(da, db), transmute::<_, Q2>(_mm_cmpneq_pd(pa, pb)));
      check!("cmpord_pd", cmpord_pd(da, db), transmute::<_, Q2>(_mm_cmpord_pd(pa, pb)));
      check!("cmple_ss", cmple_ss(fa, fb), transmute::<_, D4>(_mm_cmple_ss(ma, mb)));
      check!("cmplt_sd", cmplt_sd(da, db), transmute::<_, Q2>(_mm_cmplt_sd(pa, pb)));
      check!("cvtps_epi32", cvtps_epi32(fa), transmute::<_, D4>(_mm_cvtps_epi32(ma)));
      check!("cvttps_epi32", cvttps_epi32(fa), transmute::<_, D4>(_mm_cvttps_epi32(ma)));
    }
  }
}

fn sse3_ssse3() {
  let buf: [u8; 48] = bytes(42);
  if is_x86_feature_detected!("sse3") {
    for off in 0..16 {
      let exp: B16 = buf[off..off + 16].try_into().unwrap();
      check!("lddqu", unsafe { lddqu(buf.as_ptr().add(off)) }, exp);
    }
  }
  if !is_x86_feature_detected!("ssse3") {
    eprintln!("skipping ssse3");
    return;
  }
  for i in 0..64u64 {
    unsafe {
      let (a8, b8): (B16, B16) = (r::<B16, 16>(i), r::<B16, 16>(i + 1000));
      let (a16, b16): (W8, W8) = (r::<W8, 16>(i + 2000), r::<W8, 16>(i + 3000));
      check!("shuffle_epi8", shuffle_epi8(a8, b8), transmute::<_, B16>(_mm_shuffle_epi8(transmute(a8), transmute(b8))));
      check!("maddubs_epi16", maddubs_epi16(a8, b8), transmute::<_, W8>(_mm_maddubs_epi16(transmute(a8), transmute(b8))));
      check!("mulhrs_epi16", mulhrs_epi16(a16, b16), transmute::<_, W8>(_mm_mulhrs_epi16(transmute(a16), transmute(b16))));
    }
  }
}

fn sse42() {
  if !is_x86_feature_detected!("sse4.2") {
    eprintln!("skipping sse4.2");
    return;
  }
  unsafe {
    for i in 0..64u64 {
      let x: u64 = r::<u64, 8>(i);
      let c = x.rotate_left(11) as u32;
      assert_eq!(crc32_u8(c, x as u8), _mm_crc32_u8(c, x as u8));
      assert_eq!(crc32_u16(c, x as u16), _mm_crc32_u16(c, x as u16));
      assert_eq!(crc32_u32(c, x as u32), _mm_crc32_u32(c, x as u32));
      assert_eq!(crc32_u64(c as u64, x), _mm_crc32_u64(c as u64, x));
    }
    // CRC-32C check value.
    assert_eq!(crc32_bytes(b"123456789"), 0xE306_9283);
  }
}

fn pclmul() {
  if !is_x86_feature_detected!("pclmulqdq") {
    eprintln!("skipping pclmulqdq");
    return;
  }
  for i in 0..64u64 {
    unsafe {
      let (a, b): (Q2, Q2) = (r::<Q2, 16>(i), r::<Q2, 16>(i + 1000));
      let (ma, mb): (__m128i, __m128i) = (transmute(a), transmute(b));
      check!("clmul_00", clmul_00(a, b), transmute::<_, Q2>(_mm_clmulepi64_si128::<0x00>(ma, mb)));
      check!("clmul_01", clmul_01(a, b), transmute::<_, Q2>(_mm_clmulepi64_si128::<0x01>(ma, mb)));
      check!("clmul_10", clmul_10(a, b), transmute::<_, Q2>(_mm_clmulepi64_si128::<0x10>(ma, mb)));
      check!("clmul_11", clmul_11(a, b), transmute::<_, Q2>(_mm_clmulepi64_si128::<0x11>(ma, mb)));
    }
  }
}

fn sha() {
  if !is_x86_feature_detected!("sha") {
    eprintln!("skipping sha");
    return;
  }
  for i in 0..64u64 {
    unsafe {
      let (a, b, k): (D4, D4, D4) = (r::<D4, 16>(i), r::<D4, 16>(i + 1000), r::<D4, 16>(i + 2000));
      let (ma, mb, mk): (__m128i, __m128i, __m128i) = (transmute(a), transmute(b), transmute(k));
      check!("sha1msg1", sha1msg1(a, b), transmute::<_, D4>(_mm_sha1msg1_epu32(ma, mb)));
      check!("sha1msg2", sha1msg2(a, b), transmute::<_, D4>(_mm_sha1msg2_epu32(ma, mb)));
      check!("sha1nexte", sha1nexte(a, b), transmute::<_, D4>(_mm_sha1nexte_epu32(ma, mb)));
      check!("sha1rnds4_0", sha1rnds4_0(a, b), transmute::<_, D4>(_mm_sha1rnds4_epu32::<0>(ma, mb)));
      check!("sha1rnds4_3", sha1rnds4_3(a, b), transmute::<_, D4>(_mm_sha1rnds4_epu32::<3>(ma, mb)));
      check!("sha256msg1", sha256msg1(a, b), transmute::<_, D4>(_mm_sha256msg1_epu32(ma, mb)));
      check!("sha256msg2", sha256msg2(a, b), transmute::<_, D4>(_mm_sha256msg2_epu32(ma, mb)));
      check!("sha256rnds2", sha256rnds2(a, b, k), transmute::<_, D4>(_mm_sha256rnds2_epu32(ma, mb, mk)));
    }
  }
}

fn f16c() {
  if !is_x86_feature_detected!("f16c") {
    eprintln!("skipping f16c");
    return;
  }
  for i in 0..64u64 {
    unsafe {
      let a = floats4(i);
      let a8: [f32; 8] = std::array::from_fn(|k| floats4(i + k as u64 / 4)[k % 4] * 1.0001);
      check!("cvtps_ph_nearest", cvtps_ph_nearest(a), transmute::<_, W8>(_mm_cvtps_ph::<{ _MM_FROUND_TO_NEAREST_INT }>(transmute(a))));
      check!("cvtps_ph_zero", cvtps_ph_zero(a), transmute::<_, W8>(_mm_cvtps_ph::<{ _MM_FROUND_TO_ZERO }>(transmute(a))));
      check!("cvtps_ph_256", cvtps_ph_256(a8), transmute::<_, W8>(_mm256_cvtps_ph::<{ _MM_FROUND_TO_NEAREST_INT }>(transmute(a8))));
    }
  }
}

fn avx() {
  if !is_x86_feature_detected!("avx") {
    eprintln!("skipping avx");
    return;
  }
  let buf: [u8; 64] = bytes(7);
  for i in 0..64u64 {
    unsafe {
      let fa: [f32; 8] = std::array::from_fn(|k| floats4(i + (k as u64 / 4) * 31)[k % 4]);
      let fb: [f32; 8] = std::array::from_fn(|k| floats4(i + 500 + (k as u64 / 4) * 31)[k % 4]);
      let da: [f64; 4] = std::array::from_fn(|k| floats2(i + (k as u64 / 2) * 31)[k % 2]);
      let db: [f64; 4] = std::array::from_fn(|k| floats2(i + 500 + (k as u64 / 2) * 31)[k % 2]);
      check!("min_ps_256", min_ps_256(fa, fb), transmute::<_, [f32; 8]>(_mm256_min_ps(transmute(fa), transmute(fb))));
      check!("max_pd_256", max_pd_256(da, db), transmute::<_, [f64; 4]>(_mm256_max_pd(transmute(da), transmute(db))));
      check!("rcp_ps_256", rcp_ps_256(fa), transmute::<_, [f32; 8]>(_mm256_rcp_ps(transmute(fa))));
      check!("cvtps_epi32_256", cvtps_epi32_256(fa), transmute::<_, [i32; 8]>(_mm256_cvtps_epi32(transmute(fa))));
    }
  }
  for off in 0..32 {
    let exp: [u8; 32] = buf[off..off + 32].try_into().unwrap();
    check!("lddqu_256", unsafe { lddqu_256(buf.as_ptr().add(off)) }, exp);
  }
}

fn avx2() {
  if !is_x86_feature_detected!("avx2") {
    eprintln!("skipping avx2");
    return;
  }
  for i in 0..64u64 {
    unsafe {
      let (a8, b8): ([u8; 32], [u8; 32]) = (bytes(i), bytes(i + 1000));
      let (a16, b16): ([i16; 16], [i16; 16]) = (r::<[i16; 16], 32>(i + 2000), r::<[i16; 16], 32>(i + 3000));
      let a32: [i32; 8] = r::<[i32; 8], 32>(i + 4000);
      check!("shuffle_epi8_256", shuffle_epi8_256(a8, b8), transmute::<_, [u8; 32]>(_mm256_shuffle_epi8(transmute(a8), transmute(b8))));
      check!("sad_epu8_256", sad_epu8_256(a8, b8), transmute::<_, [u64; 4]>(_mm256_sad_epu8(transmute(a8), transmute(b8))));
      check!("madd_epi16_256", madd_epi16_256(a16, b16), transmute::<_, [i32; 8]>(_mm256_madd_epi16(transmute(a16), transmute(b16))));
      check!("maddubs_epi16_256", maddubs_epi16_256(a8, b8), transmute::<_, [i16; 16]>(_mm256_maddubs_epi16(transmute(a8), transmute(b8))));
      check!("mulhrs_epi16_256", mulhrs_epi16_256(a16, b16), transmute::<_, [i16; 16]>(_mm256_mulhrs_epi16(transmute(a16), transmute(b16))));
      for n in [0u64, 1, 15, 16, 31, 32, 100] {
        let cnt: Q2 = [n, 0];
        check!("sll_epi32_256", sll_epi32_256(a32, cnt), transmute::<_, [i32; 8]>(_mm256_sll_epi32(transmute(a32), transmute(cnt))));
        check!("sra_epi16_256", sra_epi16_256(a16, cnt), transmute::<_, [i16; 16]>(_mm256_sra_epi16(transmute(a16), transmute(cnt))));
      }
    }
  }
}

fn main() {
  misc();
  carries();
  sse2();
  sse3_ssse3();
  sse42();
  pclmul();
  sha();
  f16c();
  avx();
  avx2();
}
