// Float intrinsics: the ones lowered to instructions (fabs, sqrt, copysign)
// and the ones lowered to libm calls (sin, ..., fma, powi).

#[no_mangle]
fn sqrt_f32(a: f32) -> f32 {
    a.sqrt()
}

#[no_mangle]
fn abs_f32(a: f32) -> f32 {
    a.abs()
}

#[no_mangle]
fn sin_f32(a: f32) -> f32 {
    a.sin()
}

#[no_mangle]
fn cos_f32(a: f32) -> f32 {
    a.cos()
}

#[no_mangle]
fn exp_f32(a: f32) -> f32 {
    a.exp()
}

#[no_mangle]
fn exp2_f32(a: f32) -> f32 {
    a.exp2()
}

#[no_mangle]
fn ln_f32(a: f32) -> f32 {
    a.ln()
}

#[no_mangle]
fn log2_f32(a: f32) -> f32 {
    a.log2()
}

#[no_mangle]
fn log10_f32(a: f32) -> f32 {
    a.log10()
}

#[no_mangle]
fn ceil_f32(a: f32) -> f32 {
    a.ceil()
}

#[no_mangle]
fn floor_f32(a: f32) -> f32 {
    a.floor()
}

#[no_mangle]
fn trunc_f32(a: f32) -> f32 {
    a.trunc()
}

#[no_mangle]
fn round_f32(a: f32) -> f32 {
    a.round()
}

#[no_mangle]
fn round_ties_even_f32(a: f32) -> f32 {
    a.round_ties_even()
}

#[no_mangle]
fn powf_f32(a: f32, b: f32) -> f32 {
    a.powf(b)
}

#[no_mangle]
fn powi_f32(a: f32, n: i32) -> f32 {
    a.powi(n)
}

#[no_mangle]
fn copysign_f32(a: f32, b: f32) -> f32 {
    a.copysign(b)
}

#[no_mangle]
fn fma_f32(a: f32, b: f32, c: f32) -> f32 {
    a.mul_add(b, c)
}

// Several libm calls in a row, results must survive the calls.
#[no_mangle]
fn chain_f32(a: f32, b: f32) -> f32 {
    let s = a.sin();
    let c = b.cos();
    let e = (s * c).exp();
    s + c * e + a.sqrt().floor()
}

#[no_mangle]
fn sqrt_f64(a: f64) -> f64 {
    a.sqrt()
}

#[no_mangle]
fn abs_f64(a: f64) -> f64 {
    a.abs()
}

#[no_mangle]
fn sin_f64(a: f64) -> f64 {
    a.sin()
}

#[no_mangle]
fn cos_f64(a: f64) -> f64 {
    a.cos()
}

#[no_mangle]
fn exp_f64(a: f64) -> f64 {
    a.exp()
}

#[no_mangle]
fn exp2_f64(a: f64) -> f64 {
    a.exp2()
}

#[no_mangle]
fn ln_f64(a: f64) -> f64 {
    a.ln()
}

#[no_mangle]
fn log2_f64(a: f64) -> f64 {
    a.log2()
}

#[no_mangle]
fn log10_f64(a: f64) -> f64 {
    a.log10()
}

#[no_mangle]
fn ceil_f64(a: f64) -> f64 {
    a.ceil()
}

#[no_mangle]
fn floor_f64(a: f64) -> f64 {
    a.floor()
}

#[no_mangle]
fn trunc_f64(a: f64) -> f64 {
    a.trunc()
}

#[no_mangle]
fn round_f64(a: f64) -> f64 {
    a.round()
}

#[no_mangle]
fn round_ties_even_f64(a: f64) -> f64 {
    a.round_ties_even()
}

#[no_mangle]
fn powf_f64(a: f64, b: f64) -> f64 {
    a.powf(b)
}

#[no_mangle]
fn powi_f64(a: f64, n: i32) -> f64 {
    a.powi(n)
}

#[no_mangle]
fn copysign_f64(a: f64, b: f64) -> f64 {
    a.copysign(b)
}

#[no_mangle]
fn fma_f64(a: f64, b: f64, c: f64) -> f64 {
    a.mul_add(b, c)
}

// Several libm calls in a row, results must survive the calls.
#[no_mangle]
fn chain_f64(a: f64, b: f64) -> f64 {
    let s = a.sin();
    let c = b.cos();
    let e = (s * c).exp();
    s + c * e + a.sqrt().floor()
}
