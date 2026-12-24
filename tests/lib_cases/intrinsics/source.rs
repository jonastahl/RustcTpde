#![feature(core_intrinsics)]
#![allow(internal_features)]

// Scalar intrinsics that `codegen_intrinsic_call` lowers itself instead of
// falling back to the library implementation.

use std::intrinsics;

// ---- ctpop ----

#[no_mangle]
fn popcnt_u8(a: u8) -> u32 {
    a.count_ones()
}

#[no_mangle]
fn popcnt_u16(a: u16) -> u32 {
    a.count_ones()
}

#[no_mangle]
fn popcnt_u32(a: u32) -> u32 {
    a.count_ones()
}

#[no_mangle]
fn popcnt_u64(a: u64) -> u32 {
    a.count_ones()
}

#[no_mangle]
fn popcnt_u128(a: u128) -> u32 {
    a.count_ones()
}

#[no_mangle]
fn popcnt_i32(a: i32) -> u32 {
    a.count_ones()
}

// ---- bswap ----

#[no_mangle]
fn bswap_u16(a: u16) -> u16 {
    a.swap_bytes()
}

#[no_mangle]
fn bswap_u32(a: u32) -> u32 {
    a.swap_bytes()
}

#[no_mangle]
fn bswap_u64(a: u64) -> u64 {
    a.swap_bytes()
}

#[no_mangle]
fn bswap_u128(a: u128) -> u128 {
    a.swap_bytes()
}

#[no_mangle]
fn to_be_u32(a: u32) -> u32 {
    a.to_be()
}

// ---- bitreverse ----

#[no_mangle]
fn bitrev_u8(a: u8) -> u8 {
    a.reverse_bits()
}

#[no_mangle]
fn bitrev_u16(a: u16) -> u16 {
    a.reverse_bits()
}

#[no_mangle]
fn bitrev_u32(a: u32) -> u32 {
    a.reverse_bits()
}

#[no_mangle]
fn bitrev_u64(a: u64) -> u64 {
    a.reverse_bits()
}

#[no_mangle]
fn bitrev_u128(a: u128) -> u128 {
    a.reverse_bits()
}

// ---- saturating arithmetic ----

#[no_mangle]
fn sat_add_u8(a: u8, b: u8) -> u8 {
    a.saturating_add(b)
}

#[no_mangle]
fn sat_sub_u8(a: u8, b: u8) -> u8 {
    a.saturating_sub(b)
}

#[no_mangle]
fn sat_add_i8(a: i8, b: i8) -> i8 {
    a.saturating_add(b)
}

#[no_mangle]
fn sat_sub_i8(a: i8, b: i8) -> i8 {
    a.saturating_sub(b)
}

#[no_mangle]
fn sat_add_u16(a: u16, b: u16) -> u16 {
    a.saturating_add(b)
}

#[no_mangle]
fn sat_sub_i16(a: i16, b: i16) -> i16 {
    a.saturating_sub(b)
}

#[no_mangle]
fn sat_add_u32(a: u32, b: u32) -> u32 {
    a.saturating_add(b)
}

#[no_mangle]
fn sat_sub_u32(a: u32, b: u32) -> u32 {
    a.saturating_sub(b)
}

#[no_mangle]
fn sat_add_i32(a: i32, b: i32) -> i32 {
    a.saturating_add(b)
}

#[no_mangle]
fn sat_sub_i32(a: i32, b: i32) -> i32 {
    a.saturating_sub(b)
}

#[no_mangle]
fn sat_add_u64(a: u64, b: u64) -> u64 {
    a.saturating_add(b)
}

#[no_mangle]
fn sat_sub_i64(a: i64, b: i64) -> i64 {
    a.saturating_sub(b)
}

#[no_mangle]
fn sat_add_i64(a: i64, b: i64) -> i64 {
    a.saturating_add(b)
}

#[no_mangle]
fn sat_add_u128(a: u128, b: u128) -> u128 {
    a.saturating_add(b)
}

#[no_mangle]
fn sat_sub_i128(a: i128, b: i128) -> i128 {
    a.saturating_sub(b)
}

// ---- black_box / is_val_statically_known ----

#[no_mangle]
fn black_box_u64(a: u64) -> u64 {
    std::hint::black_box(a).wrapping_add(1)
}

#[no_mangle]
fn black_box_pair(a: (u32, u64)) -> (u32, u64) {
    std::hint::black_box(a)
}

#[no_mangle]
fn black_box_array(a: [u8; 32]) -> u32 {
    std::hint::black_box(a).iter().map(|&x| x as u32).sum()
}

// The result may be true or false, so only check that it is a valid bool
// and does not change the computed value.
#[no_mangle]
fn statically_known_i32(a: i32) -> i32 {
    if intrinsics::is_val_statically_known(a) { a * 2 } else { a + a }
}

#[no_mangle]
fn statically_known_const() -> bool {
    intrinsics::is_val_statically_known(5u8)
}

// `pow` checks `is_val_statically_known` on the base.
#[no_mangle]
fn pow_u32(a: u32, e: u32) -> u32 {
    a.wrapping_pow(e)
}

#[no_mangle]
fn pow2_u64(e: u32) -> u64 {
    2u64.wrapping_pow(e)
}

// ---- raw_eq / compare_bytes ----

#[no_mangle]
fn raw_eq_u8x4(a: &[u8; 4], b: &[u8; 4]) -> bool {
    unsafe { intrinsics::raw_eq(a, b) }
}

#[no_mangle]
fn raw_eq_u8x16(a: &[u8; 16], b: &[u8; 16]) -> bool {
    unsafe { intrinsics::raw_eq(a, b) }
}

#[no_mangle]
fn raw_eq_u32x7(a: &[u32; 7], b: &[u32; 7]) -> bool {
    unsafe { intrinsics::raw_eq(a, b) }
}

#[no_mangle]
fn raw_eq_u8x100(a: &[u8; 100], b: &[u8; 100]) -> bool {
    unsafe { intrinsics::raw_eq(a, b) }
}

// Array equality on integers goes through `raw_eq`.
#[no_mangle]
fn array_eq_u16x8(a: [u16; 8], b: [u16; 8]) -> bool {
    a == b
}

#[no_mangle]
fn compare_bytes_direct(a: &[u8], b: &[u8], n: usize) -> i32 {
    unsafe { intrinsics::compare_bytes(a.as_ptr(), b.as_ptr(), n) }
}

// `Ord` on byte slices uses `compare_bytes`.
#[no_mangle]
fn cmp_slices(a: &[u8], b: &[u8]) -> i8 {
    a.cmp(b) as i8
}

#[no_mangle]
fn cmp_strs(a: &str, b: &str) -> bool {
    a < b
}

// ---- select_unpredictable ----

#[no_mangle]
fn select_u32(c: bool, a: u32, b: u32) -> u32 {
    std::hint::select_unpredictable(c, a, b)
}

#[no_mangle]
fn select_f64(c: bool, a: f64, b: f64) -> f64 {
    std::hint::select_unpredictable(c, a, b)
}

#[no_mangle]
fn select_pair(c: bool, a: (u64, u8), b: (u64, u8)) -> (u64, u8) {
    std::hint::select_unpredictable(c, a, b)
}

#[no_mangle]
fn select_big(c: bool, a: [u64; 5], b: [u64; 5]) -> [u64; 5] {
    std::hint::select_unpredictable(c, a, b)
}

#[no_mangle]
fn select_ptr<'a>(c: bool, a: &'a u32, b: &'a u32) -> &'a u32 {
    std::hint::select_unpredictable(c, a, b)
}

// ---- volatile ----

#[no_mangle]
unsafe fn volatile_load_u8(p: *const u8) -> u8 {
    p.read_volatile()
}

#[no_mangle]
unsafe fn volatile_load_u64(p: *const u64) -> u64 {
    p.read_volatile()
}

#[no_mangle]
unsafe fn volatile_load_f32(p: *const f32) -> f32 {
    p.read_volatile()
}

#[no_mangle]
unsafe fn volatile_load_pair(p: *const (u32, u32)) -> (u32, u32) {
    p.read_volatile()
}

#[no_mangle]
unsafe fn volatile_load_array(p: *const [u16; 12]) -> [u16; 12] {
    p.read_volatile()
}

#[no_mangle]
unsafe fn unaligned_volatile_load_u32(p: *const u32) -> u32 {
    intrinsics::unaligned_volatile_load(p)
}

#[no_mangle]
unsafe fn unaligned_volatile_load_u64(p: *const u64) -> u64 {
    intrinsics::unaligned_volatile_load(p)
}

#[no_mangle]
unsafe fn volatile_store_u16(p: *mut u16, v: u16) {
    p.write_volatile(v)
}

#[no_mangle]
unsafe fn volatile_store_u64(p: *mut u64, v: u64) {
    p.write_volatile(v)
}

#[no_mangle]
unsafe fn volatile_store_array(p: *mut [u16; 12], v: [u16; 12]) {
    p.write_volatile(v)
}

#[no_mangle]
unsafe fn unaligned_volatile_store_u32(p: *mut u32, v: u32) {
    intrinsics::unaligned_volatile_store(p, v)
}

// Two volatile loads of the same address must not be merged.
#[no_mangle]
unsafe fn volatile_twice(p: *const u32) -> u32 {
    p.read_volatile().wrapping_add(p.read_volatile())
}

// ---- typed_swap_nonoverlapping ----

#[no_mangle]
fn swap_u64(a: &mut u64, b: &mut u64) {
    std::mem::swap(a, b)
}

#[no_mangle]
fn swap_pair(a: &mut (u8, u64), b: &mut (u8, u64)) {
    std::mem::swap(a, b)
}

#[no_mangle]
fn swap_big(a: &mut [u32; 33], b: &mut [u32; 33]) {
    std::mem::swap(a, b)
}

#[no_mangle]
fn swap_f32(a: &mut f32, b: &mut f32) {
    std::mem::swap(a, b)
}

#[no_mangle]
fn replace_string(a: &mut String, b: String) -> String {
    std::mem::replace(a, b)
}

// ---- abort ----

// Only called with `false` by the test, the abort path just has to compile.
#[no_mangle]
fn abort_if(c: bool) -> u32 {
    if c {
        intrinsics::abort_immediate()
    }
    7
}

#[no_mangle]
fn process_abort_if(c: bool) -> u32 {
    if c {
        std::process::abort()
    }
    9
}

// ---- assume / likely ----

#[no_mangle]
fn assume_nonzero(a: u32, b: u32) -> u32 {
    unsafe { std::hint::assert_unchecked(b != 0) };
    a / b
}

#[no_mangle]
fn likely_branch(a: u32) -> u32 {
    if intrinsics::likely(a > 10) { a - 10 } else { a + 10 }
}

#[no_mangle]
fn unlikely_branch(a: u32) -> u32 {
    if intrinsics::unlikely(a == 0) { 1 } else { a * 3 }
}
